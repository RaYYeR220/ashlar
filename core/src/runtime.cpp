#include <ashlar/runtime.h>

#include <ashlar/evaluator.h>
#include <ashlar/js.h>
#include <ashlar/json.h>
#include <ashlar/message.h>

#include <algorithm>
#include <tuple>
#include <unordered_set>

namespace ashlar {

Value ActionEvent::toJson() const {
    Object o;
    o.set("type", type);
    o.set("params", Value(params));
    o.set("humanFriendlyMessage", humanFriendlyMessage);
    o.set("formState", Value(formState));
    if (formName) o.set("formName", *formName);
    return Value(std::move(o));
}

namespace {

// One memo key: a list of values compared by identity, as React's dependency lists are.
template <typename... Ts>
class StepKey {
public:
    bool changed(const std::tuple<Ts...>& next) {
        if (key_ && *key_ == next) return false;
        key_ = next;
        return true;
    }
    void reset() { key_.reset(); }

private:
    std::optional<std::tuple<Ts...>> key_;
};

std::string signatureHint(const std::string& component, const Value* schema) {
    const Value* props = schema ? schema->find("properties") : nullptr;
    if (!props || !props->isObject()) return {};
    std::unordered_set<std::string> required;
    if (const Value* r = schema->find("required"); r && r->isArray()) {
        for (const Value& k : r->asArray()) {
            if (k.isString()) required.insert(k.asString());
        }
    }
    std::string params;
    for (const auto& entry : props->asObject()) {
        if (!params.empty()) params += ", ";
        params += entry.first + (required.count(entry.first) ? "*" : "");
    }
    return "Signature: " + component + "(" + params + ") \xE2\x80\x94 * marks required";
}

}  // namespace

struct Runtime::Impl : std::enable_shared_from_this<Runtime::Impl> {
    std::shared_ptr<const Library> lib;
    RuntimeOptions options;
    std::uint64_t initialStateVersion = 1;
    StreamingParser parser;
    Store store;
    QueryManager queries;
    EvalEnv env;

    // ── render memo ──
    bool rendered = false;
    std::string lastResponse;
    bool lastStreaming = false;
    ResponseBundle bundle;
    std::string parsedProgram;
    bool parsedStreaming = false;
    bool parsedOnce = false;
    ParseResultPtr result;
    ParseResultPtr evaluatedResult;
    std::uint64_t evaluatedStoreVersion = 0;
    std::uint64_t evaluatedQueryVersion = 0;
    bool evaluatedOnce = false;
    ErrorList runtimeErrors;
    RenderTree tree;
    std::uint64_t evaluationRevision = 0;

    // ── the last render, as commit reads it ──
    struct Frame {
        std::string program;
        ParseResultPtr result;
        bool inputStreaming = false;
        bool blocked = false;
        bool bundleBlocked = false;
        std::uint64_t evaluation = 0;
        ErrorList runtimeErrors;
        std::uint64_t queryVersion = 0;
        ErrorList queryErrors;
        Value querySnapshot;
        /// Increases when a render's output differs from the one before (lang-core's `out`).
        std::uint64_t out = 0;
    };
    std::optional<Frame> last;
    std::optional<Frame> committed;

    // ── lifecycle ──
    bool mounted = false;
    std::vector<std::pair<SubscriptionId, std::function<void()>>> listeners;
    SubscriptionId nextListener = 1;
    std::optional<SubscriptionId> storeSub;
    std::optional<SubscriptionId> querySub;
    std::optional<SubscriptionId> stateSub;
    std::string initKey = "\x01";
    bool initializing = false;
    std::optional<std::uint64_t> lastInitVersion;
    // Keys hold the parse result itself, so a freed result's address is never mistaken for it.
    StepKey<ParseResultPtr, std::uint64_t> initStep;
    StepKey<bool, ParseResultPtr, std::uint64_t> queryStep;
    StepKey<bool, ParseResultPtr> mutationStep;
    StepKey<bool, std::string, ParseResultPtr, std::uint64_t, std::uint64_t> errorStep;
    StepKey<ParseResultPtr> parseResultStep;

