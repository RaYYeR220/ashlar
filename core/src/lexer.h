#pragma once

// Tokens of OpenUI Lang (language.md, section 1.3). Lexing never fails: unknown characters
// are skipped.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ashlar::detail {

enum class Tok : std::uint8_t {
    Newline, LParen, RParen, LBrack, RBrack, LBrace, RBrace, Comma, Colon, Equals,
    True, False, Null, Eof,
    Str,        // text: the decoded string
    Num,        // number
    Ident,      // lowercase identifier: a reference
    Type,       // uppercase identifier: a component name or a reference
    StateVar,   // `$name` (text includes the `$`)
    Dot, Plus, Minus, Star, Slash, Percent,
    EqEq, NotEq, Greater, Less, GreaterEq, LessEq, And, Or, Not, Question,
    AtCall,     // `@name` (text without the `@`)
};

struct Token {
    Tok type = Tok::Eof;
    std::string text;
    double number = 0;
    /// Source offset, kept on the tokens that can open or close a statement.
    std::size_t start = 0;
};

std::vector<Token> tokenize(std::string_view src);

}  // namespace ashlar::detail
