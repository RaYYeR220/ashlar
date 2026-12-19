#include <ashlar/query_manager.h>

#include <ashlar/js.h>
#include <ashlar/json.h>

#include <chrono>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace ashlar {

namespace {

struct CacheEntry {
    std::optional<Value> data;  // nullopt: no result yet (null is a result)
    bool inFlight = false;
    bool failed = false;
};

struct QueryEntry {
    std::string id;
    std::string toolName;
    Value args;
    Value defaults;
    std::string cacheKey;
    std::optional<std::string> prevCacheKey;
    bool loading = false;
    bool everFetched = false;
    double refreshSeconds = 0;
    std::optional<std::int64_t> timerDue;
    std::int64_t timerPeriod = 0;
    bool needsRefetch = false;
    bool waiting = false;
    std::vector<std::string> waitFor;
    std::optional<Error> error;
};

struct MutationEntry {
    std::string id;
    std::string toolName;
    Value result;
    std::optional<Error> error;
};

struct QueryNode {
    std::string id;
    std::string toolName;
    Value args;
    Value defaults;
    Value deps;
    double refreshSeconds = 0;
    bool complete = true;
    std::vector<std::string> waitFor;
};

Value statusObject(const char* status) {
    Object o;
    o.set("status", status);
    return Value(std::move(o));
}

// The values JSON drops or merges get their own tokens, so they make distinct keys.
Value keyForm(const Value& v) {
    switch (v.kind()) {
        case Kind::Undefined: return Value("__undefined__");
        case Kind::Number: {
            const double n = v.asNumber();
            if (std::isnan(n)) return Value("__NaN__");
            if (std::isinf(n)) return Value(n > 0 ? "__Inf__" : "__-Inf__");
            return v;
        }
        case Kind::Array: {
            Array out;
            for (const Value& item : v.asArray()) out.push_back(keyForm(item));
            return Value(std::move(out));
        }
        case Kind::Object: {
            Object out;
            for (const auto& [key, item] : v.asObject()) out.set(key, keyForm(item));
            return Value(std::move(out));
        }
        case Kind::Element:
        case Kind::Action:
        case Kind::Binding:
        case Kind::Expr: return keyForm(json::shape(v));
        default: return v;
    }
}

// JSON with sorted keys at every level: equal arguments give equal keys.
std::string stableKey(const Value& v) {
    json::WriteOptions o;
    o.sortKeys = true;
    return json::write(keyForm(v), o);
}

bool sameData(const std::optional<Value>& a, const std::optional<Value>& b) {
    if (!a || !b) return !a && !b;
    return a->sameRef(*b);
}

}  // namespace

struct QueryManager::Impl {
    QueryManager& self;
    ToolProvider* tools;
    std::function<std::int64_t()> clock;
    // Insertion-ordered, as JavaScript maps iterate.
    std::vector<std::shared_ptr<QueryEntry>> queries;
    std::vector<std::shared_ptr<MutationEntry>> mutations;
    std::unordered_map<std::string, std::shared_ptr<CacheEntry>> cache;
    std::vector<std::pair<SubscriptionId, std::function<void()>>> listeners;
    SubscriptionId nextListener = 1;
    std::string snapshotJson;
    bool disposed = false;
    std::uint64_t generation = 0;

    std::vector<QueryStatement> statements;
    std::optional<EvalEnv> env;
    std::unordered_map<std::string, QueryNode> nodes;
    std::unordered_map<std::string, std::unordered_map<std::string, std::optional<Value>>> seen;