    // ── errors ──
    std::string lastErrorKey;
    ErrorList errors;
    // One render error per owner, in first-report order (as a JavaScript Map).
    std::vector<std::pair<std::string, Error>> renderErrors;
    // Owners that failed while streaming and have not rendered since.
    std::unordered_set<std::string> failedWhileStreaming;
    // Their first failures after the stream: listed only once no commit registers a query
    // the render read before it existed (lang-core's element boundary retries after commit).
    std::unordered_set<std::string> afterStream;
    // A render error changed while a newer render waited for its commit: that commit reports.
    bool reportSkipped = false;

    Impl(std::shared_ptr<const Library> library, RuntimeOptions opts)
        : lib(std::move(library)),
          options(std::move(opts)),
          parser(lib),
          queries(options.tools, options.clock) {
        env.library = lib.get();
        env.getState = [this](std::string_view name) {
            const Value* v = store.get(name);
            return v ? unwrapFieldValue(*v) : Value::undefined();
        };
        env.resolveRef = [this](std::string_view name) {
            if (const Value* m = queries.mutationResult(name)) return *m;
            return queries.result(name);
        };
    }

    void notify() {
        const auto current = listeners;
        for (const auto& entry : current) entry.second();
    }

    // ── render ──

    const RenderTree& render(std::string_view response, bool isStreaming) {
        QueryManager::Batch batch(queries);
        if (!rendered || response != lastResponse || isStreaming != lastStreaming) {
            bundle = parseResponse(response, isStreaming);
            lastResponse.assign(response);
            lastStreaming = isStreaming;
            rendered = true;
        }
        const bool blocked = isStreaming || !bundle.complete;
        const bool bundleBlocked = bundle.framed && blocked;

        if (!parsedOnce || bundle.program != parsedProgram || isStreaming != parsedStreaming) {
            result = bundle.program.empty() ? nullptr : parser.set(bundle.program, !isStreaming);
            parsedProgram = bundle.program;
            parsedStreaming = isStreaming;
            parsedOnce = true;
        }
        evaluate();

        Frame frame;
        frame.program = bundle.program;
        frame.result = result;
        frame.inputStreaming = isStreaming;
        frame.blocked = blocked;
        frame.bundleBlocked = bundleBlocked;
        frame.evaluation = evaluationRevision;
        frame.runtimeErrors = runtimeErrors;
        frame.queryVersion = queries.version();
        frame.querySnapshot = queries.snapshot();
        frame.queryErrors = queries.errors();
        const bool sameOut = last && last->result == frame.result && last->evaluation == frame.evaluation &&
                             last->queryVersion == frame.queryVersion && last->inputStreaming == frame.inputStreaming &&
                             last->blocked == frame.blocked && last->program == frame.program;
        frame.out = sameOut ? last->out : (last ? last->out + 1 : 1);

        ErrorList queryErrors;
        for (const Error& e : queries.errors()) {
            if (e.source == "query") queryErrors.push_back(e);
        }
        tree.isQueryLoading = !queries.loading().empty() ||
                              (isStreaming && bundleBlocked && result && !result->queryStatements.empty());
        tree.queryErrors = std::move(queryErrors);
        last = std::move(frame);
        return tree;
    }

    void evaluate() {
        if (evaluatedOnce && result == evaluatedResult && store.version() == evaluatedStoreVersion &&
            queries.version() == evaluatedQueryVersion) {
            return;
        }
        evaluatedOnce = true;
        evaluatedResult = result;
        evaluatedStoreVersion = store.version();
        evaluatedQueryVersion = queries.version();
        Value root;
        if (result && (result->root.isElement() || result->rootExpression)) {
            ErrorList found;
            root = evaluateRoot(*result, env, &found);
            runtimeErrors = std::move(found);
        } else if (result) {
            root = result->root;
        }
        const bool same = tree.root.sameRef(root) || rendersSame(tree.root, root);
        RenderTree next = RenderTree::build(std::move(root), &tree);
        next.revision = same ? tree.revision : tree.revision + 1;
        tree = std::move(next);
        ++evaluationRevision;
    }

