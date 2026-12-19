#include <ashlar/merge.h>

#include <ashlar/ast.h>
#include <ashlar/js.h>

#include "expressions.h"
#include "lexer.h"
#include "preprocess.h"
#include "statements.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ashlar {
namespace {

struct SourceStatement {
    std::string id;
    AstPtr expr;
    std::string raw;
};

// Split with the parser's own boundaries, keeping each statement's source text.
std::vector<SourceStatement> sourceStatements(std::string_view input) {
    std::vector<SourceStatement> out;
    for (auto& raw : detail::split(detail::tokenize(input))) {
        SourceStatement s;
        s.id = raw.id;
        s.expr = detail::parseExpression(raw.tokens);
        const std::size_t end = raw.end >= raw.start ? raw.end : input.size();
        s.raw = std::string(js::trimEnd(input.substr(raw.start, end - raw.start)));
        out.push_back(std::move(s));
    }
    return out;
}

void collectRefs(const Ast& node, std::vector<std::string>& out) {
    ast::walk(node, [&](const Ast& n) {
        if (n.kind == AstKind::Ref || n.kind == AstKind::RuntimeRef) out.push_back(n.text);
    });
}

}  // namespace

std::string mergeStatements(std::string_view program, std::string_view patch, std::string_view rootId) {
    const std::vector<SourceStatement> existing = sourceStatements(program);
    const std::string patchText = detail::stripFences(patch);
    const std::vector<SourceStatement> patchStmts = sourceStatements(patchText);

    if (existing.empty()) {
        std::string out;
        for (std::size_t i = 0; i < patchStmts.size(); ++i) {
            if (i) out.push_back('\n');
            out += patchStmts[i].raw;
        }
        return out;
    }
    if (patchStmts.empty()) return std::string(program);

    std::vector<std::string> order;
    std::unordered_map<std::string, std::string> merged;
    std::unordered_map<std::string, AstPtr> asts;
    const auto put = [&](const SourceStatement& s) {
        if (!merged.count(s.id)) order.push_back(s.id);
        merged[s.id] = s.raw;
        asts[s.id] = s.expr;
    };
    for (const SourceStatement& s : existing) put(s);
    for (const SourceStatement& s : patchStmts) {
        if (s.expr->kind == AstKind::Null) {
            // `name = null` in a patch deletes the statement.
            merged.erase(s.id);
            asts.erase(s.id);
            order.erase(std::remove(order.begin(), order.end(), s.id), order.end());
            continue;
        }
        put(s);
    }

    // Remove what the root no longer reaches; state declarations are bound at runtime and stay.
    const std::string root(rootId);
    if (asts.count(root)) {
        std::unordered_set<std::string> reachable{root};
        std::vector<std::string> queue{root};
        while (!queue.empty()) {
            const std::string id = queue.back();
            queue.pop_back();
            const auto it = asts.find(id);
            if (it == asts.end()) continue;
            std::vector<std::string> refs;
            collectRefs(*it->second, refs);
            for (const std::string& r : refs) {
                if (!reachable.count(r) && asts.count(r)) {
                    reachable.insert(r);
                    queue.push_back(r);
                }
            }
        }
        for (const std::string& id : order) {
            if (!id.empty() && id[0] == '$') reachable.insert(id);
        }
        order.erase(std::remove_if(order.begin(), order.end(), [&](const std::string& id) { return !reachable.count(id); }),
                    order.end());
    }

    std::string out;
    bool first = true;
    for (const std::string& id : order) {
        const auto it = merged.find(id);
        if (it == merged.end()) continue;
        if (!first) out.push_back('\n');
        first = false;
        out += it->second;
    }
    return out;
}

}  // namespace ashlar
