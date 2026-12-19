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

}  // namespace

int main() {
    numberToStringTests();
    stringToNumberTests();
    looseEqualityTests();
    collationTests();
    icuCollationTests();
    lexerTests();
    jsonTests();
    if (auto lib = fixtureLibrary()) {
        streamingTests(lib);
        runtimeTests(lib);
        referenceBehaviourTests(lib);
    } else {
        g_failures.emplace_back("cannot load spec/fixtures/1.0/library.json");
    }
    for (const auto& f : g_failures) std::printf("FAIL %s\n", f.c_str());
    std::printf("%d checks, %zu failed\n", g_checks, g_failures.size());
    return g_failures.empty() ? 0 : 1;
}
