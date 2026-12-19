#pragma once

// ECMAScript semantics the language requires clients to reproduce (language.md, section 3.1):
// number formatting, string-to-number parsing, loose equality, truthiness, String(), and the
// collation used by @Sort.

#include <ashlar/value.h>

#include <cstddef>
#include <string>
#include <string_view>

namespace ashlar::js {

/// Number::toString(x) with radix 10: "1e+21", "1e-7", "0.1", "-0" -> "0", "NaN", "Infinity".
std::string numberToString(double x);

/// StringToNumber: trims JS whitespace; "" -> 0; decimal, "Infinity", 0x/0o/0b literals; else NaN.
double stringToNumber(std::string_view s);

/// parseFloat: the longest decimal prefix after leading whitespace, else NaN.
double parseFloat(std::string_view s);

/// The language's `toNumber`: numbers as is, strings parsed (unparseable -> 0), true -> 1,
/// everything else 0. NaN only survives when it is already a number.
double toNumber(const Value& v);

/// JavaScript `Number(v)` (ToNumber with ToPrimitive for arrays and objects).
double toNumberStrict(const Value& v);

/// JavaScript `String(v)`: arrays join with ",", objects are "[object Object]".
std::string toString(const Value& v);

/// ToBoolean.
bool truthy(const Value& v);

/// IsLooselyEqual (`==`); arrays and objects compare by reference.
bool looselyEqual(const Value& a, const Value& b);

/// Strict equality as Array.prototype.includes uses it (SameValueZero).
bool sameValueZero(const Value& a, const Value& b);

/// `typeof v` ("object" for null, arrays, elements, plans and bindings).
const char* typeOf(const Value& v);

/// Length in UTF-16 code units, as JavaScript `string.length`.
std::size_t utf16Length(std::string_view utf8);

/// The UTF-16 code unit at `index` as a one-unit string, or nullopt past the end. A unit
/// inside a surrogate pair comes back as that lone surrogate (WTF-8).
bool utf16At(std::string_view utf8, std::size_t index, std::string& out);

/// JavaScript whitespace or line terminator (what `trim()` removes and `\s` matches).
bool isSpace(char32_t c) noexcept;

/// `s.trim()` with JavaScript's whitespace set.
std::string_view trim(std::string_view s);
std::string_view trimStart(std::string_view s);
std::string_view trimEnd(std::string_view s);

/// `a.localeCompare(b)` approximated without ICU: see collation.cpp for the rules.
int localeCompare(std::string_view a, std::string_view b);

/// Decodes one UTF-8 sequence at `pos` (WTF-8 tolerant); advances `pos`. Invalid bytes decode
/// as themselves.
char32_t decodeUtf8(std::string_view s, std::size_t& pos) noexcept;
void appendUtf8(std::string& out, char32_t c);

/// JavaScript Math.round.
double round(double x) noexcept;

}  // namespace ashlar::js
