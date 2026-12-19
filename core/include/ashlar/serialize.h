#pragma once

// Writing a program tree back to source text (language.md, section 9.2).

#include <ashlar/ast.h>
#include <ashlar/library.h>
#include <ashlar/value.h>

#include <string>

namespace ashlar {

struct SerializeOptions {
    /// `$name` declarations written after the component statements (null defaults skipped).
    const Object* stateDeclarations = nullptr;
};

/// Serializes an element tree: the entry first, then every other element with a statement id
/// as its own statement (children before parents), props by position with trailing optional
/// nulls trimmed. Action plans write as action calls and bindings as their `$name`, so an
/// evaluated tree also parses back to the same tree.
std::string serialize(const Value& root, const Library& library, const SerializeOptions& options = {});

/// Writes one expression, adding parentheses where parsing back would regroup it.
std::string serializeExpression(const Ast& node, const Library& library);

}  // namespace ashlar
