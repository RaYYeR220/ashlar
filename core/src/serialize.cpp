#include <ashlar/serialize.h>

#include <ashlar/js.h>
#include <ashlar/json.h>

#include <cmath>
#include <unordered_set>
#include <vector>

namespace ashlar {
namespace {

int precedence(Op op) {
    switch (op) {
        case Op::Or: return 2;
        case Op::And: return 3;
        case Op::Eq: case Op::NotEq: return 4;
        case Op::Greater: case Op::Less: case Op::GreaterEq: case Op::LessEq: return 5;
        case Op::Add: case Op::Sub: return 6;
        case Op::Mul: case Op::Div: case Op::Mod: return 7;
        default: return 0;
    }
}

bool isIdentifier(std::string_view k) {
    if (k.empty()) return false;
    const auto alpha = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
    if (!alpha(k[0])) return false;
    for (char c : k) {
        if (!alpha(c) && !(c >= '0' && c <= '9')) return false;
    }
    return true;
}

std::string key(std::string_view k) { return isIdentifier(k) ? std::string(k) : json::quote(k); }

std::string number(double v) { return std::isfinite(v) ? js::numberToString(v) : "null"; }

class Writer {
public:
    explicit Writer(const Library& library) : lib_(library) {}

    std::string expr(const Ast& node) {
        switch (node.kind) {
            case AstKind::Str: return json::quote(node.text);
            case AstKind::Num: return number(node.number);
            case AstKind::Bool: return node.boolean ? "true" : "false";
            case AstKind::Null: return "null";
            case AstKind::Placeholder:
            case AstKind::StateRef:
            case AstKind::RuntimeRef:
            case AstKind::Ref: return node.text;
            case AstKind::Arr: return "[" + list(node.children) + "]";
            case AstKind::Obj: {
                std::string out = "{";
                for (std::size_t i = 0; i < node.children.size(); ++i) {
                    if (i) out += ", ";
                    out += key(node.keys[i]) + ": " + expr(*node.children[i]);
                }
                return out + "}";
            }
            case AstKind::BinOp: {
                // Left-associative: an operand on the right that binds no tighter needs parens.
                const int prec = precedence(node.op);
                return operand(*node.children[0], prec) + " " + opText(node.op) + " " + operand(*node.children[1], prec + 1);
            }
            case AstKind::UnaryOp: return std::string(opText(node.op)) + operand(*node.children[0], 8);
            case AstKind::Ternary:
                return operand(*node.children[0], 2) + " ? " + operand(*node.children[1], 2) + " : " + operand(*node.children[2], 2);
            case AstKind::Member: return operand(*node.children[0], 9) + "." + node.text;
            case AstKind::Index: return operand(*node.children[0], 9) + "[" + expr(*node.children[1]) + "]";
            case AstKind::Assign: return node.text + " = " + expr(*node.children[0]);
            case AstKind::Comp: {
                // Built-ins, library functions and actions take `@`; Action, Query, Mutation and
                // components do not.
                const bool at = node.text != "Action" && (lib_.callDef(node.text) || node.atCall);
                return (at ? "@" : "") + node.text + "(" + list(node.children) + ")";
            }
        }
        return "null";
    }

    std::string value(const Value& v) {
        switch (v.kind()) {
            case Kind::Null: return "null";
            case Kind::Bool: return v.asBool() ? "true" : "false";
            case Kind::Number: return number(v.asNumber());
            case Kind::String: return json::quote(v.asString());
            case Kind::Element: return elementValue(v.asElement());
            case Kind::Expr: return expr(*v.asExpr());
            case Kind::Binding: return v.asBinding().target;
            case Kind::Action: return plan(v.asAction());
            case Kind::Array: {
                std::string out = "[";
                bool first = true;
                for (const Value& item : v.asArray()) {
                    if (!first) out += ", ";
                    first = false;
                    out += value(item);
                }
                return out + "]";
            }
            case Kind::Object: {
                std::string out = "{";
                bool first = true;
                for (const auto& [k, item] : v.asObject()) {
                    if (!first) out += ", ";
                    first = false;
                    out += key(k) + ": " + value(item);
                }
                return out + "}";
            }
        }
        return "null";
    }

