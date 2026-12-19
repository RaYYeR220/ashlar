#include <ashlar/evaluator.h>

#include <ashlar/js.h>
#include <ashlar/parser.h>

#include "builtin_table.h"
#include "builtins.h"
#include "schema_check.h"

#include <cmath>
#include <optional>

namespace ashlar {

Value unwrapFieldValue(const Value& v) {
    if (v.isObject()) {
        if (const Value* inner = v.asObject().find("value")) return *inner;
    }
    return v;
}

namespace {

// An @Each loop variable, visible to references inside the template.
struct Scope {
    const Scope* parent = nullptr;
    std::string_view name;
    const Value* value = nullptr;
};

// The element whose prop is being evaluated: failures are reported on it.
struct ReportTarget {
    const Element* element = nullptr;
    const std::string* key = nullptr;
};

// Two flavours of element evaluation, as in the reference: the tree pass reports failures on
// each element it visits; the inline pass (inside an expression) reports on the outer one.
enum class Flavor : unsigned char { Tree, Inline };

bool isObjectLike(const Value& v) { return !v.isNull() && !v.isBool() && !v.isNumber() && !v.isString(); }

AstPtr valueStateRef() { return ast::stateRef("$value"); }

Value bindingFor(const std::string& target) { return Value(Binding{target, valueStateRef()}); }

// Data shaped like a plan (`{steps: [...]}`) loses custom steps no real call made.
Value ownSteps(const Value& v) {
    if (!v.isObject()) return v;
    const Value* steps = v.asObject().find("steps");
    if (!steps || !steps->isArray()) return v;
    Array kept;
    bool dropped = false;
    for (const Value& s : steps->asArray()) {
        const Value* type = s.find("type");
        if (type && type->isString() && type->asString() == "custom_action") {
            dropped = true;
            continue;
        }
        kept.push_back(s);
    }
    if (!dropped) return v;
    Object copy = v.asObject();
    copy.set("steps", Value(std::move(kept)));
    return Value(std::move(copy));
}

// A data object passed where a step is expected (`Action([{type: "open_url", url}])`).
std::optional<ActionStep> stepFromData(const Value& v) {
    const Value* type = v.find("type");
    if (!type || !type->isString()) return std::nullopt;
    const std::string& t = type->asString();
    const auto text = [&](const char* key) {
        const Value* f = v.find(key);
        return f && !f->isNull() ? js::toString(*f) : std::string();
    };
    ActionStep step;
    if (t == "continue_conversation") {
        step.kind = StepKind::ToAssistant;
        step.text = text("message");
        if (const Value* c = v.find("context")) step.context = *c;
    } else if (t == "open_url") {
        step.kind = StepKind::OpenUrl;
        step.text = text("url");
    } else if (t == "run") {
        step.kind = StepKind::Run;
        step.name = text("statementId");
        step.refType = text("refType") == "mutation" ? RefType::Mutation : RefType::Query;
    } else if (t == "reset") {
        step.kind = StepKind::Reset;
        if (const Value* targets = v.find("targets"); targets && targets->isArray()) {
            for (const Value& target : targets->asArray()) {
                if (target.isString()) step.targets.push_back(target.asString());
            }
        }
    } else {
        return std::nullopt;  // custom steps only come from real calls
    }
    return step;
}

// Replaces references to an @Each loop variable with the element's literal, so deferred
// expressions (an action's @Set value) capture their own element. As in lang-core, the
// substitution also reaches into a nested @Each, even one that rebinds the same name.
AstPtr substituteRef(const AstPtr& node, std::string_view varName, const Value& value) {
    const Ast& n = *node;
    switch (n.kind) {
        case AstKind::Ref: return n.text == varName ? ast::fromValue(value) : node;
        case AstKind::Member: {
            AstPtr obj = substituteRef(n.children[0], varName, value);
            if (obj->kind == AstKind::Obj) {
                for (std::size_t i = 0; i < obj->keys.size(); ++i) {
                    if (obj->keys[i] == n.text) return obj->children[i];
                }
            }
            if (obj == n.children[0]) return node;
            return ast::member(std::move(obj), n.text);
        }
        case AstKind::Comp: {
            auto copy = std::make_shared<Ast>(n);
            for (auto& child : copy->children) child = substituteRef(child, varName, value);
            if (copy->mapped) {
                for (auto& entry : *copy->mapped) entry.second = substituteRef(entry.second, varName, value);
            }
            return copy;
        }
        case AstKind::Arr:
        case AstKind::Obj:
        case AstKind::BinOp:
        case AstKind::UnaryOp:
        case AstKind::Ternary:
        case AstKind::Index:
        case AstKind::Assign: {
            auto copy = std::make_shared<Ast>(n);
            for (auto& child : copy->children) child = substituteRef(child, varName, value);
            return copy;
        }
        default: return node;
    }
}

class Evaluator {
public:
    Evaluator(const EvalEnv& env, ErrorList* errors) : env_(env), errors_(errors) {}

