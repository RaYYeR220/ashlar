// Unit tests for the JavaScript semantics the language requires (language.md, section 3.1),
// the lexer, collation, JSON, statement memoization while streaming, and the runtime's
// node keys and change flags. A tiny self-contained harness: EXPECT records failures.

#include <ashlar/ashlar.h>

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "../src/lexer.h"

using namespace ashlar;

namespace {

int g_checks = 0;
std::vector<std::string> g_failures;

void expectTrue(bool ok, const char* expr, const char* file, int line) {
    ++g_checks;
    if (!ok) g_failures.push_back(std::string(file) + ":" + std::to_string(line) + ": " + expr);
}

void expectEq(const std::string& got, const std::string& want, const char* expr, const char* file, int line) {
    ++g_checks;
    if (got != want) {
        g_failures.push_back(std::string(file) + ":" + std::to_string(line) + ": " + expr + " -> \"" + got + "\", want \"" + want + "\"");
    }
}

#define EXPECT(cond) expectTrue((cond), #cond, __FILE__, __LINE__)
#define EXPECT_STR(got, want) expectEq((got), (want), #got, __FILE__, __LINE__)

const double kNaN = std::numeric_limits<double>::quiet_NaN();
const double kInf = std::numeric_limits<double>::infinity();

void numberToStringTests() {
    EXPECT_STR(js::numberToString(0), "0");
    EXPECT_STR(js::numberToString(-0.0), "0");
    EXPECT_STR(js::numberToString(1), "1");
    EXPECT_STR(js::numberToString(-5), "-5");
    EXPECT_STR(js::numberToString(0.1), "0.1");
    EXPECT_STR(js::numberToString(0.1 + 0.2), "0.30000000000000004");
    EXPECT_STR(js::numberToString(123.456), "123.456");
    EXPECT_STR(js::numberToString(1e21), "1e+21");
    EXPECT_STR(js::numberToString(1e20), "100000000000000000000");
    EXPECT_STR(js::numberToString(123456789012345680000.0), "123456789012345680000");
    EXPECT_STR(js::numberToString(1e-7), "1e-7");
    EXPECT_STR(js::numberToString(0.000001), "0.000001");
    EXPECT_STR(js::numberToString(1.5e-10), "1.5e-10");
    EXPECT_STR(js::numberToString(2.5e25), "2.5e+25");
    EXPECT_STR(js::numberToString(kNaN), "NaN");
    EXPECT_STR(js::numberToString(kInf), "Infinity");
    EXPECT_STR(js::numberToString(-kInf), "-Infinity");
    EXPECT_STR(js::numberToString(5e-324), "5e-324");
    EXPECT_STR(js::numberToString(1.7976931348623157e308), "1.7976931348623157e+308");
    EXPECT_STR(js::numberToString(9007199254740993.0), "9007199254740992");
}

void stringToNumberTests() {
    EXPECT(js::stringToNumber("") == 0);
    EXPECT(js::stringToNumber("  42  ") == 42);
    EXPECT(js::stringToNumber("\t\n 7\xC2\xA0") == 7);  // NBSP is JavaScript whitespace
    EXPECT(js::stringToNumber("-3.5") == -3.5);
    EXPECT(js::stringToNumber("+2") == 2);
    EXPECT(js::stringToNumber(".5") == 0.5);
    EXPECT(js::stringToNumber("5.") == 5);
    EXPECT(js::stringToNumber("1e3") == 1000);
    EXPECT(std::isnan(js::stringToNumber("1e")));
    EXPECT(js::stringToNumber("0x1F") == 31);
    EXPECT(js::stringToNumber("0o17") == 15);
    EXPECT(js::stringToNumber("0b101") == 5);
    EXPECT(std::isnan(js::stringToNumber("-0x1F")));
    EXPECT(js::stringToNumber("Infinity") == kInf);
    EXPECT(js::stringToNumber("-Infinity") == -kInf);
    EXPECT(std::isnan(js::stringToNumber("infinity")));
    EXPECT(std::isnan(js::stringToNumber("12abc")));
    EXPECT(std::isnan(js::stringToNumber("1_000")));
    EXPECT(js::stringToNumber("1e400") == kInf);
    EXPECT(js::parseFloat("12abc") == 12);
    EXPECT(js::parseFloat("  -1.5e2x") == -150);
    EXPECT(std::isnan(js::parseFloat("abc")));
    EXPECT(js::parseFloat("Infinityx") == kInf);
    // The language's toNumber: unparseable strings are 0, never NaN.
    EXPECT(js::toNumber(Value("abc")) == 0);
    EXPECT(js::toNumber(Value(true)) == 1);
    EXPECT(js::toNumber(Value()) == 0);
    EXPECT(js::toNumber(Value(Array{Value(1.0)})) == 0);
    EXPECT(js::round(2.5) == 3 && js::round(-2.5) == -2 && std::signbit(js::round(-0.4)));
}

void looseEqualityTests() {
    EXPECT(js::looselyEqual(Value(5.0), Value("5")));
    EXPECT(js::looselyEqual(Value(""), Value(0.0)));
    EXPECT(!js::looselyEqual(Value(), Value(0.0)));
    EXPECT(js::looselyEqual(Value(), Value::undefined()));
    EXPECT(!js::looselyEqual(Value(), Value(false)));
    EXPECT(js::looselyEqual(Value(true), Value("1")));
    EXPECT(js::looselyEqual(Value(false), Value("0")));
    EXPECT(js::looselyEqual(Value(Array{Value(1.0)}), Value("1")));
    EXPECT(js::looselyEqual(Value(Array{Value(1.0), Value(2.0)}), Value("1,2")));
    EXPECT(!js::looselyEqual(Value(kNaN), Value(kNaN)));
    const Value arr(Array{});
    EXPECT(js::looselyEqual(arr, arr));
    EXPECT(!js::looselyEqual(Value(Array{}), Value(Array{})));  // by reference
    EXPECT(js::looselyEqual(Value(Object()), Value("[object Object]")));
    EXPECT(js::truthy(Value(Array{})) && !js::truthy(Value("")) && !js::truthy(Value(kNaN)));
}

void collationTests() {
    EXPECT(js::localeCompare("a", "b") < 0);
    EXPECT(js::localeCompare("b", "B") < 0);            // lowercase first on a tie
    EXPECT(js::localeCompare("B", "c") < 0);            // case-insensitive first
    EXPECT(js::localeCompare("e", "\xC3\xA9") < 0);     // e < é
    EXPECT(js::localeCompare("\xC3\xA9", "f") < 0);     // é < f
    EXPECT(js::localeCompare("\xC3\xA9", "Z") < 0);
    EXPECT(js::localeCompare("10", "9") < 0);           // not numeric
    EXPECT(js::localeCompare("9", "a") < 0);            // digits before letters
    EXPECT(js::localeCompare("_", "-") < 0);            // ICU root punctuation order
    EXPECT(js::localeCompare(" ", "_") < 0);            // whitespace first
    EXPECT(js::localeCompare("$", "0") < 0);            // currency right before digits
    EXPECT(js::localeCompare("ab", "abc") < 0);
    EXPECT(js::localeCompare("", "a") < 0);
    EXPECT(js::localeCompare("same", "same") == 0);
    EXPECT(js::localeCompare("e\xCC\x81", "\xC3\xA9") == 0);  // combining acute == precomposed
    EXPECT(js::localeCompare("stra\xC3\x9F" "e", "strasse") > 0);
}

// Pairs sorted by Node 24 / ICU 77 (`a.localeCompare(b, "en-US")`), generated once into
// tests/data/collation-pairs.json: Latin with accents, punctuation, digits, Greek, Cyrillic.
void icuCollationTests() {
    std::string text;
    std::FILE* f = std::fopen(ASHLAR_REPO_ROOT "/core/tests/data/collation-pairs.json", "rb");
    if (!f) {
        g_failures.emplace_back("cannot read tests/data/collation-pairs.json");
        return;
    }
    char buf[4096];
    std::size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
    std::fclose(f);
    const std::optional<Value> pairs = json::parse(text);
    if (!pairs || !pairs->isArray()) return;
    int agree = 0;
    std::string firstMismatch;
    for (const Value& p : pairs->asArray()) {
        const Array& t = p.asArray();
        const int want = static_cast<int>(t[2].asNumber());
        const int r = js::localeCompare(t[0].asString(), t[1].asString());
        const int got = (r > 0) - (r < 0);
        if (got == want) ++agree;
        else if (firstMismatch.empty()) firstMismatch = json::write(p);
    }
    std::printf("ICU collation pairs: %d / %zu agree%s%s\n", agree, pairs->asArray().size(),
                firstMismatch.empty() ? "" : ", first mismatch ", firstMismatch.c_str());
    EXPECT(static_cast<std::size_t>(agree) == pairs->asArray().size());
}

void lexerTests() {
    using detail::Tok;
    const auto types = [](std::string_view src) {
        std::vector<Tok> out;
        for (const auto& t : detail::tokenize(src)) out.push_back(t.type);
        return out;
    };
    // `-` after a value is subtraction; after a comma a negative number.
    EXPECT((types("1 -2") == std::vector<Tok>{Tok::Num, Tok::Minus, Tok::Num, Tok::Eof}));
    EXPECT((types("[1, -2]") == std::vector<Tok>{Tok::LBrack, Tok::Num, Tok::Comma, Tok::Num, Tok::RBrack, Tok::Eof}));
    // `1.` is 1 then member access; a single & is &&.
    EXPECT((types("1.x") == std::vector<Tok>{Tok::Num, Tok::Dot, Tok::Ident, Tok::Eof}));
    EXPECT((types("a & b") == std::vector<Tok>{Tok::Ident, Tok::And, Tok::Ident, Tok::Eof}));
    // Unknown characters are skipped.
    EXPECT((types("a;b") == std::vector<Tok>{Tok::Ident, Tok::Ident, Tok::Eof}));
    const auto strings = detail::tokenize("\"q\\\"\\u0041\" 'it\\'s' \"line\ntwo\"");
    EXPECT(strings.size() == 4);
    EXPECT(strings[0].text == "q\"A");
    EXPECT(strings[1].text == "it's");
    EXPECT(strings[2].text == "line\ntwo");  // a raw newline fails JSON decoding: kept raw
    EXPECT(std::isnan(detail::tokenize("5e")[0].number));
    EXPECT(detail::tokenize("$x")[0].type == Tok::StateVar && detail::tokenize("$x")[0].text == "$x");
    EXPECT(detail::tokenize("@Count")[0].type == Tok::AtCall && detail::tokenize("@Count")[0].text == "Count");
    EXPECT(detail::tokenize("Card")[0].type == Tok::Type && detail::tokenize("card")[0].type == Tok::Ident);
}

void jsonTests() {
    const auto v = json::parse(R"({"b": 1, "10": 2, "9": 3, "s": "\ud83d\ude00", "lone": "\ud800", "n": [1e21, -0, 0.5]})");
    EXPECT(v.has_value());
    if (!v) return;
    // Integer-like keys first, ascending, as JavaScript objects order them.
    EXPECT(v->asObject().entries()[0].first == "9" && v->asObject().entries()[1].first == "10");
    EXPECT_STR(json::write(*v->find("n")), "[1e+21,0,0.5]");
    EXPECT_STR(v->find("s")->asString(), "\xF0\x9F\x98\x80");
    EXPECT_STR(json::write(*v->find("lone")), "\"\\ud800\"");
    json::WriteOptions sorted;
    sorted.sortKeys = true;
    EXPECT_STR(json::write(*json::parse(R"({"b":1,"a":{"d":1,"c":2}})"), sorted), R"({"a":{"c":2,"d":1},"b":1})");
    EXPECT_STR(json::write(Value(Array{Value(kNaN), Value::undefined()})), "[null,null]");
    Object withUndefined;
    withUndefined.set("gone", Value::undefined());
    withUndefined.set("kept", Value());
    EXPECT_STR(json::write(Value(withUndefined)), R"({"kept":null})");
    EXPECT_STR(json::quote("\xE2\x80\xA8", true), "\"\\u2028\"");
    EXPECT(!json::parse("{\"a\":1,}").has_value());
    EXPECT(!json::parse("[1] x").has_value());
}

std::shared_ptr<Library> loadSpecLibrary(const char* path) {
    std::string text;
    std::FILE* f = std::fopen((std::string(ASHLAR_REPO_ROOT "/") + path).c_str(), "rb");
    if (!f) return nullptr;
    char buf[4096];
    std::size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
    std::fclose(f);
    return Library::fromSpecJson(text).library;
}

std::shared_ptr<Library> fixtureLibrary() {
    std::string text;
    std::FILE* f = std::fopen(ASHLAR_REPO_ROOT "/spec/fixtures/1.0/library.json", "rb");
    if (!f) return nullptr;
    char buf[4096];
    std::size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
    std::fclose(f);
    return Library::fromSpecJson(text).library;
}

void streamingTests(const std::shared_ptr<Library>& lib) {
    // Completed statements are parsed once: pushing one character at a time parses each
    // completed statement exactly once, however many chunks follow it. (A statement completes
    // when the next line's first character arrives; the last one stays pending.)
    const std::string program = "root = Stack([a, b])\na = Text(\"A\")\nb = Text(\"B\")\n";
    StreamingParser parser(lib);
    for (char c : program) parser.push(std::string_view(&c, 1));
    EXPECT(parser.statementsParsed() == 2);
    const ParseResultPtr r = parser.end();
    EXPECT(r->root.isElement() && r->meta.errors.empty());

    // Appendix A: every frame is a valid page.
    StreamingParser stream(lib);
    auto frame = stream.push("root = Stack([header, kpis])\nheader = Text");
    EXPECT(frame->root.isElement());
    frame = stream.push("(\"Tickets\")\nkpis = Stack([open");
    EXPECT(frame->root.isElement());

    // A fence arriving late re-parses from the start.
    StreamingParser fenced(lib);
    fenced.push("Here is the page:\n");
    const auto late = fenced.push("```openui\nroot = Stack([Text(\"hi\")])\n```\n");
    EXPECT(late->root.isElement() && late->meta.errors.empty());
}

void runtimeTests(const std::shared_ptr<Library>& lib) {
    // Node keys stay stable across renders, and only changed nodes are flagged.
    Runtime rt(lib);
    const std::string full = "root = Stack([title, Card(\"Box\", [Text($label)])])\ntitle = Text(\"Hello\")\n$label = \"x\"\n";
    rt.render(full.substr(0, 46), true);
    rt.mount();
    rt.render(full, false);
    rt.commit();
    const RenderTree& first = rt.render(full, false);
    EXPECT(first.find("root/children[0]:title") != nullptr);
    const std::uint64_t revision = first.revision;
    rt.store().set("$label", Value("changed"));
    const RenderTree& second = rt.render(full, false);
    const RenderNode* title = second.find("root/children[0]:title");
    const RenderNode* card = second.find("root/children[1]:root.0");
    EXPECT(title && !title->changed && !title->added);
    EXPECT(card && card->changed && !card->selfChanged);
    EXPECT(second.revision == revision + 1);
    const RenderNode* text = card && !card->children.empty() ? &second.nodes[static_cast<std::size_t>(card->children[0])] : nullptr;
    EXPECT(text && text->selfChanged);
    // The same inputs with the same state give the same tree without evaluating again.
    const Value before = second.root;
    const RenderTree& third = rt.render(full, false);
    EXPECT(third.revision == revision + 1 && third.root.sameRef(before));

    // Render errors: reported once committed, kept in first-report order, cleared on recovery.
    std::vector<std::size_t> reported;
    RuntimeOptions options;
    options.callbacks.onError = [&](const ErrorList& errors) { reported.push_back(errors.size()); };
    Runtime withErrors(lib, options);
    withErrors.render(full, false);
    withErrors.mount();
    withErrors.setRenderError("root/children[0]:title", "Text", "boom");
    withErrors.setRenderError("root/children[0]:title", "Text", "boom");  // same failure: no new report
    EXPECT(!withErrors.errors().empty() && withErrors.errors().back().code == "render-error");
    withErrors.clearRenderError("root/children[0]:title");
    EXPECT(withErrors.errors().empty());
    EXPECT((reported == std::vector<std::size_t>{0, 1, 0}));  // the first commit reports an empty list

    // The host may destroy the runtime from its own callback.
    RuntimeOptions dying;
    std::unique_ptr<Runtime> victim;
    int events = 0;
    dying.callbacks.onAction = [&](const ActionEvent&) {
        ++events;
        victim.reset();
    };
    victim = std::make_unique<Runtime>(lib, dying);
    victim->render("$n = 1\nroot = Stack([b])\nb = Button(\"Go\", Action([@ToAssistant(\"a\"), @Set($n, 2), @ToAssistant(\"b\")]))", false);
    victim->mount();
    const Value* action = victim->tree().root.asElement().props.find("children")->asArray()[0].asElement().props.find("action");
    const Value plan = *action;
    victim->triggerAction("Go", std::nullopt, plan);
    EXPECT(!victim && events == 2);
}

// A tool provider whose calls complete only when the test says so.
class ManualTools final : public ToolProvider {
public:
    struct Call {
        std::string tool;
        Value args;
        ToolCompletion done;
    };
    std::vector<Call> calls;
    std::vector<std::string> known = {"list", "detail", "save"};

