#pragma once

// A small JSON reader and writer over Value, with JavaScript's JSON.parse / JSON.stringify
// behaviour where it matters: integer-like keys order first, non-finite numbers write as null,
// numbers write with Number::toString, lone surrogates survive as WTF-8.

#include <ashlar/value.h>

#include <optional>
#include <string>
#include <string_view>

namespace ashlar::json {

struct ParseError {
    std::size_t offset = 0;
    std::string message;
};

/// Parses a complete JSON text. Returns nullopt and fills `error` (when given) on failure.
std::optional<Value> parse(std::string_view text, ParseError* error = nullptr);

struct WriteOptions {
    /// Spaces per level; 0 writes everything on one line.
    int indent = 0;
    /// Sort object keys by code point (a stable form for cache keys and comparisons).
    bool sortKeys = false;
    /// Write U+2028 and U+2029 as escapes, so line-based readers never split a record.
    bool escapeLineSeparators = false;
};

/// JSON.stringify. Elements, action plans, bindings and expressions write in the shape the
/// TypeScript reference gives them (`{"type": "element", "typeName": ...}`, `{"steps": [...]}`).
std::string write(const Value& value, const WriteOptions& options = {});

/// A JSON string literal for `s` (with quotes), escaped as JSON.stringify does.
std::string quote(std::string_view s, bool escapeLineSeparators = false);

/// Strict JSON string decoding as JSON.parse does it, for the text between the quotes.
/// Returns false on a raw control character, a bad escape, or a short \u escape.
bool decodeString(std::string_view body, std::string& out);

/// JSON.parse(JSON.stringify(v)): turns every non-data kind into its JSON shape.
Value roundTrip(const Value& v);

/// The object an element, action plan, binding or expression is in the TypeScript reference
/// (one level deep: nested values keep their kind). Data values come back unchanged.
Value shape(const Value& v);

}  // namespace ashlar::json
