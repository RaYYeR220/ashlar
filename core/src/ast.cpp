#include <ashlar/ast.h>

namespace ashlar {

const char* opText(Op op) noexcept {
    switch (op) {
        case Op::Add: return "+";
        case Op::Sub: return "-";
        case Op::Mul: return "*";
        case Op::Div: return "/";
        case Op::Mod: return "%";
        case Op::Eq: return "==";
        case Op::NotEq: return "!=";
        case Op::Greater: return ">";
        case Op::Less: return "<";
        case Op::GreaterEq: return ">=";
        case Op::LessEq: return "<=";
        case Op::And: return "&&";
        case Op::Or: return "||";
        case Op::Not: return "!";
        case Op::Neg: return "-";
        case Op::None: break;
    }
    return "";
}

namespace ast {
namespace {

std::shared_ptr<Ast> make(AstKind kind) {
    auto node = std::make_shared<Ast>();
    node->kind = kind;
    return node;
}

}  // namespace

AstPtr str(std::string v) {
    auto n = make(AstKind::Str);
    n->text = std::move(v);
    return n;
}

AstPtr num(double v) {
    auto n = make(AstKind::Num);
    n->number = v;
    return n;
}

AstPtr boolean(bool v) {
    auto n = make(AstKind::Bool);
    n->boolean = v;
    return n;
}

AstPtr null() { return make(AstKind::Null); }

AstPtr arr(std::vector<AstPtr> elements) {
    auto n = make(AstKind::Arr);
    n->children = std::move(elements);
    return n;
}

AstPtr obj(std::vector<std::string> keys, std::vector<AstPtr> values) {
    auto n = make(AstKind::Obj);
    n->keys = std::move(keys);
    n->children = std::move(values);
    return n;
}

AstPtr ref(std::string name) {
    auto n = make(AstKind::Ref);
    n->text = std::move(name);
    return n;
}

AstPtr placeholder(std::string name) {
    auto n = make(AstKind::Placeholder);
    n->text = std::move(name);
    return n;
}

AstPtr stateRef(std::string name) {
    auto n = make(AstKind::StateRef);
    n->text = std::move(name);
    return n;
}

AstPtr runtimeRef(std::string name, RefType type) {
    auto n = make(AstKind::RuntimeRef);
    n->text = std::move(name);
    n->refType = type;
    return n;
}

AstPtr comp(std::string name, std::vector<AstPtr> args) {
    auto n = make(AstKind::Comp);
    n->text = std::move(name);
    n->children = std::move(args);
    return n;
}

AstPtr binOp(Op op, AstPtr left, AstPtr right) {
    auto n = make(AstKind::BinOp);
    n->op = op;
    n->children = {std::move(left), std::move(right)};
    return n;
}

AstPtr unary(Op op, AstPtr operand) {
    auto n = make(AstKind::UnaryOp);
    n->op = op;
    n->children = {std::move(operand)};
    return n;
}

AstPtr ternary(AstPtr cond, AstPtr then, AstPtr otherwise) {
    auto n = make(AstKind::Ternary);
    n->children = {std::move(cond), std::move(then), std::move(otherwise)};
    return n;
}

AstPtr member(AstPtr object, std::string field) {
    auto n = make(AstKind::Member);
    n->text = std::move(field);
    n->children = {std::move(object)};
    return n;
}

AstPtr index(AstPtr object, AstPtr indexExpr) {
    auto n = make(AstKind::Index);
    n->children = {std::move(object), std::move(indexExpr)};
    return n;
}

AstPtr assign(std::string target, AstPtr value) {
    auto n = make(AstKind::Assign);
    n->text = std::move(target);
    n->children = {std::move(value)};
    return n;
}

void walk(const Ast& node, const std::function<void(const Ast&)>& visit) {
    visit(node);
    for (const AstPtr& child : node.children) {
        if (child) walk(*child, visit);
    }
    if (node.mapped) {
        for (const auto& entry : *node.mapped) {
            if (entry.second) walk(*entry.second, visit);
        }
    }
}

AstPtr fromValue(const Value& v) {
    switch (v.kind()) {
        case Kind::Bool: return boolean(v.asBool());
        case Kind::Number: return num(v.asNumber());
        case Kind::String: return str(v.asString());
        case Kind::Array: {
            std::vector<AstPtr> items;
            items.reserve(v.asArray().size());
            for (const Value& item : v.asArray()) items.push_back(fromValue(item));
            return arr(std::move(items));
        }
        case Kind::Object: {
            std::vector<std::string> keys;
            std::vector<AstPtr> values;
            for (const auto& [key, item] : v.asObject()) {
                keys.push_back(key);
                values.push_back(fromValue(item));
            }
            return obj(std::move(keys), std::move(values));
        }
        case Kind::Expr: return v.asExpr();
        default: return null();
    }
}

std::optional<Value> literalValue(const Ast& node) {
    switch (node.kind) {
        case AstKind::Str: return Value(node.text);
        case AstKind::Num: return Value(node.number);
        case AstKind::Bool: return Value(node.boolean);
        case AstKind::Null: return Value(nullptr);
        case AstKind::Arr: {
            Array items;
            items.reserve(node.children.size());
            for (const AstPtr& child : node.children) {
                std::optional<Value> lit = literalValue(*child);
                if (!lit) return std::nullopt;
                items.push_back(std::move(*lit));
            }
            return Value(std::move(items));
        }
        case AstKind::Obj: {
            Object o;
            for (std::size_t i = 0; i < node.children.size(); ++i) {
                std::optional<Value> lit = literalValue(*node.children[i]);
                if (!lit) return std::nullopt;
                o.set(node.keys[i], std::move(*lit));
            }
            return Value(std::move(o));
        }
        default: return std::nullopt;
    }
}

namespace {

const char* kindName(AstKind k) {
    switch (k) {
        case AstKind::Comp: return "Comp";
        case AstKind::Str: return "Str";
        case AstKind::Num: return "Num";
        case AstKind::Bool: return "Bool";
        case AstKind::Null: return "Null";
        case AstKind::Arr: return "Arr";
        case AstKind::Obj: return "Obj";
        case AstKind::Ref: return "Ref";
        case AstKind::Placeholder: return "Ph";
        case AstKind::StateRef: return "StateRef";
        case AstKind::RuntimeRef: return "RuntimeRef";
        case AstKind::BinOp: return "BinOp";
        case AstKind::UnaryOp: return "UnaryOp";
        case AstKind::Ternary: return "Ternary";
        case AstKind::Member: return "Member";
        case AstKind::Index: return "Index";
        case AstKind::Assign: return "Assign";
    }
    return "Null";
}

Value shapeList(const std::vector<AstPtr>& nodes) {
    Array out;
    out.reserve(nodes.size());
    for (const AstPtr& n : nodes) out.push_back(toJsonShape(*n));
    return Value(std::move(out));
}

}  // namespace

Value toJsonShape(const Ast& node) {
    Object o;
    o.set("k", kindName(node.kind));
    switch (node.kind) {
        case AstKind::Comp: {
            o.set("name", node.text);
            o.set("args", shapeList(node.children));
            if (node.mapped) {
                Object mapped;
                for (const auto& [key, value] : *node.mapped) mapped.set(key, toJsonShape(*value));
                o.set("mappedProps", Value(std::move(mapped)));
            }
            if (node.atCall) o.set("fn", true);
            if (!node.componentId.empty()) o.set("componentId", node.componentId);
            break;
        }
        case AstKind::Str: o.set("v", node.text); break;
        case AstKind::Num: o.set("v", node.number); break;
        case AstKind::Bool: o.set("v", node.boolean); break;
        case AstKind::Null: break;
        case AstKind::Arr: o.set("els", shapeList(node.children)); break;
        case AstKind::Obj: {
            Array entries;
            for (std::size_t i = 0; i < node.children.size(); ++i) {
                entries.emplace_back(Array{Value(node.keys[i]), toJsonShape(*node.children[i])});
            }
            o.set("entries", Value(std::move(entries)));
            break;
        }
        case AstKind::Ref:
        case AstKind::Placeholder:
        case AstKind::StateRef: o.set("n", node.text); break;
        case AstKind::RuntimeRef:
            o.set("n", node.text);
            o.set("refType", node.refType == RefType::Query ? "query" : "mutation");
            break;
        case AstKind::BinOp:
            o.set("op", opText(node.op));
            o.set("left", toJsonShape(*node.children[0]));
            o.set("right", toJsonShape(*node.children[1]));
            break;
        case AstKind::UnaryOp:
            o.set("op", opText(node.op));
            o.set("operand", toJsonShape(*node.children[0]));
            break;
        case AstKind::Ternary:
            o.set("cond", toJsonShape(*node.children[0]));
            o.set("then", toJsonShape(*node.children[1]));
            o.set("else", toJsonShape(*node.children[2]));
            break;
        case AstKind::Member:
            o.set("obj", toJsonShape(*node.children[0]));
            o.set("field", node.text);
            break;
        case AstKind::Index:
            o.set("obj", toJsonShape(*node.children[0]));
            o.set("index", toJsonShape(*node.children[1]));
            break;
        case AstKind::Assign:
            o.set("target", node.text);
            o.set("value", toJsonShape(*node.children[0]));
            break;
    }
    return Value(std::move(o));
}

}  // namespace ast
}  // namespace ashlar
