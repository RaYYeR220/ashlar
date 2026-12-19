#include <ashlar/parser.h>

#include <ashlar/evaluator.h>
#include <ashlar/js.h>

#include "builtin_table.h"
#include "expressions.h"
#include "lexer.h"
#include "materialize.h"
#include "preprocess.h"
#include "statements.h"

#include <algorithm>
#include <functional>
#include <unordered_set>

namespace ashlar {
namespace {

using detail::MaterializeContext;

enum class StatementKind : unsigned char { Value, State, Query, Mutation };

struct Statement {
    StatementKind kind = StatementKind::Value;
    std::string id;
    AstPtr expr;
};

using StatementPtr = std::shared_ptr<const Statement>;

// Statements by name in first-definition order; a later definition replaces the earlier one
// in place (the later one wins, section 2.4).
class StatementMap {
public:
    void set(StatementPtr stmt) {
        const auto it = index_.find(stmt->id);
        if (it != index_.end()) {
            order_[it->second] = std::move(stmt);
            return;
        }
        index_.emplace(stmt->id, order_.size());
        order_.push_back(std::move(stmt));
    }
    bool has(const std::string& id) const { return index_.count(id) > 0; }
    const std::vector<StatementPtr>& values() const { return order_; }
    std::size_t size() const { return order_.size(); }
    void clear() {
        order_.clear();
        index_.clear();
    }

private:
    std::vector<StatementPtr> order_;
    std::unordered_map<std::string, std::size_t> index_;
};

StatementPtr classify(const detail::RawStatement& raw) {
    auto stmt = std::make_shared<Statement>();
    stmt->id = raw.id;
    stmt->expr = detail::parseExpression(raw.tokens, raw.id);
    const Ast& e = *stmt->expr;
    // `$x = Query(...)` is a query statement: check the call before the `$`.
    if (e.kind == AstKind::Comp && e.text == "Query") stmt->kind = StatementKind::Query;
    else if (e.kind == AstKind::Comp && e.text == "Mutation") stmt->kind = StatementKind::Mutation;
    else if (raw.idType == detail::Tok::StateVar) stmt->kind = StatementKind::State;
    else stmt->kind = StatementKind::Value;
    return stmt;
}

// A `$name` at the very end of streamed text may still be growing (`$d` of `$dishes`).
struct PartialRef {
    std::string name;
    std::unordered_set<const Statement*> statements;
};

ParseResult emptyResult(bool incomplete) {
    ParseResult r;
    r.meta.incomplete = incomplete;
    return r;
}

std::vector<std::string> stateRefsIn(const AstPtr& node) {
    std::vector<std::string> refs;
    if (!node) return refs;
    ast::walk(*node, [&](const Ast& n) {
        if (n.kind == AstKind::StateRef && std::find(refs.begin(), refs.end(), n.text) == refs.end()) refs.push_back(n.text);
    });
    return refs;
}

std::vector<std::string> queryReadsIn(std::initializer_list<AstPtr> nodes) {
    std::vector<std::string> reads;
    for (const AstPtr& node : nodes) {
        if (!node) continue;
        ast::walk(*node, [&](const Ast& n) {
            if (n.kind == AstKind::RuntimeRef && n.refType == RefType::Query &&
                std::find(reads.begin(), reads.end(), n.text) == reads.end()) {
                reads.push_back(n.text);
            }
        });
    }
    return reads;
}

// Queries that read each other's results can never run first: each loop, members in
// statement order.
std::vector<std::vector<std::string>> findQueryCycles(const std::vector<QueryStatement>& queries) {
    std::unordered_map<std::string, std::size_t> order;
    std::unordered_map<std::string, const std::vector<std::string>*> reads;
    for (std::size_t i = 0; i < queries.size(); ++i) {
        order.emplace(queries[i].statementId, i);
        reads.emplace(queries[i].statementId, &queries[i].waitFor);
    }
    std::unordered_set<std::string> done;
    std::vector<std::string> path;
    std::vector<std::vector<std::string>> cycles;
    std::function<void(const std::string&)> visit = [&](const std::string& id) {
        path.push_back(id);
        for (const std::string& dep : *reads.at(id)) {
            const auto at = std::find(path.begin(), path.end(), dep);
            if (at != path.end()) {
                std::vector<std::string> cycle(at, path.end());
                std::sort(cycle.begin(), cycle.end(), [&](const std::string& a, const std::string& b) { return order.at(a) < order.at(b); });
                cycles.push_back(std::move(cycle));
            } else if (reads.count(dep) && !done.count(dep)) {
                visit(dep);
            }
        }
        path.pop_back();
        done.insert(id);
    };
    for (const QueryStatement& q : queries) {
        if (!done.count(q.statementId)) visit(q.statementId);
    }
    return cycles;
}

bool onlyBuiltinFunctions(const Ast& node) {
    bool ok = true;
    ast::walk(node, [&](const Ast& n) {
        if (n.kind != AstKind::Comp) return;
        const detail::BuiltinInfo* b = detail::findBuiltin(n.text);
        if (!b || b->kind != detail::BuiltinKind::Function) ok = false;
    });
    return ok;
}

// A state default is evaluated once with the defaults declared above it; query results read as
// null. Library functions and actions exist only in the client, so a default calling one is null.
Value stateDefault(const Value& value, const Object& declared) {
    if (value.isExpr()) {
        if (!onlyBuiltinFunctions(*value.asExpr())) return Value();
        EvalEnv env;
        env.getState = [&](std::string_view name) {
            const Value* v = declared.find(name);
            return v ? *v : Value();
        };
        return evaluate(*value.asExpr(), env);
    }
    if (value.isArray()) {
        Array out;
        for (const Value& item : value.asArray()) out.push_back(stateDefault(item, declared));
        return Value(std::move(out));
    }
    if (value.isObject()) {
        Object out;
        for (const auto& [key, item] : value.asObject()) out.set(key, stateDefault(item, declared));
        return Value(std::move(out));
    }
    return value;
}

struct Entry {
    std::string id;
    bool fallback = false;
};

// The entry: `root`, else the first value statement that calls the library's root component.
std::optional<Entry> pickEntry(const StatementMap& stmts, const std::string& rootName) {
    if (stmts.has("root")) return Entry{"root", false};
    if (rootName.empty()) return std::nullopt;
    for (const StatementPtr& s : stmts.values()) {
        if (s->kind == StatementKind::Value && detail::isComponentCall(*s->expr) && s->expr->text == rootName) {
            return Entry{s->id, true};
        }
    }
    return std::nullopt;
}

// Follows references to the entry's value: a component call there was dropped by validation.
bool resolvesToComponentCall(AstPtr node, const std::unordered_map<std::string, AstPtr>& syms) {
    std::unordered_set<std::string> seen;
    while (node && node->kind == AstKind::Ref && seen.insert(node->text).second) {
        const auto it = syms.find(node->text);
        node = it == syms.end() ? nullptr : it->second;
    }
    return node && detail::isComponentCall(*node);
}

bool containsComponent(const Ast& node) {
    bool found = false;
    ast::walk(node, [&](const Ast& n) { found = found || detail::isComponentCall(n); });
    return found;
}

void extractStatements(const StatementMap& stmts, MaterializeContext& ctx, const PartialRef* partial, ParseResult& out) {
    for (const StatementPtr& stmt : stmts.values()) {
        switch (stmt->kind) {
            case StatementKind::State:
                out.stateDeclarations.set(stmt->id, stateDefault(detail::materializeValue(stmt->expr, ctx), out.stateDeclarations));
                break;
            case StatementKind::Query: {
                std::vector<AstPtr> args;
                {
                    detail::StatementScope scope(ctx, stmt->id);
                    for (const AstPtr& a : stmt->expr->children) args.push_back(detail::materializeExpr(a, ctx));
                }
                const auto at = [&](std::size_t i) { return i < args.size() ? args[i] : nullptr; };
                QueryStatement q;
                q.statementId = stmt->id;
                q.tool = at(0);
                q.args = at(1);
                q.defaults = at(2);
                q.refresh = at(3);
                // References can hide state reads the raw statement did not show.
                q.deps = stateRefsIn(q.args);
                q.waitFor = queryReadsIn({q.tool, q.args});
                out.queryStatements.push_back(std::move(q));
                break;
            }
            case StatementKind::Mutation: {
                std::vector<AstPtr> args;
                {
                    detail::StatementScope scope(ctx, stmt->id);
                    for (const AstPtr& a : stmt->expr->children) args.push_back(detail::materializeExpr(a, ctx));
                }
                MutationStatement m;
                m.statementId = stmt->id;
                m.tool = args.size() > 0 ? args[0] : nullptr;
                m.args = args.size() > 1 ? args[1] : nullptr;
                out.mutationStatements.push_back(std::move(m));
                break;
            }
            case StatementKind::Value: break;
        }
    }

    for (const auto& cycle : findQueryCycles(out.queryStatements)) {
        detail::StatementScope scope(ctx, cycle.front());
        detail::pushIssue(ctx.check, "Query", "", detail::issue::queryCycle(cycle));
    }

    // An undeclared `$name` is declared with the default null.
    for (const StatementPtr& stmt : stmts.values()) {
        const bool isCall = stmt->kind == StatementKind::Query || stmt->kind == StatementKind::Mutation;
        const std::vector<AstPtr> nodes = isCall ? stmt->expr->children : std::vector<AstPtr>{stmt->expr};
        for (const AstPtr& node : nodes) {
            for (const std::string& dep : stateRefsIn(node)) {
                if (partial && dep == partial->name && partial->statements.count(stmt.get())) continue;
                if (!out.stateDeclarations.contains(dep)) out.stateDeclarations.set(dep, Value());
            }
        }
    }
}

ParseResult buildResult(const StatementMap& stmts, bool wasIncomplete, std::size_t statementCount, const Library& lib,
                        const PartialRef* partial) {
    ParseResult out;
    const std::optional<Entry> entry = pickEntry(stmts, lib.root());

    std::unordered_map<std::string, AstPtr> syms;
    detail::OrderedNames unreached;
    for (const StatementPtr& s : stmts.values()) {
        syms[s->id] = s->expr;
        if (entry && s->id == entry->id) continue;
        if (s->kind != StatementKind::Value) continue;  // state, query and mutation are never orphans
        unreached.add(s->id);
    }

    MaterializeContext ctx;
    ctx.syms = &syms;
    ctx.library = &lib;
    ctx.check.errors = &out.meta.errors;
    ctx.check.partial = wasIncomplete;
    ctx.check.library = &lib;
    if (entry) ctx.check.statementId = entry->id;
    ctx.unreached = &unreached;

    if (entry) {
        const Value materialized = detail::materializeValue(syms.at(entry->id), ctx, &entry->id);
        if (materialized.isElement()) {
            out.root = detail::withStatementId(materialized, entry->id);
        } else if (materialized.isExpr() && containsComponent(*materialized.asExpr())) {
            out.rootExpression = materialized.asExpr();
        }
    }

    extractStatements(stmts, ctx, partial, out);

    // Streaming consumers drop parser errors until the stream ends: these are stream-end checks.
    ctx.check.statementId = entry ? std::optional<std::string>(entry->id) : std::nullopt;
    const std::string& rootName = lib.root();
    using detail::issue::NoRoot;
    if (!entry) {
        detail::pushIssue(ctx.check, rootName, "", detail::issue::noRoot(rootName, NoRoot::Missing));
    } else if (out.root.isNull() && !out.rootExpression && !resolvesToComponentCall(syms.at(entry->id), syms)) {
        detail::pushIssue(ctx.check, rootName, "", detail::issue::noRoot(rootName, NoRoot::NotComponent));
    } else if (entry->fallback) {
        detail::pushIssue(ctx.check, rootName, "",
                          detail::issue::noRoot(rootName, out.root.isNull() ? NoRoot::Missing : NoRoot::Fallback));
    }

    out.meta.incomplete = wasIncomplete;
    out.meta.unresolved = std::move(ctx.unresolved);
    // With no entry nothing is reachable; `no-root` alone describes the problem.
    if (entry) out.meta.orphaned = unreached.values();
    out.meta.statementCount = statementCount;
    return out;
}

}  // namespace

ParseResult parse(std::string_view text, const Library& library) {
    const std::string cleaned = detail::preprocess(text);
    if (cleaned.empty()) return emptyResult(true);
    const detail::AutoClosed closed = detail::autoClose(cleaned);
    const std::vector<detail::RawStatement> raw = detail::split(detail::tokenize(closed.text));
    if (raw.empty()) return emptyResult(closed.wasIncomplete);
    StatementMap stmts;
    for (const auto& r : raw) stmts.set(classify(r));
    return buildResult(stmts, closed.wasIncomplete, stmts.size(), library, nullptr);
}

// ─── Streaming ───

struct StreamingParser::State {
    std::shared_ptr<const Library> library;
    std::string buf;
    // The preprocessed buffer. Statement boundaries are found here, never in the raw text, so
    // prose or a fence before the program cannot shift them.
    std::string cleaned;
    // How far into `cleaned` statements are completed.
    std::size_t completedEnd = 0;
    StatementMap completed;
    std::size_t completedCount = 0;
    std::size_t parsed = 0;

