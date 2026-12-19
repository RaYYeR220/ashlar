// Level 2 of the conformance fixtures, run headless: the program is mounted in a Runtime, the
// test renderers for the fixture library's components register their handlers (Form names its
// subtree, Input types through its binding or into its form, Button triggers its action), and
// the interactions replay. As lang-core's runner: tool steps before the first user step apply
// before mounting, every tool answers asynchronously, and the runtime settles between steps.

#include "interactions.h"

#include <ashlar/ashlar.h>

#include "fixture_support.h"

#include <functional>
#include <map>

using namespace ashlar;

namespace interactions {
namespace {

struct Handlers {
    std::map<std::string, std::function<void()>> clicks;
    std::map<std::string, std::function<void(const std::string&)>> inputs;
};

std::string text(const Element& el, const char* prop) {
    const Value* v = el.props.find(prop);
    return v && !v->isNull() ? js::toString(*v) : std::string();
}

void collect(Runtime& rt, const Value& v, const std::optional<std::string>& formName, Handlers& out) {
    if (v.isArray()) {
        for (const Value& item : v.asArray()) collect(rt, item, formName, out);
        return;
    }
    if (!v.isElement()) return;
    const Element& el = v.asElement();
    if (el.typeName == "Form") {
        const Value* children = el.props.find("children");
        if (children) collect(rt, *children, text(el, "name"), out);
        return;
    }
    if (el.typeName == "Input") {
        const std::string name = text(el, "name");
        const Value* bound = el.props.find("value");
        const Value binding = bound ? *bound : Value();
        out.inputs[el.statementId] = [&rt, name, binding, formName](const std::string& typed) {
            if (binding.isBinding()) rt.writeBinding(binding.asBinding(), Value(typed));
            else rt.setFieldValue(formName, std::string("input"), name, Value(typed));
        };
        return;
    }
    if (el.typeName == "Button") {
        const std::string label = text(el, "label");
        const Value* action = el.props.find("action");
        const Value plan = action ? *action : Value();
        out.clicks[el.statementId] = [&rt, label, plan, formName] { rt.triggerAction(label, formName, plan); };
        return;
    }
    for (const auto& entry : el.props) collect(rt, entry.second, formName, out);
}

bool sameJson(const Value& a, const Value& b) { return compare::sameJson(a, b); }

}  // namespace

std::vector<std::string> run(const std::string& program, const std::string& interactionsPath,
                             const std::shared_ptr<Library>& library) {
    const std::optional<Value> file = tools::readJson(interactionsPath);
    const Value* steps = file ? file->find("interactions") : nullptr;
    const Value* expected = file ? file->find("expected") : nullptr;
    if (!steps || !steps->isArray() || !expected) return {"bad interactions.json"};

    std::vector<Value> events;
    std::vector<Value> toolCalls;
    std::vector<std::function<void()>> pendingTools;
    ToolMap tools;
    const auto setTool = [&](const std::string& name, const Value& toolResult) {
        tools.set(name, [&, name, toolResult](const Value& args, ToolCompletion done) {
            Object call;
            call.set("tool", name);
            call.set("args", json::roundTrip(args));
            toolCalls.emplace_back(std::move(call));
            // An async tool: it answers after the current task.
            pendingTools.push_back([done, toolResult] { done(ToolResult::ok(json::roundTrip(toolResult))); });
        });
    };

    const Array& list = steps->asArray();
    std::size_t i = 0;
    for (; i < list.size() && list[i].find("tool"); ++i) {
        const Value* r = list[i].find("result");
        setTool(list[i].find("tool")->asString(), r ? *r : Value());
    }

    RuntimeOptions options;
    options.tools = &tools;
    options.callbacks.onAction = [&](const ActionEvent& e) { events.push_back(json::roundTrip(e.toJson())); };
    Runtime rt(library, options);
    bool dirty = false;
    rt.subscribe([&] { dirty = true; });
    bool mounted = false;
    const auto update = [&] {
        rt.render(program, false);
        if (!mounted) {
            mounted = true;
            rt.mount();
        } else {
            rt.commit();
        }
        rt.render(program, false);
    };
    const auto settle = [&] {
        for (int round = 0; round < 50 && (dirty || !pendingTools.empty()); ++round) {
            std::vector<std::function<void()>> now;
            now.swap(pendingTools);
            for (auto& task : now) task();
            if (dirty) {
                dirty = false;
                update();
            }
        }
    };

    std::vector<std::string> diffs;
    update();
    settle();
    for (; i < list.size(); ++i) {
        const Value& step = list[i];
        if (const Value* tool = step.find("tool")) {
            const Value* r = step.find("result");
            setTool(tool->asString(), r ? *r : Value());
            continue;
        }
        Handlers handlers;
        collect(rt, rt.tree().root, std::nullopt, handlers);
        if (const Value* typed = step.find("type")) {
            const std::string id = typed->asArray()[0].asString();
            const auto h = handlers.inputs.find(id);
            if (h == handlers.inputs.end()) {
                diffs.push_back("step " + std::to_string(i) + ": nothing rendered for " + id);
                break;
            }
            h->second(typed->asArray()[1].asString());
        } else {
            const std::string id = step.find("click")->asString();
            const auto h = handlers.clicks.find(id);
            if (h == handlers.clicks.end()) {
                diffs.push_back("step " + std::to_string(i) + ": nothing rendered for " + id);
                break;
            }
            h->second();
        }
        settle();
    }

    // Each expected event is compared on the keys it lists; null means absent or null.
    const Value* want = expected->find("events");
    const Array wantEvents = want && want->isArray() ? want->asArray() : Array();
    bool eventsOk = wantEvents.size() == events.size();
    for (std::size_t k = 0; eventsOk && k < wantEvents.size(); ++k) {
        for (const auto& [key, v] : wantEvents[k].asObject()) {
            const Value* got = events[k].find(key);
            if (!sameJson(v, got ? *got : Value())) eventsOk = false;
        }
    }
    if (!eventsOk) {
        diffs.push_back("events: expected " + json::write(Value(wantEvents)) + ", got " + json::write(Value(Array(events))));
    }
    if (const Value* state = expected->find("state"); state && state->isObject()) {
        for (const auto& [key, v] : state->asObject()) {
            const Value* got = rt.store().get(key);
            if (!sameJson(v, got ? *got : Value())) {
                diffs.push_back("state " + key + ": expected " + json::write(v) + ", got " + json::write(got ? *got : Value()));
            }
        }
    }
    // Consecutive identical calls count once.
    Array calls;
    for (const Value& c : toolCalls) {
        if (calls.empty() || !sameJson(calls.back(), c)) calls.push_back(c);
    }
    if (const Value* wantCalls = expected->find("toolCalls"); wantCalls && !sameJson(*wantCalls, Value(calls))) {
        diffs.push_back("toolCalls: expected " + json::write(*wantCalls) + ", got " + json::write(Value(calls)));
    }
    rt.unmount();
    return diffs;
}

}  // namespace interactions
