#include <ashlar/message.h>

#include <ashlar/json.h>

#include <optional>
#include <vector>

namespace ashlar {
namespace {

constexpr std::string_view kPrefix = "]]>openui:";
constexpr std::string_view kContentMarker = "]]>openui:content";

bool startsWith(std::string_view s, std::string_view p) { return s.substr(0, p.size()) == p; }

std::string_view stripCr(std::string_view line) {
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    return line;
}

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// decodeURIComponent with `+` as space; malformed escapes leave the text as it was.
std::string decodeComponent(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '+') {
            out.push_back(' ');
        } else if (s[i] == '%') {
            if (i + 2 >= s.size()) return std::string(s);
            const int hi = hexDigit(s[i + 1]);
            const int lo = hexDigit(s[i + 2]);
            if (hi < 0 || lo < 0) return std::string(s);
            out.push_back(static_cast<char>(hi * 16 + lo));
            i += 2;
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

Object readAttributes(std::string_view query) {
    Object out;
    std::size_t start = 0;
    while (start <= query.size()) {
        std::size_t amp = query.find('&', start);
        if (amp == std::string_view::npos) amp = query.size();
        const std::string_view pair = query.substr(start, amp - start);
        const std::size_t eq = pair.find('=');
        const std::string key = decodeComponent(eq == std::string_view::npos ? pair : pair.substr(0, eq));
        if (!key.empty()) out.set(key, eq == std::string_view::npos ? std::string() : decodeComponent(pair.substr(eq + 1)));
        start = amp + 1;
    }
    return out;
}

struct Marker {
    std::string kind;
    std::string_view query;
};

// `^\]\]>openui:([a-z]+)(?:\?(.*))?$`
std::optional<Marker> matchMarker(std::string_view line) {
    if (!startsWith(line, kPrefix)) return std::nullopt;
    std::size_t i = kPrefix.size();
    const std::size_t kindStart = i;
    while (i < line.size() && line[i] >= 'a' && line[i] <= 'z') ++i;
    if (i == kindStart) return std::nullopt;
    Marker m{std::string(line.substr(kindStart, i - kindStart)), {}};
    if (i == line.size()) return m;
    if (line[i] != '?') return std::nullopt;
    m.query = line.substr(i + 1);
    if (m.query.find('\r') != std::string_view::npos) return std::nullopt;
    return m;
}

struct Section {
    std::optional<std::string> kind;
    Object attributes;
    std::vector<std::string> lines;
};

std::string joinLines(const std::vector<std::string>& lines) {
    std::string out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (i) out.push_back('\n');
        out += lines[i];
    }
    return out;
}

}  // namespace

ParsedMessage parseMessage(std::string_view raw, bool streaming) {
    ParsedMessage msg;
    if (raw.find("]]>") == std::string_view::npos) {
        // No marker: all content, except a streaming last line that may still become one.
        const std::size_t nl = raw.rfind('\n');
        const std::string_view last = nl == std::string_view::npos ? raw : raw.substr(nl + 1);
        const bool held = streaming && !last.empty() && startsWith(kPrefix, last);
        if (held) msg.content = std::string(stripCr(raw.substr(0, nl == std::string_view::npos ? 0 : nl)));
        else msg.content = std::string(raw);
        return msg;
    }

    // A regenerated response writes its content line right after the cut-off text: start it on
    // its own line so the last content wins.
    std::string text;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (i > 0 && raw[i - 1] != '\n' && startsWith(raw.substr(i), kContentMarker)) {
            const std::string_view after = raw.substr(i + kContentMarker.size());
            if (after.empty() || after[0] == '?' || after[0] == '\n' || startsWith(after, "\r\n")) text.push_back('\n');
        }
        text.push_back(raw[i]);
    }
    if (streaming) {
        // Hold back a mid-line `]]>openui:con` that may become a content line.
        const std::size_t at = text.rfind("]]>");
        if (at != std::string::npos && at > 0 && text[at - 1] != '\n') {
            bool tail = true;
            for (std::size_t i = at + 3; i < text.size(); ++i) tail = tail && ((text[i] >= 'a' && text[i] <= 'z') || text[i] == ':');
            if (tail && startsWith(kContentMarker, std::string_view(text).substr(at))) text.resize(at);
        }
    }
    std::vector<std::string> lines;
    {
        std::size_t start = 0;
        for (;;) {
            const std::size_t nl = text.find('\n', start);
            if (nl == std::string::npos) {
                lines.push_back(text.substr(start));
                break;
            }
            lines.push_back(text.substr(start, nl - start));
            start = nl + 1;
        }
    }
    const std::string& lastLine = lines.back();
    const bool held = streaming && !lastLine.empty() && (startsWith(lastLine, kPrefix) || startsWith(kPrefix, lastLine));
    if (held) lines.pop_back();

    std::vector<Section> sections(1);
    // The newline (and its \r) before a marker is not part of the body.
    const auto close = [&] {
        auto& body = sections.back().lines;
        if (!body.empty() && !body.back().empty() && body.back().back() == '\r') body.back().pop_back();
    };
    std::size_t endAt = 0;
    bool hasEnd = false;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::optional<Marker> marker = matchMarker(stripCr(lines[i]));
        if (!marker) {
            sections.back().lines.push_back(lines[i]);
            continue;
        }
        close();
        if (marker->kind == "end") {
            endAt = sections.size() - 1;
            hasEnd = true;
            if (i + 2 == lines.size() && lines[i + 1].empty()) break;
            continue;
        }
        Section s;
        s.kind = marker->kind;
        s.attributes = readAttributes(marker->query);
        sections.push_back(std::move(s));
    }
    if (held) close();

    // The last content wins; text before the first marker is content only when there is none.
    std::size_t win = 0;
    std::optional<std::size_t> context;
    for (std::size_t i = 0; i < sections.size(); ++i) {
        if (sections[i].kind == "content") win = i;
        if (sections[i].kind == "context") context = i;
    }
    if (context && *context > win) {
        const std::string body = joinLines(sections[*context].lines);
        const std::optional<Value> parsed = json::parse(body);
        msg.context = parsed ? *parsed : Value(body);
    }
    msg.content = joinLines(sections[win].lines);
    msg.attributes = sections[win].attributes;
    // Like context, an end before the winning content belongs to an earlier attempt.
    msg.end = hasEnd && endAt >= win;
    return msg;
}

ResponseBundle parseResponse(std::string_view response, bool streaming) {
    ResponseBundle out;
    // Framed once a content line is in; a content line still streaming does not count yet.
    bool framed = false;
    std::size_t start = 0;
    while (start <= response.size()) {
        std::size_t nl = response.find('\n', start);
        const bool hasNewline = nl != std::string_view::npos;
        if (!hasNewline) nl = response.size();
        const std::string_view line = stripCr(response.substr(start, nl - start));
        if (line == kContentMarker || startsWith(line, std::string(kContentMarker) + "?")) {
            framed = !streaming || hasNewline;
            break;
        }
        start = nl + 1;
    }
    const ParsedMessage msg = parseMessage(response, streaming);
    out.program = msg.content;
    if (!framed && !msg.end) return out;
    out.framed = true;
    out.complete = msg.end || !streaming || !framed;
    return out;
}

}  // namespace ashlar