    void addCompleted(std::string_view text) {
        const std::string_view t = js::trim(text);
        if (t.empty()) return;
        for (const auto& raw : detail::split(detail::tokenize(t))) {
            completed.set(classify(raw));
            ++completedCount;
            ++parsed;
        }
    }

    void resetCache() {
        completedEnd = 0;
        completed.clear();
        completedCount = 0;
    }

    void refreshCleaned() {
        std::string next = detail::preprocess(buf);
        // The completed prefix moved (a fence opener arrived): parse again from the start.
        if (next.compare(0, completedEnd, cleaned, 0, completedEnd) != 0 || next.size() < completedEnd) resetCache();
        cleaned = std::move(next);
    }

    // Completes every statement whose ending newline has arrived and that nothing can extend;
    // returns where the pending statement starts.
    std::size_t scanNewCompleted() {
        int depth = 0;
        int ternaryDepth = 0;
        char inStr = 0;
        bool esc = false;
        std::size_t stmtStart = completedEnd;
        for (std::size_t i = completedEnd; i < cleaned.size(); ++i) {
            const char c = cleaned[i];
            if (esc) {
                esc = false;
                continue;
            }
            if (c == '\\' && inStr) {
                esc = true;
                continue;
            }
            if (inStr) {
                if (c == inStr) inStr = 0;
                continue;
            }
            if (c == '"' || c == '\'') {
                inStr = c;
                continue;
            }
            if (c == '(' || c == '[' || c == '{') {
                ++depth;
            } else if (c == ')' || c == ']' || c == '}') {
                depth = (std::max)(0, depth - 1);
            } else if (c == '?' && depth == 0) {
                ++ternaryDepth;
            } else if (c == ':' && depth == 0 && ternaryDepth > 0) {
                --ternaryDepth;
            } else if (c == '\n' && depth <= 0 && ternaryDepth <= 0) {
                // A next line starting with `?` (or `:` in an open ternary) continues it; one
                // not arrived yet keeps the statement pending.
                std::size_t peek = i + 1;
                while (peek < cleaned.size() && (cleaned[peek] == ' ' || cleaned[peek] == '\t' || cleaned[peek] == '\r' ||
                                                 cleaned[peek] == '\n')) {
                    ++peek;
                }
                if (peek < cleaned.size() && (cleaned[peek] == '?' || (cleaned[peek] == ':' && ternaryDepth > 0))) continue;
                addCompleted(std::string_view(cleaned).substr(stmtStart, i - stmtStart));
                stmtStart = i + 1;
                completedEnd = i + 1;
            }
        }
        return stmtStart;
    }