    // ── lifecycle ──

    void mount() {
        if (mounted) return;
        mounted = true;
        storeSub = store.subscribe([this] { notify(); });
        // A write between the last render and this subscription notified nobody.
        if (last && (store.version() != evaluatedStoreVersion || queries.version() != evaluatedQueryVersion)) notify();
        commit();
    }

    void commit() {
        if (!mounted || !last) return;
        QueryManager::Batch batch(queries);
        commitFrame(*last);
        // Declared defaults and restored state fire no onStateUpdate: listen after the first commit.
        if (mounted && !stateSub) {
            lastInitVersion = store.version();
            stateSub = store.subscribe([this] {
                if (initializing || (lastInitVersion && store.version() == *lastInitVersion)) return;
                lastInitVersion.reset();
                if (options.callbacks.onStateUpdate) options.callbacks.onStateUpdate(store.snapshot());
            });
        }
    }

    void initializeState(const ParseResult* r) {
        const Object* decls = r ? &r->stateDeclarations : nullptr;
        const bool hasInitial = !options.initialState.empty();
        if (!decls && !hasInitial) return;
        const std::string key = (decls ? json::write(Value(*decls)) : "") + "::" + json::write(Value(options.initialState));
        if (key == initKey) return;
        initKey = key;
        initializing = true;
        // `$`-keys are bindings; everything else is form state, restored as it is.
        Object bindings;
        for (const auto& [name, value] : options.initialState) {
            if (!name.empty() && name[0] == '$') bindings.set(name, value);
            else store.set(name, value);
        }
        store.initialize(decls ? *decls : Object(), bindings);
        initializing = false;
    }

    void commitFrame(const Frame& frame) {
        if (!querySub) {
            queries.activate();
            querySub = queries.subscribe([this] { notify(); });
        }
        const ParseResult* r = frame.result.get();
        if (initStep.changed({frame.result, initialStateVersion})) initializeState(r);
        if (queryStep.changed({frame.blocked, frame.result, store.version()}) && !frame.blocked) {
            // Always called: an empty list clears removed queries and their errors.
            queries.evaluateStatements(r ? r->queryStatements : std::vector<QueryStatement>{}, env);
        }
        if (mutationStep.changed({frame.blocked, frame.result}) && !frame.blocked) {
            std::vector<std::pair<std::string, std::string>> list;
            if (r) {
                for (const MutationStatement& m : r->mutationStatements) {
                    std::string tool;
                    if (m.tool) {
                        const Value t = ashlar::evaluate(*m.tool, env);
                        tool = t.isString() ? t.asString() : js::toString(t);
                    }
                    list.emplace_back(m.statementId, std::move(tool));
                }
            }
            queries.registerMutations(list);
        }
        committed = frame;
        if (errorStep.changed({frame.inputStreaming, frame.program, frame.result, frame.evaluation, frame.queryVersion})) report(frame);
        // A render-error change skipped for this render, not committed then: report it now.
        if (reportSkipped) {
            reportSkipped = false;
            report(frame);
        }
        if (parseResultStep.changed({frame.result}) && options.callbacks.onParseResult) options.callbacks.onParseResult(r);
    }

    void unmount() {
        if (!mounted) return;
        mounted = false;
        if (querySub) {
            queries.unsubscribe(*querySub);
            querySub.reset();
        }
        queries.dispose();
        // Disposing dropped the mutations and stopped the queries: a later mount syncs again.
        queryStep.reset();
        mutationStep.reset();
        if (stateSub) store.unsubscribe(*stateSub);
        stateSub.reset();
        if (storeSub) store.unsubscribe(*storeSub);
        storeSub.reset();
        committed.reset();
        reportSkipped = false;
        renderErrors.clear();
        failedWhileStreaming.clear();
        afterStream.clear();
    }

    // ── errors ──

