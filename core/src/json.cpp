#include <ashlar/json.h>

#include <ashlar/ast.h>
#include <ashlar/js.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <system_error>

namespace ashlar::json {
namespace {

constexpr int kMaxDepth = 512;

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool readHex4(std::string_view s, std::size_t at, char32_t& out) {
    if (at + 4 > s.size()) return false;
    char32_t v = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        const int h = hexValue(s[at + i]);
        if (h < 0) return false;
        v = (v << 4) | static_cast<char32_t>(h);
    }
    out = v;
    return true;
}

class Reader {
public:
    explicit Reader(std::string_view text) : s_(text) {}

    std::optional<Value> run(ParseError* error) {
        skipSpace();
        std::optional<Value> v = value(0);
        if (v) {
            skipSpace();
            if (pos_ != s_.size()) v = fail("unexpected trailing text");
        }
        if (!v && error) {
            error->offset = pos_;
            error->message = message_;
        }
        return v;
    }

private:
    std::optional<Value> fail(const char* message) {
        if (message_.empty()) message_ = message;
        return std::nullopt;
    }

    void skipSpace() {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r')) ++pos_;
    }

    bool literal(std::string_view word) {
        if (s_.substr(pos_, word.size()) != word) return false;
        pos_ += word.size();
        return true;
    }

    std::optional<Value> value(int depth) {
        if (depth > kMaxDepth) return fail("nesting too deep");
        if (pos_ >= s_.size()) return fail("unexpected end of input");
        const char c = s_[pos_];
        if (c == '{') return object(depth);
        if (c == '[') return array(depth);
        if (c == '"') {
            std::string str;
            if (!string(str)) return fail("bad string");
            return Value(std::move(str));
        }
        if (literal("true")) return Value(true);
        if (literal("false")) return Value(false);
        if (literal("null")) return Value(nullptr);
        if (c == '-' || (c >= '0' && c <= '9')) return number();
        return fail("unexpected character");
    }

    std::optional<Value> number() {
        const std::size_t start = pos_;
        if (s_[pos_] == '-') ++pos_;
        if (pos_ >= s_.size()) return fail("bad number");
        if (s_[pos_] == '0') {
            ++pos_;
        } else if (s_[pos_] >= '1' && s_[pos_] <= '9') {
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        } else {
            return fail("bad number");
        }
        if (pos_ < s_.size() && s_[pos_] == '.') {
            ++pos_;
            const std::size_t digits = pos_;
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
            if (pos_ == digits) return fail("bad number");
        }
        if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
            const std::size_t digits = pos_;
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
            if (pos_ == digits) return fail("bad number");
        }
        return Value(js::stringToNumber(s_.substr(start, pos_ - start)));
    }

    bool string(std::string& out) {
        const std::size_t open = pos_++;
        while (pos_ < s_.size()) {
            const char c = s_[pos_];
            if (c == '\\') {
                pos_ += 2;
                continue;
            }
            if (c == '"') {
                const bool ok = decodeString(s_.substr(open + 1, pos_ - open - 1), out);
                ++pos_;
                return ok;
            }
            ++pos_;
        }
        return false;
    }

    std::optional<Value> array(int depth) {
        ++pos_;
        Array items;
        skipSpace();
        if (pos_ < s_.size() && s_[pos_] == ']') {
            ++pos_;
            return Value(std::move(items));
        }
        for (;;) {
            skipSpace();
            std::optional<Value> item = value(depth + 1);
            if (!item) return std::nullopt;
            items.push_back(std::move(*item));
            skipSpace();
            if (pos_ < s_.size() && s_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < s_.size() && s_[pos_] == ']') {
                ++pos_;
                return Value(std::move(items));
            }
            return fail("expected , or ]");
        }
    }

