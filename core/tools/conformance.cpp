// Runs the spec/fixtures conformance cases (language.md, Appendix B):
//   Level 1 - every case's program (batch, streamed chunk by chunk, merged edits, roundtrip)
//             and the validation.json sub-cases;
//   Level 2 - interactions.json, replayed against a mounted Runtime with headless test
//             renderers for the fixture library's components.
// Prints a table and writes results/conformance.json.

#include <ashlar/ashlar.h>
#include <ashlar/regex_std.h>

#include "fixture_support.h"
#include "interactions.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace ashlar;

namespace {

struct CaseResult {
    std::string id;
    bool level1 = false;
    std::vector<std::string> level1Diffs;
    bool hasLevel2 = false;
    bool level2 = false;
    std::vector<std::string> level2Diffs;
    int validationPassed = 0;
    int validationTotal = 0;
    int checks = 0;
};

Value stringArray(const std::vector<std::string>& xs) {
    Array a;
    for (const auto& x : xs) a.emplace_back(x);
    return Value(std::move(a));
}

// The statement names of a merged program: each line that starts `name =` at column 0.
std::vector<std::string> statementNames(const std::string& text) {
    std::vector<std::string> names;
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t nl = text.find('\n', start);
        if (nl == std::string::npos) nl = text.size();
        const std::string_view line(text.data() + start, nl - start);
        std::size_t i = 0;
        if (i < line.size() && line[i] == '$') ++i;
        const std::size_t nameStart = i;
        while (i < line.size() && ((line[i] >= 'a' && line[i] <= 'z') || (line[i] >= 'A' && line[i] <= 'Z') ||
                                   (line[i] >= '0' && line[i] <= '9') || line[i] == '_')) {
            ++i;
        }
        if (i > nameStart) {
            const std::size_t nameEnd = i;
            while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
            if (i < line.size() && line[i] == '=' && (i + 1 >= line.size() || line[i + 1] != '=')) {
                names.emplace_back(line.substr(0, nameEnd));
            }
        }
        start = nl + 1;
    }
    return names;
}

// Fixture files may have been checked out with CRLF; the fixtures are LF upstream.
std::string foldCrlf(std::string text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') continue;
        out.push_back(text[i]);
    }
    return out;
}

bool readText(const std::string& path, std::string& out) {
    if (!tools::readFile(path, out)) return false;
    out = foldCrlf(std::move(out));
    return true;
}

std::vector<std::string> compareResult(const std::string& id, const Value& expected, const ParseResult& result, const Library& lib,
                               const std::vector<std::string>* statements) {
    const CanonicalResult canon = canonicalResult(result, lib);
    std::vector<std::string> diffs;
    for (const std::string& key : compare::summaryDiff(expected, canon.summary)) {
        const Value* want = expected.find(key);
        diffs.push_back(key + ": expected " + json::write(want ? *want : Value()) + ", got " +
                        json::write(*canon.summary.find(key)));
    }
    if (const Value* want = expected.find("statements")) {
        const Value got = statements ? stringArray(*statements) : Value();
        if (!compare::sameJson(*want, got)) diffs.push_back("statements: expected " + json::write(*want) + ", got " + json::write(got));
    }
    if (const Value* want = expected.find("errorObjects")) {
        Array got;
        for (const Error& e : canon.errorObjects) got.push_back(e.toJson());
        if (!compare::claims(*want, Value(got))) {
            diffs.push_back("errorObjects: expected " + json::write(*want) + ", got " + json::write(Value(got)));
        }
    }
    if (id.find("-roundtrip-") != std::string::npos && canon.tree.isElement()) {
        const std::string text = serialize(canon.tree, lib);
        const CanonicalResult again = canonicalResult(parse(text, lib), lib);
        const Value* want = expected.find("root");
        if (!want || !compare::sameJson(*want, *again.summary.find("root"))) {
            diffs.push_back("roundtrip: " + json::quote(text) + " parses to " + json::write(*again.summary.find("root")));
        }
    }
    return diffs;
}