    // A query the render read before it was registered (its reference read null) is
    // registered now: the host renders again with its defaults.
    bool registeredSinceRender(const Frame& frame) const {
        if (frame.queryVersion == queries.version() || !frame.result) return false;
        for (const QueryStatement& q : frame.result->queryStatements) {
            if (!frame.querySnapshot.find(q.statementId) && queries.snapshot().find(q.statementId)) return true;
        }
        return false;
    }

    // Records or clears an owner's render failure; true when the reported list changes.
    bool updateRenderError(const std::string& owner, const std::optional<Error>& failure, bool streaming) {
        const auto at = std::find_if(renderErrors.begin(), renderErrors.end(), [&](const auto& e) { return e.first == owner; });
        const auto drop = [&] {
            if (at == renderErrors.end()) return false;
            renderErrors.erase(at);
            return true;
        };
        if (!failure) {
            failedWhileStreaming.erase(owner);
            afterStream.erase(owner);
            return drop();
        }
        if (streaming) {
            failedWhileStreaming.insert(owner);
            afterStream.erase(owner);
            return drop();
        }
        if (failedWhileStreaming.erase(owner)) afterStream.insert(owner);
        if (at != renderErrors.end()) {
            if (at->second.message == failure->message) return false;
            at->second = *failure;
            return true;
        }
        renderErrors.emplace_back(owner, *failure);
        return true;
    }

    // Reports render errors against the committed frame; when a newer render is waiting for
    // its commit, that commit reports instead (the two never existed together).
    void renderErrorsChanged() {
        if (!mounted || !committed) return;
        if (last && last->out != committed->out) reportSkipped = true;
        else report(*committed);
    }

    void report(const Frame& frame) {
        if (frame.inputStreaming) {
            // A clean signal while the next response is generated.
            if (!lastErrorKey.empty()) {
                lastErrorKey.clear();
                errors.clear();
                if (options.callbacks.onError) options.callbacks.onError(errors);
            }
            return;
        }
        ErrorList next;
        const ParseResult* r = frame.result.get();
        if (!frame.program.empty() && !(r && r->meta.statementCount)) {
            Error e;
            e.source = "parser";
            e.code = "parse-failed";
            e.message = "Response could not be parsed as valid openui-lang";
            e.hint = "The entire response must be valid openui-lang code starting with root = " +
                     (lib->root().empty() ? std::string("Root") : lib->root()) + "(...)";
            next.push_back(std::move(e));
        }
        if (r) {
            for (const Error& pe : r->meta.errors) {
                Error e = pe;
                if (e.code == "unknown-component" && !lib->components().empty()) {
                    std::string names;
                    for (const ComponentDef& c : lib->components()) names += (names.empty() ? "" : ", ") + c.name;
                    e.hint = "Available components: " + names;
                } else if ((e.code == "missing-required" || e.code == "null-required") && e.component) {
                    std::string hint = signatureHint(*e.component, lib->componentSchema(*e.component));
                    if (!hint.empty()) e.hint = std::move(hint);
                } else if (e.code == "inline-reserved" && e.component) {
                    e.hint = "Declare as a top-level statement: myVar = " + *e.component + "(...)";
                }
                next.push_back(std::move(e));
            }
        }
        for (const Error& e : frame.runtimeErrors) next.push_back(e);
        const bool settled = !registeredSinceRender(frame);
        for (const auto& [owner, error] : renderErrors) {
            if (settled || !afterStream.count(owner)) next.push_back(error);
        }
        if (settled) afterStream.clear();
        for (const Error& e : frame.queryErrors) next.push_back(e);

        Array asJson;
        for (const Error& e : next) asJson.push_back(e.toJson());
        std::string key = json::write(Value(std::move(asJson)));
        if (key == lastErrorKey) return;
        lastErrorKey = std::move(key);
        errors = std::move(next);
        if (options.callbacks.onError) options.callbacks.onError(errors);
    }

    // ── fields ──

