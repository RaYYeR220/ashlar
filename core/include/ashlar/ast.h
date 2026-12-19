#pragma once

// Expression trees of OpenUI Lang (language.md, section 1.5).

#include <ashlar/export.h>
#include <ashlar/value.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ashlar {

enum class AstKind : std::uint8_t {
    Comp,        // a call: `Card(...)`, `@Count(...)`, `Action([...])`, `Query(...)`
    Str,
    Num,
    Bool,
    Null,
    Arr,
    Obj,
    Ref,         // a reference to a statement (or an @Each loop variable)
    Placeholder, // a reference that could not be resolved
    StateRef,    // `$name`
    RuntimeRef,  // a reference to a query or mutation, resolved by the runtime
    BinOp,
    UnaryOp,
    Ternary,
    Member,      // `a.field`
    Index,       // `a[i]`
    Assign,      // `$name = expr` inside an expression (two-way binding)
};

enum class Op : std::uint8_t {
    None,
    Add, Sub, Mul, Div, Mod,
    Eq, NotEq, Greater, Less, GreaterEq, LessEq,
    And, Or,
    Not, Neg,
};

ASHLAR_API const char* opText(Op op) noexcept;

using NamedArgs = std::vector<std::pair<std::string, AstPtr>>;

/// One expression node. Fields not used by a kind stay empty.
struct ASHLAR_API Ast {
    AstKind kind = AstKind::Null;
    /// Str: the value. Ref, Placeholder, StateRef, RuntimeRef: the name. Comp: the callee.
    /// Member: the field. Assign: the target.
    std::string text;
    double number = 0;
    bool boolean = false;
    Op op = Op::None;
    RefType refType = RefType::Query;
    /// Comp: arguments. Arr: elements. Obj: values (keys in `keys`). BinOp: {left, right}.
    /// UnaryOp: {operand}. Ternary: {cond, then, else}. Member: {object}. Index: {object, index}.
    /// Assign: {value}.
    std::vector<AstPtr> children;
    std::vector<std::string> keys;
    /// Comp: written `@Name(...)` with a name that is not a built-in.
    bool atCall = false;
    /// Comp: the call's id (see Element::componentId).
    std::string componentId;
    /// Comp: arguments named by the callee's params, once the materializer mapped them.
    std::optional<NamedArgs> mapped;
};

namespace ast {
ASHLAR_API AstPtr str(std::string v);
ASHLAR_API AstPtr num(double v);
ASHLAR_API AstPtr boolean(bool v);
ASHLAR_API AstPtr null();
ASHLAR_API AstPtr arr(std::vector<AstPtr> elements);
ASHLAR_API AstPtr obj(std::vector<std::string> keys, std::vector<AstPtr> values);
ASHLAR_API AstPtr ref(std::string name);
ASHLAR_API AstPtr placeholder(std::string name);
ASHLAR_API AstPtr stateRef(std::string name);
ASHLAR_API AstPtr runtimeRef(std::string name, RefType type);
ASHLAR_API AstPtr comp(std::string name, std::vector<AstPtr> args);
ASHLAR_API AstPtr binOp(Op op, AstPtr left, AstPtr right);
ASHLAR_API AstPtr unary(Op op, AstPtr operand);
ASHLAR_API AstPtr ternary(AstPtr cond, AstPtr then, AstPtr otherwise);
ASHLAR_API AstPtr member(AstPtr object, std::string field);
ASHLAR_API AstPtr index(AstPtr object, AstPtr indexExpr);
ASHLAR_API AstPtr assign(std::string target, AstPtr value);

/// Pre-order walk over a node, its children, and a call's mapped arguments.
ASHLAR_API void walk(const Ast& node, const std::function<void(const Ast&)>& visit);

/// A literal expression for a plain value (`{n: [1]}` -> Obj with an Arr).
ASHLAR_API AstPtr fromValue(const Value& v);

/// The value of a literal expression, or nullopt when it holds a reference or a call.
ASHLAR_API std::optional<Value> literalValue(const Ast& node);

/// The node as the TypeScript reference prints it in JSON (`{"k": "Str", "v": "x"}`).
ASHLAR_API Value toJsonShape(const Ast& node);
}  // namespace ast

}  // namespace ashlar