    Value evaluateNode(const Ast& node, const Scope* scope, bool schema) {
        switch (node.kind) {
            case AstKind::Str: return Value(node.text);
            case AstKind::Num: return Value(node.number);
            case AstKind::Bool: return Value(node.boolean);
            case AstKind::Null:
            case AstKind::Placeholder: return Value();
            case AstKind::StateRef: {
                if (env_.extraScope) {
                    const Value* extra = env_.extraScope->find(node.text);
                    if (extra && !extra->isNull()) return *extra;
                }
                return state(node.text);
            }
            case AstKind::Ref:
            case AstKind::RuntimeRef: return resolve(node.text, scope);
            case AstKind::Arr: {
                Array items;
                items.reserve(node.children.size());
                for (const AstPtr& child : node.children) items.push_back(evaluateNode(*child, scope, false));
                return Value(std::move(items));
            }
            case AstKind::Obj: {
                Object o;
                for (std::size_t i = 0; i < node.children.size(); ++i) o.set(node.keys[i], evaluateNode(*node.children[i], scope, false));
                return Value(std::move(o));
            }
            case AstKind::Comp: return call(node, scope, schema);
            case AstKind::BinOp: return binary(node, scope);
            case AstKind::UnaryOp: {
                const Value operand = evaluateNode(*node.children[0], scope, false);
                if (node.op == Op::Not) return Value(!js::truthy(operand));
                return Value(-js::toNumber(operand));
            }
            case AstKind::Ternary:
                return js::truthy(evaluateNode(*node.children[0], scope, false)) ? evaluateNode(*node.children[1], scope, false)
                                                                         : evaluateNode(*node.children[2], scope, false);
            case AstKind::Member: {
                const Value obj = evaluateNode(*node.children[0], scope, false);
                if (obj.isNull()) return Value();
                if (obj.isArray()) {
                    // Pluck the field from every element; `.length` counts.
                    if (node.text == "length") return Value(static_cast<double>(obj.asArray().size()));
                    Array out;
                    out.reserve(obj.asArray().size());
                    for (const Value& item : obj.asArray()) out.push_back(detail::propertyOf(item, node.text));
                    return Value(std::move(out));
                }
                return detail::propertyOf(obj, node.text);
            }
            case AstKind::Index: {
                const Value obj = evaluateNode(*node.children[0], scope, false);
                const Value idx = evaluateNode(*node.children[1], scope, false);
                if (obj.isNull() || idx.isNull()) return Value();
                if (obj.isArray()) {
                    const double i = js::toNumber(idx);
                    const Array& a = obj.asArray();
                    if (i >= 0 && i == std::floor(i) && i < static_cast<double>(a.size())) return a[static_cast<std::size_t>(i)];
                    return Value();
                }
                return detail::propertyOf(obj, js::toString(idx));
            }
            case AstKind::Assign: return Value(Binding{node.text, node.children[0]});
        }
        return Value();
    }

    // evaluate-tree's evaluateElementProps: failures in a prop are reported on this element.
    Value elementTree(const Value& v) {
        const Element& el = v.asElement();
        if (!el.hasDynamicProps) return v;
        const ComponentDef* def = env_.library ? env_.library->component(el.typeName) : nullptr;
        Element out = el;
        Object props;
        const ReportTarget* saved = target_;
        for (const auto& [key, value] : el.props) {
            ReportTarget here{&el, &key};
            target_ = &here;
            props.set(key, propValue(value, nullptr, def && def->isBindable(key), Flavor::Tree));
        }
        target_ = saved;
        out.props = std::move(props);
        return Value(std::move(out));
    }

