// Differential runner: replays the TypeScript reference corpus (tools/reference/out/*.jsonl,
// one record per line: {id, library, chunks, states, final, batch?}) through the streaming and
// batch parsers and compares every summary with the reference's, byte for byte after
// canonicalization (keys in code point order, errors sorted, sets sorted).
//
//   ashlar-diff [--corpus <file.jsonl|dir>[,<file.jsonl|dir>...]] [--large] [--out <report.json>]
//               [--limit N] [--show N] [--expect N]
//
// Exits 0 when the mismatched-state count is 0 (or exactly N with --expect, which the smoke
// test uses to prove that a wrong record is caught).

#include <ashlar/ashlar.h>

#include "fixture_support.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

using namespace ashlar;

namespace {

// A corpus path as the report shows it: forward slashes, relative to the repository root when it
// lies under it, otherwise as given.
std::string displayPath(std::string root, std::string file) {
    for (char& c : root) c = c == '\\' ? '/' : c;
    for (char& c : file) c = c == '\\' ? '/' : c;
    while (!root.empty() && root.back() == '/') root.pop_back();
    if (file.size() > root.size() + 1 && file.compare(0, root.size(), root) == 0 && file[root.size()] == '/')
        return file.substr(root.size() + 1);
    while (file.rfind("./", 0) == 0) file.erase(0, 2);
    return file;
}

// Reads a file line by line; lines may be megabytes long.
class LineReader {
public:
    explicit LineReader(const std::string& path) : f_(std::fopen(path.c_str(), "rb")), buf_(1 << 16) {}
    ~LineReader() {
        if (f_) std::fclose(f_);
    }
    LineReader(const LineReader&) = delete;
    LineReader& operator=(const LineReader&) = delete;
    bool ok() const { return f_ != nullptr; }

    bool next(std::string& line) {
        line.clear();
        for (;;) {
            if (pos_ == len_) {
                len_ = f_ ? std::fread(buf_.data(), 1, buf_.size(), f_) : 0;
                pos_ = 0;
                if (len_ == 0) return !line.empty();
            }
            const char* start = buf_.data() + pos_;
            const void* nl = std::memchr(start, '\n', len_ - pos_);
            if (nl) {
                const std::size_t n = static_cast<std::size_t>(static_cast<const char*>(nl) - start);
                line.append(start, n);
                pos_ += n + 1;
                return true;
            }
            line.append(start, len_ - pos_);
            pos_ = len_;
        }
    }

private:
    std::FILE* f_;
    std::vector<char> buf_;
    std::size_t pos_ = 0;
    std::size_t len_ = 0;
};

struct Mismatch {
    std::string id;
    std::string where;
    std::string expected;
    std::string actual;
    bool collation = false;
};

std::string clip(const std::string& s, std::size_t max = 4000) { return s.size() <= max ? s : s.substr(0, max) + "..."; }

bool hasNonAscii(const std::string& s) {
    for (char c : s) {
        if (static_cast<unsigned char>(c) >= 0x80) return true;
    }
    return false;
}

struct Totals {
    std::size_t records = 0;
    std::size_t states = 0;
    std::size_t mismatchedStates = 0;
    std::size_t collationStates = 0;
    std::size_t mismatchedRecords = 0;
    std::size_t collationRecords = 0;
    std::size_t badRecords = 0;
};

}  // namespace

