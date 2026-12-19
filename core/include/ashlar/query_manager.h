#pragma once

// Queries and mutations (language.md, sections 6.1 and 6.2): fetching through the host's
// tools, caching by tool and arguments, waiting for the queries a query reads, refresh timers,
// and mutation results. Single-threaded: tool completions arrive on the host's thread.

#include <ashlar/errors.h>
#include <ashlar/evaluator.h>
#include <ashlar/export.h>
#include <ashlar/parser.h>
#include <ashlar/store.h>
#include <ashlar/tools.h>
#include <ashlar/value.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ashlar {

class ASHLAR_API QueryManager {
public:
    /// `tools` may be null (nothing is fetched). `clock` gives milliseconds for refresh timers;
    /// empty uses a steady clock.
    explicit QueryManager(ToolProvider* tools, std::function<std::int64_t()> clock = {});
    ~QueryManager();
    QueryManager(const QueryManager&) = delete;
    QueryManager& operator=(const QueryManager&) = delete;

    /// Runs the parse result's queries. A query fetches when its tool and arguments (and the
    /// `$variables` they read) change; a query reading another's result waits for it and runs
    /// again when it changes. `env` is kept and read live.
    void evaluateStatements(const std::vector<QueryStatement>& statements, EvalEnv env);

    /// The latest result, or the previous one while refetching, or the defaults; null for an
    /// unknown name.
    Value result(std::string_view statementId) const;
    bool hasQuery(std::string_view statementId) const;
    /// Fetching, or waiting on a query that is.
    bool isLoading(std::string_view statementId) const;
    bool isAnyLoading() const;
    /// Fetches again (all queries when `statementIds` is empty). Waiting queries are skipped.
    void invalidate(const std::vector<std::string>& statementIds = {});

    /// The program's mutations: statement id and tool name.
    void registerMutations(const std::vector<std::pair<std::string, std::string>>& mutations);
    /// Runs a mutation with evaluated arguments. `done(true)` on success; false when it failed,
    /// is unknown, or is already running. Successful runs refetch `refreshQueryIds`.
    void fireMutation(const std::string& statementId, const Value& args, std::function<void(bool)> done,
                      const std::vector<std::string>& refreshQueryIds = {});
    /// `{status, data?, error?}`, or nullptr for an unknown mutation.
    const Value* mutationResult(std::string_view statementId) const;

    /// `{<id>: result..., __openui_loading: [...], __openui_refetching: [...], __openui_errors: [...]}`.
    const Value& snapshot() const noexcept { return snapshot_; }
    std::uint64_t version() const noexcept { return version_; }
    /// The failed queries and mutations (`tool-not-found`, `tool-error`, `mcp-error`).
    const ErrorList& errors() const noexcept { return errors_; }
    std::vector<std::string> loading() const;

    SubscriptionId subscribe(std::function<void()> listener);
    void unsubscribe(SubscriptionId id);

    /// Fires refresh timers due at `nowMs`.
    void tick(std::int64_t nowMs);
    /// When the next refresh timer is due, if any.
    std::optional<std::int64_t> nextTimer() const;

    void activate();
    /// Stops timers and drops listeners and mutations; results stay for a later activate().
    void dispose();

    /// Defers tool completions that arrive while it lives until it ends, the way JavaScript
    /// runs promise continuations after the current task.
    class Batch {
    public:
        explicit Batch(QueryManager& qm);
        ~Batch();
        Batch(const Batch&) = delete;
        Batch& operator=(const Batch&) = delete;

    private:
        QueryManager& qm_;
    };

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    Value snapshot_;
    ErrorList errors_;
    std::uint64_t version_ = 0;
};

}  // namespace ashlar