    Object formPayload(const std::optional<std::string>& formName) const {
        if (formName) {
            const Value* raw = store.get(*formName);
            if (raw && raw->isObject()) {
                Object o;
                o.set(*formName, *raw);
                return o;
            }
        }
        return store.snapshot();
    }

    void setFieldValue(const std::optional<std::string>& formName, const std::optional<std::string>& componentType,
                       const std::string& name, const Value& value, bool notifyUpdate) {
        Object wrapped;
        wrapped.set("value", value);
        if (componentType) wrapped.set("componentType", *componentType);
        if (!formName) {
            store.set(name, Value(std::move(wrapped)));
        } else {
            const Value* raw = store.get(*formName);
            Object form = raw && raw->isObject() ? raw->asObject() : Object();
            form.set(name, Value(std::move(wrapped)));
            store.set(*formName, Value(std::move(form)));
        }
        if (notifyUpdate && options.callbacks.onStateUpdate) options.callbacks.onStateUpdate(store.snapshot());
    }

    // ── actions ──

    void emit(ActionEvent event) {
        if (options.callbacks.onAction) options.callbacks.onAction(event);
    }

    ActionEvent event(std::string type, Object params, std::string message, const std::optional<std::string>& formName) const {
        ActionEvent e;
        e.type = std::move(type);
        e.params = std::move(params);
        e.humanFriendlyMessage = std::move(message);
        e.formState = formPayload(formName);
        e.formName = formName;
        return e;
    }

    // Runs the steps from `index`; a mutation is awaited and a failed one stops the plan.
    void runSteps(std::shared_ptr<const ActionPlan> plan, std::size_t index, std::optional<std::string> formName) {
        for (std::size_t i = index; i < plan->steps.size(); ++i) {
            const ActionStep& step = plan->steps[i];
            switch (step.kind) {
                case StepKind::Run: {
                    if (step.refType == RefType::Mutation) {
                        Value args{Object()};
                        if (result) {
                            for (const MutationStatement& m : result->mutationStatements) {
                                if (m.statementId == step.name && m.args) args = ashlar::evaluate(*m.args, env);
                            }
                        }
                        std::weak_ptr<Impl> self = weak_from_this();
                        queries.fireMutation(step.name, args, [self, plan, i, formName](bool ok) {
                            if (const auto impl = self.lock(); impl && ok) impl->runSteps(plan, i + 1, formName);
                        });
                        return;
                    }
                    queries.invalidate({step.name});
                    break;
                }
                case StepKind::ToAssistant: {
                    Object params;
                    if (!step.context.isNullish()) params.set("context", step.context);
                    emit(event("continue_conversation", std::move(params), step.text, formName));
                    break;
                }
                case StepKind::OpenUrl: {
                    Object params;
                    params.set("url", step.text);
                    emit(event("open_url", std::move(params), "", formName));
                    break;
                }
                case StepKind::Custom: emit(event(step.name, step.params, "", formName)); break;
                case StepKind::Set:
                    if (step.valueAst) store.set(step.name, ashlar::evaluate(*step.valueAst, env));
                    break;
                case StepKind::Reset:
                    for (const std::string& target : step.targets) {
                        const Value* declared = result ? result->stateDeclarations.find(target) : nullptr;
                        store.set(target, declared && !declared->isNullish() ? *declared : Value(), true);
                    }
                    break;
                case StepKind::Data:
                    if (!runDataStep(step.data, plan, i, formName)) return;
                    break;
            }
        }
    }