    int depth = 0;
    std::vector<std::function<void()>> deferred;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);

    Impl(QueryManager& owner, ToolProvider* provider, std::function<std::int64_t()> clockFn)
        : self(owner), tools(provider), clock(std::move(clockFn)) {
        if (!clock) {
            clock = [] {
                return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
            };
        }
    }

    // ── deferral (promise continuations run after the current operation) ──

    void enter() { ++depth; }
    void leave() {
        if (--depth > 0) return;
        ++depth;
        while (!deferred.empty()) {
            std::vector<std::function<void()>> batch;
            batch.swap(deferred);
            for (auto& task : batch) task();
        }
        --depth;
    }
    void schedule(std::function<void()> task) {
        if (depth > 0) {
            deferred.push_back(std::move(task));
            return;
        }
        enter();
        task();
        leave();
    }

    // ── lookups ──

    std::shared_ptr<QueryEntry> query(std::string_view id) const {
        for (const auto& q : queries) {
            if (q->id == id) return q;
        }
        return nullptr;
    }
    std::shared_ptr<MutationEntry> mutation(std::string_view id) const {
        for (const auto& m : mutations) {
            if (m->id == id) return m;
        }
        return nullptr;
    }
    std::shared_ptr<CacheEntry> cached(const std::string& key) const {
        const auto it = cache.find(key);
        return it == cache.end() ? nullptr : it->second;
    }

    // Fetched result, or the previous one while refetching; nullopt before the first.
    std::optional<Value> data(std::string_view id) const {
        const auto q = query(id);
        if (!q) return std::nullopt;
        const auto entry = cached(q->cacheKey);
        std::optional<Value> d = entry ? entry->data : std::nullopt;
        if (d || !q->prevCacheKey) return d;
        const auto prev = cached(*q->prevCacheKey);
        return prev ? prev->data : std::nullopt;
    }

    bool pending(std::string_view id, std::unordered_set<std::string>& visited) const {
        const auto q = query(id);
        if (!q || !visited.insert(std::string(id)).second) return false;
        if (q->loading) return true;
        if (!q->waiting) return false;
        for (const auto& dep : q->waitFor) {
            if (pending(dep, visited)) return true;
        }
        return false;
    }

    Value result(std::string_view id) const {
        const auto q = query(id);
        if (!q) return Value();
        std::optional<Value> d = data(id);
        return d ? *d : q->defaults;
    }

    // ── snapshot ──

    bool rebuildSnapshot() {
        Object out;
        Array loading;
        Array refetching;
        ErrorList errors;
        for (const auto& q : queries) {
            out.set(q->id, result(q->id));
            std::unordered_set<std::string> visited;
            if (pending(q->id, visited)) {
                loading.emplace_back(q->id);
                if (q->everFetched) refetching.emplace_back(q->id);
            }
            if (q->error) errors.push_back(*q->error);
        }
        for (const auto& m : mutations) {
            out.set(m->id, m->result);
            if (m->error) errors.push_back(*m->error);
        }
        Array errorValues;
        for (const Error& e : errors) errorValues.push_back(e.toJson());
        out.set("__openui_loading", Value(std::move(loading)));
        out.set("__openui_refetching", Value(std::move(refetching)));
        out.set("__openui_errors", Value(std::move(errorValues)));
        Value snapshot(std::move(out));
        std::string text = json::write(snapshot);
        if (text == snapshotJson) return false;
        snapshotJson = std::move(text);
        self.snapshot_ = std::move(snapshot);
        self.errors_ = std::move(errors);
        ++self.version_;
        return true;
    }

    void notify() {
        const auto current = listeners;
        for (const auto& entry : current) entry.second();
    }

    // ── fetching ──

    void cleanupCacheEntry(const std::string& key) {
        for (const auto& q : queries) {
            if (q->cacheKey == key || (q->prevCacheKey && *q->prevCacheKey == key)) return;
        }
        cache.erase(key);
    }

    Error queryError(const std::string& id, const std::string& toolName, const ToolResult& r) const {
        Error e;
        e.source = "query";
        e.statementId = id;
        e.component = "Query";
        e.toolName = toolName;
        switch (r.status) {
            case ToolResult::Status::NotFound:
                e.code = "tool-not-found";
                e.message = "Query tool \"" + toolName + "\" not found";
                if (!r.availableTools.empty()) e.hint = "Available tools: " + joined(r.availableTools);
                break;
            case ToolResult::Status::McpError:
                e.code = "mcp-error";
                e.message = "Query \"" + toolName + "\" returned an error: " + r.message;
                break;
            default:
                e.code = "tool-error";
                e.message = "Query \"" + toolName + "\" failed: " + r.message;
                break;
        }
        return e;
    }

    static std::string joined(const std::vector<std::string>& xs) {
        std::string out;
        for (std::size_t i = 0; i < xs.size(); ++i) out += (i ? ", " : "") + xs[i];
        return out;
    }

    void executeFetch(const std::string& cacheKey, const std::string& id) {
        if (!tools) return;
        const auto q = query(id);
        if (!q) return;
        const std::string fetchKey = cacheKey;
        const std::string toolName = q->toolName;
        const Value args = q->args;
        auto entry = cached(fetchKey);
        if (!entry) {
            entry = std::make_shared<CacheEntry>();
            cache[fetchKey] = entry;
        }
        entry->inFlight = true;
        q->loading = true;
        rebuildSnapshot();
        notify();

        std::weak_ptr<bool> token = alive;
        tools->callTool(toolName, args.isNull() ? Value(Object()) : args,
                        [this, token, entry, fetchKey, id, toolName](ToolResult r) {
                            if (token.expired()) return;
                            schedule([this, entry, fetchKey, id, toolName, r = std::move(r)] {
                                finishFetch(entry, fetchKey, id, toolName, r);
                            });
                        });
    }

    void finishFetch(const std::shared_ptr<CacheEntry>& entry, const std::string& fetchKey, const std::string& id,
                     const std::string& toolName, const ToolResult& r) {
        if (r.status == ToolResult::Status::Ok) {
            if (!disposed) {
                const auto current = query(id);
                // A result for stale arguments is discarded.
                if (current && current->cacheKey == fetchKey) {
                    entry->data = r.data.isUndefined() ? Value() : r.data;
                    entry->failed = false;
                    current->everFetched = true;
                    for (const auto& other : queries) {
                        if (other->cacheKey == fetchKey) other->error.reset();
                    }
                    if (current->prevCacheKey && *current->prevCacheKey != fetchKey) {
                        const std::string prev = *current->prevCacheKey;
                        current->prevCacheKey.reset();
                        cleanupCacheEntry(prev);
                    }
                }
            }
        } else {
            // Every query on this key shares the failure (recorded even after dispose, so a
            // re-attached manager shows it rather than refetching).
            for (const auto& other : queries) {
                if (other->cacheKey != fetchKey) continue;
                other->error = queryError(other->id, toolName, r);
                entry->failed = true;
            }
        }
        entry->inFlight = false;
        const auto current = query(id);
        if (current && current->cacheKey == fetchKey) {
            current->loading = false;
            if (rebuildSnapshot()) notify();
            if (current->needsRefetch) {
                current->needsRefetch = false;
                executeFetch(current->cacheKey, id);
            }
        } else if (rebuildSnapshot()) {
            notify();
        }
        reevaluateReaders();
    }

    // ── evaluation ──

    QueryNode toNode(const QueryStatement& s) {
        const EvalEnv& e = *env;
        QueryNode n;
        n.id = s.statementId;
        if (s.tool) {
            const Value tool = evaluate(*s.tool, e);
            n.toolName = tool.isString() ? tool.asString() : js::toString(tool);
        }
        Object deps;
        for (const auto& ref : s.deps) deps.set(ref, e.getState ? e.getState(ref) : Value());
        n.args = s.args ? evaluate(*s.args, e) : Value();
        n.defaults = s.defaults ? evaluate(*s.defaults, e) : Value();
        n.refreshSeconds = s.refresh ? js::toNumber(evaluate(*s.refresh, e)) : 0;
        if (!deps.empty()) n.deps = Value(std::move(deps));
        n.complete = s.complete;
        n.waitFor = s.waitFor;
        return n;
    }

    QueryNode buildNode(const QueryStatement& s) {
        std::unordered_map<std::string, std::optional<Value>> reads;
        for (const auto& id : s.waitFor) reads[id] = data(id);
        QueryNode n = toNode(s);
        seen[s.statementId] = std::move(reads);
        nodes[s.statementId] = n;
        return n;
    }

    // Re-evaluates the readers whose waited-on result changed. Never for a query's own result,
    // so it cannot loop; each round follows one link, and the bound stops cycles.
    void reevaluateReaders() {
        for (std::size_t round = 0; round <= statements.size(); ++round) {
            if (disposed || !env) return;
            std::vector<bool> stale(statements.size(), false);
            bool any = false;
            for (std::size_t i = 0; i < statements.size(); ++i) {
                const QueryStatement& s = statements[i];
                for (const auto& id : s.waitFor) {
                    const auto& reads = seen[s.statementId];
                    const auto it = reads.find(id);
                    if (!sameData(data(id), it == reads.end() ? std::nullopt : it->second)) {
                        stale[i] = true;
                        any = true;
                        break;
                    }
                }
            }
            if (!any) return;
            std::vector<QueryNode> next;
            for (std::size_t i = 0; i < statements.size(); ++i) {
                next.push_back(stale[i] ? buildNode(statements[i]) : nodes[statements[i].statementId]);
            }
            applyNodes(next);
        }
    }

    void applyNodes(const std::vector<QueryNode>& next) {
        if (disposed) return;
        std::unordered_set<std::string> active;
        for (const auto& n : next) active.insert(n.id);
        for (auto it = queries.begin(); it != queries.end();) {
            if (active.count((*it)->id)) {
                ++it;
                continue;
            }
            const auto removed = *it;
            it = queries.erase(it);
            cleanupCacheEntry(removed->cacheKey);
            if (removed->prevCacheKey) cleanupCacheEntry(*removed->prevCacheKey);
        }

        for (const QueryNode& n : next) {
            if (!n.complete) continue;
            std::string key = n.toolName + "::" + stableKey(n.args);
            if (!n.deps.isNull()) key += "::" + stableKey(n.deps);
            auto q = query(n.id);
            if (q) {
                // The old key's result is shown while the new one loads.
                if (q->cacheKey != key) q->prevCacheKey = q->cacheKey;
                q->toolName = n.toolName;
                q->args = n.args;
                q->defaults = n.defaults;
                q->cacheKey = key;
            } else {
                q = std::make_shared<QueryEntry>();
                q->id = n.id;
                q->toolName = n.toolName;
                q->args = n.args;
                q->defaults = n.defaults;
                q->cacheKey = key;
                queries.push_back(q);
            }
            q->waitFor = n.waitFor;
            q->waiting = false;
            for (const auto& dep : n.waitFor) q->waiting = q->waiting || !data(dep);
            if (q->waiting) continue;

            const auto entry = cached(key);
            const bool settled = entry && (entry->data || entry->failed);
            if (tools && !settled && !(entry && entry->inFlight)) executeFetch(key, n.id);

            if (n.refreshSeconds != q->refreshSeconds) {
                q->timerDue.reset();
                if (n.refreshSeconds > 0) {
                    q->timerPeriod = static_cast<std::int64_t>(std::llround(n.refreshSeconds * 1000));
                    if (q->timerPeriod < 1) q->timerPeriod = 1;
                    q->timerDue = clock() + q->timerPeriod;
                }
                q->refreshSeconds = n.refreshSeconds;
            }
        }
        if (rebuildSnapshot()) notify();
    }

    void invalidate(const std::vector<std::string>& ids) {
        if (disposed || !tools) return;
        std::vector<std::shared_ptr<QueryEntry>> targets;
        if (ids.empty()) {
            targets = queries;
        } else {
            for (const auto& id : ids) {
                if (auto q = query(id)) targets.push_back(q);
            }
        }
        for (const auto& q : targets) {
            // A waiting query runs when its inputs arrive.
            if (q->waiting) continue;
            const auto entry = cached(q->cacheKey);
            if (entry && entry->inFlight) q->needsRefetch = true;
            else executeFetch(q->cacheKey, q->id);
        }
    }

    Error mutationError(const MutationEntry& m, const ToolResult& r) const {
        Error e;
        e.source = "mutation";
        e.statementId = m.id;
        e.component = "Mutation";
        e.toolName = m.toolName;
        switch (r.status) {
            case ToolResult::Status::NotFound:
                e.code = "tool-not-found";
                e.message = "Mutation tool \"" + m.toolName + "\" not found";
                if (!r.availableTools.empty()) e.hint = "Available tools: " + joined(r.availableTools);
                break;
            case ToolResult::Status::McpError:
                e.code = "mcp-error";
                e.message = "Mutation \"" + m.toolName + "\" returned an error: " + r.message;
                break;
            default:
                e.code = "tool-error";
                e.message = "Mutation \"" + m.toolName + "\" failed: " + r.message;
                break;
        }
        return e;
    }
};

