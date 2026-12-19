#pragma once

// One message's renderer runtime: a port of lang-core's createRendererRuntime. It owns the
// streaming parser, the state store, the query manager and the error list, and gives a host
// renderer (Slate, or anything else) an evaluated tree with stable node keys, two-way
// bindings, form fields, and action dispatch with the host event shape of language.md, 6.3.
//
// Driving it, as lang-core's headless driver does:
//   render(text, streaming) -> mount() the first time, commit() after every later render;
//   subscribe() to hear that the store or the queries changed, then render + commit again.
// Listeners must not call back into the runtime synchronously; mark the view dirty instead.
// Destroying the Runtime from one of its callbacks is safe: it is freed once the call returns.

#include <ashlar/errors.h>
#include <ashlar/export.h>
#include <ashlar/library.h>
#include <ashlar/parser.h>
#include <ashlar/query_manager.h>
#include <ashlar/render_tree.h>
#include <ashlar/store.h>
#include <ashlar/tools.h>
#include <ashlar/value.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace ashlar {

/// What the host receives when an action reaches it (language.md, section 6.3).
struct ASHLAR_API ActionEvent {
    /// "continue_conversation", "open_url", or a custom action's name.
    std::string type;
    Object params;
    std::string humanFriendlyMessage;
    /// Inside a form: `{formName: {field: {value, componentType}}}`. Outside: the whole store.
    Object formState;
    std::optional<std::string> formName;

    Value toJson() const;
};

struct ASHLAR_API RuntimeCallbacks {
    std::function<void(const ActionEvent&)> onAction;
    /// The store after a user change (not after declared defaults).
    std::function<void(const Object& state)> onStateUpdate;
    /// The current errors; an empty list once they clear. Never the same list twice in a row.
    std::function<void(const ErrorList& errors)> onError;
    /// The raw parse result, once per new result.
    std::function<void(const ParseResult* result)> onParseResult;
};

struct ASHLAR_API RuntimeOptions {
    /// Query and mutation tools; may be null. Not owned; must outlive the runtime.
    ToolProvider* tools = nullptr;
    /// Restored state: `$`-keys are bindings, other keys form state.
    Object initialState;
    RuntimeCallbacks callbacks;
    /// Milliseconds for query refresh timers; empty uses a steady clock.
    std::function<std::int64_t()> clock;
};

/// A component's default value, persisted once streaming finishes unless the user set one.
struct ASHLAR_API DefaultValueRequest {
    std::optional<std::string> formName;
    std::optional<std::string> componentType;
    std::string name;
    /// Absent when the field has no value yet.
    std::optional<Value> existingValue;
    Value defaultValue;
    bool notifyStateUpdate = false;
};

class ASHLAR_API Runtime {
public:
    Runtime(std::shared_ptr<const Library> library, RuntimeOptions options = {});
    ~Runtime();
    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;

    /// Parses (incrementally) and evaluates a response. Memoized: the same input with the same
    /// store and query state returns the same tree without evaluating again. The reference
    /// stays valid until the next render; copy the RenderTree to keep it longer.
    const RenderTree& render(std::string_view response, bool isStreaming);
    /// Attaches the store and query listeners and commits the last render.
    void mount();
    /// After each render: syncs state defaults, queries, mutations, errors and the parse result.
    void commit();
    void unmount();

    /// Store and query notifications: render again.
    SubscriptionId subscribe(std::function<void()> listener);
    void unsubscribe(SubscriptionId id);

    /// Runs an action prop's value: an ActionPlan step by step (a mutation is awaited and a
    /// failed one stops the plan), a legacy `{type, params}` object, or - for null - the
    /// default `continue_conversation` with `label`.
    void triggerAction(const std::string& label, const std::optional<std::string>& formName, const Value& action);

    /// A bound `$variable`'s current value.
    Value bindingValue(const Binding& binding) const;
    /// Writes user input through a binding (evaluates its expression with `$value` = input).
    void writeBinding(const Binding& binding, const Value& input);

    /// Form fields: inside a form (`formName`) or page-level. Values are stored as
    /// `{value, componentType}`.
    Value fieldValue(const std::optional<std::string>& formName, const std::string& name) const;
    void setFieldValue(const std::optional<std::string>& formName, const std::optional<std::string>& componentType,
                       const std::string& name, const Value& value, bool notifyStateUpdate = true);
    void applyDefault(const DefaultValueRequest& request);

    /// A component renderer failed (or recovered, with an empty message): reported as
    /// `render-error`, one per owner key. Ignored while streaming.
    void setRenderError(const std::string& ownerKey, const std::string& component, const std::string& message);
    void clearRenderError(const std::string& ownerKey);

    /// Refetches the failed queries.
    void retry();
    /// Fires query refresh timers due at `nowMs`.
    void tick(std::int64_t nowMs);
    std::optional<std::int64_t> nextTimer() const;

    /// Streaming, or a framed response not finished: components should disable interaction.
    bool isStreaming() const noexcept;
    const RenderTree& tree() const noexcept;
    ParseResultPtr parseResult() const;
    const ErrorList& errors() const noexcept;
    Store& store() noexcept;
    QueryManager& queries() noexcept;
    const Library& library() const noexcept;

    /// The evaluation environment (store and query results, read live).
    const EvalEnv& evalEnv() const noexcept;

    void setInitialState(Object state);

private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};

}  // namespace ashlar
