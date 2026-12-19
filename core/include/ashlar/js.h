#pragma once

// ECMAScript semantics the language requires clients to reproduce (language.md, section 3.1):
// number formatting, string-to-number parsing, loose equality, truthiness, String(), and the
// collation used by @Sort.

#include <ashlar/export.h>
#include <ashlar/value.h>

#include <cstddef>
#include <string>
#include <string_view>

namespace ashlar::js {

/// Number::toString(x) with radix 10: "1e+21", "1e-7", "0.1", "-0" -> "0", "NaN", "Infinity".
ASHLAR_API std::string numberToString(double x);

/// StringToNumber: trims JS whitespace; "" -> 0; decimal, "Infinity", 0x/0o/0b literals; else NaN.
ASHLAR_API double stringToNumber(std::string_view s);

/// parseFloat: the longest decimal prefix after leading whitespace, else NaN.
ASHLAR_API double parseFloat(std::string_view s);

/// The language's `toNumber`: numbers as is, strings parsed (unparseable -> 0), true -> 1,
/// everything else 0. NaN only survives when it is already a number.
ASHLAR_API double toNumber(const Value& v);

/// JavaScript `Number(v)` (ToNumber with ToPrimitive for arrays and objects).
ASHLAR_API double toNumberStrict(const Value& v);

/// JavaScript `String(v)`: arrays join with ",", objects are "[object Object]".
ASHLAR_API std::string toString(const Value& v);

/// ToBoolean.
ASHLAR_API bool truthy(const Value& v);

/// IsLooselyEqual (`==`); arrays and objects compare by reference.
ASHLAR_API bool looselyEqual(const Value& a, const Value& b);

/// Strict equality as Array.prototype.includes uses it (SameValueZero).
ASHLAR_API bool sameValueZero(const Value& a, const Value& b);

/// `typeof v` ("object" for null, arrays, elements, plans and bindings).
ASHLAR_API const char* typeOf(const Value& v);

/// Length in UTF-16 code units, as JavaScript `string.length`.
ASHLAR_API std::size_t utf16Length(std::string_view utf8);

/// The UTF-16 code unit at `index` as a one-unit string, or nullopt past the end. A unit
/// inside a surrogate pair comes back as that lone surrogate (WTF-8).
ASHLAR_API bool utf16At(std::string_view utf8, std::size_t index, std::string& out);

/// JavaScript whitespace or line terminator (what `trim()` removes and `\s` matches).
ASHLAR_API bool isSpace(char32_t c) noexcept;

/// `s.trim()` with JavaScript's whitespace set.
ASHLAR_API std::string_view trim(std::string_view s);
ASHLAR_API std::string_view trimStart(std::string_view s);
ASHLAR_API std::string_view trimEnd(std::string_view s);

/// `a.localeCompare(b)` approximated without ICU: see collation.cpp for the rules.
ASHLAR_API int localeCompare(std::string_view a, std::string_view b);

/// Decodes one UTF-8 sequence at `pos` (WTF-8 tolerant); advances `pos`. Invalid bytes decode
/// as themselves.
ASHLAR_API char32_t decodeUtf8(std::string_view s, std::size_t& pos) noexcept;
ASHLAR_API void appendUtf8(std::string& out, char32_t c);

/// JavaScript Math.round.
ASHLAR_API double round(double x) noexcept;

}  // namespace ashlar::js