    std::optional<Value> object(int depth) {
        ++pos_;
        Object obj;
        skipSpace();
        if (pos_ < s_.size() && s_[pos_] == '}') {
            ++pos_;
            return Value(std::move(obj));
        }
        for (;;) {
            skipSpace();
            if (pos_ >= s_.size() || s_[pos_] != '"') return fail("expected key");
            std::string key;
            if (!string(key)) return fail("bad key");
            skipSpace();
            if (pos_ >= s_.size() || s_[pos_] != ':') return fail("expected :");
            ++pos_;
            skipSpace();
            std::optional<Value> item = value(depth + 1);
            if (!item) return std::nullopt;
            obj.set(std::move(key), std::move(*item));
            skipSpace();
            if (pos_ < s_.size() && s_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < s_.size() && s_[pos_] == '}') {
                ++pos_;
                return Value(std::move(obj));
            }
            return fail("expected , or }");
        }
    }

    std::string_view s_;
    std::size_t pos_ = 0;
    std::string message_;
};

void writeIndent(std::string& out, const WriteOptions& o, int depth) {
    if (o.indent <= 0) return;
    out.push_back('\n');
    out.append(static_cast<std::size_t>(o.indent * depth), ' ');
}

void writeValue(std::string& out, const Value& v, const WriteOptions& o, int depth);

void writeObject(std::string& out, const Object& obj, const WriteOptions& o, int depth) {
    std::vector<const Object::Entry*> entries;
    entries.reserve(obj.size());
    for (const auto& e : obj) {
        if (!e.second.isUndefined()) entries.push_back(&e);  // JSON leaves undefined members out
    }
    if (entries.empty()) {
        out += "{}";
        return;
    }
    if (o.sortKeys) {
        std::sort(entries.begin(), entries.end(), [](const auto* a, const auto* b) { return a->first < b->first; });
    }
    out.push_back('{');
    bool first = true;
    for (const auto* e : entries) {
        if (!first) out.push_back(',');
        first = false;
        writeIndent(out, o, depth + 1);
        out += quote(e->first, o.escapeLineSeparators);
        out += o.indent > 0 ? ": " : ":";
        writeValue(out, e->second, o, depth + 1);
    }
    writeIndent(out, o, depth);
    out.push_back('}');
}

Value stepShape(const ActionStep& step) {
    Object o;
    switch (step.kind) {
        case StepKind::Run:
            o.set("type", "run");
            o.set("statementId", step.name);
            o.set("refType", step.refType == RefType::Query ? "query" : "mutation");
            break;
        case StepKind::ToAssistant:
            o.set("type", "continue_conversation");
            o.set("message", step.text);
            if (!step.context.isNull()) o.set("context", step.context);
            break;
        case StepKind::OpenUrl:
            o.set("type", "open_url");
            o.set("url", step.text);
            break;
        case StepKind::Set:
            o.set("type", "set");
            o.set("target", step.name);
            if (step.valueAst) o.set("valueAST", ast::toJsonShape(*step.valueAst));
            break;
        case StepKind::Reset: {
            o.set("type", "reset");
            Array targets;
            for (const auto& t : step.targets) targets.emplace_back(t);
            o.set("targets", Value(std::move(targets)));
            break;
        }
        case StepKind::Custom:
            o.set("type", "custom_action");
            o.set("name", step.name);
            o.set("params", Value(step.params));
            break;
        case StepKind::Data: return step.data;
    }
    return Value(std::move(o));
}

// The JSON shape of a non-data value, as the TypeScript reference would stringify it.
Value shapeOf(const Value& v) {
    switch (v.kind()) {
        case Kind::Element: {
            const Element& el = v.asElement();
            Object o;
            o.set("type", "element");
            o.set("typeName", el.typeName);
            o.set("props", Value(el.props));
            o.set("partial", el.partial);
            o.set("hasDynamicProps", el.hasDynamicProps);
            if (!el.componentId.empty()) o.set("componentId", el.componentId);
            if (!el.statementId.empty()) o.set("statementId", el.statementId);
            return Value(std::move(o));
        }
        case Kind::Action: {
            Array steps;
            for (const auto& s : v.asAction().steps) steps.push_back(stepShape(s));
            Object o;
            o.set("steps", Value(std::move(steps)));
            return Value(std::move(o));
        }
        case Kind::Binding: {
            Object o;
            o.set("__reactive", "assign");
            o.set("target", v.asBinding().target);
            if (v.asBinding().expr) o.set("expr", ast::toJsonShape(*v.asBinding().expr));
            return Value(std::move(o));
        }
        case Kind::Expr: return ast::toJsonShape(*v.asExpr());
        default: return v;
    }
}