QueryManager::QueryManager(ToolProvider* tools, std::function<std::int64_t()> clock)
    : impl_(std::make_unique<Impl>(*this, tools, std::move(clock))) {
    impl_->rebuildSnapshot();
}

QueryManager::~QueryManager() = default;

QueryManager::Batch::Batch(QueryManager& qm) : qm_(qm) { qm_.impl_->enter(); }
QueryManager::Batch::~Batch() { qm_.impl_->leave(); }

void QueryManager::evaluateStatements(const std::vector<QueryStatement>& statements, EvalEnv env) {
    Impl& s = *impl_;
    if (s.disposed) return;
    Batch batch(*this);
    s.statements = statements;
    s.env = std::move(env);
    s.nodes.clear();
    s.seen.clear();
    std::vector<QueryNode> next;
    for (const auto& st : s.statements) next.push_back(s.buildNode(st));
    s.applyNodes(next);
    s.reevaluateReaders();
}

Value QueryManager::result(std::string_view statementId) const { return impl_->result(statementId); }

bool QueryManager::hasQuery(std::string_view statementId) const { return impl_->query(statementId) != nullptr; }

bool QueryManager::isLoading(std::string_view statementId) const {
    std::unordered_set<std::string> visited;
    return impl_->pending(statementId, visited);
}