    // A step written as data, run by its `type` as lang-core does. False when the plan stops
    // here (a mutation is running, and its completion continues the plan).
    bool runDataStep(const Value& data, const std::shared_ptr<const ActionPlan>& plan, std::size_t i,
                     const std::optional<std::string>& formName) {
        const auto field = [&](const char* key) {
            const Value* f = data.find(key);
            return f ? *f : Value::undefined();
        };
        const Value type = field("type");
        const std::string t = type.isString() ? type.asString() : std::string();
        if (t == "run") {
            const std::string id = js::toString(field("statementId"));
            if (field("refType").isString() && field("refType").asString() == "mutation") {
                Value args{Object()};
                if (result) {
                    for (const MutationStatement& m : result->mutationStatements) {
                        if (m.statementId == id && m.args) args = ashlar::evaluate(*m.args, env);
                    }
                }
                std::weak_ptr<Impl> self = weak_from_this();
                queries.fireMutation(id, args, [self, plan, i, formName](bool ok) {
                    if (const auto impl = self.lock(); impl && ok) impl->runSteps(plan, i + 1, formName);
                });
                return false;
            }
            queries.invalidate({id});
        } else if (t == "continue_conversation") {
            Object params;
            if (!field("context").isUndefined()) params.set("context", field("context"));
            const Value message = field("message");
            emit(event("continue_conversation", std::move(params), message.isNullish() ? std::string() : js::toString(message), formName));
        } else if (t == "open_url") {
            Object params;
            params.set("url", field("url"));
            emit(event("open_url", std::move(params), "", formName));
        } else if (t == "reset") {
            const Value targets = field("targets");
            if (targets.isArray()) {
                for (const Value& target : targets.asArray()) {
                    const std::string name = js::toString(target);
                    const Value* declared = result ? result->stateDeclarations.find(name) : nullptr;
                    store.set(name, declared && !declared->isNullish() ? *declared : Value(), true);
                }
            }
        }
        // `set` without a value expression is skipped, as lang-core does; other types do nothing.
        return true;
    }

