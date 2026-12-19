#include "preprocess.h"

#include <ashlar/js.h>

#include <optional>
#include <vector>

namespace ashlar::detail {
namespace {

bool isWordChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

std::size_t skipSpaces(std::string_view s, std::size_t pos) {
    while (pos < s.size()) {
        std::size_t next = pos;
        if (!js::isSpace(js::decodeUtf8(s, next))) break;
        pos = next;
    }
    return pos;
}

std::vector<std::string_view> splitLines(std::string_view s) {
    std::vector<std::string_view> lines;
    std::size_t start = 0;
    for (;;) {
        const std::size_t nl = s.find('\n', start);
        if (nl == std::string_view::npos) {
            lines.push_back(s.substr(start));
            return lines;
        }
        lines.push_back(s.substr(start, nl - start));
        start = nl + 1;
    }
}

std::string joinLines(const std::vector<std::string_view>& lines) {
    std::string out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (i) out.push_back('\n');
        out.append(lines[i]);
    }
    return out;
}

struct FenceLine {
    std::string_view tag;
    std::string_view rest;
};

// `^[ \t]*```[ \t]*([\w.+-]*)[ \t]*(.*?)[ \t]*\r?$` on one line.
std::optional<FenceLine> matchFence(std::string_view line) {
    std::size_t i = 0;
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
    if (line.substr(i, 3) != "```") return std::nullopt;
    i += 3;
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
    const std::size_t tagStart = i;
    while (i < line.size() && (isWordChar(line[i]) || line[i] == '.' || line[i] == '+' || line[i] == '-')) ++i;
    FenceLine fence;
    fence.tag = line.substr(tagStart, i - tagStart);
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
    std::string_view rest = line.substr(i);
    if (!rest.empty() && rest.back() == '\r') rest.remove_suffix(1);
    // `.` stops at line terminators, so a \r (or U+2028/9) inside the rest fails the match.
    if (rest.find('\r') != std::string_view::npos || rest.find("\xE2\x80\xA8") != std::string_view::npos ||
        rest.find("\xE2\x80\xA9") != std::string_view::npos) {
        return std::nullopt;
    }
    while (!rest.empty() && (rest.back() == ' ' || rest.back() == '\t')) rest.remove_suffix(1);
    fence.rest = rest;
    return fence;
}

// Code on a fence opener's line (```openui root = ... or ```root = ...), or nullopt.
std::optional<std::string> openerCode(std::string_view tag, std::string_view rest) {
    if (startsStatement(rest)) return std::string(rest);
    if (!tag.empty() && !rest.empty() && rest[0] == '=' && (rest.size() < 2 || rest[1] != '=')) {
        return std::string(tag) + " " + std::string(rest);
    }
    return std::nullopt;
}

struct CodeScan {
    bool open = false;
    int depth = 0;
};

// String and bracket state after a line of code: an open "..." string, and the bracket depth.
void scanCode(std::string_view line, CodeScan& state) {
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (state.open) {
            if (c == '\\') ++i;
            else if (c == '"') state.open = false;
        } else if (c == '"') {
            state.open = true;
        } else if (c == '(' || c == '[' || c == '{') {
            ++state.depth;
        } else if ((c == ')' || c == ']' || c == '}') && state.depth > 0) {
            --state.depth;
        }
    }
}

// Whether a block's first code line, after blank and comment lines, starts a statement.
bool startsProgram(std::string_view block) {
    // Drop leading `^(\s*(//|#)[^\n]*\n)+`.
    std::size_t pos = 0;
    for (;;) {
        const std::size_t at = skipSpaces(block, pos);
        const bool comment = block.substr(at, 2) == "//" || block.substr(at, 1) == "#";
        if (!comment) break;
        const std::size_t nl = block.find('\n', at);
        if (nl == std::string_view::npos) break;
        pos = nl + 1;
    }
    return startsStatement(block.substr(pos));
}

bool isBlank(std::string_view s) { return js::trim(s).empty(); }

}  // namespace