void runProgram(const std::string& id, const std::string& dir, const std::shared_ptr<Library>& lib, CaseResult& out) {
    std::vector<std::string>& diffs = out.level1Diffs;
    const std::optional<Value> expected = tools::readJson(tools::join(dir, "expected.json"));
    if (!expected) {
        diffs.emplace_back("cannot read expected.json");
        return;
    }
    const auto prefixed = [&](const char* how, std::vector<std::string> found) {
        ++out.checks;
        for (auto& d : found) diffs.push_back(std::string(how) + " " + d);
    };

    if (tools::exists(tools::join(dir, "chunks.json"))) {
        const std::optional<Value> chunks = tools::readJson(tools::join(dir, "chunks.json"));
        if (!chunks || !chunks->isArray()) {
            diffs.emplace_back("bad chunks.json");
            return;
        }
        StreamingParser parser(lib);
        std::string joined;
        for (const Value& c : chunks->asArray()) {
            parser.push(c.asString());
            joined += c.asString();
        }
        prefixed("streamed", compareResult(id, *expected, *parser.end(), *lib, nullptr));
        prefixed("batch", compareResult(id, *expected, parse(joined, *lib), *lib, nullptr));
        return;
    }

    std::string input;
    if (!readText(tools::join(dir, "input.oui"), input)) {
        diffs.emplace_back("cannot read input.oui");
        return;
    }
    std::string patch;
    if (readText(tools::join(dir, "patch.oui"), patch)) {
        const std::string merged = mergeStatements(input, patch);
        const std::vector<std::string> names = statementNames(merged);
        prefixed("merged", compareResult(id, *expected, parse(merged, *lib), *lib, &names));
        return;
    }
    prefixed("batch", compareResult(id, *expected, parse(input, *lib), *lib, nullptr));
    // Streaming equals parsing: the same text one character at a time, ended.
    StreamingParser parser(lib);
    for (char c : input) parser.push(std::string_view(&c, 1));
    prefixed("char-streamed", compareResult(id, *expected, *parser.end(), *lib, nullptr));
}

void runValidation(const std::string& dir, CaseResult& out) {
    const std::optional<Value> file = tools::readJson(tools::join(dir, "validation.json"));
    const Value* cases = file ? file->find("cases") : nullptr;
    if (!cases || !cases->isArray()) {
        out.level1Diffs.emplace_back("bad validation.json");
        return;
    }
    StdRegexEngine regex;
    ValidationOptions options;
    options.regex = &regex;
    int index = 0;
    for (const Value& c : cases->asArray()) {
        const Value* rules = c.find("rules");
        const Value* value = c.find("value");
        const Value* valid = c.find("valid");
        const auto error = validate(value ? *value : Value(), parseStructuredRules(rules ? *rules : Value()), options);
        ++out.validationTotal;
        if (valid && valid->isBool() && error.has_value() != valid->asBool()) {
            ++out.validationPassed;
        } else {
            out.level1Diffs.push_back("case " + std::to_string(index) + " " + json::write(rules ? *rules : Value()) + " " +
                                      json::write(value ? *value : Value()) + ": got " + (error ? json::quote(*error) : "pass"));
        }
        ++index;
    }
}

}  // namespace