    void triggerAction(const std::string& label, const std::optional<std::string>& formName, const Value& action) {
        if (last && last->bundleBlocked) return;
        QueryManager::Batch batch(queries);
        if (action.isAction()) {
            runSteps(std::make_shared<const ActionPlan>(action.asAction()), 0, formName);
            return;
        }
        if (action.isObject() || action.isArray() || action.isElement() || action.isBinding() || action.isExpr()) {
            // A legacy `{type, params}` action object (v0.1).
            const Value shape = json::shape(action);
            const Value* typeValue = shape.find("type");
            const std::string type = typeValue && js::truthy(*typeValue) ? js::toString(*typeValue) : "continue_conversation";
            // Only a real call delivers a custom action; an object cannot pose as one.
            if (lib->actionSchema(type)) return;
            Object params;
            if (const Value* p = shape.find("params"); p && p->isObject()) params = p->asObject();
            if (const Value* url = shape.find("url"); url && js::truthy(*url)) params.set("url", *url);
            if (const Value* ctx = shape.find("context"); ctx && js::truthy(*ctx)) params.set("context", *ctx);
            emit(event(type, std::move(params), label, formName));
            return;
        }
        // A truthy primitive is not an action (lang-core throws on it); a falsy one means none.
        if (js::truthy(action)) return;
        emit(event("continue_conversation", Object(), label, formName));
    }
};

Runtime::Runtime(std::shared_ptr<const Library> library, RuntimeOptions options)
    : impl_(std::make_shared<Impl>(std::move(library), std::move(options))) {}

// Calls that may reach host callbacks hold the implementation for their duration: a host that
// destroys the Runtime from a callback frees it only when the outermost call returns.
Runtime::~Runtime() = default;

const RenderTree& Runtime::render(std::string_view response, bool isStreaming) { return impl_->render(response, isStreaming); }

void Runtime::mount() {
    const auto hold = impl_;
    hold->mount();
}

void Runtime::commit() {
    const auto hold = impl_;
    hold->commit();
}

void Runtime::unmount() {
    const auto hold = impl_;
    hold->unmount();
}

SubscriptionId Runtime::subscribe(std::function<void()> listener) {
    const SubscriptionId id = impl_->nextListener++;
    impl_->listeners.emplace_back(id, std::move(listener));
    return id;
}

void Runtime::unsubscribe(SubscriptionId id) {
    auto& ls = impl_->listeners;
    for (auto it = ls.begin(); it != ls.end(); ++it) {
        if (it->first == id) {
            ls.erase(it);
            return;
        }
    }
}

void Runtime::triggerAction(const std::string& label, const std::optional<std::string>& formName, const Value& action) {
    const auto hold = impl_;
    hold->triggerAction(label, formName, action);
}

Value Runtime::bindingValue(const Binding& binding) const {
    const Value* v = impl_->store.get(binding.target);
    return v ? *v : Value();
}

void Runtime::writeBinding(const Binding& binding, const Value& input) {
    const auto hold = impl_;
    QueryManager::Batch batch(hold->queries);
    Object scope;
    scope.set("$value", input);
    EvalEnv env = hold->env;
    env.extraScope = &scope;
    const Value next = binding.expr ? evaluate(*binding.expr, env) : input;
    hold->store.set(binding.target, next);
}

Value Runtime::fieldValue(const std::optional<std::string>& formName, const std::string& name) const {
    const Store& s = impl_->store;
    if (!formName) {
        const Value* v = s.get(name);
        return v ? unwrapFieldValue(*v) : Value();
    }
    const Value* form = s.get(*formName);
    if (!form || !form->isObject()) return Value();
    const Value* field = form->find(name);
    return field ? unwrapFieldValue(*field) : Value();
}

void Runtime::setFieldValue(const std::optional<std::string>& formName, const std::optional<std::string>& componentType,
                            const std::string& name, const Value& value, bool notifyStateUpdate) {
    const auto hold = impl_;
    QueryManager::Batch batch(hold->queries);
    hold->setFieldValue(formName, componentType, name, value, notifyStateUpdate);
}

void Runtime::applyDefault(const DefaultValueRequest& r) {
    const bool hasValue = r.existingValue && !r.existingValue->isUndefined();
    if (isStreaming() || hasValue || r.defaultValue.isUndefined()) return;
    setFieldValue(r.formName, r.componentType, r.name, r.defaultValue, r.notifyStateUpdate);
}

void Runtime::setRenderError(const std::string& ownerKey, const std::string& component, const std::string& message) {
    if (message.empty()) {
        clearRenderError(ownerKey);
        return;
    }
    const auto hold = impl_;
    Error e;
    e.source = "runtime";
    e.code = "render-error";
    e.component = component;
    e.message = "Component " + component + " render failed: " + message;
    // While streaming a failure only marks the owner; it is never reported.
    const bool streaming = hold->last && hold->last->inputStreaming;
    if (hold->updateRenderError(ownerKey, e, streaming)) hold->renderErrorsChanged();
}

void Runtime::clearRenderError(const std::string& ownerKey) {
    const auto hold = impl_;
    if (hold->updateRenderError(ownerKey, std::nullopt, false)) hold->renderErrorsChanged();
}

void Runtime::retry() {
    const auto hold = impl_;
    if (!hold->last || hold->last->bundleBlocked) return;
    std::vector<std::string> failed;
    for (const Error& e : hold->queries.errors()) {
        if (e.source == "query" && e.statementId) failed.push_back(*e.statementId);
    }
    hold->queries.invalidate(failed);
}

void Runtime::tick(std::int64_t nowMs) {
    const auto hold = impl_;
    hold->queries.tick(nowMs);
}
std::optional<std::int64_t> Runtime::nextTimer() const { return impl_->queries.nextTimer(); }
bool Runtime::isStreaming() const noexcept { return impl_->last ? impl_->last->blocked : false; }
const RenderTree& Runtime::tree() const noexcept { return impl_->tree; }
ParseResultPtr Runtime::parseResult() const { return impl_->result; }
const ErrorList& Runtime::errors() const noexcept { return impl_->errors; }
Store& Runtime::store() noexcept { return impl_->store; }
QueryManager& Runtime::queries() noexcept { return impl_->queries; }
const Library& Runtime::library() const noexcept { return *impl_->lib; }
const EvalEnv& Runtime::evalEnv() const noexcept { return impl_->env; }

void Runtime::setInitialState(Object state) {
    impl_->options.initialState = std::move(state);
    ++impl_->initialStateVersion;
}

}  // namespace ashlar