    void callTool(const std::string& tool, const Value& args, ToolCompletion done) override {
        bool found = false;
        for (const auto& k : known) found = found || k == tool;
        if (!found) {
            ToolResult r;
            r.status = ToolResult::Status::NotFound;
            r.availableTools = known;
            done(std::move(r));
            return;
        }
        calls.push_back({tool, args, std::move(done)});
    }
    void complete(std::size_t i, Value data) { calls[i].done(ToolResult::ok(std::move(data))); }
};

Value obj(std::initializer_list<std::pair<const char*, Value>> entries) {
    Object o;
    for (const auto& [k, v] : entries) o.set(k, v);
    return Value(std::move(o));
}

void queryManagerTests(const std::shared_ptr<Library>& lib) {
    // Section 6.1: a query runs once, shows its defaults until data arrives, re-runs when a
    // $variable its args read changes, keeps the previous result while refetching, and drops
    // a result for stale arguments. A query reading another waits for it.
    const ParseResult r = parse(
        "$q = \"a\"\n"
        "list = Query(\"list\", {q: $q}, {rows: []})\n"
        "detail = Query(\"detail\", {id: @First(list.rows)}, {name: \"-\"})\n"
        "root = Stack([Text(detail.name)])", *lib);
    EXPECT(r.meta.errors.empty());
    Store store;
    store.initialize(r.stateDeclarations, Object());
    ManualTools tools;
    QueryManager qm(&tools);
    EvalEnv env;
    env.getState = [&](std::string_view n) { const Value* v = store.get(n); return v ? *v : Value(); };
    env.resolveRef = [&](std::string_view n) { return qm.result(n); };
    qm.evaluateStatements(r.queryStatements, env);
    EXPECT(tools.calls.size() == 1 && tools.calls[0].tool == "list");          // detail waits
    EXPECT(qm.isLoading("list") && qm.isLoading("detail"));
    EXPECT_STR(json::write(qm.result("list")), "{\"rows\":[]}");
    tools.complete(0, obj({{"rows", Value(Array{Value("r1")})}}));
    EXPECT(tools.calls.size() == 2 && tools.calls[1].tool == "detail");
    EXPECT_STR(json::write(tools.calls[1].args), "{\"id\":\"r1\"}");
    tools.complete(1, obj({{"name", Value("Row one")}}));
    EXPECT_STR(json::write(qm.result("detail")), "{\"name\":\"Row one\"}");
    EXPECT(!qm.isAnyLoading());

    store.set("$q", Value("b"));
    qm.evaluateStatements(r.queryStatements, env);
    EXPECT(tools.calls.size() == 3 && json::write(tools.calls[2].args) == "{\"q\":\"b\"}");
    EXPECT_STR(json::write(qm.result("list")), "{\"rows\":[\"r1\"]}");  // previous result while refetching
    store.set("$q", Value("c"));
    qm.evaluateStatements(r.queryStatements, env);
    // A second change while the first refetch is in flight forgets the last result (as
    // lang-core does: the previous key is overwritten), so the defaults show until "c" lands.
    tools.complete(2, obj({{"rows", Value(Array{Value("stale")})}}));         // for "b": discarded
    EXPECT_STR(json::write(qm.result("list")), "{\"rows\":[]}");
    tools.complete(3, obj({{"rows", Value(Array{Value("r9")})}}));
    EXPECT_STR(json::write(qm.result("list")), "{\"rows\":[\"r9\"]}");
    EXPECT(tools.calls.size() == 5 && json::write(tools.calls[4].args) == "{\"id\":\"r9\"}");  // reader re-runs

    // Queries that read each other never run; the parser reports query-cycle.
    const ParseResult cyc = parse("a = Query(\"list\", {x: b.v}, {})\nb = Query(\"list\", {x: a.v}, {})\nroot = Stack([])", *lib);
    bool cycle = false;
    for (const Error& e : cyc.meta.errors) cycle = cycle || e.code == "query-cycle";
    EXPECT(cycle);
    ManualTools cycleTools;
    QueryManager cycleQm(&cycleTools);
    cycleQm.evaluateStatements(cyc.queryStatements, env);
    EXPECT(cycleTools.calls.empty());

    // A missing tool: tool-not-found with the available tools, and the defaults stay.
    const ParseResult missing = parse("x = Query(\"nope\", {}, {n: 1})\nroot = Stack([])", *lib);
    ManualTools few;
    QueryManager fewQm(&few);
    fewQm.evaluateStatements(missing.queryStatements, env);
    EXPECT(fewQm.errors().size() == 1 && fewQm.errors()[0].code == "tool-not-found" && fewQm.errors()[0].hint);
    EXPECT_STR(json::write(fewQm.result("x")), "{\"n\":1}");

    // A refresh interval runs the query again on tick().
    std::int64_t now = 1000;
    const ParseResult timed = parse("t = Query(\"list\", {}, {}, 5)\nroot = Stack([])", *lib);
    ManualTools ticking;
    QueryManager timedQm(&ticking, [&] { return now; });
    timedQm.evaluateStatements(timed.queryStatements, env);
    ticking.complete(0, Value(Object()));
    EXPECT(timedQm.nextTimer() && *timedQm.nextTimer() == 6000);
    timedQm.tick(5999);
    EXPECT(ticking.calls.size() == 1);
    timedQm.tick(6000);
    EXPECT(ticking.calls.size() == 2);

    // Section 6.2: a mutation runs only when fired, rejects a second run while loading, and
    // resolves to {status, data, error}.
    ManualTools saving;
    QueryManager mq(&saving);
    mq.registerMutations({{"save1", "save"}});
    EXPECT_STR(json::write(*mq.mutationResult("save1")), "{\"status\":\"idle\"}");
    int okCount = 0;
    int failCount = 0;
    mq.fireMutation("save1", obj({{"title", Value("x")}}), [&](bool ok) { (ok ? okCount : failCount)++; });
    mq.fireMutation("save1", Value(Object()), [&](bool ok) { (ok ? okCount : failCount)++; });
    EXPECT(failCount == 1 && saving.calls.size() == 1);
    saving.complete(0, obj({{"id", Value(7.0)}}));
    EXPECT(okCount == 1);
    EXPECT_STR(json::write(*mq.mutationResult("save1")), "{\"status\":\"success\",\"data\":{\"id\":7}}");
}

// Behaviours of lang-core 1.3.1 that differ from the spec prose, reproduced on purpose (the
// differential corpus is generated by lang-core). Listed in README.md.
void referenceBehaviourTests(const std::shared_ptr<Library>& lib) {
    const auto rootText = [&](const std::string& program) {
        const CanonicalResult c = canonicalResult(parse(program, *lib), *lib);
        const Value* root = c.summary.find("root");
        const Value* children = root && root->isObject() ? root->find("props")->find("children") : nullptr;
        if (!children || children->asArray().empty()) return std::string("<none>");
        return json::write(*children->asArray()[0].find("props")->find("text"));
    };
    // An unresolved reference inside a computed array is null, not left out: @Count gives 2.
    EXPECT_STR(rootText("root = Stack([Text(\"\" + @Count([a, b]))])\na = 1"), "\"2\"");
    // Member access on a component instance reads its object fields.
    EXPECT_STR(rootText("root = Stack([Text(card.typeName)])\ncard = Card(\"x\")"), "\"Card\"");
    // A missing field is undefined: JSON leaves it out of a state default.
    const ParseResult r = parse("$a = {k: o.missing, n: 1}\no = {}\nroot = Stack([])", *lib);
    EXPECT_STR(json::write(Value(r.stateDeclarations)), "{\"$a\":{\"n\":1}}");
}


// A library authored in code (LibraryBuilder), as the Unreal plugin defines its own components:
// signatures, spec, prompt, runtime library, extend, and the errors createLibrary reports.
void authoringTests() {
    const Schema vec3 = Schema::object({{"x", Schema::number()}, {"y", Schema::number()}, {"z", Schema::number()}}).named("Vec3");
    const auto result =
        LibraryBuilder()
            .component("Stack", "A column.",
                       {{"children", Schema::array(Schema::unionOf({Schema::component("Viewport"), Schema::component("Slider")}))}}, "Layout")
            .component("Viewport", "A 3D view.",
                       {{"asset", Schema::string()},
                        {"at", vec3.optional()},
                        {"onPick", Schema::unionOf({Schema::actionRef("Focus"), Schema::actionRef("OpenUrl")}).optional()}},
                       "Scene")
            .component("Slider", "A slider.", {{"name", Schema::string()}, {"value", Schema::number().withDefault(Value(0)).bindable()}}, "Scene")
            .function("Distance", "Distance between points.", {{"a", vec3}, {"b", vec3}}, Schema::number())
            .action("Focus", "Focus the camera.", {{"target", Schema::string().optional()}})
            .groupNotes("Scene", {"- One viewport per screen."})
            .root("Stack")
            .id("scene")
            .build();
    EXPECT(result.ok());
    if (!result.ok()) return;
    const AuthoredLibrary& lib = *result.library;
    EXPECT_STR(lib.signature("Viewport"), "Viewport(asset: string, at?: Vec3, onPick?: @Focus | @OpenUrl)");
    EXPECT_STR(lib.signature("Slider"), "Slider(name: string, value?: $binding<number>)");
    EXPECT_STR(lib.signature("Distance"), "Distance(a: Vec3, b: Vec3) → number");
    EXPECT_STR(lib.signature("Focus"), "Focus(target?: string)");

    const Value spec = lib.toSpec();
    const Value* defs = spec.find("schema") ? spec.find("schema")->find("$defs") : nullptr;
    EXPECT(defs && defs->find("Vec3") && defs->find("Focus") && defs->find("OpenUrl"));
    EXPECT(spec.find("id") && spec.find("id")->asString() == "scene");
    EXPECT(json::parse(lib.toSpecJson()).has_value());

    const std::string prompt = lib.prompt();
    EXPECT(prompt == generateSystemPrompt(spec));
    EXPECT(prompt.find("### Scene\nViewport(asset: string, at?: Vec3, onPick?: @Focus | @OpenUrl) — A 3D view.") != std::string::npos);
    EXPECT(prompt.find("- One viewport per screen.") != std::string::npos);
    EXPECT(prompt.find("@Distance(a: Vec3, b: Vec3) → number — Distance between points.") != std::string::npos);
    EXPECT(prompt.find("- @Focus(target?: string) — Focus the camera.") != std::string::npos);
    PromptOptions withTools;
    withTools.tools = Array{Value("list_actors"), toolSpec("spawn", "Spawn one.", Value(Object()), Value(Object()))};
    EXPECT(lib.prompt(withTools).find("## Available Tools") != std::string::npos);

    const auto runtime = lib.toLibrary();
    EXPECT(runtime && runtime->root() == "Stack");
    if (runtime) {
        const ComponentDef* slider = runtime->component("Slider");
        EXPECT(slider && slider->isBindable("value"));
        const ParseResult r = parse("root = Stack([v, s])\nv = Viewport(\"/Game/Ship\", {x: 1, y: 2, z: 3}, @Focus(\"ship\"))\ns = Slider(\"speed\", $speed)",
                                    *runtime);
        EXPECT(r.root.isElement() && r.root.asElement().typeName == "Stack");
        EXPECT(r.meta.errors.empty());
    }

    LibraryExtension ext;
    ext.add.push_back({ComponentDefinition{"Light", "A light.", {{"kind", Schema::enumOf({"point", "spot"})}}}, std::vector<std::string>{"Stack"}});
    const auto extended = lib.extend(ext);
    EXPECT(extended.ok());
    if (extended.ok()) {
        EXPECT_STR(extended.library->signature("Stack"), "Stack(children: (Viewport | Slider | Light)[])");
        EXPECT(extended.library->toSpec().find("id") == nullptr);
        EXPECT_STR(lib.signature("Stack"), "Stack(children: (Viewport | Slider)[])");
    }
    LibraryExtension bad;
    bad.remove = {"Stack"};
    EXPECT_STR(lib.extend(bad).error, "[extend] Cannot remove \"Stack\": it is the library root.");
    EXPECT_STR(LibraryBuilder().component("A", "", {}).root("B").build().error,
               "[createLibrary] Root component \"B\" was not found in components. Available components: A");
    EXPECT(!LibraryBuilder().component("A", "", {{"b", Schema::component("Missing")}}).build().ok());

    const PromptResult cloud = generateCloudConfig(CloudConfigRequest{&spec, std::nullopt, "Be brief."});
    EXPECT(cloud.ok() && cloud.text.rfind("]]>openui:config\n{\"chatLibrary\":{\"root\":\"Stack\",\"componentGroups\":", 0) == 0);
    EXPECT(cloud.text.size() > 10 && cloud.text.substr(cloud.text.size() - 10) == "\nBe brief.");
    EXPECT_STR(generateCloudConfig(CloudConfigRequest{}).text, "]]>openui:config\n{\"libraryVersion\":\"0.1.0\"}");
}


// Tools that answer every call with something unexpected, in turn.
class WeirdTools final : public ToolProvider {
public:
    void callTool(const std::string&, const Value&, ToolCompletion done) override {
        switch (calls_++ % 5) {
            case 0: done(ToolResult::ok(Value("not an object"))); break;
            case 1: done(ToolResult::ok(Value(Array{Value(1), Value(Object()), Value()}))); break;
            case 2: done(ToolResult::error("down")); break;
            case 3: done(ToolResult{ToolResult::Status::NotFound, Value(), "", {"list"}}); break;
            default: {
                Object o;
                o.set("rows", Value("no"));
                o.set("status", Value(7));
                done(ToolResult::ok(Value(std::move(o))));
            }
        }
    }

private:
    int calls_ = 0;
};

// Model output with the wrong type in every prop and argument of every component of the three
// libraries, then everything a host does with a tree: render, mount, trigger every action,
// read and write every binding, set form fields, validate, serialize, summarize. Nothing may
// abort (a failed std::get would end the process).
void wrongTypeTests() {
    const Value n(5);
    EXPECT(n.asStringPtr() == nullptr && n.asArrayPtr() == nullptr && n.asObjectPtr() == nullptr && n.asElementPtr() == nullptr);
    EXPECT(n.asActionPtr() == nullptr && n.asBindingPtr() == nullptr && n.asExprPtr() == nullptr && n.getIf<std::string>() == nullptr);
    EXPECT_STR(n.asStringOr("x"), "x");
    EXPECT(n.asNumberOr(1) == 5 && Value("s").asNumberOr(1) == 1 && Value("s").asBoolOr(true) && !Value().asBoolOr());
    EXPECT(Value("s").asStringViewOr() == "s" && *Value("s").getIf<std::string>() == "s" && *n.getIf<double>() == 5);
    EXPECT(Value(Array{Value(1)}).getIf<Array>()->size() == 1 && Value(Object()).getIf<Object>() != nullptr);

    const std::vector<std::string> wrongs = {
        "42", "-0.5", "true", "null", "\"text\"", "\"\"", "[1, \"a\", null, [2]]", "{a: 1, b: [true]}", "{}", "[]", "$v", "q",
        "q.rows", "m.status", "m", "@Each(q.rows, \"i\", i)", "@ToAssistant({x: 1}, [2])",
        "Action([5, \"x\", @OpenUrl(7), @Set($v, {a: 1}), @Reset(5), @Run(m), @Run(q)])", "@Set(5, 1)", "@Reset($v, 3)",
        "@Run(\"m\")", "@OpenUrl([1])", "@Sum(\"abc\")", "@Sort({a: 1}, 5, 7)", "@Filter(\"x\", 1, {}, [])", "@Round(\"x\", \"y\")",
        "@Count(5)", "@First(\"s\")", "@Avg([\"a\", {}])", "@Upper(5)", "@CopyToClipboard({})", "Action(5)", "@Nope(1)", "Missing(1)",
        "{type: \"open_url\", url: 5}", "[{type: \"continue_conversation\", context: []}]", "$v ? q : m", "-q", "q[\"rows\"][0].x",
    };
    const std::string prelude =
        "$v = [1, {a: 2}]\nq = Query(5, \"args\", 7, \"x\")\nm = Mutation([], 3)\nq2 = Query(\"list\", {f: $v}, {rows: \"no\"}, \"x\")\n";
    int renders = 0;
    int triggered = 0;
    int bindings = 0;
    for (const char* path : {"spec/fixtures/1.0/library.json", "spec/libraries/openui-chat.spec.json", "spec/libraries/openui-playground.spec.json"}) {
        const std::shared_ptr<Library> lib = loadSpecLibrary(path);
        EXPECT(lib != nullptr);
        if (!lib) continue;
        lib->setFunction("Upper", [](const Object& args) {
            const Value* t = args.find("text");
            return FunctionResult::success(Value(t ? t->asStringOr() : std::string()));
        });
        std::vector<std::string> programs;
        std::vector<std::string> always;  // a `$variable` in every bindable prop, never sampled out
        for (const ComponentDef& c : lib->components()) {
            const std::size_t count = c.params.size();
            if (!c.bindable.empty()) {
                std::string args;
                for (std::size_t j = 0; j < count; ++j) args += std::string(j ? ", " : "") + "$v";
                always.push_back("root = " + c.name + "(" + args + ")\n");
            }
            for (const std::string& w : wrongs) {
                std::string all;
                for (std::size_t i = 0; i < count; ++i) all += (i ? ", " : "") + w;
                programs.push_back("root = " + c.name + "(" + all + ")\n");
            }
            for (std::size_t i = 0; i < count; ++i) {
                for (std::size_t k = 0; k < wrongs.size(); k += 3) {
                    std::string args;
                    for (std::size_t j = 0; j < count; ++j) args += std::string(j ? ", " : "") + (j == i ? wrongs[k] : "null");
                    programs.push_back("root = " + c.name + "(" + args + ")\n");
                }
            }
        }
#ifdef NDEBUG
        constexpr std::size_t stride = 1;
#else
        constexpr std::size_t stride = 25;  // the whole sweep runs in Release; Debug samples it
#endif
        std::vector<std::string> run = always;
        for (std::size_t p = 0; p < programs.size(); p += stride) run.push_back(programs[p]);
        for (const std::string& body : run) {
            const std::string text = prelude + body;
            WeirdTools tools;
            RuntimeOptions options;
            options.tools = &tools;
            options.callbacks.onAction = [&triggered](const ActionEvent&) { ++triggered; };
            options.clock = [] { return std::int64_t(0); };
            Runtime rt(lib, options);
            const RenderTree& tree = rt.render(text, false);
            rt.mount();
            ++renders;
            std::vector<std::shared_ptr<const NodeSnapshot>> snaps;
            for (const RenderNode& node : tree.nodes) snaps.push_back(node.snapshot);
            const Value root = tree.root;
            for (const auto& snap : snaps) {
                const Object* props = snap ? snap->props() : nullptr;
                if (!props) continue;
                for (const auto& [key, prop] : *props) {
                    if (prop.isAction() || prop.isObject() || prop.isNull() || prop.isArray()) {
                        rt.triggerAction(key, std::nullopt, prop);
                        rt.triggerAction(key, std::string("form"), prop);
                    }
                    if (const Binding* b = prop.asBindingPtr()) {
                        ++bindings;
                        rt.bindingValue(*b);
                        rt.writeBinding(*b, Value(Object()));
                        rt.writeBinding(*b, Value(Array{Value(), Value("x")}));
                    }
                    rt.setFieldValue(std::string("form"), std::string(snap->typeName()), key, prop);
                    rt.fieldValue(std::string("form"), key);
                    FormValidator validator;
                    validator.validateField(key, prop, parseStructuredRules(prop));
                    validator.validateField(key, Value(Object()), parseRules(prop));
                    (void)prop.asStringOr();
                    (void)prop.asNumberOr();
                    (void)js::toString(prop);
                }
            }
            rt.tick(1000000);
            rt.retry();
            rt.render(text, false);
            rt.commit();
            (void)serialize(root, *lib);
            (void)json::write(root);
            if (const ParseResultPtr parsed = rt.parseResult()) (void)canonicalText(canonicalResult(*parsed, *lib).summary);
            StreamingParser streaming(lib);
            for (std::size_t at = 0; at < text.size(); at += 7) streaming.push(std::string_view(text).substr(at, 7));
            streaming.end();
        }
    }
    std::printf("wrong-type sweep: %d renders, %d actions delivered, %d bindings written\n", renders, triggered, bindings);
    EXPECT(renders > 300 && triggered > 0 && bindings > 0);
}

// A widget keeps its node's snapshot across renders: it outlives the tree, and a node that did
// not change keeps the same snapshot.
void snapshotTests(const std::shared_ptr<Library>& lib) {
    Runtime rt(lib);
    const RenderTree& first = rt.render("root = Stack([a, b])\na = Text(\"A\")\nb = Text(\"B\")", false);
    rt.mount();
    const RenderNode* a = first.find("root/children[0]:a");
    EXPECT(a && a->snapshot && a->snapshot->typeName() == "Text");
    const std::shared_ptr<const NodeSnapshot> keptA = a ? a->snapshot : nullptr;
    const std::shared_ptr<const NodeSnapshot> keptRoot = first.nodes.empty() ? nullptr : first.nodes[0].snapshot;
    EXPECT(keptRoot && keptRoot->childKeys == (std::vector<std::string>{"root/children[0]:a", "root/children[1]:b"}));
    const RenderTree& second = rt.render("root = Stack([a, b])\na = Text(\"A\")\nb = Text(\"Changed\")", false);
    rt.commit();
    const RenderNode* a2 = second.find("root/children[0]:a");
    EXPECT(a2 && keptA && a2->snapshot == keptA);
    const RenderTree& third = rt.render("root = Card(\"Other\")", false);
    rt.commit();
    EXPECT(third.find("root/children[0]:a") == nullptr);
    EXPECT(keptA && keptA->prop("text") && keptA->prop("text")->asStringOr() == "A");
    EXPECT(keptA && keptA->prop("missing") == nullptr && keptA->key == "root/children[0]:a");
    EXPECT(NodeSnapshot().typeName().empty() && NodeSnapshot().props() == nullptr);
}

}  // namespace

int main() {
    numberToStringTests();
    stringToNumberTests();
    looseEqualityTests();
    collationTests();
    icuCollationTests();
    lexerTests();
    jsonTests();
    authoringTests();
    wrongTypeTests();
    if (auto lib = fixtureLibrary()) {
        streamingTests(lib);
        runtimeTests(lib);
        referenceBehaviourTests(lib);
        queryManagerTests(lib);
        snapshotTests(lib);
    } else {
        g_failures.emplace_back("cannot load spec/fixtures/1.0/library.json");
    }
    for (const auto& f : g_failures) std::printf("FAIL %s\n", f.c_str());
    std::printf("%d checks, %zu failed\n", g_checks, g_failures.size());
    return g_failures.empty() ? 0 : 1;
}