    // evaluator's evaluateElementInline: same walk, reports go to the enclosing element.
    Value elementInline(const Value& v, const Scope* scope) {
        const Element& el = v.asElement();
        if (!el.hasDynamicProps) return v;
        const ComponentDef* def = env_.library ? env_.library->component(el.typeName) : nullptr;
        Element out = el;
        Object props;
        for (const auto& [key, value] : el.props) {
            props.set(key, propValue(value, scope, def && def->isBindable(key), Flavor::Inline));
        }
        out.props = std::move(props);
        return Value(std::move(out));
    }

    void reportRuntime(const std::string& message) {
        if (target_ && errors_) {
            const Element& el = *target_->element;
            Error e;
            e.source = "runtime";
            e.code = "runtime-error";
            e.component = el.typeName;
            if (!el.statementId.empty()) e.statementId = el.statementId;
            e.message = "Evaluating prop \"" + *target_->key + "\" on " + el.typeName + " failed: " + message;
            e.hint = "Check the expression used for prop \"" + *target_->key + "\"";
            errors_->push_back(std::move(e));
            return;
        }
        if (env_.reportError) env_.reportError(message);
    }

private:
    Value state(std::string_view name) const { return env_.getState ? env_.getState(name) : Value(); }

    Value resolve(std::string_view name, const Scope* scope) const {
        for (const Scope* s = scope; s; s = s->parent) {
            if (s->name == name) return *s->value;
        }
        return env_.resolveRef ? env_.resolveRef(name) : Value();
    }

    Value propValue(const Value& value, const Scope* scope, bool reactive, Flavor flavor) {
        Value result = propValueInner(value, scope, reactive, flavor);
        return ownSteps(result);
    }

    Value recurseElement(const Value& el, const Scope* scope, Flavor flavor) {
        return flavor == Flavor::Tree ? elementTree(el) : elementInline(el, scope);
    }

    Value propValueInner(const Value& value, const Scope* scope, bool reactive, Flavor flavor) {
        switch (value.kind()) {
            case Kind::Null:
            case Kind::Bool:
            case Kind::Number:
            case Kind::String:
            case Kind::Action: return value;
            case Kind::Binding: return reactive ? value : state(value.asBinding().target);
            case Kind::Element: return recurseElement(value, scope, flavor);
            case Kind::Expr: {
                const Ast& node = *value.asExpr();
                if (node.kind == AstKind::StateRef && reactive) return bindingFor(node.text);
                Value result = evaluateNode(node, scope, true);
                if (result.isElement()) return recurseElement(result, scope, flavor);
                if (result.isArray()) {
                    Array out;
                    out.reserve(result.asArray().size());
                    for (const Value& item : result.asArray()) {
                        out.push_back(item.isElement() ? recurseElement(item, scope, flavor) : item);
                    }
                    return Value(std::move(out));
                }
                if (result.isBinding() && !reactive) return state(result.asBinding().target);
                return result;
            }
            case Kind::Array: {
                Array out;
                out.reserve(value.asArray().size());
                for (const Value& item : value.asArray()) out.push_back(propValue(item, scope, reactive, flavor));
                return Value(std::move(out));
            }
            case Kind::Object: {
                const Object& obj = value.asObject();
                // Data shaped like a plan is kept as it is.
                if (const Value* steps = obj.find("steps"); steps && steps->isArray()) return value;
                bool nested = false;
                for (const auto& entry : obj) nested = nested || isObjectLike(entry.second);
                if (!nested) return value;
                Object out;
                for (const auto& [key, item] : obj) out.set(key, propValue(item, scope, reactive, flavor));
                return Value(std::move(out));
            }
        }
        return value;
    }

