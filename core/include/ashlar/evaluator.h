#pragma once

// Evaluation (language.md, section 3): expressions to values, and a parsed element tree to the
// evaluated tree a renderer draws.

#include <ashlar/ast.h>
#include <ashlar/errors.h>
#include <ashlar/export.h>
#include <ashlar/library.h>
#include <ashlar/value.h>

#include <functional>
#include <string>
#include <string_view>

namespace ashlar {

struct ParseResult;

/// What evaluation reads from its host. Every callback may be empty.
struct ASHLAR_API EvalEnv {
    /// `$name` -> its value; null when unset. Form field wrappers (`{value, componentType}`)
    /// should already be unwrapped.
    std::function<Value(std::string_view name)> getState;
    /// A query or mutation statement -> its current result; null otherwise.
    std::function<Value(std::string_view name)> resolveRef;
    /// Custom functions and actions, and which props are bindable. May be null.
    const Library* library = nullptr;
    /// Extra `$` names that shadow the store (the binding setter's `$value`).
    const Object* extraScope = nullptr;
    /// Receives evaluation failures outside element props (a function that failed, ...).
    std::function<void(const std::string& message)> reportError;
};

/// Evaluates one expression.
ASHLAR_API Value evaluate(const Ast& node, const EvalEnv& env);

/// Evaluates an element's props, recursively: the tree a renderer draws. Bindable props keep a
/// `Binding`, action props an `ActionPlan`; everything else becomes plain values. Failures in
/// a prop are reported to `errors` as `runtime-error` on the element's statement.
ASHLAR_API Value evaluateElement(const Value& element, const EvalEnv& env, ErrorList* errors);

/// Evaluates the entry: the parsed root, or the component a runtime entry (`root = $t ? A : B`)
/// picks. Null when nothing renders; a runtime entry that gives no component reports `no-root`.
ASHLAR_API Value evaluateRoot(const ParseResult& result, const EvalEnv& env, ErrorList* errors);

/// The value a store entry reads as in expressions: a form field's `value`, else itself.
ASHLAR_API Value unwrapFieldValue(const Value& v);

}  // namespace ashlar
