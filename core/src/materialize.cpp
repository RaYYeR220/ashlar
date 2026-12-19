#include "materialize.h"

#include "builtin_table.h"
#include "expressions.h"

#include <set>

namespace ashlar::detail {

void OrderedNames::add(const std::string& name) {
    if (live_.insert(name).second) order_.push_back(name);
}

void OrderedNames::remove(const std::string& name) { live_.erase(name); }

std::vector<std::string> OrderedNames::values() const {
    std::vector<std::string> out;
    for (const std::string& n : order_) {
        if (live_.count(n)) out.push_back(n);
    }
    return out;
}

bool containsDynamicValue(const Value& v) {
    switch (v.kind()) {
        case Kind::Expr:
        case Kind::Action:
        case Kind::Binding: return true;
        case Kind::Array:
            for (const Value& item : v.asArray()) {
                if (containsDynamicValue(item)) return true;
            }
            return false;
        case Kind::Element: return v.asElement().hasDynamicProps;
        case Kind::Object: {
            // A `{steps: [...]}` literal is evaluated too, so data cannot pose as an action.
            if (const Value* steps = v.asObject().find("steps"); steps && steps->isArray()) return true;
            for (const auto& entry : v.asObject()) {
                if (containsDynamicValue(entry.second)) return true;
            }
            return false;
        }
        default: return false;
    }
}

Value withStatementId(const Value& element, const std::string& id) {
    const Element& el = element.asElement();
    if (el.statementId == id) return element;
    Element copy = el;
    copy.statementId = id;
    return Value(std::move(copy));
}

namespace {

bool isRuntimeCall(std::string_view name, const MaterializeContext& ctx) {
    return (ctx.library ? ctx.library->callDef(name) != nullptr : isBuiltinCall(name)) || isReservedCall(name);
}

const CallDef* callDefOf(std::string_view name, const MaterializeContext& ctx) {
    return ctx.library ? ctx.library->callDef(name) : nullptr;
}

std::shared_ptr<Ast> copyNode(const Ast& node) { return std::make_shared<Ast>(node); }

AstPtr materializeExprIn(const AstPtr& node, MaterializeContext& ctx, const std::set<std::string>& scoped);

// A reference: inlined from its statement, a placeholder when missing or cyclic, a runtime
// reference for a query or mutation. Memoized per pass; a result that met an unresolved or
// cyclic reference depends on the path, so it is not.
template <typename Result, typename Compute>
Result resolveRef(const std::string& name, MaterializeContext& ctx, std::unordered_map<std::string, Result>& memo,
                  Result missing, Compute compute) {
    const auto it = ctx.syms->find(name);
    if (ctx.visiting.count(name) || it == ctx.syms->end()) {
        ctx.unresolved.push_back(name);
        return missing;
    }
    const AstPtr& target = it->second;
    if (ctx.unreached) ctx.unreached->remove(name);
    if (target->kind == AstKind::Comp && isReservedCall(target->text)) {
        return Result(ast::runtimeRef(name, target->text == "Mutation" ? RefType::Mutation : RefType::Query));
    }
    if (const auto hit = memo.find(name); hit != memo.end()) return hit->second;
    ctx.visiting.insert(name);
    Result value;
    {
        StatementScope scope(ctx, name);
        const std::size_t unresolvedBefore = ctx.unresolved.size();
        value = compute(target);
        if (ctx.unresolved.size() == unresolvedBefore) memo[name] = value;
    }
    ctx.visiting.erase(name);
    return value;
}

AstPtr resolveRefExpr(const std::string& name, MaterializeContext& ctx) {
    return resolveRef<AstPtr>(name, ctx, ctx.exprMemo, ast::placeholder(name),
                              [&](const AstPtr& target) { return materializeExpr(target, ctx); });
}

Value resolveRefValue(const std::string& name, MaterializeContext& ctx) {
    return resolveRef<Value>(name, ctx, ctx.valueMemo, Value(), [&](const AstPtr& target) {
        Value v = materializeValue(target, ctx, &name);
        return v.isElement() ? withStatementId(v, name) : v;
    });
}

// [Num 1, Ref x] with params [a, b] -> {a: Num 1, b: Ref x}; extra arguments are dropped.
NamedArgs nameArgs(const std::vector<AstPtr>& args, const std::vector<ParamDef>& params) {
    NamedArgs named;
    for (std::size_t i = 0; i < params.size() && i < args.size(); ++i) named.emplace_back(params[i].name, args[i]);
    return named;
}

// Checks a library call's literal arguments when parsing; null when the call is invalid.
std::optional<NamedArgs> mapCallArgs(const std::string& name, const std::vector<AstPtr>& args, const CallDef& def,
                                     MaterializeContext& ctx) {
    const auto& params = def.params;
    if (args.size() > params.size()) pushIssue(ctx.check, name, "", issue::excessArgs(name, params.size(), args.size()));
    NamedArgs mapped = nameArgs(args, params);
    bool invalid = false;
    const std::size_t errorsBefore = ctx.check.errors->size();
    for (const ParamDef& p : params) {
        auto slot = mapped.end();
        for (auto it = mapped.begin(); it != mapped.end(); ++it) {
            if (it->first == p.name) slot = it;
        }
        std::optional<Value> lit;
        if (slot != mapped.end()) {
            lit = ast::literalValue(*slot->second);
            if (!lit) continue;  // known only at runtime
        } else {
            lit = Value();
        }
        if (lit->isNull()) {
            if (!p.required || p.defaultValue) continue;
            const std::string path = "/" + p.name;
            const std::string sig = paramsSignature(name, params);
            pushIssue(ctx.check, name, path,
                      slot != mapped.end() ? issue::nullRequired(path, sig) : issue::missingRequired(path, sig));
            invalid = true;
            continue;
        }
        const JsonPath root;
        Checked next = validateSchemaValue(*lit, p.schema, name, root.child(p.name), ctx.check);
        if (next.state == Checked::State::Invalid) next = resolveInvalidValue(p.required, p.defaultValue);
        if (next.state == Checked::State::Invalid) {
            invalid = true;
        } else if (next.state == Checked::State::Omit) {
            mapped.erase(slot);
        } else if (next.state == Checked::State::Replaced) {
            slot->second = ast::fromValue(next.value);
        }
    }
    // An action never runs with a value the model did not write.
    if (def.kind == CallKind::Action && ctx.check.errors->size() > errorsBefore) invalid = true;
    if (invalid) return std::nullopt;
    return mapped;
}

// @Percent(3, total) -> mappedProps {part: Num 3, total: <total>}.
template <typename MaterializeArg>
AstPtr materializeCall(const Ast& node, MaterializeContext& ctx, MaterializeArg materializeArg) {
    auto out = copyNode(node);
    for (auto& a : out->children) a = materializeArg(a);
    const CallDef* def = callDefOf(node.text, ctx);
    if (!def || def->lazy) return out;
    // Built-ins coerce their arguments, so only library calls are checked.
    std::optional<NamedArgs> mapped =
        def->builtin ? std::optional<NamedArgs>(nameArgs(out->children, def->params)) : mapCallArgs(node.text, out->children, *def, ctx);
    if (mapped) {
        out->mapped = std::move(*mapped);
        return out;
    }
    // An invalid action is an empty plan, a no-op; an invalid function call is null.
    if (def->kind == CallKind::Action) return ast::comp("Action", {ast::arr({})});
    return ast::null();
}

// @Each(array, varName, template): the loop variable is in scope inside the template.
AstPtr materializeLazyBuiltin(const Ast& node, MaterializeContext& ctx, const std::set<std::string>& scoped) {
    const CallDef* def = callDefOf(node.text, ctx);
    if (!def || def->kind != CallKind::Function || !def->lazy || node.children.size() < 3) return nullptr;
    const Ast& var = *node.children[1];
    if ((var.kind != AstKind::Ref && var.kind != AstKind::Str) || var.text.empty()) return nullptr;
    std::set<std::string> inner = scoped;
    inner.insert(var.text);
    auto out = copyNode(node);
    for (std::size_t i = 0; i < out->children.size(); ++i) {
        if (i != 1) out->children[i] = materializeExprIn(out->children[i], ctx, inner);
    }
    return out;
}

AstPtr materializeExprIn(const AstPtr& node, MaterializeContext& ctx, const std::set<std::string>& scoped) {
    const Ast& n = *node;
    switch (n.kind) {
        case AstKind::Ref: return scoped.count(n.text) ? node : resolveRefExpr(n.text, ctx);
        case AstKind::Comp: {
            if (n.atCall && !isRuntimeCall(n.text, ctx)) {
                pushIssue(ctx.check, n.text, "", issue::unknownFunction(n.text));
                return ast::null();
            }
            if (AstPtr lazy = materializeLazyBuiltin(n, ctx, scoped)) return lazy;
            if (isRuntimeCall(n.text, ctx)) {
                return materializeCall(n, ctx, [&](const AstPtr& a) { return materializeExprIn(a, ctx, scoped); });
            }
            auto out = copyNode(n);
            for (auto& a : out->children) a = materializeExprIn(a, ctx, scoped);
            if (const ComponentDef* def = ctx.library ? ctx.library->component(n.text) : nullptr) {
                NamedArgs mapped;
                for (std::size_t i = 0; i < def->params.size() && i < out->children.size(); ++i) {
                    mapped.emplace_back(def->params[i].name, out->children[i]);
                }
                out->mapped = std::move(mapped);
                return out;
            }
            // An unknown component in an expression stays for the error to point at.
            pushIssue(ctx.check, n.text, "", issue::unknownComponent(n.text, ctx.library));
            return out;
        }
        case AstKind::Arr:
        case AstKind::Obj:
        case AstKind::BinOp:
        case AstKind::UnaryOp:
        case AstKind::Ternary:
        case AstKind::Member:
        case AstKind::Index:
        case AstKind::Assign: {
            auto out = copyNode(n);
            for (auto& child : out->children) child = materializeExprIn(child, ctx, scoped);
            return out;
        }
        default: return node;  // literals, placeholders, state and runtime references
    }
}

bool isRuntimeExpr(AstKind k) {
    switch (k) {
        case AstKind::StateRef:
        case AstKind::RuntimeRef:
        case AstKind::BinOp:
        case AstKind::UnaryOp:
        case AstKind::Ternary:
        case AstKind::Member:
        case AstKind::Index:
        case AstKind::Assign: return true;
        default: return false;
    }
}

Value materializeComponent(const Ast& node, MaterializeContext& ctx, const std::string* statementId) {
    const std::string& name = node.text;
    const ComponentDef* def = ctx.library ? ctx.library->component(name) : nullptr;
    if (!def) {
        pushIssue(ctx.check, name, "", issue::unknownComponent(name, ctx.library));
        return Value();
    }
    Object props;
    // Set when a required prop holds invalid data with no default: the component is dropped.
    bool dropComponent = false;
    const auto& args = node.children;
    for (std::size_t i = 0; i < def->params.size() && i < args.size(); ++i) {
        const ParamDef& param = def->params[i];
        Value value = materializeValue(args[i], ctx);
        const JsonPath root;
        Checked next = validateSchemaValue(value, param.schema, name, root.child(param.name), ctx.check);
        if (next.state == Checked::State::Invalid) next = resolveInvalidValue(param.required, param.defaultValue);
        switch (next.state) {
            case Checked::State::Invalid: dropComponent = true; props.set(param.name, std::move(value)); break;
            case Checked::State::Omit: break;
            case Checked::State::Same: props.set(param.name, std::move(value)); break;
            case Checked::State::Replaced: props.set(param.name, std::move(next.value)); break;
        }
    }
    if (args.size() > def->params.size()) {
        pushIssue(ctx.check, name, "", issue::excessArgs(name, def->params.size(), args.size()));
    }
    // Required props absent or null take their default; otherwise the component is dropped.
    bool missing = false;
    for (const ParamDef& p : def->params) {
        if (!p.required) continue;
        const Value* present = props.find(p.name);
        if (present && !present->isNull()) continue;
        if (p.defaultValue) {
            props.set(p.name, *p.defaultValue);
            continue;
        }
        const std::string path = "/" + p.name;
        const std::string sig = paramsSignature(name, def->params);
        pushIssue(ctx.check, name, path, present ? issue::nullRequired(path, sig) : issue::missingRequired(path, sig));
        missing = true;
    }
    if (missing || dropComponent) return Value();

    Element el;
    el.typeName = name;
    el.componentId = node.componentId;
    if (statementId) el.statementId = *statementId;
    el.partial = ctx.check.partial;
    el.hasDynamicProps = false;
    for (const auto& entry : props) el.hasDynamicProps = el.hasDynamicProps || containsDynamicValue(entry.second);
    el.props = std::move(props);
    return Value(std::move(el));
}

}  // namespace

AstPtr materializeExpr(const AstPtr& node, MaterializeContext& ctx) {
    const std::set<std::string> none;
    return materializeExprIn(node, ctx, none);
}

Value materializeValue(const AstPtr& nodePtr, MaterializeContext& ctx, const std::string* statementId) {
    const Ast& node = *nodePtr;
    switch (node.kind) {
        case AstKind::Ref: return resolveRefValue(node.text, ctx);
        case AstKind::Str: return Value(node.text);
        case AstKind::Num: return Value(node.number);
        case AstKind::Bool: return Value(node.boolean);
        case AstKind::Null:
        case AstKind::Placeholder: return Value();
        case AstKind::Arr: {
            Array items;
            for (const AstPtr& e : node.children) {
                if (e->kind == AstKind::Placeholder) continue;
                Value v = materializeValue(e, ctx);
                // Unresolved references and dropped components are left out of arrays.
                if (v.isNull() && (e->kind == AstKind::Comp || e->kind == AstKind::Ref)) continue;
                items.push_back(std::move(v));
            }
            return Value(std::move(items));
        }
        case AstKind::Obj: {
            Object o;
            for (std::size_t i = 0; i < node.children.size(); ++i) o.set(node.keys[i], materializeValue(node.children[i], ctx));
            return Value(std::move(o));
        }
        case AstKind::Comp: {
            if (node.atCall && !isRuntimeCall(node.text, ctx)) {
                pushIssue(ctx.check, node.text, "", issue::unknownFunction(node.text));
                return Value();
            }
            // Query and Mutation in a value position (not a statement of their own).
            if (isReservedCall(node.text)) {
                pushIssue(ctx.check, node.text, "", issue::inlineReserved(node.text));
                return Value();
            }
            if (isRuntimeCall(node.text, ctx)) {
                const std::set<std::string> none;
                if (AstPtr lazy = materializeLazyBuiltin(node, ctx, none)) return Value(lazy);
                return Value(materializeCall(node, ctx, [&](const AstPtr& a) { return materializeExpr(a, ctx); }));
            }
            return materializeComponent(node, ctx, statementId);
        }
        default:
            if (isRuntimeExpr(node.kind)) return Value(materializeExpr(nodePtr, ctx));
            return Value(nodePtr);
    }
}

}  // namespace ashlar::detail
