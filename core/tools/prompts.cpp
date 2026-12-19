// Prompt runner: replays the reference prompt corpus (tools/reference/out/prompts.jsonl, written
// by lang-core 1.3.1) and checks that Ashlar writes every system prompt, cloud config block and
// authored LibrarySpec byte for byte the same.
//
//   ashlar-prompts [--corpus <prompts.jsonl>] [--libraries <prompt-libraries.json>]
//                  [--out <report.json>] [--show N]
//
// Libraries "authored:<name>" are built from tools/reference/data/prompt-libraries.json with
// LibraryBuilder-level API (Schema, AuthoredLibrary::create/extend), the same definitions the
// oracle builds with zod.

#include <ashlar/ashlar.h>

#include "fixture_support.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace ashlar;

namespace {

const Value* get(const Value& v, const char* key) { return v.isObject() ? v.find(key) : nullptr; }

std::string str(const Value* v) { return v && v->isString() ? v->asString() : std::string(); }

// ─── Library definitions (the corpus's small schema language) ──────────────

class Scope {
public:
    Scope(const Value& types, Scope* parent) : types_(types), parent_(parent) {}

    bool type(const std::string& name, Schema& out, std::string& error) {
        if (auto it = cache_.find(name); it != cache_.end()) {
            out = it->second;
            return true;
        }
        if (const Value* def = get(types_, name.c_str())) {
            if (!build(*def, out, error)) return false;
            cache_.emplace(name, out);
            return true;
        }
        if (parent_) return parent_->type(name, out, error);
        error = "unknown type " + name;
        return false;
    }

    bool build(const Value& node, Schema& out, std::string& error) {
        const std::string t = str(get(node, "t"));
        const Value* of = get(node, "of");
        Schema inner;
        auto buildOf = [&]() { return of && build(*of, inner, error); };
        if (t == "string") {
            out = Schema::string();
        } else if (t == "number") {
            out = Schema::number();
        } else if (t == "boolean") {
            out = Schema::boolean();
        } else if (t == "any") {
            out = Schema::any();
        } else if (t == "enum") {
            std::vector<std::string> values;
            if (const Value* v = get(node, "values"); v && v->isArray()) {
                for (const Value& s : v->asArray()) values.push_back(str(&s));
            }
            out = Schema::enumOf(std::move(values));
        } else if (t == "literal") {
            out = Schema::literal(get(node, "value") ? *get(node, "value") : Value());
        } else if (t == "array") {
            if (!buildOf()) return false;
            out = Schema::array(inner);
        } else if (t == "object") {
            Shape shape;
            if (!buildShape(get(node, "shape"), shape, error)) return false;
            out = Schema::object(std::move(shape));
        } else if (t == "union") {
            std::vector<Schema> options;
            if (of && of->isArray()) {
                for (const Value& o : of->asArray()) {
                    Schema s;
                    if (!build(o, s, error)) return false;
                    options.push_back(s);
                }
            }
            out = Schema::unionOf(std::move(options));
        } else if (t == "record") {
            Schema key;
            Schema value;
            if (!build(*get(node, "key"), key, error) || !build(*get(node, "value"), value, error)) return false;
            out = Schema::record(key, value);
        } else if (t == "optional" || t == "nullable" || t == "default" || t == "reactive" || t == "named") {
            if (!buildOf()) return false;
            if (t == "optional") out = inner.optional();
            if (t == "nullable") out = inner.nullable();
            if (t == "default") out = inner.withDefault(get(node, "value") ? *get(node, "value") : Value());
            if (t == "reactive") out = inner.bindable();
            if (t == "named") out = inner.named(str(get(node, "name")));
        } else if (t == "type") {
            return type(str(get(node, "name")), out, error);
        } else if (t == "ref") {
            out = Schema::component(str(get(node, "component")));
        } else if (t == "action") {
            out = Schema::action();
        } else if (t == "actionRef") {
            out = Schema::actionRef(str(get(node, "name")));
        } else {
            error = "unknown schema node " + t;
            return false;
        }
        return true;
    }

    bool buildShape(const Value* shapeValue, Shape& shape, std::string& error) {
        if (!shapeValue || !shapeValue->isObject()) return true;
        for (const auto& [key, node] : shapeValue->asObject()) {
            Schema s;
            if (!build(node, s, error)) return false;
            shape.emplace_back(key, s);
        }
        return true;
    }

    bool component(const Value& c, ComponentDefinition& out, std::string& error) {
        out.name = str(get(c, "name"));
        out.description = str(get(c, "description"));
        return buildShape(get(c, "props"), out.props, error);
    }

