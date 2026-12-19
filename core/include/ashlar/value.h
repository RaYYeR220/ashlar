#pragma once

// The value model shared by the parser, the evaluator and the runtime.
//
// A Value is JSON data (null, bool, number, string, array, object) plus the four kinds a
// program produces besides data: a component instance (Element), an action plan (ActionPlan),
// a two-way binding (Binding), and an unevaluated runtime expression (Expr, only inside parse
// results). Values are immutable and share their payload, so copies are cheap and a copy is
// the "same reference" in the JavaScript sense (see Value::sameRef).

#include <ashlar/export.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace ashlar {

struct Ast;
using AstPtr = std::shared_ptr<const Ast>;

class Value;
class Object;
struct Element;
struct ActionPlan;
struct Binding;

using Array = std::vector<Value>;

enum class Kind : std::uint8_t {
    Null,
    Bool,
    Number,
    String,
    Array,
    Object,
    Element,
    Action,
    Binding,
    Expr,
    /// JavaScript `undefined`: a missing field read in an expression. It behaves like null,
    /// except that JSON leaves it out of objects (state defaults, event payloads).
    Undefined,
};

struct ASHLAR_API UndefinedTag {};

class ASHLAR_API Value {
public:
    Value() noexcept = default;
    Value(std::nullptr_t) noexcept {}
    Value(bool b) : data_(b) {}
    Value(double d) : data_(d) {}
    Value(int i) : data_(static_cast<double>(i)) {}
    Value(const char* s) : data_(std::string(s)) {}
    Value(std::string s) : data_(std::move(s)) {}
    Value(std::string_view s) : data_(std::string(s)) {}
    Value(Array a);
    Value(Object o);
    Value(Element e);
    Value(ActionPlan p);
    Value(Binding b);
    Value(AstPtr expr);
    Value(UndefinedTag) noexcept : data_(UndefinedTag{}) {}

    static Value undefined() noexcept { return Value(UndefinedTag{}); }

    Kind kind() const noexcept { return static_cast<Kind>(data_.index()); }
    bool isNull() const noexcept { return kind() == Kind::Null; }
    bool isBool() const noexcept { return kind() == Kind::Bool; }
    bool isNumber() const noexcept { return kind() == Kind::Number; }
    bool isString() const noexcept { return kind() == Kind::String; }
    bool isArray() const noexcept { return kind() == Kind::Array; }
    bool isObject() const noexcept { return kind() == Kind::Object; }
    bool isElement() const noexcept { return kind() == Kind::Element; }
    bool isAction() const noexcept { return kind() == Kind::Action; }
    bool isBinding() const noexcept { return kind() == Kind::Binding; }
    bool isExpr() const noexcept { return kind() == Kind::Expr; }
    bool isUndefined() const noexcept { return kind() == Kind::Undefined; }
    /// null or undefined (JavaScript `v == null`).
    bool isNullish() const noexcept { return isNull() || isUndefined(); }

    // Unchecked accessors: the kind must already be known (isString() before asString(), a
    // `switch (kind())`, or data Ashlar built itself). On a mismatch they abort the process,
    // since nothing can throw. For anything the model wrote (props, arguments, tool results)
    // use the checked forms below.
    bool asBool() const { return std::get<bool>(data_); }
    double asNumber() const { return std::get<double>(data_); }
    const std::string& asString() const { return std::get<std::string>(data_); }
    const Array& asArray() const;
    const Object& asObject() const;
    const Element& asElement() const;
    const ActionPlan& asAction() const;
    const Binding& asBinding() const;
    const AstPtr& asExpr() const { return std::get<AstPtr>(data_); }

    // Checked accessors: never abort. A pointer that is null when the kind differs, or the
    // fallback.
    const std::string* asStringPtr() const noexcept { return std::get_if<std::string>(&data_); }
    const Array* asArrayPtr() const noexcept;
    const Object* asObjectPtr() const noexcept;
    const Element* asElementPtr() const noexcept;
    const ActionPlan* asActionPtr() const noexcept;
    const Binding* asBindingPtr() const noexcept;
    const AstPtr* asExprPtr() const noexcept { return std::get_if<AstPtr>(&data_); }
    std::string asStringOr(std::string_view fallback = {}) const;
    /// A view of this value's own string (valid while the value lives), or the fallback.
    std::string_view asStringViewOr(std::string_view fallback = {}) const noexcept;
    double asNumberOr(double fallback = 0) const noexcept;
    bool asBoolOr(bool fallback = false) const noexcept;
    /// `getIf<T>()` for T in bool, double, std::string, Array, Object, Element, ActionPlan,
    /// Binding, AstPtr: the payload, or null when the kind differs.
    template <typename T>
    const T* getIf() const noexcept {
        if constexpr (std::is_same_v<T, Array>) {
            return asArrayPtr();
        } else if constexpr (std::is_same_v<T, Object>) {
            return asObjectPtr();
        } else if constexpr (std::is_same_v<T, Element>) {
            return asElementPtr();
        } else if constexpr (std::is_same_v<T, ActionPlan>) {
            return asActionPtr();
        } else if constexpr (std::is_same_v<T, Binding>) {
            return asBindingPtr();
        } else {
            return std::get_if<T>(&data_);
        }
    }