    std::string elementExpr(const Element& el) {
        std::vector<std::string> args;
        if (const ComponentDef* def = lib_.component(el.typeName)) {
            for (const ParamDef& p : def->params) {
                const Value* v = el.props.find(p.name);
                args.push_back(v ? value(*v) : "null");
            }
            // Trailing nulls of optional props are trimmed; a required position keeps its null.
            while (!args.empty() && args.back() == "null" && !def->params[args.size() - 1].required) args.pop_back();
        } else {
            for (const auto& entry : el.props) args.push_back(value(entry.second));
        }
        std::string out = el.typeName + "(";
        for (std::size_t i = 0; i < args.size(); ++i) {
            if (i) out += ", ";
            out += args[i];
        }
        return out + ")";
    }

    // A named element becomes its own statement (children registered first) and a reference.
    std::string elementValue(const Element& el) {
        if (el.statementId.empty()) return elementExpr(el);
        if (!registered_.count(el.statementId)) {
            registered_.insert(el.statementId);
            const std::string text = elementExpr(el);
            statements_.emplace_back(el.statementId, el.statementId + " = " + text);
        }
        return el.statementId;
    }

    const std::vector<std::pair<std::string, std::string>>& statements() const { return statements_; }

private:
    std::string list(const std::vector<AstPtr>& nodes) {
        std::string out;
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            if (i) out += ", ";
            out += expr(*nodes[i]);
        }
        return out;
    }

    std::string operand(const Ast& node, int min) {
        const std::string inner = expr(node);
        const int prec = node.kind == AstKind::Ternary ? 1
                         : node.kind == AstKind::BinOp ? precedence(node.op)
                         : node.kind == AstKind::UnaryOp ? 8
                                                         : 10;
        return prec < min ? "(" + inner + ")" : inner;
    }

    std::string step(const ActionStep& s) {
        switch (s.kind) {
            case StepKind::ToAssistant:
                return "@ToAssistant(" + json::quote(s.text) + (s.context.isNull() ? "" : ", " + value(s.context)) + ")";
            case StepKind::OpenUrl: return "@OpenUrl(" + json::quote(s.text) + ")";
            case StepKind::Set: return "@Set(" + s.name + ", " + (s.valueAst ? expr(*s.valueAst) : "null") + ")";
            case StepKind::Reset: {
                std::string out = "@Reset(";
                for (std::size_t i = 0; i < s.targets.size(); ++i) out += (i ? ", " : "") + s.targets[i];
                return out + ")";
            }
            case StepKind::Run: return "@Run(" + s.name + ")";
            case StepKind::Custom: {
                std::vector<std::string> args;
                const Value* schema = lib_.actionSchema(s.name);
                const Value* props = schema && schema->find("params") ? schema->find("params")->find("properties") : nullptr;
                if (props && props->isObject()) {
                    for (const auto& entry : props->asObject()) {
                        const Value* v = s.params.find(entry.first);
                        args.push_back(v ? value(*v) : "null");
                    }
                    while (!args.empty() && args.back() == "null") args.pop_back();
                } else {
                    for (const auto& entry : s.params) args.push_back(value(entry.second));
                }
                std::string out = "@" + s.name + "(";
                for (std::size_t i = 0; i < args.size(); ++i) out += (i ? ", " : "") + args[i];
                return out + ")";
            }
        }
        return "null";
    }

    std::string plan(const ActionPlan& p) {
        if (p.steps.size() == 1) return step(p.steps.front());
        std::string out = "Action([";
        for (std::size_t i = 0; i < p.steps.size(); ++i) out += (i ? ", " : "") + step(p.steps[i]);
        return out + "])";
    }

    const Library& lib_;
    std::vector<std::pair<std::string, std::string>> statements_;
    std::unordered_set<std::string> registered_;
};

}  // namespace

std::string serialize(const Value& root, const Library& library, const SerializeOptions& options) {
    if (!root.isElement()) return {};
    Writer w(library);
    const Element& el = root.asElement();
    const std::string rootExpr = w.elementExpr(el);
    const std::string rootId = el.statementId.empty() ? "root" : el.statementId;
    std::string out = rootId + " = " + rootExpr;
    for (const auto& [id, text] : w.statements()) {
        if (id == rootId) continue;
        out += "\n" + text;
    }
    if (options.stateDeclarations) {
        for (const auto& [name, v] : *options.stateDeclarations) {
            if (v.isNull()) continue;
            out += "\n" + name + " = " + w.value(v);
        }
    }
    return out;
}

std::string serializeExpression(const Ast& node, const Library& library) { return Writer(library).expr(node); }

}  // namespace ashlar