    Value binary(const Ast& node, const Scope* scope) {
        if (node.op == Op::And) {
            Value left = evaluateNode(*node.children[0], scope, false);
            return js::truthy(left) ? evaluateNode(*node.children[1], scope, false) : left;
        }
        if (node.op == Op::Or) {
            Value left = evaluateNode(*node.children[0], scope, false);
            return js::truthy(left) ? left : evaluateNode(*node.children[1], scope, false);
        }
        const Value left = evaluateNode(*node.children[0], scope, false);
        const Value right = evaluateNode(*node.children[1], scope, false);
        switch (node.op) {
            case Op::Add:
                if (left.isString() || right.isString()) {
                    // null joins as "", not "null"
                    return Value((left.isNull() ? std::string() : js::toString(left)) +
                                 (right.isNull() ? std::string() : js::toString(right)));
                }
                return Value(js::toNumber(left) + js::toNumber(right));
            case Op::Sub: return Value(js::toNumber(left) - js::toNumber(right));
            case Op::Mul: return Value(js::toNumber(left) * js::toNumber(right));
            case Op::Div: {
                // A divisor of 0 gives 0 (language.md, section 3.2).
                const double d = js::toNumber(right);
                return Value(d == 0 ? 0.0 : js::toNumber(left) / d);
            }
            case Op::Mod: {
                const double d = js::toNumber(right);
                return Value(d == 0 ? 0.0 : std::fmod(js::toNumber(left), d));
            }
            case Op::Eq: return Value(js::looselyEqual(left, right));
            case Op::NotEq: return Value(!js::looselyEqual(left, right));
            case Op::Greater: return Value(js::toNumber(left) > js::toNumber(right));
            case Op::Less: return Value(js::toNumber(left) < js::toNumber(right));
            case Op::GreaterEq: return Value(js::toNumber(left) >= js::toNumber(right));
            case Op::LessEq: return Value(js::toNumber(left) <= js::toNumber(right));
            default: return Value();
        }
    }

    // Arguments by parameter name: the parser's mapping, else positional.
    Object namedArgs(const Ast& node, const Scope* scope, const std::vector<std::string_view>& params) {
        Object args;
        if (node.mapped) {
            for (const auto& [key, expr] : *node.mapped) args.set(key, evaluateNode(*expr, scope, false));
            return args;
        }
        for (std::size_t i = 0; i < params.size() && i < node.children.size(); ++i) {
            args.set(std::string(params[i]), evaluateNode(*node.children[i], scope, false));
        }
        return args;
    }

    static std::vector<std::string_view> builtinParams(const detail::BuiltinInfo& b) {
        return std::vector<std::string_view>(b.params.begin(), b.params.begin() + static_cast<std::ptrdiff_t>(b.paramCount));
    }

    static std::vector<std::string_view> schemaParams(const Value& paramsSchema) {
        std::vector<std::string_view> names;
        if (const Value* props = paramsSchema.find("properties"); props && props->isObject()) {
            for (const auto& entry : props->asObject()) names.push_back(entry.first);
        }
        return names;
    }

    static bool isRequiredParam(const Value& paramsSchema, std::string_view key) {
        if (const Value* req = paramsSchema.find("required"); req && req->isArray()) {
            for (const Value& r : req->asArray()) {
                if (r.isString() && r.asString() == key) return true;
            }
        }
        return false;
    }

    // A library call's arguments; an explicit null for an optional param is dropped so its
    // default applies.
    Object callArgs(const Ast& node, const Scope* scope, const Value& paramsSchema) {
        Object args = namedArgs(node, scope, schemaParams(paramsSchema));
        Object out;
        for (const auto& [key, value] : args) {
            if (value.isNull() && !isRequiredParam(paramsSchema, key)) continue;
            out.set(key, value);
        }
        return out;
    }

    // A required argument that is null, with no default: the call is null (or a no-op).
    static bool missesRequired(const Object& args, const Value& paramsSchema) {
        const Value* req = paramsSchema.find("required");
        if (!req || !req->isArray()) return false;
        const Value* props = paramsSchema.find("properties");
        for (const Value& r : req->asArray()) {
            if (!r.isString()) continue;
            const Value* v = args.find(r.asString());
            if (v && !v->isNull()) continue;
            const Value* sub = props ? props->find(r.asString()) : nullptr;
            if (!sub || !sub->find("default")) return true;
        }
        return false;
    }