bool QueryManager::isAnyLoading() const {
    for (const auto& q : impl_->queries) {
        if (q->loading) return true;
    }
    return false;
}

void QueryManager::invalidate(const std::vector<std::string>& statementIds) {
    Batch batch(*this);
    impl_->invalidate(statementIds);
}

void QueryManager::registerMutations(const std::vector<std::pair<std::string, std::string>>& list) {
    Impl& s = *impl_;
    Batch batch(*this);
    std::unordered_set<std::string> active;
    for (const auto& m : list) active.insert(m.first);
    for (auto it = s.mutations.begin(); it != s.mutations.end();) {
        if (active.count((*it)->id)) ++it;
        else it = s.mutations.erase(it);
    }
    for (const auto& [id, tool] : list) {
        if (auto existing = s.mutation(id)) {
            if (existing->toolName != tool) {
                existing->toolName = tool;
                Object idle;
                idle.set("status", "idle");
                idle.set("data", Value());
                idle.set("error", Value());
                existing->result = Value(std::move(idle));
                existing->error.reset();
            }
        } else {
            auto m = std::make_shared<MutationEntry>();
            m->id = id;
            m->toolName = tool;
            m->result = statusObject("idle");
            s.mutations.push_back(std::move(m));
        }
    }
    if (s.rebuildSnapshot()) s.notify();
}

