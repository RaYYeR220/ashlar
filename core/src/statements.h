#pragma once

// Statement boundaries (language.md, section 1.4) and implicit closing of a streamed tail
// (section 4, rule 2).

#include "lexer.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ashlar::detail {

struct AutoClosed {
    std::string text;
    bool wasIncomplete = false;
};

/// Closes an unterminated string (adding a `\` first when it ends mid-escape), then the open
/// brackets in reverse order. A closing bracket that does not match is skipped.
AutoClosed autoClose(std::string_view input);

struct RawStatement {
    std::string id;
    Tok idType = Tok::Ident;
    std::vector<Token> tokens;
    /// Source offsets: `start` at the name, `end` at the newline or end that closes it.
    std::size_t start = 0;
    std::size_t end = 0;
};

/// Splits tokens into `name = expression` statements. Lines without that shape are skipped.
std::vector<RawStatement> split(std::vector<Token> tokens);

}  // namespace ashlar::detail
