// JavaScript conversions and comparisons over Value, plus UTF-8 helpers that count like
// JavaScript strings (UTF-16 code units).

#include <ashlar/js.h>

#include <cmath>
#include <limits>

namespace ashlar::js {

char32_t decodeUtf8(std::string_view s, std::size_t& pos) noexcept {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(s[i]); };
    const unsigned char b0 = byte(pos);
    if (b0 < 0x80) {
        ++pos;
        return b0;
    }
    int extra = 0;
    char32_t cp = 0;
    if ((b0 & 0xE0) == 0xC0) {
        extra = 1;
        cp = b0 & 0x1F;
    } else if ((b0 & 0xF0) == 0xE0) {
        extra = 2;
        cp = b0 & 0x0F;
    } else if ((b0 & 0xF8) == 0xF0) {
        extra = 3;
        cp = b0 & 0x07;
    } else {
        ++pos;
        return b0;
    }
    if (pos + static_cast<std::size_t>(extra) >= s.size()) {
        ++pos;
        return b0;
    }
    for (int i = 1; i <= extra; ++i) {
        const unsigned char b = byte(pos + static_cast<std::size_t>(i));
        if ((b & 0xC0) != 0x80) {
            ++pos;
            return b0;
        }
        cp = (cp << 6) | (b & 0x3F);
    }
    pos += static_cast<std::size_t>(extra) + 1;
    return cp;
}

void appendUtf8(std::string& out, char32_t c) {
    if (c < 0x80) {
        out.push_back(static_cast<char>(c));
    } else if (c < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (c >> 6)));
        out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    } else if (c < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (c >> 12)));
        out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (c >> 18)));
        out.push_back(static_cast<char>(0x80 | ((c >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    }
}

std::size_t utf16Length(std::string_view s) {
    std::size_t units = 0;
    std::size_t pos = 0;
    while (pos < s.size()) {
        units += decodeUtf8(s, pos) >= 0x10000 ? 2 : 1;
    }
    return units;
}

bool utf16At(std::string_view s, std::size_t index, std::string& out) {
    std::size_t units = 0;
    std::size_t pos = 0;
    while (pos < s.size()) {
        const char32_t c = decodeUtf8(s, pos);
        if (c >= 0x10000) {
            if (index == units || index == units + 1) {
                const char32_t v = c - 0x10000;
                out.clear();
                appendUtf8(out, index == units ? 0xD800 + (v >> 10) : 0xDC00 + (v & 0x3FF));
                return true;
            }
            units += 2;
        } else {
            if (index == units) {
                out.clear();
                appendUtf8(out, c);
                return true;
            }
            units += 1;
        }
    }
    return false;
}

bool isSpace(char32_t c) noexcept {
    switch (c) {
        case 0x09: case 0x0A: case 0x0B: case 0x0C: case 0x0D: case 0x20:
        case 0xA0: case 0x1680: case 0x2028: case 0x2029: case 0x202F:
        case 0x205F: case 0x3000: case 0xFEFF:
            return true;
        default:
            return c >= 0x2000 && c <= 0x200A;
    }
}

std::string_view trimStart(std::string_view s) {
    std::size_t pos = 0;
    while (pos < s.size()) {
        std::size_t next = pos;
        if (!isSpace(decodeUtf8(s, next))) break;
        pos = next;
    }
    return s.substr(pos);
}

std::string_view trimEnd(std::string_view s) {
    std::size_t end = s.size();
    while (end > 0) {
        // Step back to the start of the last character, then decode it.
        std::size_t start = end - 1;
        while (start > 0 && end - start < 4 && (static_cast<unsigned char>(s[start]) & 0xC0) == 0x80) --start;
        std::size_t pos = start;
        const char32_t c = decodeUtf8(s, pos);
        if (pos != end) {
            // Not a whole character ending here: an invalid byte, never whitespace.
            break;
        }
        if (!isSpace(c)) break;
        end = start;
    }
    return s.substr(0, end);
}

std::string_view trim(std::string_view s) { return trimEnd(trimStart(s)); }

const char* typeOf(const Value& v) {
    switch (v.kind()) {
        case Kind::Undefined: return "undefined";
        case Kind::Bool: return "boolean";
        case Kind::Number: return "number";
        case Kind::String: return "string";
        default: return "object";
    }
}

bool truthy(const Value& v) {
    switch (v.kind()) {
        case Kind::Null:
        case Kind::Undefined: return false;
        case Kind::Bool: return v.asBool();
        case Kind::Number: return v.asNumber() != 0 && !std::isnan(v.asNumber());
        case Kind::String: return !v.asString().empty();
        default: return true;
    }
}

std::string toString(const Value& v) {
    switch (v.kind()) {
        case Kind::Null: return "null";
        case Kind::Undefined: return "undefined";
        case Kind::Bool: return v.asBool() ? "true" : "false";
        case Kind::Number: return numberToString(v.asNumber());
        case Kind::String: return v.asString();
        case Kind::Array: {
            std::string out;
            bool first = true;
            for (const Value& item : v.asArray()) {
                if (!first) out.push_back(',');
                first = false;
                if (!item.isNullish()) out += toString(item);
            }
            return out;
        }
        default: return "[object Object]";
    }
}

double toNumber(const Value& v) {
    switch (v.kind()) {
        case Kind::Number: return v.asNumber();
        case Kind::String: {
            const double n = stringToNumber(v.asString());
            return std::isnan(n) ? 0 : n;
        }
        case Kind::Bool: return v.asBool() ? 1 : 0;
        default: return 0;
    }
}

double toNumberStrict(const Value& v) {
    switch (v.kind()) {
        case Kind::Null: return 0;
        case Kind::Bool: return v.asBool() ? 1 : 0;
        case Kind::Number: return v.asNumber();
        case Kind::String: return stringToNumber(v.asString());
        case Kind::Array: return stringToNumber(toString(v));
        default: return std::numeric_limits<double>::quiet_NaN();
    }
}

namespace {

bool isPrimitive(const Value& v) {
    return v.isNullish() || v.isBool() || v.isNumber() || v.isString();
}

}  // namespace

bool looselyEqual(const Value& a, const Value& b) {
    if (a.kind() == b.kind()) {
        if (a.isNumber()) return a.asNumber() == b.asNumber();
        return a.sameRef(b);
    }
    if (a.isNullish() || b.isNullish()) return a.isNullish() && b.isNullish();
    if (a.isNumber() && b.isString()) return a.asNumber() == stringToNumber(b.asString());
    if (a.isString() && b.isNumber()) return stringToNumber(a.asString()) == b.asNumber();
    if (a.isBool()) return looselyEqual(Value(a.asBool() ? 1.0 : 0.0), b);
    if (b.isBool()) return looselyEqual(a, Value(b.asBool() ? 1.0 : 0.0));
    // An object against a string or number compares its primitive form (String(array)).
    if (!isPrimitive(a) && (b.isString() || b.isNumber())) return looselyEqual(Value(toString(a)), b);
    if (!isPrimitive(b) && (a.isString() || a.isNumber())) return looselyEqual(a, Value(toString(b)));
    return false;
}

bool sameValueZero(const Value& a, const Value& b) {
    if (a.isNumber() && b.isNumber()) {
        const double x = a.asNumber();
        const double y = b.asNumber();
        return x == y || (std::isnan(x) && std::isnan(y));
    }
    return a.sameRef(b);
}

}  // namespace ashlar::js
