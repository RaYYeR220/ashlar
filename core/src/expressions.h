#pragma once

// The expression parser (language.md, sections 1.5 and 1.6): a Pratt parser over one
// statement's tokens. It never fails; a token that starts nothing reads as null.

#include "lexer.h"

#include <ashlar/ast.h>

#include <string_view>
#include <vector>

namespace ashlar::detail {

/// Parses an expression. When `statementId` is given, component calls get their ids: the
/// statement's own call its name, an inline call `name.n` in source order.
AstPtr parseExpression(const std::vector<Token>& tokens, std::string_view statementId = {});

/// A call to a library component: not an `@` function, a built-in, `Query` or `Mutation`.
bool isComponentCall(const Ast& node) noexcept;

}  // namespace ashlar::detail