bool startsStatement(std::string_view text) {
    std::size_t i = skipSpaces(text, 0);
    if (i < text.size() && text[i] == '$') ++i;
    if (i >= text.size()) return false;
    const char first = text[i];
    if (!((first >= 'a' && first <= 'z') || (first >= 'A' && first <= 'Z') || first == '_')) return false;
    while (i < text.size() && isWordChar(text[i])) ++i;
    i = skipSpaces(text, i);
    return i < text.size() && text[i] == '=' && (i + 1 >= text.size() || text[i + 1] != '=');
}

std::string stripFences(std::string_view input) {
    if (input.find("```") == std::string_view::npos) return std::string(input);

    std::vector<std::string> blocks;
    std::vector<std::string_view> outside;
    // The open block: its lines, with an opener-line code fragment owned separately.
    std::optional<std::vector<std::string>> body;
    bool script = false;
    CodeScan scan;

    for (std::string_view line : splitLines(input)) {
        const std::optional<FenceLine> fence = scan.open ? std::nullopt : matchFence(line);
        if (!fence) {
            if (script) continue;
            if (body) body->emplace_back(line);
            else outside.push_back(line);
            // Code lines are scanned for strings: every line inside a fence, and outside one a
            // statement and its continuation lines, so a quote in prose like `5"` is harmless.
            if (scan.open || scan.depth > 0 || body || startsStatement(line)) scanCode(line, scan);
            continue;
        }
        scan.depth = 0;  // a fence line ends any statement
        if (body) {
            // Any fence line closes an open fence; what follows it on that line is ignored.
            if (!script) {
                std::string joined;
                for (std::size_t i = 0; i < body->size(); ++i) {
                    if (i) joined.push_back('\n');
                    joined += (*body)[i];
                }
                blocks.push_back(std::move(joined));
            }
            body.reset();
            script = false;
            continue;
        }
        if (fence->rest.find("```") != std::string_view::npos) continue;  // inline code in prose
        const std::optional<std::string> code = openerCode(fence->tag, fence->rest);
        std::string tag(fence->tag);
        for (char& ch : tag) ch = static_cast<char>((ch >= 'A' && ch <= 'Z') ? ch - 'A' + 'a' : ch);
        script = tag == "openui-js";
        body.emplace();
        if (code) body->push_back(*code);
    }
    if (body && !script) {
        std::string joined;
        for (std::size_t i = 0; i < body->size(); ++i) {
            if (i) joined.push_back('\n');
            joined += (*body)[i];
        }
        blocks.push_back(std::move(joined));  // unterminated (streaming)
    }

    const auto joinBlocks = [&] {
        std::string out;
        for (std::size_t i = 0; i < blocks.size(); ++i) {
            if (i) out.push_back('\n');
            out += blocks[i];
        }
        return out;
    };

    for (const std::string& b : blocks) {
        if (startsProgram(b)) return joinBlocks();
    }
    // No fence starts a program: use an unfenced program (a stray closing ```, or js helpers).
    bool unfenced = false;
    for (std::string_view l : outside) unfenced = unfenced || startsStatement(l);
    bool allBlank = true;
    for (const std::string& b : blocks) allBlank = allBlank && isBlank(b);
    return unfenced || allBlank ? joinLines(outside) : joinBlocks();
}

std::string stripComments(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    char inStr = 0;
    bool firstLine = true;
    for (std::string_view line : splitLines(input)) {
        if (!firstLine) out.push_back('\n');
        firstLine = false;
        std::size_t cut = std::string_view::npos;
        for (std::size_t i = 0; i < line.size(); ++i) {
            const char c = line[i];
            if (inStr) {
                if (c == '\\' && i + 1 < line.size()) {
                    ++i;
                    continue;
                }
                if (c == inStr) inStr = 0;
                continue;
            }
            if (c == '"' || c == '\'') {
                inStr = c;
                continue;
            }
            if ((c == '/' && i + 1 < line.size() && line[i + 1] == '/') || c == '#') {
                cut = i;
                break;
            }
        }
        if (cut == std::string_view::npos) out.append(line);
        else out.append(js::trimEnd(line.substr(0, cut)));
    }
    return out;
}

std::string preprocess(std::string_view input) {
    return std::string(js::trim(stripComments(stripFences(js::trim(input)))));
}

}  // namespace ashlar::detail