    bool function(const Value& f, FunctionDefinition& out, std::string& error) {
        out.name = str(get(f, "name"));
        out.description = str(get(f, "description"));
        if (!buildShape(get(f, "params"), out.params, error)) return false;
        if (const Value* r = get(f, "returns")) {
            Schema s;
            if (!build(*r, s, error)) return false;
            out.returns = s;
        }
        return true;
    }

    bool action(const Value& a, ActionDefinition& out, std::string& error) {
        out.name = str(get(a, "name"));
        out.description = str(get(a, "description"));
        return buildShape(get(a, "params"), out.params, error);
    }

private:
    Value types_;
    Scope* parent_;
    std::map<std::string, Schema> cache_;
};

std::vector<std::string> strings(const Value* v) {
    std::vector<std::string> out;
    if (v && v->isArray()) {
        for (const Value& s : v->asArray()) out.push_back(str(&s));
    }
    return out;
}

struct Authored {
    std::shared_ptr<const AuthoredLibrary> library;
    std::unique_ptr<Scope> scope;
    Value spec;
};

// Builds one definition. Returns false when the definition itself is malformed (`error`); a
// library that createLibrary/extend rejects comes back with `libraryError` set.
bool buildOne(const Value& def, std::map<std::string, Authored>& out, Authored& a, std::string& error, std::string& libraryError) {
    if (const Value* baseName = get(def, "base")) {
        const auto base = out.find(str(baseName));
        if (base == out.end()) {
            error = "unknown base " + str(baseName);
            return false;
        }
        const Value& ext = *get(def, "extend");
        a.scope = std::make_unique<Scope>(get(ext, "types") ? *get(ext, "types") : Value(Object()), base->second.scope.get());
        LibraryExtension extension;
        const Value* comps = get(ext, "components");
        if (const Value* add = comps ? get(*comps, "add") : nullptr; add && add->isArray()) {
            for (const Value& entry : add->asArray()) {
                LibraryExtension::Addition addition;
                const Value* c = get(entry, "component");
                if (!a.scope->component(c ? *c : entry, addition.component, error)) return false;
                if (c && get(entry, "slots")) addition.slots = strings(get(entry, "slots"));
                extension.add.push_back(std::move(addition));
            }
        }
        if (const Value* ov = comps ? get(*comps, "override") : nullptr; ov && ov->isArray()) {
            for (const Value& entry : ov->asArray()) {
                ComponentDefinition c;
                if (!a.scope->component(entry, c, error)) return false;
                extension.overrides.push_back(std::move(c));
            }
        }
        if (comps) extension.remove = strings(get(*comps, "remove"));
        if (const Value* fns = get(ext, "functions")) {
            for (const Value& f : get(*fns, "add") ? get(*fns, "add")->asArray() : Array()) {
                FunctionDefinition fd;
                if (!a.scope->function(f, fd, error)) return false;
                extension.functions.push_back(std::move(fd));
            }
        }
        if (const Value* acts = get(ext, "actions")) {
            for (const Value& x : get(*acts, "add") ? get(*acts, "add")->asArray() : Array()) {
                ActionDefinition ad;
                if (!a.scope->action(x, ad, error)) return false;
                extension.actions.push_back(std::move(ad));
            }
        }
        auto result = base->second.library->extend(extension);
        libraryError = result.error;
        a.library = result.library;
    } else {
        a.scope = std::make_unique<Scope>(get(def, "types") ? *get(def, "types") : Value(Object()), nullptr);
        LibraryDefinition ld;
        for (const Value& c : get(def, "components") ? get(def, "components")->asArray() : Array()) {
            ComponentDefinition cd;
            if (!a.scope->component(c, cd, error)) return false;
            ld.components.push_back(std::move(cd));
        }
        if (const Value* groups = get(def, "componentGroups"); groups && groups->isArray()) {
            ld.componentGroups.emplace();
            for (const Value& g : groups->asArray()) {
                ComponentGroup group{str(get(g, "name")), strings(get(g, "components")), std::nullopt};
                if (get(g, "notes")) group.notes = strings(get(g, "notes"));
                ld.componentGroups->push_back(std::move(group));
            }
        }
        for (const Value& f : get(def, "functions") ? get(def, "functions")->asArray() : Array()) {
            FunctionDefinition fd;
            if (!a.scope->function(f, fd, error)) return false;
            ld.functions.push_back(std::move(fd));
        }
        for (const Value& x : get(def, "actions") ? get(def, "actions")->asArray() : Array()) {
            ActionDefinition ad;
            if (!a.scope->action(x, ad, error)) return false;
            ld.actions.push_back(std::move(ad));
        }
        if (const Value* r = get(def, "root")) ld.root = str(r);
        if (const Value* i = get(def, "id")) ld.id = str(i);
        auto result = AuthoredLibrary::create(ld);
        libraryError = result.error;
        a.library = result.library;
    }
    if (a.library) a.spec = a.library->toSpec();
    return true;
}

bool buildAuthored(const Value& defs, std::map<std::string, Authored>& out, std::string& error) {
    const Value* libraries = get(defs, "libraries");
    if (!libraries || !libraries->isArray()) {
        error = "no libraries";
        return false;
    }
    for (const Value& def : libraries->asArray()) {
        const std::string name = str(get(def, "name"));
        Authored a;
        std::string libraryError;
        if (!buildOne(def, out, a, error, libraryError)) return false;
        if (!libraryError.empty()) {
            error = name + ": " + libraryError;
            return false;
        }
        out.emplace(name, std::move(a));
    }
    return true;
}


// ─── Replay ────────────────────────────────────────────────────────────────

struct Mismatch {
    std::string id;
    std::string where;
    std::string expected;
    std::string actual;
};

// The text around the first difference, so a report shows where two prompts part.
void clipAround(const std::string& expected, const std::string& actual, std::string& e, std::string& a) {
    std::size_t at = 0;
    while (at < expected.size() && at < actual.size() && expected[at] == actual[at]) ++at;
    const std::size_t from = at > 200 ? at - 200 : 0;
    e = "@" + std::to_string(at) + ": " + expected.substr(from, 600);
    a = "@" + std::to_string(at) + ": " + actual.substr(from, 600);
}

}  // namespace