int main(int argc, char** argv) {
    const std::string root = tools::repoRoot();
    const bool large = tools::hasFlag(argc, argv, "--large");
    std::string corpus = tools::flag(argc, argv, "--corpus", tools::join(root, "tools/reference/out/sample.jsonl"));
    if (large) corpus = tools::join(root, "tools/reference/out/large");
    // The full corpus result is the headline; the committed sample gets its own file.
    const std::string outPath = tools::flag(argc, argv, "--out",
                                            tools::join(root, large ? "results/differential.json" : "results/differential-sample.json"));
    const long limit = std::atol(tools::flag(argc, argv, "--limit", "0").c_str());
    const std::size_t show = static_cast<std::size_t>(std::atol(tools::flag(argc, argv, "--show", "20").c_str()));
    const std::size_t expected = static_cast<std::size_t>(std::atol(tools::flag(argc, argv, "--expect", "0").c_str()));

    std::vector<std::string> files;
    const auto isJsonl = [](const std::string& f) { return f.size() > 6 && f.substr(f.size() - 6) == ".jsonl"; };
    for (std::size_t start = 0; start <= corpus.size();) {
        std::size_t end = corpus.find(',', start);
        if (end == std::string::npos) end = corpus.size();
        const std::string path = corpus.substr(start, end - start);
        start = end + 1;
        if (path.empty()) continue;
        if (isJsonl(path)) {
            files.push_back(path);
        } else {
            for (const std::string& f : tools::listFiles(path)) {
                if (isJsonl(f)) files.push_back(tools::join(path, f));
            }
        }
    }
    if (files.empty()) {
        std::fprintf(stderr, "no corpus files at %s\n", corpus.c_str());
        return 2;
    }

    std::map<std::string, std::shared_ptr<Library>> libraries;
    const auto libraryFor = [&](const std::string& libId) -> std::shared_ptr<Library> {
        const auto it = libraries.find(libId);
        if (it != libraries.end()) return it->second;
        std::string error;
        std::shared_ptr<Library> lib = tools::loadLibrary(tools::join(root, libId), &error);
        if (!lib) std::fprintf(stderr, "cannot load %s: %s\n", libId.c_str(), error.c_str());
        libraries[libId] = lib;
        return lib;
    };

    Totals t;
    std::vector<Mismatch> mismatches;
    std::map<std::string, std::size_t> perFile;
    const auto started = std::chrono::steady_clock::now();

    for (const std::string& file : files) {
        LineReader reader(file);
        if (!reader.ok()) {
            std::fprintf(stderr, "cannot read %s\n", file.c_str());
            continue;
        }
        std::string line;
        while (reader.next(line)) {
            if (line.empty()) continue;
            if (limit > 0 && static_cast<long>(t.records) >= limit) break;
            const std::optional<Value> record = json::parse(line);
            const Value* id = record ? record->find("id") : nullptr;
            const Value* libId = record ? record->find("library") : nullptr;
            const Value* chunks = record ? record->find("chunks") : nullptr;
            const Value* states = record ? record->find("states") : nullptr;
            const Value* final = record ? record->find("final") : nullptr;
            if (!id || !libId || !chunks || !states || !final || !chunks->isArray() || !states->isArray()) {
                ++t.badRecords;
                continue;
            }
            const std::shared_ptr<Library> lib = libraryFor(libId->asString());
            if (!lib) {
                ++t.badRecords;
                continue;
            }
            ++t.records;
            ++perFile[file];

            std::string text;
            for (const Value& c : chunks->asArray()) text += c.asString();
            // @Sort on non-ASCII text depends on ICU collation, which is approximated here.
            const bool collationSuspect = text.find("Sort(") != std::string::npos && hasNonAscii(text);

            bool recordMismatch = false;
            const auto compareOne = [&](const Value& expected, const ParseResult& result, const std::string& where) {
                ++t.states;
                const std::string want = canonicalText(expected);
                const std::string got = canonicalText(canonicalResult(result, *lib).summary);
                if (want == got) return;
                ++t.mismatchedStates;
                if (collationSuspect) ++t.collationStates;
                if (!recordMismatch && mismatches.size() < show * 4) {
                    mismatches.push_back({id->asString(), where, clip(want), clip(got), collationSuspect});
                }
                recordMismatch = true;
            };

            StreamingParser parser(lib);
            const Array& chunkList = chunks->asArray();
            const Array& stateList = states->asArray();
            for (std::size_t i = 0; i < chunkList.size() && i < stateList.size(); ++i) {
                const ParseResultPtr r = parser.push(chunkList[i].asString());
                compareOne(stateList[i], *r, "states[" + std::to_string(i) + "]");
            }
            compareOne(*final, *parser.end(), "final");
            const Value* batch = record->find("batch");
            compareOne(batch ? *batch : *final, parse(text, *lib), "batch");
            if (recordMismatch) {
                ++t.mismatchedRecords;
                if (collationSuspect) ++t.collationRecords;
            }
            if (t.records % 500 == 0) {
                std::fprintf(stderr, "  %zu records, %zu states, %zu mismatched\n", t.records, t.states, t.mismatchedStates);
            }
        }
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();

    std::printf("records %zu  states %zu  mismatched states %zu (collation-suspect %zu)  mismatched records %zu  (%.1fs)\n",
                t.records, t.states, t.mismatchedStates, t.collationStates, t.mismatchedRecords, seconds);
    std::size_t shown = 0;
    for (const Mismatch& m : mismatches) {
        if (shown++ >= show) break;
        std::printf("\n%s %s%s\n  expected %s\n  actual   %s\n", m.id.c_str(), m.where.c_str(),
                    m.collation ? " (collation?)" : "", clip(m.expected, 1500).c_str(), clip(m.actual, 1500).c_str());
    }

    Object report;
    report.set("comparison",
               "byte-for-byte canonical text: keys in code point order, errors sorted by statementId, code, source, "
               "component, path, severity; unresolved and orphans as sorted sets (tools/reference/README.md)");
    Array corpusFiles;
    for (const auto& [file, count] : perFile) {
        Object f;
        f.set("file", displayPath(root, file));
        f.set("records", static_cast<double>(count));
        corpusFiles.emplace_back(std::move(f));
    }
    report.set("corpus", Value(std::move(corpusFiles)));
    report.set("programs", static_cast<double>(t.records));
    report.set("states", static_cast<double>(t.states));
    report.set("statesNote", "per record: every streamed state, plus final (streaming parser after end) and batch");
    report.set("mismatches", static_cast<double>(t.mismatchedStates));
    report.set("mismatchedRecords", static_cast<double>(t.mismatchedRecords));
    report.set("collationSuspectMismatches", static_cast<double>(t.collationStates));
    report.set("collationNote",
               "mismatched states in records whose program calls @Sort on non-ASCII text, where the ICU approximation "
               "may differ; they are counted in `mismatches` too");
    report.set("badRecords", static_cast<double>(t.badRecords));
    report.set("seconds", seconds);
    Array first;
    for (const Mismatch& m : mismatches) {
        if (first.size() >= show) break;
        Object o;
        o.set("id", m.id);
        o.set("where", m.where);
        o.set("collationSuspect", m.collation);
        o.set("expected", m.expected);
        o.set("actual", m.actual);
        first.emplace_back(std::move(o));
    }
    report.set("firstMismatches", Value(std::move(first)));
    json::WriteOptions pretty;
    pretty.indent = 2;
    tools::writeFile(outPath, json::write(Value(std::move(report)), pretty) + "\n");
    return t.mismatchedStates == expected && t.badRecords == 0 ? 0 : 1;
}
