#pragma once

// A component library, read from a LibrarySpec JSON document (prompt.md, section 2): the root
// component, each component's positional props, the custom functions and actions, and the
// host's implementations of the functions.

#include <ashlar/export.h>
#include <ashlar/value.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ashlar {

/// One positional parameter of a component, function or action.
struct ASHLAR_API ParamDef {
    std::string name;
    bool required = false;
    /// The schema's `default`, when it has one.
    std::optional<Value> defaultValue;
    /// The JSON Schema of the parameter, with data `$ref`s inlined. Null when unconstrained.
    Value schema;
};

enum class CallKind : std::uint8_t { Function, Action };

/// A `@Name(...)` call: a built-in, or one of the library's functions or actions.
struct ASHLAR_API CallDef {
    CallKind kind = CallKind::Function;
    std::vector<ParamDef> params;
    /// Built-ins coerce their arguments, so they are mapped by name and not validated.
    bool builtin = false;
    /// Lazy built-ins (@Each, Action, @Run, @Set, @Reset) receive their arguments unevaluated.
    bool lazy = false;
};

struct ASHLAR_API ComponentDef {
    std::string name;
    std::string signature;
    std::string description;
    /// Positional order: the key order of the component's `properties`.
    std::vector<ParamDef> params;
    /// Props whose signature prints `$binding<...>`: a `$variable` there is a two-way binding.
    std::vector<std::string> bindable;

    const ParamDef* param(std::string_view propName) const;
    bool isBindable(std::string_view propName) const;
};

/// What a custom function returns: a value, or a failure (the TypeScript reference's throw),
/// which the evaluator reports as `runtime-error`.
struct ASHLAR_API FunctionResult {
    bool ok = true;
    Value value;
    std::string error;

    static FunctionResult success(Value v) { return {true, std::move(v), {}}; }
    static FunctionResult failure(std::string message) { return {false, Value(), std::move(message)}; }
};

/// A custom function's implementation. Receives the arguments keyed by parameter name.
/// Must be pure and synchronous (language.md, section 3.6).
using LibraryFunction = std::function<FunctionResult(const Object& args)>;

/// Hashing for maps keyed by std::string that look up by std::string_view without copying.
struct ASHLAR_API StringHash {
    using is_transparent = void;
    std::size_t operator()(std::string_view s) const noexcept { return std::hash<std::string_view>{}(s); }
};

template <typename T>
using StringMap = std::unordered_map<std::string, T, StringHash, std::equal_to<>>;

class ASHLAR_API Library {
public:
    struct LoadResult {
        std::shared_ptr<Library> library;
        std::string error;
    };

    /// Reads a LibrarySpec JSON document.
    static LoadResult fromSpecJson(std::string_view json);
    /// Reads a LibrarySpec already parsed to a Value.
    static LoadResult fromSpec(const Value& spec);

    /// The root component used for the fallback entry; empty when the spec has none.
    const std::string& root() const noexcept { return root_; }

    const ComponentDef* component(std::string_view name) const;
    /// Components in the order the schema lists them.
    const std::vector<ComponentDef>& components() const noexcept { return components_; }

    /// Built-ins first, then the library's functions and actions.
    const CallDef* callDef(std::string_view name) const;

    /// The schema of a custom function (`{params, returns?}`) or action (`{params}`).
    const Value* functionSchema(std::string_view name) const;
    const Value* actionSchema(std::string_view name) const;
    /// The library's action names, in schema order.
    const std::vector<std::string>& actionNames() const noexcept { return actionNames_; }

    /// Registers the host's implementation of a custom function.
    void setFunction(std::string name, LibraryFunction fn);
    const LibraryFunction* function(std::string_view name) const;

    /// The `$defs` entry of a component, as written in the spec (for hints).
    const Value* componentSchema(std::string_view name) const;

private:
    std::string root_;
    std::vector<ComponentDef> components_;
    StringMap<std::size_t> componentIndex_;
    StringMap<CallDef> callDefs_;
    Value functions_;
    Value actions_;
    Value defs_;
    std::vector<std::string> actionNames_;
    StringMap<LibraryFunction> implementations_;
};

/// The built-in call names: functions, action steps and `Action`.
ASHLAR_API bool isBuiltinCall(std::string_view name) noexcept;
/// `Query` and `Mutation`, the reserved statement forms.
ASHLAR_API bool isReservedCall(std::string_view name) noexcept;

}  // namespace ashlar