int main(int argc, char** argv) {
    const std::string root = tools::repoRoot();
    const std::string corpusPath = tools::flag(argc, argv, "--corpus", tools::join(root, "tools/reference/out/prompts.jsonl"));
    const std::string librariesPath = tools::flag(argc, argv, "--libraries", tools::join(root, "tools/reference/data/prompt-libraries.json"));
    const std::string outPath = tools::flag(argc, argv, "--out", tools::join(root, "results/prompts.json"));
    const int show = std::atoi(tools::flag(argc, argv, "--show", "5").c_str());

    std::string corpus;
    if (!tools::readFile(corpusPath, corpus)) {
        std::fprintf(stderr, "cannot read %s\n", corpusPath.c_str());
        return 2;
    }
    const auto defs = tools::readJson(librariesPath);
    if (!defs) {
        std::fprintf(stderr, "cannot read %s\n", librariesPath.c_str());
        return 2;
    }
    std::map<std::string, Authored> authored;
    std::string buildError;
    if (!buildAuthored(*defs, authored, buildError)) {
        std::fprintf(stderr, "authoring failed: %s\n", buildError.c_str());
        return 2;
    }

    std::map<std::string, Value> specFiles;
    auto librarySpec = [&](const std::string& library, Value& out) -> bool {
        if (library.rfind("authored:", 0) == 0) {
            auto it = authored.find(library.substr(9));
            if (it == authored.end()) return false;
            out = it->second.spec;
            return true;
        }
        auto it = specFiles.find(library);
        if (it == specFiles.end()) {
            auto spec = tools::readJson(tools::join(root, library));
            if (!spec) return false;
            it = specFiles.emplace(library, *spec).first;
        }
        out = it->second;
        return true;
    };

    std::size_t cases = 0;
    std::size_t prompts = 0;
    std::size_t cloud = 0;
    std::size_t specs = 0;
    std::size_t failures = 0;
    std::vector<Mismatch> mismatches;
    auto check = [&](const std::string& id, const std::string& where, const std::string& expected, const std::string& actual) {
        ++cases;
        if (expected == actual) return;
        Mismatch m{id, where, {}, {}};
        clipAround(expected, actual, m.expected, m.actual);
        mismatches.push_back(std::move(m));
    };

    std::size_t pos = 0;
    while (pos < corpus.size()) {
        std::size_t end = corpus.find('\n', pos);
        if (end == std::string::npos) end = corpus.size();
        std::string line = corpus.substr(pos, end - pos);
        pos = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        json::ParseError err;
        const auto record = json::parse(line, &err);
        if (!record) {
            std::fprintf(stderr, "bad record: %s\n", err.message.c_str());
            return 2;
        }
        const std::string id = str(get(*record, "id"));

        if (const Value* failure = get(*record, "failure")) {
            ++failures;
            std::string expected = str(get(*record, "error"));
            std::string actual = "<no definition>";
            for (const Value& def : get(*defs, "failures") ? get(*defs, "failures")->asArray() : Array()) {
                if (str(get(def, "name")) != str(failure)) continue;
                Authored a;
                std::string dslError;
                std::string libraryError;
                if (!buildOne(def, authored, a, dslError, libraryError)) {
                    actual = "<definition> " + dslError;
                } else {
                    actual = libraryError.empty() ? "<no error>" : libraryError;
                }
            }
            check(id, "library error", expected, actual);
            continue;
        }

        if (const Value* spec = get(*record, "spec")) {
            ++specs;
            const auto it = authored.find(str(get(*record, "authored")));
            check(id, "spec", str(spec), it == authored.end() ? std::string("<no library>") : it->second.library->toSpecJson(2));
            continue;
        }

        const std::string library = str(get(*record, "library"));
        Value spec;
        if (const Value* inline_ = get(*record, "libraryJson")) {
            spec = *inline_;
        } else if (!library.empty() && !librarySpec(library, spec)) {
            check(id, "library", library, "<cannot load>");
            continue;
        }

        if (const Value* options = get(*record, "options")) {
            ++prompts;
            if (const Value* specTools = get(*record, "specTools")) {
                Object withTools = spec.asObject();
                withTools.set("tools", *specTools);
                spec = Value(std::move(withTools));
            }
            const std::string expected = str(get(*record, "prompt"));
            check(id, "prompt", expected, generateSystemPrompt(spec, *options));
            // the typed options give the same prompt
            check(id, "prompt (PromptOptions)", expected, generateSystemPrompt(spec, PromptOptions::fromJson(*options)));
            // and an authored library prints it without going through the spec
            if (library.rfind("authored:", 0) == 0 && !get(*record, "specTools")) {
                const auto it = authored.find(library.substr(9));
                check(id, "AuthoredLibrary::prompt", expected,
                      it == authored.end() ? std::string("<no library>") : it->second.library->prompt(PromptOptions::fromJson(*options)));
            }
            continue;
        }

        if (const Value* set = get(*record, "cloud")) {
            ++cloud;
            const Value* promptOptions = get(*set, "promptOptions");
            const PromptResult r =
                generateCloudConfig(library.empty() && !get(*record, "libraryJson") ? nullptr : &spec, promptOptions ? *promptOptions : Value(),
                                    str(get(*set, "instructions")));
            if (const Value* error = get(*record, "error")) {
                check(id, "cloud error", str(error), r.ok() ? "<no error> " + r.text : r.error);
            } else {
                check(id, "cloud", str(get(*record, "prompt")), r.ok() ? r.text : "<error> " + r.error);
            }
            continue;
        }
        check(id, "record", "a known record kind", "unknown");
    }

    const std::size_t passed = cases - mismatches.size();
    std::printf("prompts: %zu prompt records, %zu cloud records, %zu authored specs, %zu rejected definitions\n", prompts, cloud, specs,
                failures);
    std::printf("checks: %zu, byte-identical: %zu, mismatches: %zu\n", cases, passed, mismatches.size());
    for (std::size_t i = 0; i < mismatches.size() && static_cast<int>(i) < show; ++i) {
        const Mismatch& m = mismatches[i];
        std::printf("\n--- %s [%s]\nexpected %s\nactual   %s\n", m.id.c_str(), m.where.c_str(), m.expected.c_str(), m.actual.c_str());
    }

    Object report;
    report.set("corpus", Value("tools/reference/out/prompts.jsonl"));
    report.set("records", Value(static_cast<double>(prompts + cloud + specs + failures)));
    report.set("promptRecords", Value(static_cast<double>(prompts)));
    report.set("cloudRecords", Value(static_cast<double>(cloud)));
    report.set("authoredSpecs", Value(static_cast<double>(specs)));
    report.set("rejectedDefinitions", Value(static_cast<double>(failures)));
    report.set("cases", Value(static_cast<double>(cases)));
    report.set("passed", Value(static_cast<double>(passed)));
    report.set("mismatches", Value(static_cast<double>(mismatches.size())));
    Array first;
    for (std::size_t i = 0; i < mismatches.size() && i < 20; ++i) {
        Object m;
        m.set("id", Value(mismatches[i].id));
        m.set("where", Value(mismatches[i].where));
        m.set("expected", Value(mismatches[i].expected));
        m.set("actual", Value(mismatches[i].actual));
        first.emplace_back(std::move(m));
    }
    report.set("firstMismatches", Value(std::move(first)));
    json::WriteOptions wo;
    wo.indent = 2;
    tools::writeFile(outPath, json::write(Value(std::move(report)), wo) + "\n");
    return mismatches.empty() ? 0 : 1;
}