int main(int argc, char** argv) {
    const std::string root = tools::repoRoot();
    const std::string fixtures = tools::flag(argc, argv, "--fixtures", tools::join(root, "spec/fixtures/1.0"));
    const std::string outPath = tools::flag(argc, argv, "--out", tools::join(root, "results/conformance.json"));
    const std::string only = tools::flag(argc, argv, "--case", "");
    const bool verbose = tools::hasFlag(argc, argv, "-v");

    std::string error;
    const std::shared_ptr<Library> lib = tools::loadLibrary(tools::join(fixtures, "library.json"), &error);
    if (!lib) {
        std::fprintf(stderr, "cannot load library.json: %s\n", error.c_str());
        return 2;
    }

    std::vector<CaseResult> results;
    for (const std::string& area : tools::listDirs(fixtures)) {
        for (const std::string& name : tools::listDirs(tools::join(fixtures, area))) {
            CaseResult r;
            r.id = area + "/" + name;
            if (!only.empty() && r.id.find(only) == std::string::npos) continue;
            const std::string dir = tools::join(tools::join(fixtures, area), name);
            if (tools::exists(tools::join(dir, "validation.json"))) {
                runValidation(dir, r);
                r.level1 = r.level1Diffs.empty() && r.validationTotal > 0;
            } else {
                runProgram(r.id, dir, lib, r);
                r.level1 = r.level1Diffs.empty() && r.checks > 0;
            }
            if (tools::exists(tools::join(dir, "interactions.json"))) {
                r.hasLevel2 = true;
                std::string program;
                readText(tools::join(dir, "input.oui"), program);
                r.level2Diffs = interactions::run(program, tools::join(dir, "interactions.json"), lib);
                r.level2 = r.level2Diffs.empty();
            }
            results.push_back(std::move(r));
        }
    }

    int l1 = 0, l2 = 0, l2Total = 0, vPassed = 0, vTotal = 0;
    std::printf("%-46s %-8s %-8s %s\n", "case", "level 1", "level 2", "validation");
    for (const CaseResult& r : results) {
        l1 += r.level1 ? 1 : 0;
        if (r.hasLevel2) {
            ++l2Total;
            l2 += r.level2 ? 1 : 0;
        }
        vPassed += r.validationPassed;
        vTotal += r.validationTotal;
        const std::string v = r.validationTotal ? std::to_string(r.validationPassed) + "/" + std::to_string(r.validationTotal) : "";
        std::printf("%-46s %-8s %-8s %s\n", r.id.c_str(), r.level1 ? "pass" : "FAIL",
                    r.hasLevel2 ? (r.level2 ? "pass" : "FAIL") : "-", v.c_str());
        if (verbose || !r.level1) {
            for (const auto& d : r.level1Diffs) std::printf("    L1 %s\n", d.c_str());
        }
        if (verbose || (r.hasLevel2 && !r.level2)) {
            for (const auto& d : r.level2Diffs) std::printf("    L2 %s\n", d.c_str());
        }
    }
    std::printf("\nLevel 1: %d/%zu   Level 2: %d/%d   validation sub-cases: %d/%d\n", l1, results.size(), l2, l2Total, vPassed,
                vTotal);

    if (only.empty()) {
        Array cases;
        for (const CaseResult& r : results) {
            Object c;
            c.set("id", r.id);
            c.set("level1", r.level1 ? "pass" : "fail");
            if (!r.level1Diffs.empty()) c.set("level1Diffs", stringArray(r.level1Diffs));
            if (r.hasLevel2) {
                c.set("level2", r.level2 ? "pass" : "fail");
                if (!r.level2Diffs.empty()) c.set("level2Diffs", stringArray(r.level2Diffs));
            }
            if (r.validationTotal) {
                Object v;
                v.set("passed", r.validationPassed);
                v.set("total", r.validationTotal);
                c.set("validation", Value(std::move(v)));
            }
            cases.emplace_back(std::move(c));
        }
        const auto score = [](int passed, int total) {
            Object o;
            o.set("passed", passed);
            o.set("total", total);
            return Value(std::move(o));
        };
        Object report;
        report.set("fixtures", "spec/fixtures/1.0");
        report.set("level1", score(l1, static_cast<int>(results.size())));
        report.set("level2", score(l2, l2Total));
        report.set("validation", score(vPassed, vTotal));
        report.set("cases", Value(std::move(cases)));
        json::WriteOptions pretty;
        pretty.indent = 2;
        if (!tools::writeFile(outPath, json::write(Value(std::move(report)), pretty) + "\n")) {
            std::fprintf(stderr, "cannot write %s\n", outPath.c_str());
        }
    }
    const bool allPass = l1 == static_cast<int>(results.size()) && l2 == l2Total && vPassed == vTotal;
    return allPass ? 0 : 1;
}