    /// Object field lookup; nullptr when this is not an object or has no such key.
    const Value* find(std::string_view key) const;

    /// JavaScript reference identity: primitives compare by value, everything else by payload.
    bool sameRef(const Value& other) const noexcept;

    /// Deep structural equality (numbers by value, objects by keys regardless of order).
    friend ASHLAR_API bool operator==(const Value& a, const Value& b);
    friend bool operator!=(const Value& a, const Value& b) { return !(a == b); }

private:
    using Storage = std::variant<std::monostate,
                                 bool,
                                 double,
                                 std::string,
                                 std::shared_ptr<const Array>,
                                 std::shared_ptr<const Object>,
                                 std::shared_ptr<const Element>,
                                 std::shared_ptr<const ActionPlan>,
                                 std::shared_ptr<const Binding>,
                                 AstPtr,
                                 UndefinedTag>;
    Storage data_;
};

/// A string-keyed map that keeps JavaScript property order: array-index keys ("0", "17")
/// ascending first, then the other keys in insertion order. Setting an existing key keeps
/// its position.
class ASHLAR_API Object {
public:
    using Entry = std::pair<std::string, Value>;

    Object() = default;

    const Value* find(std::string_view key) const;
    bool contains(std::string_view key) const { return find(key) != nullptr; }
    void set(std::string key, Value value);
    bool erase(std::string_view key);

    std::size_t size() const noexcept { return entries_.size(); }
    bool empty() const noexcept { return entries_.empty(); }
    std::vector<Entry>::const_iterator begin() const noexcept { return entries_.begin(); }
    std::vector<Entry>::const_iterator end() const noexcept { return entries_.end(); }
    const std::vector<Entry>& entries() const noexcept { return entries_; }

private:
    std::vector<Entry> entries_;
};

/// Whether `key` is a canonical array index ("0", "12", not "01" or "-1").
ASHLAR_API bool isArrayIndexKey(std::string_view key) noexcept;

/// A component call: its type, the statement and call it came from, and its named props.
struct ASHLAR_API Element {
    std::string typeName;
    /// The statement this element is the value of; empty for an inline call.
    std::string statementId;
    /// The call's id: its statement's name, or `name.n` for the nth call inside statement `name`.
    std::string componentId;
    Object props;
    /// Built from a statement that was still streaming.
    bool partial = false;
    /// False when every prop is a literal, so evaluation can skip the element.
    bool hasDynamicProps = true;
};

enum class RefType : std::uint8_t { Query, Mutation };

/// Data: an object with a `type` key listed in `Action([...])` (a legacy step written as data);
/// it is kept as it is, in `data`.
enum class StepKind : std::uint8_t { Run, ToAssistant, OpenUrl, Set, Reset, Custom, Data };

/// One step of an action plan. Which fields are used depends on `kind`.
struct ASHLAR_API ActionStep {
    StepKind kind = StepKind::ToAssistant;
    /// Run: the query or mutation statement id. Set: the `$name` target. Custom: the action name.
    std::string name;
    /// Run: whether `name` is a query or a mutation.
    RefType refType = RefType::Query;
    /// ToAssistant: the message. OpenUrl: the url.
    std::string text;
    /// ToAssistant: the context, null when there is none.
    Value context;
    /// Set: the value expression, evaluated when the step runs.
    AstPtr valueAst;
    /// Reset: the `$name` targets.
    std::vector<std::string> targets;
    /// Custom: the arguments keyed by the action's param names.
    Object params;
    /// Data: the object as written.
    Value data;
};

/// What an action prop holds: steps run in order when the component triggers it.
struct ASHLAR_API ActionPlan {
    std::vector<ActionStep> steps;
};

/// A `$variable` passed to a bindable prop: the component reads `target` and writes back
/// through `expr`, which is evaluated with `$value` bound to the new input.
struct ASHLAR_API Binding {
    std::string target;
    AstPtr expr;
};

}  // namespace ashlar
