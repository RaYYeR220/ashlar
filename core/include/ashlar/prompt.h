#pragma once

// System prompt generation (prompt.md, section 4) and the OpenUI Cloud config block, written
// byte for byte as lang-core 1.3's `generateSystemPrompt` writes them: the same LibrarySpec and
// options give the same text on every platform.

#include <ashlar/export.h>
#include <ashlar/value.h>

#include <optional>
#include <string>
#include <vector>

namespace ashlar {

/// A tool the prompt lists for Query() and Mutation(), as a ToolSpec object:
/// `{name, description?, inputSchema, outputSchema}`. A plain tool name (a string Value) works
/// too, wherever a tool is expected.
ASHLAR_API Value toolSpec(std::string name, std::string description, Value inputSchema, Value outputSchema);

/// The prompt options (prompt.md, section 4.2). Unset options take lang-core's defaults:
/// `toolCalls` is on when tools are given, `bindings` follows `toolCalls`, `builtinFunctions`
/// follows either.
struct ASHLAR_API PromptOptions {
    std::optional<bool> toolCalls;
    std::optional<bool> bindings;
    std::optional<bool> builtinFunctions;
    std::optional<bool> editMode;
    std::optional<bool> inlineMode;
    /// Each a tool name (string) or a ToolSpec object (see toolSpec()).
    std::optional<Array> tools;
    /// Replaces the opening paragraph.
    std::optional<std::string> preamble;
    std::optional<std::vector<std::string>> examples;
    std::optional<std::vector<std::string>> toolExamples;
    std::optional<std::vector<std::string>> additionalRules;

    /// Reads a `promptOptions` JSON object. Unknown keys, and values of the wrong type, are ignored.
    static PromptOptions fromJson(const Value& options);
    /// The set options as a JSON object (lang-core's key order).
    Value toJson() const;
};

/// `generateSystemPrompt({ library, promptOptions })`. Options written into the spec itself (a
/// spec saved with `tools`, for example) apply unless `options` sets the same option.
ASHLAR_API std::string generateSystemPrompt(const Value& librarySpec, const PromptOptions& options = {});

/// The same, with the options as a JSON object (`{...library, ...promptOptions}` in lang-core).
ASHLAR_API std::string generateSystemPrompt(const Value& librarySpec, const Value& promptOptions);

/// One problem `validateChatLibrary` finds in a library sent to OpenUI Cloud.
struct ASHLAR_API LibraryIssue {
    /// `invalid-shape`, `root-not-found`, `invalid-required`, `unresolved-ref`, `unknown-group-component`.
    std::string code;
    std::string message;
    /// A path into the spec (`schema/$defs`, `$defs/Card/required`); empty when the issue has none.
    std::string path;
};

/// lang-core's structural check of a library before it is sent in cloud mode.
ASHLAR_API std::vector<LibraryIssue> validateChatLibrary(const Value& library);

/// `generateSystemPrompt({ cloud: true, library?, promptOptions?, instructions? })`.
struct ASHLAR_API CloudConfigRequest {
    /// The library to send; null to use OpenUI Cloud's built-in chat library.
    const Value* library = nullptr;
    /// Only `examples`, `preamble` and `additionalRules` reach the wire; the rest are dropped.
    std::optional<PromptOptions> promptOptions;
    /// Extra prose appended after the config block.
    std::string instructions;
};

struct ASHLAR_API PromptResult {
    std::string text;
    /// Set instead of `text` where lang-core throws (an invalid library, conflicting options).
    std::string error;
    bool ok() const noexcept { return error.empty(); }
};

/// The `]]>openui:config` system message for the OpenUI Gateway's cloud mode.
ASHLAR_API PromptResult generateCloudConfig(const CloudConfigRequest& request);

/// The same, with `promptOptions` as a JSON object (null when absent).
ASHLAR_API PromptResult generateCloudConfig(const Value* library, const Value& promptOptions, const std::string& instructions);

}  // namespace ashlar
