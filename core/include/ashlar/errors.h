#pragma once

// The error object of language.md, section 8.3.

#include <ashlar/export.h>
#include <ashlar/value.h>

#include <optional>
#include <string>
#include <vector>

namespace ashlar {

struct ASHLAR_API Error {
    /// "parser", "runtime", "query" or "mutation".
    std::string source = "parser";
    /// One of the 16 codes of section 8.2, e.g. "missing-required".
    std::string code;
    std::string message;
    std::optional<std::string> statementId;
    std::optional<std::string> component;
    /// JSON pointer to the prop, e.g. "/value"; absent for the whole call.
    std::optional<std::string> path;
    std::optional<std::string> toolName;
    std::optional<std::string> hint;
    /// "severity": "warning": the page still renders (today only the fallback `no-root`).
    bool warning = false;

    /// The wire shape: `{source, code, message, statementId?, component?, path?, ...}`.
    Value toJson() const;
};

using ErrorList = std::vector<Error>;

}  // namespace ashlar