    // The `$name` that ends the raw buffer, if any.
    std::string trailingStateName() const {
        std::size_t i = buf.size();
        while (i > 0) {
            const char c = buf[i - 1];
            const bool word = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
            if (!word) break;
            --i;
        }
        if (i == buf.size() || i == 0 || buf[i - 1] != '$') return {};
        return buf.substr(i - 1);
    }

    ParseResultPtr current(bool complete) {
        refreshCleaned();
        const std::size_t pendingStart = scanNewCompleted();
        const std::string pendingText(js::trim(std::string_view(cleaned).substr(pendingStart)));
        const Library& lib = *library;

        if (pendingText.empty()) {
            if (completedCount == 0) return std::make_shared<ParseResult>(emptyResult(true));
            return std::make_shared<ParseResult>(buildResult(completed, false, completedCount, lib, nullptr));
        }

        const detail::AutoClosed closed = detail::autoClose(pendingText);
        const std::vector<detail::RawStatement> raw = detail::split(detail::tokenize(closed.text));
        if (raw.empty()) {
            if (completedCount == 0) return std::make_shared<ParseResult>(emptyResult(closed.wasIncomplete));
            return std::make_shared<ParseResult>(buildResult(completed, closed.wasIncomplete, completedCount, lib, nullptr));
        }

        // New names render progressively. A pending statement that needed closing never
        // replaces a completed one - also when the stream ends (lang-core 1.3.1 keeps the
        // completed statement there, unlike a batch parse; see README).
        StatementMap all = completed;
        PartialRef partial;
        for (const auto& r : raw) {
            if (closed.wasIncomplete && completed.has(r.id)) continue;
            StatementPtr stmt = classify(r);
            partial.statements.insert(stmt.get());
            all.set(std::move(stmt));
        }

        // A `$name` ending the text may still grow: skip auto-declaring it, unless the stream is
        // complete or the same name already appears whole in the pending text.
        bool hasPartial = false;
        if (!complete) {
            const std::string tail = trailingStateName();
            const std::string_view pending(pendingText);
            if (!tail.empty() && pending.size() >= tail.size() && pending.substr(pending.size() - tail.size()) == tail) {
                const std::string_view before = pending.substr(0, pending.size() - tail.size());
                bool seenWhole = false;
                for (std::size_t at = before.find(tail); at != std::string_view::npos; at = before.find(tail, at + 1)) {
                    const std::size_t after = at + tail.size();
                    const bool wordFollows = after < before.size() &&
                                             ((before[after] >= 'a' && before[after] <= 'z') || (before[after] >= 'A' && before[after] <= 'Z') ||
                                              (before[after] >= '0' && before[after] <= '9') || before[after] == '_');
                    if (!wordFollows) {
                        seenWhole = true;
                        break;
                    }
                }
                if (!seenWhole) {
                    partial.name = tail;
                    hasPartial = true;
                }
            }
        }
        return std::make_shared<ParseResult>(
            buildResult(all, closed.wasIncomplete, completedCount + raw.size(), lib, hasPartial ? &partial : nullptr));
    }
};

StreamingParser::StreamingParser(std::shared_ptr<const Library> library) : state_(std::make_unique<State>()) {
    state_->library = std::move(library);
}

StreamingParser::~StreamingParser() = default;
StreamingParser::StreamingParser(StreamingParser&&) noexcept = default;
StreamingParser& StreamingParser::operator=(StreamingParser&&) noexcept = default;

ParseResultPtr StreamingParser::push(std::string_view chunk) {
    state_->buf.append(chunk);
    return state_->current(false);
}

ParseResultPtr StreamingParser::end() { return state_->current(true); }

ParseResultPtr StreamingParser::set(std::string_view fullText, bool complete) {
    State& s = *state_;
    if (fullText.size() < s.buf.size() || fullText.substr(0, s.buf.size()) != s.buf) reset();
    s.buf.append(fullText.substr(s.buf.size()));
    return s.current(complete);
}

ParseResultPtr StreamingParser::result(bool complete) { return state_->current(complete); }

void StreamingParser::reset() {
    state_->buf.clear();
    state_->cleaned.clear();
    state_->resetCache();
}

const std::string& StreamingParser::text() const noexcept { return state_->buf; }

std::size_t StreamingParser::statementsParsed() const noexcept { return state_->parsed; }

}  // namespace ashlar
