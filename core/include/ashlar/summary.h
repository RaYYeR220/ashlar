#pragma once

// The canonical summary of a program result (language.md, Appendix B, and the rules in
// spec/fixtures/1.0/README.md), and the comparisons the fixtures use.

#include <ashlar/errors.h>
#include <ashlar/evaluator.h>
#include <ashlar/export.h>
#include <ashlar/library.h>
#include <ashlar/parser.h>
#include <ashlar/value.h>

#include <functional>

namespace ashlar {

/// A summary of an evaluated value: elements as `{type, props}` (null props left out), action
/// plans as `{actions: [{action, args}]}`, bindings as `{"$binding": "$name"}`.
/// `evaluateSetValue` evaluates a @Set step's value for its args.
ASHLAR_API Value summarize(const Value& value, const std::function<Value(const Ast&)>& evaluateSetValue, const Library& library);

/// A program result at stream end as the fixtures read it: state at its defaults, queries at
/// their defaults, mutations idle.
struct ASHLAR_API CanonicalResult {
    /// The evaluated tree (null when nothing renders).
    Value tree;
    /// The parser's errors then the evaluation's, as error objects.
    ErrorList errorObjects;
    /// `{root, errors, errorObjects, unresolved, orphans, incomplete, state}` in canonical form:
    /// values as JSON, errors sorted by statementId (null first), code, source, component, path,
    /// severity, with absent fields null; unresolved and orphans de-duplicated and sorted.
    Value summary;
};

ASHLAR_API CanonicalResult canonicalResult(const ParseResult& result, const Library& library);

/// JSON text with every object's keys in code point order and U+2028/U+2029 escaped: equal
/// summaries give byte-identical text.
ASHLAR_API std::string canonicalText(const Value& summary);

namespace compare {

/// Equal as JSON (JSON.stringify then deep equality; object key order ignored).
ASHLAR_API bool sameJson(const Value& a, const Value& b);

/// Each expected entry claims its own actual entry agreeing on the keys it lists (an absent
/// actual key reads as null). Entries listing more keys claim first.
ASHLAR_API bool claims(const Value& expected, const Value& actual);

/// `errors`: a multiset with the claim rule, equal sizes.
ASHLAR_API bool sameErrors(const Value& expected, const Value& actual);

/// `unresolved` and `orphans`: as sets.
ASHLAR_API bool sameSet(const Value& expected, const Value& actual);

/// Compares a canonical summary to an expected one: root, errors, unresolved, orphans and
/// incomplete always, `state` when the expected one has it. Returns the keys that differ.
ASHLAR_API std::vector<std::string> summaryDiff(const Value& expected, const Value& actual);

}  // namespace compare
}  // namespace ashlar
