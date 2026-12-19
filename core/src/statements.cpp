#include "statements.h"

namespace ashlar::detail {

AutoClosed autoClose(std::string_view input) {
    std::string stack;
    char inStr = 0;
    bool esc = false;
    for (char c : input) {
        if (esc) {
            esc = false;
            continue;
        }
        if (c == '\\' && inStr) {
            esc = true;
            continue;
        }
        if (inStr) {
            if (c == inStr) inStr = 0;
            continue;
        }
        if (c == '"' || c == '\'') {
            inStr = c;
            continue;
        }
        if (c == '(' || c == '[' || c == '{') {
            stack.push_back(c);
        } else if (!stack.empty() && ((c == ')' && stack.back() == '(') || (c == ']' && stack.back() == '[') ||
                                      (c == '}' && stack.back() == '{'))) {
            stack.pop_back();
        }
    }

    AutoClosed out;
    out.wasIncomplete = inStr != 0 || !stack.empty();
    out.text.assign(input);
    if (!out.wasIncomplete) return out;
    if (inStr) {
        if (esc) out.text.push_back('\\');
        out.text.push_back(inStr);
    }
    for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
        out.text.push_back(*it == '(' ? ')' : *it == '[' ? ']' : '}');
    }
    return out;
}

std::vector<RawStatement> split(std::vector<Token> tokens) {
    std::vector<RawStatement> stmts;
    std::size_t pos = 0;
    const std::size_t count = tokens.size();
    const auto skipLine = [&] {
        while (pos < count && tokens[pos].type != Tok::Newline && tokens[pos].type != Tok::Eof) ++pos;
    };

    while (pos < count) {
        while (pos < count && tokens[pos].type == Tok::Newline) ++pos;
        if (pos >= count || tokens[pos].type == Tok::Eof) break;

        const Token& head = tokens[pos];
        if (head.type != Tok::Ident && head.type != Tok::Type && head.type != Tok::StateVar) {
            skipLine();
            continue;
        }
        RawStatement stmt;
        stmt.id = head.text;
        stmt.idType = head.type;
        stmt.start = head.start;
        ++pos;
        if (pos >= count || tokens[pos].type != Tok::Equals) {
            skipLine();
            continue;
        }
        ++pos;

        // Collect to a newline at bracket depth 0, unless a ternary continues past it: one is
        // open, or the next line starts with `?` (or `:` while one is open).
        int depth = 0;
        int ternaryDepth = 0;
        while (pos < count && tokens[pos].type != Tok::Eof) {
            const Tok t = tokens[pos].type;
            if (t == Tok::Newline && depth <= 0 && ternaryDepth <= 0) {
                std::size_t peek = pos + 1;
                while (peek < count && tokens[peek].type == Tok::Newline) ++peek;
                const Tok next = peek < count ? tokens[peek].type : Tok::Eof;
                if (next == Tok::Question || (next == Tok::Colon && ternaryDepth > 0)) {
                    ++pos;
                    continue;
                }
                break;
            }
            if (t == Tok::Newline) {
                ++pos;
                continue;
            }
            if (t == Tok::LParen || t == Tok::LBrack || t == Tok::LBrace) {
                ++depth;
            } else if ((t == Tok::RParen || t == Tok::RBrack || t == Tok::RBrace) && depth > 0) {
                --depth;
            } else if (t == Tok::Question && depth == 0) {
                ++ternaryDepth;
            } else if (t == Tok::Colon && depth == 0 && ternaryDepth > 0) {
                --ternaryDepth;
            }
            stmt.tokens.push_back(std::move(tokens[pos++]));
        }
        stmt.end = pos < count ? tokens[pos].start : 0;
        if (!stmt.tokens.empty()) stmts.push_back(std::move(stmt));
    }
    return stmts;
}

}  // namespace ashlar::detail
