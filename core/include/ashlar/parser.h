#pragma once

// Parsing (language.md, sections 1, 2 and 4): source text to a program tree, in one pass or a
// chunk at a time.

#include <ashlar/ast.h>
#include <ashlar/errors.h>
#include <ashlar/export.h>
#include <ashlar/library.h>
#include <ashlar/value.h>

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ashlar {

/// `name = Query(tool, args, defaults, refreshSeconds?)`, with its arguments resolved.
struct ASHLAR_API QueryStatement {
    std::string statementId;
    AstPtr tool;
    AstPtr args;
    AstPtr defaults;
    AstPtr refresh;
    /// The `$variables` its arguments read: a change runs the query again.
    std::vector<std::string> deps;
    /// The queries whose results its tool name or arguments read: it waits for them.
    std::vector<std::string> waitFor;
    bool complete = true;
};

/// `name = Mutation(tool, args)`.
struct ASHLAR_API MutationStatement {
    std::string statementId;
    AstPtr tool;
    AstPtr args;
};

struct ASHLAR_API ParseMeta {
    /// The input ended inside an unclosed string or bracket.
    bool incomplete = false;
    /// References to missing statements (and those that close a cycle).
    std::vector<std::string> unresolved;
    /// Value statements the entry cannot reach.
    std::vector<std::string> orphaned;
    std::size_t statementCount = 0;
    /// Parser errors (section 8.2), in the order they were found.
    ErrorList errors;
};

struct ASHLAR_API ParseResult {
    /// The entry's element, with literal props resolved and runtime expressions kept as
    /// `Expr` values for the evaluator. Null when nothing renders yet.
    Value root;
    /// Set when the entry picks its component at runtime (`root = $dark ? a : b`).
    AstPtr rootExpression;
    ParseMeta meta;
    /// `$name` -> default value, in program order (undeclared names read as null).
    Object stateDeclarations;
    std::vector<QueryStatement> queryStatements;
    std::vector<MutationStatement> mutationStatements;
};

using ParseResultPtr = std::shared_ptr<const ParseResult>;

/// Parses a complete program.
ASHLAR_API ParseResult parse(std::string_view text, const Library& library);

/// Parses a program as it streams in (section 4). Completed statements are parsed once and
/// cached; only the pending tail is parsed again on each chunk. After `end()`, the result
/// equals `parse()` of the whole text.
class ASHLAR_API StreamingParser {
public:
    explicit StreamingParser(std::shared_ptr<const Library> library);
    ~StreamingParser();
    StreamingParser(StreamingParser&&) noexcept;
    StreamingParser& operator=(StreamingParser&&) noexcept;
    StreamingParser(const StreamingParser&) = delete;
    StreamingParser& operator=(const StreamingParser&) = delete;

    /// Appends a chunk and returns the result so far.
    ParseResultPtr push(std::string_view chunk);
    /// Ends the stream: the pending tail is finalized.
    ParseResultPtr end();
    /// Replaces the whole text; an appended text pushes only the new part, anything else
    /// starts over. `complete` ends the stream.
    ParseResultPtr set(std::string_view fullText, bool complete);
    /// The result for the text so far, without new input.
    ParseResultPtr result(bool complete = false);
    /// Forgets all input.
    void reset();

    const std::string& text() const noexcept;
    /// Statements parsed so far (each completed statement is parsed exactly once).
    std::size_t statementsParsed() const noexcept;

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace ashlar
