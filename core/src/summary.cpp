#include <ashlar/summary.h>

#include <ashlar/js.h>
#include <ashlar/json.h>

#include <algorithm>
#include <set>

namespace ashlar {
namespace {

Value summarizeDataStep(const Value& s, const std::function<Value(const Ast&)>& ev, const Library& library);

Value summarizeStep(const ActionStep& step, const std::function<Value(const Ast&)>& ev, const Library& library) {
    Object o;
    Array args;
    switch (step.kind) {
        case StepKind::ToAssistant:
            o.set("action", "ToAssistant");
            args.emplace_back(step.text);
            if (!step.context.isNullish()) args.push_back(step.context);
            break;
        case StepKind::OpenUrl:
            o.set("action", "OpenUrl");
            args.emplace_back(step.text);
            break;
        case StepKind::Set:
            o.set("action", "Set");
            args.emplace_back(step.name);
            args.push_back(step.valueAst && ev ? ev(*step.valueAst) : Value());
            break;
        case StepKind::Reset:
            o.set("action", "Reset");
            for (const auto& t : step.targets) args.emplace_back(t);
            break;
        case StepKind::Run:
            o.set("action", "Run");
            args.emplace_back(step.name);
            break;
        case StepKind::Data: return summarizeDataStep(step.data, ev, library);
        case StepKind::Custom: {
            o.set("action", step.name);
            // Arguments in the key order of the action's params.
            std::vector<std::string> keys;
            const Value* schema = library.actionSchema(step.name);
            const Value* props = schema && schema->find("params") ? schema->find("params")->find("properties") : nullptr;
            if (props && props->isObject()) {
                for (const auto& entry : props->asObject()) keys.push_back(entry.first);
            } else {
                for (const auto& entry : step.params) keys.push_back(entry.first);
            }
            for (const auto& k : keys) {
                const Value* v = step.params.find(k);
                args.push_back(v ? summarize(*v, ev, library) : Value());
            }
            break;
        }
    }
    o.set("args", Value(std::move(args)));
    return Value(std::move(o));
}

// A step written as data, summarized by its `type` as lang-core's runner does: raw fields for
// the built-in shapes, the params in the action's key order otherwise.
Value summarizeDataStep(const Value& s, const std::function<Value(const Ast&)>& ev, const Library& library) {
    const auto field = [&](const char* key) {
        const Value* f = s.find(key);
        return f ? *f : Value::undefined();
    };
    const Value type = field("type");
    const std::string t = type.isString() ? type.asString() : std::string();
    Object o;
    Array args;
    if (t == "continue_conversation") {
        o.set("action", "ToAssistant");
        args.push_back(field("message"));
        if (!field("context").isNullish()) args.push_back(field("context"));
    } else if (t == "open_url") {
        o.set("action", "OpenUrl");
        args.push_back(field("url"));
    } else if (t == "set") {
        o.set("action", "Set");
        args.push_back(field("target"));
        args.emplace_back();
    } else if (t == "reset") {
        o.set("action", "Reset");
        o.set("args", field("targets"));
        return Value(std::move(o));
    } else if (t == "run") {
        o.set("action", "Run");
        args.push_back(field("statementId"));
    } else {
        const Value name = field("name");
        o.set("action", name);
        const Value params = field("params");
        std::vector<std::string> keys;
        const Value* schema = name.isString() ? library.actionSchema(name.asString()) : nullptr;
        const Value* props = schema && schema->find("params") ? schema->find("params")->find("properties") : nullptr;
        if (props && props->isObject()) {
            for (const auto& entry : props->asObject()) keys.push_back(entry.first);
        } else if (params.isObject()) {
            for (const auto& entry : params.asObject()) keys.push_back(entry.first);
        }
        for (const auto& k : keys) {
            const Value* v = params.isObject() ? params.find(k) : nullptr;
            args.push_back(v ? summarize(*v, ev, library) : Value());
        }
    }
    o.set("args", Value(std::move(args)));
    return Value(std::move(o));
}

}  // namespace

Value summarize(const Value& v, const std::function<Value(const Ast&)>& ev, const Library& library) {
    switch (v.kind()) {
        case Kind::Undefined: return Value();
        case Kind::Null:
        case Kind::Bool:
        case Kind::Number:
        case Kind::String: return v;
        case Kind::Array: {
            Array out;
            out.reserve(v.asArray().size());
            for (const Value& item : v.asArray()) out.push_back(summarize(item, ev, library));
            return Value(std::move(out));
        }
        case Kind::Element: {
            const Element& el = v.asElement();
            Object props;
            for (const auto& [key, pv] : el.props) {
                Value s = summarize(pv, ev, library);
                if (!s.isNull()) props.set(key, std::move(s));
            }
            Object o;
            o.set("type", el.typeName);
            o.set("props", Value(std::move(props)));
            return Value(std::move(o));
        }
        case Kind::Action: {
            Array actions;
            for (const ActionStep& step : v.asAction().steps) actions.push_back(summarizeStep(step, ev, library));
            Object o;
            o.set("actions", Value(std::move(actions)));
            return Value(std::move(o));
        }
        case Kind::Binding: {
            Object o;
            o.set("$binding", v.asBinding().target);
            return Value(std::move(o));
        }
        case Kind::Expr: return summarize(ast::toJsonShape(*v.asExpr()), ev, library);
        case Kind::Object: {
            const Object& obj = v.asObject();
            if (const Value* steps = obj.find("steps"); steps && steps->isArray()) {
                Array actions;
                for (const Value& s : steps->asArray()) actions.push_back(summarizeDataStep(s, ev, library));
                Object o;
                o.set("actions", Value(std::move(actions)));
                return Value(std::move(o));
            }
            Object out;
            for (const auto& [key, item] : obj) out.set(key, summarize(item, ev, library));
            return Value(std::move(out));
        }
    }
    return v;
}

CanonicalResult canonicalResult(const ParseResult& result, const Library& library) {
    CanonicalResult out;
    const Object& state = result.stateDeclarations;
    EvalEnv env;
    env.library = &library;
    env.getState = [&state](std::string_view name) {
        const Value* v = state.find(name);
        return v && !v->isUndefined() ? *v : Value();
    };
    // At stream end no fetch has returned: a query reads its defaults, a mutation is idle.
    env.resolveRef = [&](std::string_view name) -> Value {
        for (const QueryStatement& q : result.queryStatements) {
            if (q.statementId == name) return q.defaults ? evaluate(*q.defaults, env) : Value();
        }
        for (const MutationStatement& m : result.mutationStatements) {
            if (m.statementId == name) {
                Object idle;
                idle.set("status", "idle");
                idle.set("data", Value());
                idle.set("error", Value());
                return Value(std::move(idle));
            }
        }
        return Value();
    };

    ErrorList runtimeErrors;
    out.tree = evaluateRoot(result, env, &runtimeErrors);
    out.errorObjects = result.meta.errors;
    for (Error& e : runtimeErrors) out.errorObjects.push_back(std::move(e));

    // Error objects: the structural fields of section 8.3, absent ones null, sorted.
    std::vector<Value> objects;
    for (const Error& e : out.errorObjects) {
        const auto opt = [](const std::optional<std::string>& f) { return f ? Value(*f) : Value(); };
        Object o;
        o.set("source", e.source);
        o.set("code", e.code);
        o.set("statementId", opt(e.statementId));
        o.set("component", opt(e.component));
        o.set("path", e.path && !e.path->empty() ? Value(*e.path) : Value());
        o.set("severity", e.warning ? Value("warning") : Value());
        objects.emplace_back(std::move(o));
    }
    const auto field = [](const Value& v, const char* key) {
        const Value* f = v.find(key);
        return f ? *f : Value();
    };
    std::stable_sort(objects.begin(), objects.end(), [&](const Value& a, const Value& b) {
        for (const char* key : {"statementId", "code", "source", "component", "path", "severity"}) {
            const Value x = field(a, key);
            const Value y = field(b, key);
            if (x == y) continue;
            if (x.isNull()) return true;
            if (y.isNull()) return false;
            return x.asString() < y.asString();
        }
        return false;
    });
    Array errors;
    for (const Value& o : objects) {
        Object e;
        e.set("code", field(o, "code"));
        e.set("statementId", field(o, "statementId"));
        errors.emplace_back(std::move(e));
    }
    const auto sortedSet = [](const std::vector<std::string>& xs) {
        std::set<std::string> unique(xs.begin(), xs.end());
        Array a;
        for (const auto& x : unique) a.emplace_back(x);
        return Value(std::move(a));
    };

    Object summary;
    summary.set("root", json::roundTrip(summarize(out.tree, [&](const Ast& n) { return evaluate(n, env); }, library)));
    summary.set("errors", Value(std::move(errors)));
    summary.set("errorObjects", Value(Array(objects.begin(), objects.end())));
    summary.set("unresolved", sortedSet(result.meta.unresolved));
    summary.set("orphans", sortedSet(result.meta.orphaned));
    summary.set("incomplete", result.meta.incomplete);
    summary.set("state", json::roundTrip(Value(result.stateDeclarations)));
    out.summary = Value(std::move(summary));
    return out;
}

std::string canonicalText(const Value& summary) {
    json::WriteOptions o;
    o.sortKeys = true;
    o.escapeLineSeparators = true;
    return json::write(summary, o);
}

namespace compare {

namespace {

bool deepEqual(const Value& a, const Value& b) {
    if (a.kind() != b.kind()) return false;
    switch (a.kind()) {
        case Kind::Array: {
            const Array& x = a.asArray();
            const Array& y = b.asArray();
            if (x.size() != y.size()) return false;
            for (std::size_t i = 0; i < x.size(); ++i) {
                if (!deepEqual(x[i], y[i])) return false;
            }
            return true;
        }
        case Kind::Object: {
            const Object& x = a.asObject();
            const Object& y = b.asObject();
            if (x.size() != y.size()) return false;
            for (const auto& [key, value] : x) {
                const Value* other = y.find(key);
                if (!other || !deepEqual(value, *other)) return false;
            }
            return true;
        }
        default: return a == b;
    }
}

Value orNull(const Value* v) { return v ? *v : Value(); }

}  // namespace

bool sameJson(const Value& a, const Value& b) { return deepEqual(json::roundTrip(a), json::roundTrip(b)); }

bool claims(const Value& expected, const Value& actual) {
    if (!expected.isArray() || !actual.isArray()) return false;
    std::vector<Value> want = expected.asArray();
    std::stable_sort(want.begin(), want.end(), [](const Value& x, const Value& y) {
        const std::size_t nx = x.isObject() ? x.asObject().size() : 0;
        const std::size_t ny = y.isObject() ? y.asObject().size() : 0;
        return nx > ny;
    });
    std::vector<Value> pool = actual.asArray();
    for (const Value& w : want) {
        auto it = std::find_if(pool.begin(), pool.end(), [&](const Value& a) {
            if (!w.isObject()) return sameJson(w, a);
            for (const auto& [key, v] : w.asObject()) {
                if (!sameJson(v, orNull(a.find(key)))) return false;
            }
            return true;
        });
        if (it == pool.end()) return false;
        pool.erase(it);
    }
    return true;
}

bool sameErrors(const Value& expected, const Value& actual) {
    return expected.isArray() && actual.isArray() && expected.asArray().size() == actual.asArray().size() &&
           claims(expected, actual);
}

bool sameSet(const Value& expected, const Value& actual) {
    if (!expected.isArray() || !actual.isArray()) return sameJson(expected, actual);
    std::set<std::string> a;
    std::set<std::string> b;
    for (const Value& v : expected.asArray()) a.insert(json::write(v));
    for (const Value& v : actual.asArray()) b.insert(json::write(v));
    return a == b;
}

std::vector<std::string> summaryDiff(const Value& expected, const Value& actual) {
    std::vector<std::string> diffs;
    const auto get = [](const Value& v, const char* key) { return orNull(v.find(key)); };
    if (!sameJson(get(expected, "root"), get(actual, "root"))) diffs.emplace_back("root");
    if (!sameErrors(get(expected, "errors"), get(actual, "errors"))) diffs.emplace_back("errors");
    if (!sameSet(get(expected, "unresolved"), get(actual, "unresolved"))) diffs.emplace_back("unresolved");
    if (!sameSet(get(expected, "orphans"), get(actual, "orphans"))) diffs.emplace_back("orphans");
    if (!sameJson(get(expected, "incomplete"), get(actual, "incomplete"))) diffs.emplace_back("incomplete");
    if (expected.find("state") && !sameJson(get(expected, "state"), get(actual, "state"))) diffs.emplace_back("state");
    return diffs;
}

}  // namespace compare
}  // namespace ashlar