void QueryManager::fireMutation(const std::string& statementId, const Value& args, std::function<void(bool)> done,
                                const std::vector<std::string>& refreshQueryIds) {
    Impl& s = *impl_;
    Batch batch(*this);
    const auto m = s.mutation(statementId);
    // No double submit.
    if (s.disposed || !s.tools || !m || m->result.find("status")->asString() == "loading") {
        if (done) done(false);
        return;
    }
    const std::uint64_t generation = s.generation;
    m->result = statusObject("loading");
    s.rebuildSnapshot();
    s.notify();
    std::weak_ptr<bool> token = s.alive;
    s.tools->callTool(m->toolName, args, [this, token, m, generation, done, refreshQueryIds](ToolResult r) {
        if (token.expired()) return;
        impl_->schedule([this, m, generation, done, refreshQueryIds, r = std::move(r)] {
            Impl& st = *impl_;
            if (st.disposed || generation != st.generation) {
                if (done) done(false);
                return;
            }
            const bool ok = r.status == ToolResult::Status::Ok;
            if (ok) {
                Object o;
                o.set("status", "success");
                o.set("data", r.data);
                m->result = Value(std::move(o));
                m->error.reset();
            } else {
                Object o;
                o.set("status", "error");
                o.set("error", r.message);
                m->result = Value(std::move(o));
                m->error = st.mutationError(*m, r);
            }
            st.rebuildSnapshot();
            st.notify();
            if (ok && !refreshQueryIds.empty()) st.invalidate(refreshQueryIds);
            if (done) done(ok);
        });
    });
}

