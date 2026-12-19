#pragma once

// Checking values against JSON Schema fragments (language.md, sections 8.2 and 8.4), and the
// validation issues the parser reports.

#include <ashlar/errors.h>
#include <ashlar/library.h>
#include <ashlar/value.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ashlar::detail {

/// Where issues go, and what the check may look at.
struct CheckContext {
    ErrorList* errors = nullptr;
    /// The statement issues are reported on.
    std::optional<std::string> statementId;
    /// Streaming input: enum and required-key checks wait for the stream end.
    bool partial = false;
    /// For component-only slots; null in runtime checks, where every slot reads as data.
    const Library* library = nullptr;
};

struct Issue {
    std::string code;
    std::string message;
    /// The non-fatal `no-root` of a fallback entry.
    bool warning = false;
};

namespace issue {
Issue typeMismatch(std::string_view component, std::string_view path, std::string_view expected, std::string_view actual);
Issue missingRequired(std::string_view path, std::string_view signature);
Issue nullRequired(std::string_view path, std::string_view signature);
Issue unknownComponent(std::string_view component, const Library* library);
Issue inlineReserved(std::string_view component);
Issue excessArgs(std::string_view component, std::size_t declared, std::size_t got);
Issue unknownFunction(std::string_view component);
Issue queryCycle(const std::vector<std::string>& cycle);
enum class NoRoot { Missing, NotComponent, Fallback };
Issue noRoot(std::string_view rootComponent, NoRoot reason);
}  // namespace issue

void pushIssue(CheckContext& ctx, std::string_view component, std::string_view path, Issue issue);

/// A JSON pointer built lazily: segments link to their parent and the text is made only when
/// an issue is reported. Keys must outlive the path (they come from the schema being checked).
class JsonPath {
public:
    JsonPath() = default;
    explicit JsonPath(std::string_view base) : base_(base) {}

    JsonPath child(std::string_view key) const {
        JsonPath p;
        p.parent_ = this;
        p.key_ = key;
        p.isIndex_ = false;
        return p;
    }
    JsonPath child(std::size_t index) const {
        JsonPath p;
        p.parent_ = this;
        p.index_ = index;
        p.isIndex_ = true;
        return p;
    }
    std::string str() const {
        std::string out = parent_ ? parent_->str() : std::string(base_);
        if (!parent_) return out;
        out.push_back('/');
        if (isIndex_) out += std::to_string(index_);
        else out.append(key_);
        return out;
    }

private:
    const JsonPath* parent_ = nullptr;
    std::string_view base_;
    std::string_view key_;
    std::size_t index_ = 0;
    bool isIndex_ = false;
};

/// The outcome of a check: the value unchanged, a cleaned copy, invalid (already reported),
/// or omitted (an invalid optional value with no default).
struct Checked {
    enum class State : unsigned char { Same, Replaced, Invalid, Omit };
    State state = State::Same;
    Value value;

    static Checked same() { return {State::Same, Value()}; }
    static Checked replaced(Value v) { return {State::Replaced, std::move(v)}; }
    static Checked invalid() { return {State::Invalid, Value()}; }
    static Checked omit() { return {State::Omit, Value()}; }
};

/// The edge rule: an invalid value takes its default; else an optional one is omitted and a
/// required one makes its parent invalid.
Checked resolveInvalidValue(bool required, const std::optional<Value>& defaultValue);

/// Validates a materialized value against a schema fragment, reporting every violation.
Checked validateSchemaValue(const Value& value, const Value& schema, std::string_view component,
                            const JsonPath& path, CheckContext& ctx);

/// `Card(title*: string, children: Stack|Card|...)`: the typed signature used in messages.
std::string paramsSignature(std::string_view component, const std::vector<ParamDef>& params);

}  // namespace ashlar::detail