    // Validates a runtime value; each violation is reported as a runtime error.
    std::optional<Value> checkValue(const Value& value, const Value& schema, std::string_view name, const std::string& path,
                                    bool strict) {
        ErrorList found;
        detail::CheckContext ctx;
        ctx.errors = &found;
        detail::Checked checked = detail::validateSchemaValue(value, schema, name, path, ctx);
        for (const Error& e : found) reportRuntime("@" + std::string(name) + ": " + e.message);
        if (checked.state == detail::Checked::State::Invalid || (strict && !found.empty())) return std::nullopt;
        if (checked.state == detail::Checked::State::Replaced) return checked.value;
        return value;
    }

    Value call(const Ast& node, const Scope* scope, bool schema) {
        if (const detail::BuiltinInfo* b = detail::findBuiltin(node.text)) {
            if (b->kind == detail::BuiltinKind::Function) {
                if (b->lazy) return each(node, scope, schema);
                return detail::callBuiltinFunction(node.text, namedArgs(node, scope, builtinParams(*b)));
            }
            return Value(actionCall(node, scope));
        }
        const Library* lib = env_.library;
        if (lib) {
            const LibraryFunction* fn = lib->function(node.text);
            const Value* fnSchema = lib->functionSchema(node.text);
            if (fn && fnSchema) return callFunction(node, scope, *fn, *fnSchema);
            if (const Value* actionSchema = lib->actionSchema(node.text)) return Value(customAction(node, scope, *actionSchema));
        }
        if (node.mapped) return componentCall(node, scope, schema);
        return Value();
    }

    Value callFunction(const Ast& node, const Scope* scope, const LibraryFunction& fn, const Value& fnSchema) {
        const Value* paramsSchema = fnSchema.find("params");
        const Value params = paramsSchema ? *paramsSchema : Value(Object());
        Object raw = callArgs(node, scope, params);
        if (missesRequired(raw, params)) return Value();
        std::optional<Value> args = checkValue(Value(raw), params, node.text, "", false);
        if (!args) return Value();
        FunctionResult result = fn(args->isObject() ? args->asObject() : Object());
        if (!result.ok) {
            reportRuntime("@" + node.text + " threw: " + result.error);
            return Value();
        }
        const Value* returns = fnSchema.find("returns");
        if (!returns) return result.value;
        std::optional<Value> checked = checkValue(result.value, *returns, node.text, "/returns", false);
        return checked ? *checked : Value();
    }

    ActionPlan customAction(const Ast& node, const Scope* scope, const Value& actionSchema) {
        const Value* paramsSchema = actionSchema.find("params");
        const Value params = paramsSchema ? *paramsSchema : Value(Object());
        Object args = callArgs(node, scope, params);
        // Any invalid argument makes the action a no-op, even an optional one with a default.
        if (missesRequired(args, params)) return {};
        std::optional<Value> checked = checkValue(Value(args), params, node.text, "", true);
        if (!checked) return {};
        ActionStep step;
        step.kind = StepKind::Custom;
        step.name = node.text;
        step.params = checked->isObject() ? checked->asObject() : Object();
        return ActionPlan{{std::move(step)}};
    }

    Value componentCall(const Ast& node, const Scope* scope, bool schema) {
        const ComponentDef* def = schema && env_.library ? env_.library->component(node.text) : nullptr;
        Element el;
        el.typeName = node.text;
        el.componentId = node.componentId;
        el.partial = false;
        el.hasDynamicProps = true;
        for (const auto& [key, expr] : *node.mapped) {
            const bool reactive = def && def->isBindable(key);
            if (expr->kind == AstKind::StateRef && reactive) {
                el.props.set(key, bindingFor(expr->text));
            } else if (expr->kind == AstKind::StateRef) {
                // Without schema context the reference stays for the tree pass.
                el.props.set(key, schema ? state(expr->text) : Value(expr));
            } else {
                el.props.set(key, evaluateNode(*expr, scope, schema));
            }
        }
        if (schema) {
            Object props;
            for (const auto& [key, v] : el.props) {
                if (v.isElement()) {
                    props.set(key, elementInline(v, scope));
                } else if (v.isArray()) {
                    Array items;
                    for (const Value& item : v.asArray()) items.push_back(item.isElement() ? elementInline(item, scope) : item);
                    props.set(key, Value(std::move(items)));
                } else {
                    props.set(key, v);
                }
            }
            el.props = std::move(props);
        }
        return Value(std::move(el));
    }

