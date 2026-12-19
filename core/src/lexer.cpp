#include "lexer.h"

#include <ashlar/js.h>
#include <ashlar/json.h>

namespace ashlar::detail {
namespace {

bool isDigit(char c) { return c >= '0' && c <= '9'; }
bool isAlpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool isWord(char c) { return isAlpha(c) || isDigit(c); }

// A `-` after a value is subtraction; elsewhere, before a digit, it starts a number.
bool isValueToken(Tok t) {
    switch (t) {
        case Tok::Num: case Tok::Str: case Tok::Ident: case Tok::Type: case Tok::RParen:
        case Tok::RBrack: case Tok::True: case Tok::False: case Tok::Null: case Tok::StateVar:
        case Tok::AtCall:
            return true;
        default:
            return false;
    }
}

// A double-quoted string decodes with JSON rules. When those reject it (a raw newline, a bad
// escape, a cut-off \u while streaming), the raw text between the quotes is kept.
std::string decodeDoubleQuoted(std::string_view raw, bool closed) {
    std::string_view body = raw.substr(1);
    if (closed) body.remove_suffix(1);
    // An unclosed string gets a closing quote; a trailing lone backslash then fails to decode.
    std::string out;
    if (json::decodeString(body, out)) return out;
    std::string_view stripped = raw.substr(1);
    if (!stripped.empty() && stripped.back() == '"') stripped.remove_suffix(1);
    return std::string(stripped);
}

}  // namespace

std::vector<Token> tokenize(std::string_view src) {
    std::vector<Token> tokens;
    tokens.reserve(src.size() / 3 + 4);
    const std::size_t n = src.size();
    std::size_t i = 0;

    const auto push = [&](Tok t) { tokens.push_back(Token{t, {}, 0, 0}); };
    const auto pushTwo = [&](char second, Tok both, Tok one) {
        if (i + 1 < n && src[i + 1] == second) {
            push(both);
            i += 2;
        } else {
            push(one);
            ++i;
        }
    };

    while (i < n) {
        while (i < n && (src[i] == ' ' || src[i] == '\t' || src[i] == '\r')) ++i;
        if (i >= n) break;
        const char c = src[i];

        switch (c) {
            case '\n': tokens.push_back(Token{Tok::Newline, {}, 0, i}); ++i; continue;
            case '(': push(Tok::LParen); ++i; continue;
            case ')': push(Tok::RParen); ++i; continue;
            case '[': push(Tok::LBrack); ++i; continue;
            case ']': push(Tok::RBrack); ++i; continue;
            case '{': push(Tok::LBrace); ++i; continue;
            case '}': push(Tok::RBrace); ++i; continue;
            case ',': push(Tok::Comma); ++i; continue;
            case ':': push(Tok::Colon); ++i; continue;
            case '=': pushTwo('=', Tok::EqEq, Tok::Equals); continue;
            case '!': pushTwo('=', Tok::NotEq, Tok::Not); continue;
            case '>': pushTwo('=', Tok::GreaterEq, Tok::Greater); continue;
            case '<': pushTwo('=', Tok::LessEq, Tok::Less); continue;
            // A single `&` or `|` means `&&` or `||`.
            case '&': pushTwo('&', Tok::And, Tok::And); continue;
            case '|': pushTwo('|', Tok::Or, Tok::Or); continue;
            case '.': push(Tok::Dot); ++i; continue;
            case '?': push(Tok::Question); ++i; continue;
            case '+': push(Tok::Plus); ++i; continue;
            case '*': push(Tok::Star); ++i; continue;
            case '%': push(Tok::Percent); ++i; continue;
            default: break;
        }

        if (c == '#' || (c == '/' && i + 1 < n && src[i + 1] == '/')) {
            while (i < n && src[i] != '\n') ++i;
            continue;
        }
        if (c == '/') {
            push(Tok::Slash);
            ++i;
            continue;
        }

        if (c == '"') {
            const std::size_t start = i++;
            bool closed = false;
            while (i < n) {
                if (src[i] == '\\') {
                    i += 2;
                } else if (src[i] == '"') {
                    ++i;
                    closed = true;
                    break;
                } else {
                    ++i;
                }
            }
            if (i > n) i = n;
            Token t{Tok::Str, decodeDoubleQuoted(src.substr(start, i - start), closed), 0, 0};
            tokens.push_back(std::move(t));
            continue;
        }

        if (c == '\'') {
            ++i;
            std::string value;
            while (i < n) {
                if (src[i] == '\\') {
                    ++i;
                    if (i < n) {
                        const char e = src[i];
                        if (e == 'n') value.push_back('\n');
                        else if (e == 't') value.push_back('\t');
                        else value.push_back(e);  // \' and \\ too: other escapes keep the character
                        ++i;
                    }
                } else if (src[i] == '\'') {
                    ++i;
                    break;
                } else {
                    value.push_back(src[i++]);
                }
            }
            tokens.push_back(Token{Tok::Str, std::move(value), 0, 0});
            continue;
        }

        const bool digitNext = i + 1 < n && isDigit(src[i + 1]);
        if (c == '-') {
            const bool afterValue = !tokens.empty() && isValueToken(tokens.back().type);
            if (afterValue || !digitNext) {
                push(Tok::Minus);
                ++i;
                continue;
            }
        }

        if (isDigit(c) || (c == '-' && digitNext)) {
            const std::size_t start = i;
            if (src[i] == '-') ++i;
            while (i < n && isDigit(src[i])) ++i;
            if (i + 1 < n && src[i] == '.' && isDigit(src[i + 1])) {
                ++i;
                while (i < n && isDigit(src[i])) ++i;
            }
            if (i < n && (src[i] == 'e' || src[i] == 'E')) {
                ++i;
                if (i < n && (src[i] == '+' || src[i] == '-')) ++i;
                while (i < n && isDigit(src[i])) ++i;
            }
            Token t{Tok::Num, {}, js::stringToNumber(src.substr(start, i - start)), 0};
            tokens.push_back(std::move(t));
            continue;
        }

        if (c == '$' && i + 1 < n && isAlpha(src[i + 1])) {
            const std::size_t start = i++;
            while (i < n && isWord(src[i])) ++i;
            tokens.push_back(Token{Tok::StateVar, std::string(src.substr(start, i - start)), 0, start});
            continue;
        }

        if (isAlpha(c)) {
            const std::size_t start = i;
            while (i < n && isWord(src[i])) ++i;
            const std::string_view word = src.substr(start, i - start);
            if (word == "true") push(Tok::True);
            else if (word == "false") push(Tok::False);
            else if (word == "null") push(Tok::Null);
            else tokens.push_back(Token{c >= 'A' && c <= 'Z' ? Tok::Type : Tok::Ident, std::string(word), 0, start});
            continue;
        }

        if (c == '@' && i + 1 < n && isAlpha(src[i + 1])) {
            const std::size_t start = ++i;
            while (i < n && isWord(src[i])) ++i;
            tokens.push_back(Token{Tok::AtCall, std::string(src.substr(start, i - start)), 0, 0});
            continue;
        }

        ++i;  // any other character is skipped
    }

    tokens.push_back(Token{Tok::Eof, {}, 0, n});
    return tokens;
}

}  // namespace ashlar::detail
