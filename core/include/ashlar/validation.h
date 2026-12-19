#pragma once

// Form validation rules (language.md, section 5.4): `{required, email, url, numeric, minLength,
// maxLength, min, max, pattern}`, first failing rule wins, every rule but `required` skips
// empty values.

#include <ashlar/export.h>
#include <ashlar/value.h>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ashlar {

/// JavaScript RegExp matching for the `pattern` rule, supplied by the host (the core has no
/// regex engine). `ok` is set to false for a pattern the engine cannot compile.
class ASHLAR_API RegexEngine {
public:
    virtual ~RegexEngine() = default;
    /// True when `pattern` (no flags) matches somewhere in `text`.
    virtual bool search(std::string_view pattern, std::string_view text, bool& ok) = 0;
};

struct ASHLAR_API ValidationRule {
    std::string type;
    /// The rule's argument (`minLength: 3` -> 3); null for flag rules.
    Value arg;
};

/// `{ required: true, maxLength: 80 }` -> rules in key order; false and null values skipped.
ASHLAR_API std::vector<ValidationRule> parseStructuredRules(const Value& rules);

/// `["required", "min:8"]` -> rules (the string form).
ASHLAR_API std::vector<ValidationRule> parseRules(const Value& rules);

/// A host rule: an error message, or nullopt when the value passes.
using CustomValidator = std::function<std::optional<std::string>(const Value& value, const Value& arg)>;

struct ASHLAR_API ValidationOptions {
    /// Without an engine, `pattern` passes (as an uncompilable pattern does).
    RegexEngine* regex = nullptr;
    /// Checked before the built-in rule of the same name.
    const std::unordered_map<std::string, CustomValidator>* custom = nullptr;
};

/// The first failing rule's message, or nullopt when the value passes. Unknown rules are skipped.
ASHLAR_API std::optional<std::string> validate(const Value& value, const std::vector<ValidationRule>& rules,
                                    const ValidationOptions& options = {});

/// Empty for validation: null, "", [], {}, or a form field wrapping one of those.
ASHLAR_API bool isEmptyValue(const Value& value);

/// `new URL(value)` succeeds: an absolute URL with a scheme (special schemes need a host).
ASHLAR_API bool isAbsoluteUrl(std::string_view value);

/// `^[^\s@]+@[^\s@]+\.[^\s@]+$`, hand-written.
ASHLAR_API bool isEmail(std::string_view value);

/// Validation for one form's fields (port of react-lang's useFormValidation).
class ASHLAR_API FormValidator {
public:
    explicit FormValidator(ValidationOptions options = {}) : options_(options) {}

    void registerField(std::string name, std::vector<ValidationRule> rules, std::function<Value()> getValue);
    void unregisterField(std::string_view name);
    /// Validates one value and records its error; true when it passes.
    bool validateField(const std::string& name, const Value& value, const std::vector<ValidationRule>& rules);
    /// Validates every registered field; the form submits only when this is true.
    bool validateForm();
    void clearFieldError(const std::string& name);
    std::optional<std::string> fieldError(std::string_view name) const;
    const std::map<std::string, std::optional<std::string>>& errors() const noexcept { return errors_; }

private:
    struct Field {
        std::vector<ValidationRule> rules;
        std::function<Value()> getValue;
    };
    ValidationOptions options_;
    std::map<std::string, Field, std::less<>> fields_;
    std::map<std::string, std::optional<std::string>> errors_;
};

}  // namespace ashlar