    // A step call is a one-step plan, an invalid step an empty plan; Action([...]) flattens.
    ActionPlan actionCall(const Ast& node, const Scope* scope) {
        ActionPlan plan;
        const std::string& name = node.text;
        const auto& args = node.children;
        if (name == "Action") {
            const Value list = args.empty() ? Value(Array()) : evaluateNode(*args[0], scope, false);
            if (!list.isArray()) return plan;
            for (const Value& item : list.asArray()) {
                if (item.isAction()) {
                    for (const ActionStep& s : item.asAction().steps) plan.steps.push_back(s);
                } else if (item.isObject()) {
                    if (auto s = stepFromData(item)) plan.steps.push_back(std::move(*s));
                }
            }
            return plan;
        }
        ActionStep step;
        if (name == "ToAssistant" || name == "OpenUrl") {
            const Object a = namedArgs(node, scope, builtinParams(*detail::findBuiltin(name)));
            const auto text = [&](const char* key) {
                const Value* v = a.find(key);
                return v && !v->isNull() ? js::toString(*v) : std::string();
            };
            if (name == "ToAssistant") {
                step.kind = StepKind::ToAssistant;
                step.text = text("message");
                if (const Value* c = a.find("context")) step.context = *c;
            } else {
                step.kind = StepKind::OpenUrl;
                step.text = text("url");
            }
        } else if (name == "Run") {
            if (args.empty() || args[0]->kind != AstKind::RuntimeRef) return plan;
            step.kind = StepKind::Run;
            step.name = args[0]->text;
            step.refType = args[0]->refType;
        } else if (name == "Set") {
            if (args.size() < 2 || args[0]->kind != AstKind::StateRef) return plan;
            step.kind = StepKind::Set;
            step.name = args[0]->text;
            step.valueAst = args[1];
        } else if (name == "Reset") {
            step.kind = StepKind::Reset;
            for (const AstPtr& a : args) {
                if (a->kind == AstKind::StateRef) step.targets.push_back(a->text);
            }
            if (step.targets.empty()) return plan;
        } else {
            return plan;
        }
        plan.steps.push_back(std::move(step));
        return plan;
    }

    Value each(const Ast& node, const Scope* scope, bool schema) {
        const auto& args = node.children;
        if (args.size() < 3) return Value(Array());
        const Value arr = evaluateNode(*args[0], scope, false);
        if (!arr.isArray()) return Value(Array());
        const Ast& var = *args[1];
        if ((var.kind != AstKind::Ref && var.kind != AstKind::Str) || var.text.empty()) return Value(Array());
        const std::string& varName = var.text;
        Array out;
        out.reserve(arr.asArray().size());
        for (const Value& item : arr.asArray()) {
            const AstPtr substituted = substituteRef(args[2], varName, item);
            const Scope child{scope, varName, &item};
            Value result = evaluateNode(*substituted, &child, schema);
            if (schema && result.isElement()) result = elementInline(result, &child);
            out.push_back(std::move(result));
        }
        return Value(std::move(out));
    }

    const EvalEnv& env_;
    ErrorList* errors_;
    const ReportTarget* target_ = nullptr;
};

}  // namespace

Value evaluate(const Ast& node, const EvalEnv& env) {
    Evaluator ev(env, nullptr);
    return ev.evaluateNode(node, nullptr, false);
}

Value evaluateElement(const Value& element, const EvalEnv& env, ErrorList* errors) {
    if (!element.isElement()) return element;
    Evaluator ev(env, errors);
    return ev.elementTree(element);
}

Value evaluateRoot(const ParseResult& result, const EvalEnv& env, ErrorList* errors) {
    Evaluator ev(env, errors);
    if (result.root.isElement()) return ev.elementTree(result.root);
    if (!result.rootExpression) return Value();
    Value v = ev.evaluateNode(*result.rootExpression, nullptr, true);
    if (v.isElement()) return ev.elementTree(v);
    if (errors) {
        Error e;
        e.source = "runtime";
        e.code = "no-root";
        e.statementId = "root";
        e.message = "root does not evaluate to a component";
        errors->push_back(std::move(e));
    }
    return Value();
}

}  // namespace ashlar
