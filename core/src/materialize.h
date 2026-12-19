#pragma once

// Schema-aware lowering of statement expressions: references resolved (with cycle detection),
// component arguments mapped to named props and validated, literals turned into values, and
// runtime expressions kept as `Expr` for the evaluator.

#include "schema_check.h"

#include <ashlar/ast.h>
#include <ashlar/library.h>
#include <ashlar/value.h>

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ashlar::detail {

/// Insertion-ordered set of statement names.
class OrderedNames {
public:
    void add(const std::string& name);
    void remove(const std::string& name);
    std::vector<std::string> values() const;

private:
    std::vector<std::string> order_;
    std::unordered_set<std::string> live_;
};

struct MaterializeContext {
    /// Statement name -> its expression (a state declaration's default).
    const std::unordered_map<std::string, AstPtr>* syms = nullptr;
    const Library* library = nullptr;
    CheckContext check;
    std::vector<std::string> unresolved;
    std::unordered_set<std::string> visiting;
    /// Value statements not reached yet; what is left are orphans.
    OrderedNames* unreached = nullptr;
    std::unordered_map<std::string, Value> valueMemo;
    std::unordered_map<std::string, AstPtr> exprMemo;
};

/// Runs `fn` with issues reported on statement `id`.
class StatementScope {
public:
    StatementScope(MaterializeContext& ctx, std::string id) : ctx_(ctx), saved_(std::move(ctx.check.statementId)) {
        ctx_.check.statementId = std::move(id);
    }
    ~StatementScope() { ctx_.check.statementId = std::move(saved_); }
    StatementScope(const StatementScope&) = delete;
    StatementScope& operator=(const StatementScope&) = delete;

private:
    MaterializeContext& ctx_;
    std::optional<std::string> saved_;
};

/// Materializes a value position: elements, plain values, or `Expr` for runtime expressions.
/// `statementId` names the statement a component call is the whole value of.
Value materializeValue(const AstPtr& node, MaterializeContext& ctx, const std::string* statementId = nullptr);

/// Normalizes an expression for the evaluator: references inlined, component calls mapped.
AstPtr materializeExpr(const AstPtr& node, MaterializeContext& ctx);

/// Tags an element with the statement it came from (a copy when it already names another).
Value withStatementId(const Value& element, const std::string& id);

/// True when the value holds anything the evaluator must still resolve.
bool containsDynamicValue(const Value& v);

}  // namespace ashlar::detail