void writeValue(std::string& out, const Value& v, const WriteOptions& o, int depth) {
    switch (v.kind()) {
        case Kind::Null:
        case Kind::Undefined: out += "null"; return;  // in an array, undefined writes as null
        case Kind::Bool: out += v.asBool() ? "true" : "false"; return;
        case Kind::Number:
            out += std::isfinite(v.asNumber()) ? js::numberToString(v.asNumber()) : "null";
            return;
        case Kind::String: out += quote(v.asString(), o.escapeLineSeparators); return;
        case Kind::Array: {
            const Array& a = v.asArray();
            if (a.empty()) {
                out += "[]";
                return;
            }
            out.push_back('[');
            bool first = true;
            for (const Value& item : a) {
                if (!first) out.push_back(',');
                first = false;
                writeIndent(out, o, depth + 1);
                writeValue(out, item, o, depth + 1);
            }
            writeIndent(out, o, depth);
            out.push_back(']');
            return;
        }
        case Kind::Object: writeObject(out, v.asObject(), o, depth); return;
        default: writeValue(out, shapeOf(v), o, depth); return;
    }
}

}  // namespace

bool decodeString(std::string_view body, std::string& out) {
    out.clear();
    out.reserve(body.size());
    std::size_t i = 0;
    while (i < body.size()) {
        const char c = body[i];
        if (static_cast<unsigned char>(c) < 0x20) return false;
        if (c != '\\') {
            out.push_back(c);
            ++i;
            continue;
        }
        if (i + 1 >= body.size()) return false;
        const char e = body[i + 1];
        i += 2;
        switch (e) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                char32_t unit = 0;
                if (!readHex4(body, i, unit)) return false;
                i += 4;
                // A high surrogate followed by an escaped low surrogate is one code point.
                if (unit >= 0xD800 && unit <= 0xDBFF && i + 1 < body.size() && body[i] == '\\' && body[i + 1] == 'u') {
                    char32_t low = 0;
                    if (readHex4(body, i + 2, low) && low >= 0xDC00 && low <= 0xDFFF) {
                        i += 6;
                        unit = 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00);
                    }
                }
                js::appendUtf8(out, unit);
                break;
            }
            default: return false;
        }
    }
    return true;
}

std::string quote(std::string_view s, bool escapeLineSeparators) {
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    std::size_t pos = 0;
    while (pos < s.size()) {
        const std::size_t start = pos;
        const char32_t c = js::decodeUtf8(s, pos);
        switch (c) {
            case '"': out += "\\\""; continue;
            case '\\': out += "\\\\"; continue;
            case '\b': out += "\\b"; continue;
            case '\f': out += "\\f"; continue;
            case '\n': out += "\\n"; continue;
            case '\r': out += "\\r"; continue;
            case '\t': out += "\\t"; continue;
            default: break;
        }
        if (c < 0x20 || (c >= 0xD800 && c <= 0xDFFF) || (escapeLineSeparators && (c == 0x2028 || c == 0x2029))) {
            static constexpr char kHex[] = "0123456789abcdef";
            out += "\\u";
            for (int shift = 12; shift >= 0; shift -= 4) out.push_back(kHex[(c >> shift) & 0xF]);
            continue;
        }
        out.append(s.substr(start, pos - start));
    }
    out.push_back('"');
    return out;
}

std::optional<Value> parse(std::string_view text, ParseError* error) {
    // A UTF-8 byte order mark is not JSON, but files often carry one.
    if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
    return Reader(text).run(error);
}

std::string write(const Value& value, const WriteOptions& options) {
    std::string out;
    writeValue(out, value, options, 0);
    return out;
}

Value shape(const Value& v) { return shapeOf(v); }

Value roundTrip(const Value& v) {
    if (v.isUndefined()) return v;
    std::optional<Value> parsed = parse(write(v));
    return parsed ? *parsed : Value();
}

}  // namespace ashlar::json