const Value* QueryManager::mutationResult(std::string_view statementId) const {
    const auto m = impl_->mutation(statementId);
    return m ? &m->result : nullptr;
}

std::vector<std::string> QueryManager::loading() const {
    std::vector<std::string> out;
    if (const Value* l = snapshot_.find("__openui_loading")) {
        for (const Value& v : l->asArray()) out.push_back(v.asString());
    }
    return out;
}

SubscriptionId QueryManager::subscribe(std::function<void()> listener) {
    const SubscriptionId id = impl_->nextListener++;
    impl_->listeners.emplace_back(id, std::move(listener));
    return id;
}

void QueryManager::unsubscribe(SubscriptionId id) {
    auto& ls = impl_->listeners;
    for (auto it = ls.begin(); it != ls.end(); ++it) {
        if (it->first == id) {
            ls.erase(it);
            return;
        }
    }
}

void QueryManager::tick(std::int64_t nowMs) {
    Impl& s = *impl_;
    Batch batch(*this);
    const auto due = s.queries;  // a fetch may change the list
    for (const auto& q : due) {
        if (!q->timerDue || *q->timerDue > nowMs) continue;
        q->timerDue = *q->timerDue + q->timerPeriod;
        if (*q->timerDue <= nowMs) q->timerDue = nowMs + q->timerPeriod;
        if (s.disposed || !s.tools || q->waiting) continue;
        const auto entry = s.cached(q->cacheKey);
        if (!(entry && entry->inFlight)) s.executeFetch(q->cacheKey, q->id);
    }
}

std::optional<std::int64_t> QueryManager::nextTimer() const {
    std::optional<std::int64_t> next;
    for (const auto& q : impl_->queries) {
        if (q->timerDue && (!next || *q->timerDue < *next)) next = q->timerDue;
    }
    return next;
}

void QueryManager::activate() { impl_->disposed = false; }

void QueryManager::dispose() {
    Impl& s = *impl_;
    s.disposed = true;
    ++s.generation;
    s.listeners.clear();
    // Results stay for a later re-attach.
    for (const auto& q : s.queries) {
        q->timerDue.reset();
        q->refreshSeconds = 0;
        q->loading = false;
        q->needsRefetch = false;
    }
    s.mutations.clear();
}

}  // namespace ashlar
