// Number::toString, StringToNumber and parseFloat as ECMA-262 defines them.

#include <ashlar/js.h>

#include <charconv>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <system_error>

namespace ashlar::js {

std::string numberToString(double x) {
    if (std::isnan(x)) return "NaN";
    if (x == 0) return "0";  // also -0
    if (std::isinf(x)) return x < 0 ? "-Infinity" : "Infinity";

    std::string out;
    if (x < 0) {
        out.push_back('-');
        x = -x;
    }

    // Shortest round-trip digits in scientific form: "d.ddde±xx".
    char buf[64];
    const auto res = std::to_chars(buf, buf + sizeof buf, x, std::chars_format::scientific);
    std::string_view sci(buf, static_cast<std::size_t>(res.ptr - buf));
    const std::size_t e = sci.find('e');
    std::string digits;
    for (std::size_t i = 0; i < e; ++i) {
        if (sci[i] != '.') digits.push_back(sci[i]);
    }
    int exponent = 0;
    std::from_chars(sci.data() + e + 1 + (sci[e + 1] == '+' ? 1 : 0), sci.data() + sci.size(), exponent);

    const int k = static_cast<int>(digits.size());
    const int n = exponent + 1;  // the decimal point sits after n digits

    if (k <= n && n <= 21) {
        out += digits;
        out.append(static_cast<std::size_t>(n - k), '0');
    } else if (0 < n && n <= 21) {
        out.append(digits, 0, static_cast<std::size_t>(n));
        out.push_back('.');
        out.append(digits, static_cast<std::size_t>(n), std::string::npos);
    } else if (-6 < n && n <= 0) {
        out += "0.";
        out.append(static_cast<std::size_t>(-n), '0');
        out += digits;
    } else {
        out.push_back(digits[0]);
        if (k > 1) {
            out.push_back('.');
            out.append(digits, 1, std::string::npos);
        }
        out.push_back('e');
        out.push_back(n - 1 < 0 ? '-' : '+');
        out += std::to_string(n - 1 < 0 ? -(n - 1) : n - 1);
    }
    return out;
}

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

bool isDigit(char c) noexcept { return c >= '0' && c <= '9'; }

// Length of the StrUnsignedDecimalLiteral at the start of `s` (digits, fraction, exponent),
// without "Infinity"; 0 when there is none.
std::size_t decimalPrefix(std::string_view s) {
    std::size_t i = 0;
    std::size_t intDigits = 0;
    while (i < s.size() && isDigit(s[i])) {
        ++i;
        ++intDigits;
    }
    std::size_t fracDigits = 0;
    if (i < s.size() && s[i] == '.') {
        std::size_t j = i + 1;
        while (j < s.size() && isDigit(s[j])) {
            ++j;
            ++fracDigits;
        }
        if (intDigits > 0 || fracDigits > 0) i = j;
    }
    if (intDigits == 0 && fracDigits == 0) return 0;
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
        std::size_t j = i + 1;
        if (j < s.size() && (s[j] == '+' || s[j] == '-')) ++j;
        const std::size_t expStart = j;
        while (j < s.size() && isDigit(s[j])) ++j;
        if (j > expStart) i = j;
    }
    return i;
}

double convertDecimal(std::string_view s) {
    // from_chars rejects a leading '.', so give it a leading zero.
    std::string text;
    if (!s.empty() && s[0] == '.') {
        text = "0";
    }
    text.append(s);
    double value = 0;
    const auto res = std::from_chars(text.data(), text.data() + text.size(), value);
    if (res.ec == std::errc::result_out_of_range) {
        // Overflow gives Infinity, underflow 0, as in JavaScript.
        const std::size_t e = text.find_first_of("eE");
        const bool negativeExponent = e != std::string::npos && e + 1 < text.size() && text[e + 1] == '-';
        return negativeExponent ? 0.0 : kInf;
    }
    return value;
}

double radixLiteral(std::string_view digits, int radix) {
    if (digits.empty()) return kNaN;
    double value = 0;
    for (char c : digits) {
        int d = -1;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'z') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'Z') d = c - 'A' + 10;
        if (d < 0 || d >= radix) return kNaN;
        value = value * radix + d;
    }
    return value;
}

}  // namespace

double stringToNumber(std::string_view input) {
    const std::string_view s = trim(input);
    if (s.empty()) return 0;
    if (s.size() > 2 && s[0] == '0') {
        const char p = s[1];
        if (p == 'x' || p == 'X') return radixLiteral(s.substr(2), 16);
        if (p == 'o' || p == 'O') return radixLiteral(s.substr(2), 8);
        if (p == 'b' || p == 'B') return radixLiteral(s.substr(2), 2);
    }
    std::string_view body = s;
    bool negative = false;
    if (body[0] == '+' || body[0] == '-') {
        negative = body[0] == '-';
        body.remove_prefix(1);
    }
    if (body == "Infinity") return negative ? -kInf : kInf;
    const std::size_t len = decimalPrefix(body);
    if (len == 0 || len != body.size()) return kNaN;
    const double v = convertDecimal(body);
    return negative ? -v : v;
}

double parseFloat(std::string_view input) {
    std::string_view s = trimStart(input);
    bool negative = false;
    if (!s.empty() && (s[0] == '+' || s[0] == '-')) {
        negative = s[0] == '-';
        s.remove_prefix(1);
    }
    if (s.substr(0, 8) == "Infinity") return negative ? -kInf : kInf;
    const std::size_t len = decimalPrefix(s);
    if (len == 0) return kNaN;
    const double v = convertDecimal(s.substr(0, len));
    return negative ? -v : v;
}

double round(double x) noexcept {
    if (!std::isfinite(x)) return x;
    double r = std::floor(x);
    if (x - r >= 0.5) r += 1.0;
    if (r == 0 && std::signbit(x)) return -0.0;
    return r;
}

}  // namespace ashlar::js
