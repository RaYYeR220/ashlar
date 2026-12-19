// Streams realistic chat-library programs one code point per chunk and measures each chunk:
//   parse  - StreamingParser::push alone;
//   render - Runtime::render (parse + evaluate + node index with change flags), what a
//            renderer pays per chunk.
// Writes results/bench.json.

#include <ashlar/ashlar.h>

#include "fixture_support.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace ashlar;

namespace {

using Clock = std::chrono::steady_clock;

struct Stats {
    std::size_t chunks = 0;
    double medianUs = 0;
    double p99Us = 0;
    double maxUs = 0;
    double totalMs = 0;
};

Stats stats(std::vector<double> us) {
    Stats s;
    if (us.empty()) return s;
    s.chunks = us.size();
    double total = 0;
    for (double u : us) total += u;
    std::sort(us.begin(), us.end());
    s.medianUs = us[us.size() / 2];
    s.p99Us = us[(std::min)(us.size() - 1, static_cast<std::size_t>(static_cast<double>(us.size()) * 0.99))];
    s.maxUs = us.back();
    s.totalMs = total / 1000.0;
    return s;
}

Value statsJson(const Stats& s) {
    Object o;
    o.set("chunks", static_cast<double>(s.chunks));
    o.set("medianUs", s.medianUs);
    o.set("p99Us", s.p99Us);
    o.set("maxUs", s.maxUs);
    o.set("totalMs", s.totalMs);
    return Value(std::move(o));
}

// One code point per chunk, as the reference corpus chunks.
std::vector<std::string> codePoints(const std::string& text) {
    std::vector<std::string> out;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t start = pos;
        js::decodeUtf8(text, pos);
        out.push_back(text.substr(start, pos - start));
    }
    return out;
}

double elapsedUs(Clock::time_point start) {
    return std::chrono::duration<double, std::micro>(Clock::now() - start).count();
}

}  // namespace

int main(int argc, char** argv) {
    const std::string root = tools::repoRoot();
    const std::string dir = tools::flag(argc, argv, "--programs", tools::join(root, "core/tests/data/bench"));
    const std::string outPath = tools::flag(argc, argv, "--out", tools::join(root, "results/bench.json"));
    const int repeat = std::max(1, std::atoi(tools::flag(argc, argv, "--repeat", "5").c_str()));

    std::string error;
    const std::shared_ptr<Library> lib = tools::loadLibrary(tools::join(root, "spec/libraries/openui-chat.spec.json"), &error);
    if (!lib) {
        std::fprintf(stderr, "cannot load the chat library: %s\n", error.c_str());
        return 2;
    }

    Array programs;
    std::printf("%-16s %7s | %-34s | %-34s\n", "program", "chunks", "parse us/chunk (median p99 max)",
                "render us/chunk (median p99 max)");
    for (const std::string& file : tools::listFiles(dir)) {
        if (file.size() < 4 || file.substr(file.size() - 4) != ".oui") continue;
        std::string text;
        if (!tools::readFile(tools::join(dir, file), text)) continue;
        // Checkouts may turn LF into CRLF; the programs are LF.
        std::string lf;
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (!(text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n')) lf.push_back(text[i]);
        }
        const std::vector<std::string> chunks = codePoints(lf);

        // Per chunk, the fastest of the runs: the machine's noise (other processes) only ever
        // adds time, so the minimum is the stable measure of the code itself.
        std::vector<double> parseUs(chunks.size(), 1e300);
        std::vector<double> renderUs(chunks.size(), 1e300);
        bool rendered = false;
        std::size_t errors = 0;
        for (int r = 0; r < repeat; ++r) {
            StreamingParser parser(lib);
            for (std::size_t i = 0; i < chunks.size(); ++i) {
                const auto start = Clock::now();
                parser.push(chunks[i]);
                parseUs[i] = (std::min)(parseUs[i], elapsedUs(start));
            }
            errors = parser.end()->meta.errors.size();

            Runtime rt(lib);
            std::string sofar;
            for (std::size_t i = 0; i < chunks.size(); ++i) {
                sofar += chunks[i];
                const auto start = Clock::now();
                rt.render(sofar, true);
                renderUs[i] = (std::min)(renderUs[i], elapsedUs(start));
            }
            rendered = rt.render(sofar, false).root.isElement();
        }
        const Stats p = stats(parseUs);
        const Stats rs = stats(renderUs);
        std::printf("%-16s %7zu | %9.1f %9.1f %12.1f | %9.1f %9.1f %12.1f\n", file.c_str(), chunks.size(), p.medianUs,
                    p.p99Us, p.maxUs, rs.medianUs, rs.p99Us, rs.maxUs);
        Object o;
        o.set("program", file);
        o.set("bytes", static_cast<double>(lf.size()));
        o.set("chunks", static_cast<double>(chunks.size()));
        o.set("parse", statsJson(p));
        o.set("render", statsJson(rs));
        o.set("parseMsPerStream", p.totalMs);
        o.set("renderMsPerStream", rs.totalMs);
        o.set("rendersAtEnd", rendered);
        o.set("parserErrorsAtEnd", static_cast<double>(errors));
        programs.emplace_back(std::move(o));
    }

    Object report;
    report.set("library", "spec/libraries/openui-chat.spec.json");
    report.set("chunking", "one code point per chunk");
#ifdef NDEBUG
    report.set("build", "Release");
#else
    report.set("build", "Debug");
#endif
    report.set("repeat", repeat);
    report.set("statistic", "each chunk's fastest time over `repeat` streams, then median / p99 / max over chunks");
    report.set("programs", Value(std::move(programs)));
    json::WriteOptions pretty;
    pretty.indent = 2;
    tools::writeFile(outPath, json::write(Value(std::move(report)), pretty) + "\n");
    return 0;
}
