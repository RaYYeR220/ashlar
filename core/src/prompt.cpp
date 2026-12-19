// The system prompt and the cloud config block, ported from lang-core 1.3.1
// (src/parser/prompt.ts, cloud-config.ts, validate-library.ts). The prompt is plain text built
// from the merged spec object exactly as generatePrompt() builds it; where the TypeScript reads a
// field with JavaScript semantics (`??`, truthiness, template literals), the helpers below do
// the same on Values.

#include <ashlar/prompt.h>

#include <ashlar/js.h>
#include <ashlar/json.h>

#include <string_view>
#include <utility>

namespace ashlar {

namespace {

// ─── JavaScript reads ──────────────────────────────────────────────────────

const Value* get(const Value& v, std::string_view key) { return v.isObject() ? v.find(key) : nullptr; }

bool nullish(const Value* v) { return v == nullptr || v->isNullish(); }

bool truthy(const Value* v) { return v != nullptr && js::truthy(*v); }

// `${v}` in a template literal; an absent field reads `undefined`.
std::string text(const Value* v) { return v ? js::toString(*v) : std::string("undefined"); }

// `v ?? fallback`, then used as a condition.
bool flag(const Value* v, bool fallback) { return nullish(v) ? fallback : js::truthy(*v); }

// Object.entries of an object and the items of an array; anything else reads as empty here.
template <typename It>
struct Range {
    It first{};
    It last{};
    It begin() const { return first; }
    It end() const { return last; }
    bool empty() const { return first == last; }
};

Range<std::vector<Object::Entry>::const_iterator> entriesOf(const Value* v) {
    if (v && v->isObject()) return {v->asObject().begin(), v->asObject().end()};
    return {};
}

Range<Array::const_iterator> itemsOf(const Value* v) {
    if (v && v->isArray()) return {v->asArray().begin(), v->asArray().end()};
    return {};
}

// `x?.length` as a condition: a non-empty array or string.
bool hasLength(const Value* v) {
    if (!v) return false;
    if (v->isArray()) return !v->asArray().empty();
    if (v->isString()) return !v->asString().empty();
    return false;
}

// `list.includes(key)` for a `required` list (an array of names, or a string searched as text).
bool includes(const Value* list, const std::string& key) {
    if (!list) return false;
    if (list->isArray()) {
        for (const Value& item : list->asArray()) {
            if (item.isString() && item.asString() == key) return true;
        }
        return false;
    }
    if (list->isString()) return list->asString().find(key) != std::string::npos;
    return false;
}

void appendJoined(std::string& out, const std::vector<std::string>& parts, std::string_view sep) {
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i) out += sep;
        out += parts[i];
    }
}

std::string joined(const std::vector<std::string>& parts, std::string_view sep) {
    std::string out;
    appendJoined(out, parts, sep);
    return out;
}

// An array element as Array.prototype.join writes it: null and undefined are empty.
std::string joinPart(const Value& v) { return v.isNullish() ? std::string() : js::toString(v); }

// A restricted action slot in a signature: /[:|] @[A-Z]/
bool hasRestrictedSlot(const Value* signature) {
    if (nullish(signature)) return false;
    const std::string s = js::toString(*signature);
    for (std::size_t i = 0; i + 3 < s.size(); ++i) {
        if ((s[i] == ':' || s[i] == '|') && s[i + 1] == ' ' && s[i + 2] == '@' && s[i + 3] >= 'A' && s[i + 3] <= 'Z') return true;
    }
    return false;
}

bool signatureIncludes(const Value* signature, std::string_view what) {
    return signature && signature->isString() && signature->asString().find(what) != std::string::npos;
}

// ─── Built-ins (lang-core's BUILTINS and BUILTIN_STEPS, printed by schemaSignature) ─────────

struct BuiltinLine {
    std::string_view name;
    std::string_view signature;
    std::string_view description;
};

constexpr BuiltinLine kBuiltinFunctions[] = {
    {"Count", "Count(array: any[]) → number", "Returns array length"},
    {"First", "First(array: any[]) → any", "Returns first element of array"},
    {"Last", "Last(array: any[]) → any", "Returns last element of array"},
    {"Sum", "Sum(numbers: number[]) → number", "Sum of numeric array"},
    {"Avg", "Avg(numbers: number[]) → number", "Average of numeric array"},
    {"Min", "Min(numbers: number[]) → number", "Minimum value in array"},
    {"Max", "Max(numbers: number[]) → number", "Maximum value in array"},
    {"Sort", "Sort(array: any[], field: string, direction?: \"asc\" | \"desc\") → any[]",
     "Sort array by field. Direction: \"asc\" (default) or \"desc\""},
    {"Filter",
     "Filter(array: any[], field: string, operator: \"==\" | \"!=\" | \">\" | \"<\" | \">=\" | \"<=\" | \"contains\", value: any) → any[]",
     "Filter array by field value"},
    {"Round", "Round(number: number | number[], decimals?: number) → number | number[]", "Round to N decimal places (default 0)"},
    {"Abs", "Abs(number: number | number[]) → number | number[]", "Absolute value"},
    {"Floor", "Floor(number: number | number[]) → number | number[]", "Round down to nearest integer"},
    {"Ceil", "Ceil(number: number | number[]) → number | number[]", "Round up to nearest integer"},
    {"Each", "Each(array: any[], varName: string, template: any)",
     "Evaluate template for each element. varName is the loop variable — use it ONLY inside the template expression (inline). Do NOT create a separate statement for the template."},
};

constexpr BuiltinLine kBuiltinSteps[] = {
    {"Run", "Run(ref: Query | Mutation)", "Execute a Mutation or re-fetch a Query (ref must be a declared Query/Mutation)"},
    {"ToAssistant", "ToAssistant(message: string, context?: any)",
     "Send a message to the assistant (for conversational buttons like \"Tell me more\", \"Explain this\"). The optional context is any value (object, array, string, number) passed to the assistant as hidden data, e.g. @ToAssistant(\"Show details\", {orderId: 42})"},
    {"OpenUrl", "OpenUrl(url: string)", "Navigate to a URL"},
    {"Set", "Set(variable: $variable, value: any)", "Set a $variable to a specific value"},
    {"Reset", "Reset(variable: $variable)",
     "Reset $variables to their declared defaults; pass several to reset each (e.g. @Reset($title, $priority) restores $title=\"\" and $priority=\"medium\")"},
};

struct Flags {
    bool toolCalls = false;
    bool bindings = false;
    bool supportsExpressions = false;
    bool usesActionExpression = false;
};

// @Run needs toolCalls, @Set and @Reset need bindings.
std::vector<const BuiltinLine*> builtinSteps(const Flags& flags) {
    std::vector<const BuiltinLine*> out;
    for (const BuiltinLine& s : kBuiltinSteps) {
        if (s.name == "Run" && !flags.toolCalls) continue;
        if ((s.name == "Set" || s.name == "Reset") && !flags.bindings) continue;
        out.push_back(&s);
    }
    return out;
}

// functionLine(): `@sig — description`, or `@sig` without one.
std::string functionLine(const Value& f) {
    std::string line = "@" + text(get(f, "signature"));
    if (const Value* d = get(f, "description"); truthy(d)) line += " — " + js::toString(*d);
    return line;
}

std::string functionLine(const BuiltinLine& b) {
    std::string line = "@";
    line += b.signature;
    line += " — ";
    line += b.description;
    return line;
}

// ─── Sections ──────────────────────────────────────────────────────────────

constexpr std::string_view kPreamble =
    "You are an AI assistant that responds using openui-lang, a declarative UI language. Your ENTIRE response must be valid openui-lang code — no markdown, no explanations, just openui-lang.";

constexpr std::string_view kActionHeader = "## Action — Button Behavior";

std::string syntaxRules(const std::string& rootName, const Flags& flags) {
    std::vector<std::string> lines = {
        "## Syntax Rules",
        "",
        "1. Each statement is on its own line: `identifier = Expression`",
        "2. `root` is the entry point — every program must define `root = " + rootName + "(...)`",
        "3. Expressions are: strings (\"...\"), numbers, booleans (true/false), null, arrays ([...]), objects ({...}), or component calls TypeName(arg1, arg2, ...)",
        "4. Use references for readability: define `name = ...` on one line, then use `name` later",
        "5. EVERY variable (except root) MUST be referenced by at least one other variable. Unreferenced variables are silently dropped and will NOT render. Always include defined variables in their parent's children/items array.",
        "6. Arguments are POSITIONAL (order matters, not names). Write `SomeComp([children], \"row\", \"l\")` NOT `SomeComp([children], direction: \"row\", gap: \"l\")` — colon syntax is NOT supported and silently breaks",
        "7. Optional arguments can be omitted from the end",
    };
    int rule = 8;
    auto numbered = [&rule](std::string_view body) { return std::to_string(rule++) + ". " + std::string(body); };
    if (flags.bindings) {
        lines.push_back(numbered(
            "Declare mutable state with `$varName = defaultValue`. Components marked with `$binding` can read/write these. Undeclared $variables are auto-created with null default."));
    }
    if (flags.supportsExpressions) {
        lines.push_back(numbered("String concatenation: `\"text\" + $var + \"more\"`"));
        lines.push_back(numbered("Dot member access: `query.field` reads a field; on arrays it extracts that field from every element"));
        lines.push_back(numbered("Index access: `arr[0]`, `data[index]`"));
        lines.push_back(numbered("Arithmetic operators: +, -, *, /, % (work on numbers; + is string concat when either side is a string)"));
        lines.push_back(numbered("Comparison: ==, !=, >, <, >=, <="));
        lines.push_back(numbered("Logical: &&, ||, ! (prefix)"));
        lines.push_back(numbered("Ternary: `condition ? valueIfTrue : valueIfFalse`"));
        lines.push_back(numbered("Parentheses for grouping: `(a + b) * c`"));
    }
    lines.push_back("- Strings use double quotes with backslash escaping");
    return joined(lines, "\n");
}

std::string builtinFunctionsSection(const std::vector<std::string>& custom, bool toolCalls) {
    std::vector<std::string> lines;
    for (const BuiltinLine& b : kBuiltinFunctions) lines.push_back(functionLine(b));
    for (const std::string& c : custom) lines.push_back(c);
    std::string out =
        "## Built-in Functions\n"
        "\n"
        "Data functions prefixed with `@` to distinguish from components. These are the ONLY functions available — do NOT invent new ones.\n"
        "Use @-prefixed built-in functions (@Count, @Sum, @Avg, @Min, @Max, @Round) on ";
    out += toolCalls ? "Query results" : "data";
    out += ". Do NOT hardcode computed values.\n\n";
    appendJoined(out, lines, "\n");
    out += R"OUI(

Builtins compose — output of one is input to the next:
`@Count(@Filter(data.rows, "field", "==", "val"))` for KPIs/chart values, `@Round(@Avg(data.rows.score), 1)`, `@Each(data.rows, "item", Comp(item.field))` for per-item rendering.
Array pluck: `data.rows.field` extracts a field from every row → use with @Sum, @Avg, charts, tables.

IMPORTANT @Each rule: The loop variable (e.g. "item") is ONLY available inside the @Each template expression. Always inline the template — do NOT extract it to a separate statement.
CORRECT: `list = @Each(rows, "t", Comp(t.name))`
WRONG: `item = Comp(t.name)` then `list = @Each(rows, "t", item)`, because t is undefined in item.)OUI";
    return out;
}

constexpr std::string_view kQuerySection = R"OUI(## Query — Live Data Fetching

Fetch data from available tools. Returns defaults instantly, swaps in real data when it arrives.

```
metrics = Query("tool_name", {arg1: value, arg2: $binding}, {defaultField: 0, defaultData: []}, refreshInterval?)
```

- First arg: tool name (string)
- Second arg: arguments object (may reference $bindings — re-fetches automatically on change)
- Third arg: default data (rendered immediately before fetch resolves)
- Fourth arg (optional): refresh interval in seconds (e.g. 30 for auto-refresh every 30s)
- Use dot access on results: metrics.totalEvents, metrics.data.day (array pluck)
- Query results must use regular identifiers: `metrics = Query(...)`, NOT `$metrics = Query(...)`
- Manual refresh: `Button("Refresh", Action([@Run(query1), @Run(query2)]), "secondary")` — re-fetches the listed queries
- Refresh all queries: create Action with @Run for each query)OUI";

constexpr std::string_view kMutationSection = R"OUI(## Mutation — Write Operations

Execute state-changing tool calls (create, update, delete). Unlike Query (auto-fetches on render), Mutation fires only on button click via Action.

```
result = Mutation("tool_name", {arg1: $binding, arg2: "value"})
```

- First arg: tool name (string)
- Second arg: arguments object (evaluated with current $binding values at click time)
- result.status: "idle" | "loading" | "success" | "error"
- result.data: tool response on success
- result.error: error message on failure
- Mutation results use regular identifiers: `result = Mutation(...)`, NOT `$result`
- Show loading state: `result.status == "loading" ? TextContent("Saving...") : null`)OUI";

std::string actionSection(const Flags& flags, const std::vector<std::string>& custom) {
    std::vector<std::string> stepLines;
    for (const BuiltinLine* s : builtinSteps(flags)) stepLines.push_back("- " + functionLine(*s));
    for (const std::string& c : custom) stepLines.push_back(c);

    std::vector<std::string> examples;
    if (flags.toolCalls) {
        examples.emplace_back(R"OUI(Example — mutation + refresh + reset (PREFERRED pattern):
```
$binding = "default"
result = Mutation("tool_name", {field: $binding})
data = Query("tool_name", {}, {rows: []})
onSubmit = Action([@Run(result), @Run(data), @Reset($binding)])
```)OUI");
    }
    examples.emplace_back(R"OUI(Example — simple nav:
```
viewBtn = Button("View", @OpenUrl("https://example.com"))
```)OUI");

    std::vector<std::string> rules = {
        "- An action can be assigned to a variable or inlined: Button(\"Go\", onSubmit) and Button(\"Go\", Action([...])) both work",
    };
    if (flags.toolCalls) {
        rules.emplace_back("- If a @Run(mutation) step fails, remaining steps are skipped (halt on failure)");
        rules.emplace_back("- @Run(queryRef) re-fetches the query (fire-and-forget, cannot fail)");
    }

    std::string out(kActionHeader);
    out += R"OUI(

An action wires a button click to operations. Pass one @-prefixed step bare, e.g. Button("Ask", @ToAssistant("Tell me more")). Put several steps in Action([...]), e.g. Button("Read", Action([@OpenUrl("https://example.com"), @ToAssistant("Summarize this page")])). Steps execute in order.
Buttons without an action automatically send their label to the assistant (equivalent to @ToAssistant(label)).

Available steps:
)OUI";
    appendJoined(out, stepLines, "\n");
    out += "\n\n";
    appendJoined(out, examples, "\n\n");
    out += "\n\n";
    appendJoined(out, rules, "\n");
    return out;
}

constexpr std::string_view kInteractiveFiltersSection = R"OUI(## Interactive Filters

To let the user filter data with a dropdown:
1. Declare a $variable with a default: `$dateRange = "14"`
2. Create a Select with name, items, and binding: `Select("dateRange", [SelectItem("7", "Last 7 days"), ...], null, null, $dateRange)`
3. Wrap in FormControl for a label: `FormControl("Date Range", Select(...))`
4. Pass $dateRange in Query args: `Query("tool", {dateRange: $dateRange}, {defaults})`
5. When the user changes the Select, $dateRange updates and the Query automatically re-fetches

FILTER WIRING RULE: If a $binding filter is visible in the UI, EVERY relevant Query MUST reference that $binding in its args. Never show a filter dropdown while hardcoding the query args.

Rules for $variables:
- $variables hold simple values (strings or numbers), NOT arrays or objects
- $variables must be bound to a Select/Input component via the value argument (last positional arg) to be interactive
- Queries must use regular identifiers (NOT $variables): `metrics = Query(...)` not `$metrics = Query(...)`
- **Auto-declare**: You do NOT need to explicitly declare $variables. If you use `$foo` without declaring it, the parser auto-creates `$foo = null`. You can still declare explicitly to set a default: `$days = "14"`

## Forms

Simple form — no $bindings needed. Field values are managed internally by the Form via the name prop:
```
contactForm = Form("contact", submitBtn, [nameField, emailField])
nameField = FormControl("Name", Input("name", "Your name", "text", {required: true}))
emailField = FormControl("Email", Input("email", "your@email.com", "email", {required: true, email: true}))
submitBtn = Button("Submit")
```

Use $bindings when you need to read field values elsewhere (in Action context, Query args, or conditionals). They are auto-declared:
```
$role = "engineer"
contactForm = Form("contact", submitBtn, [nameField, emailField, roleField])
nameField = FormControl("Name", Input("name", "Enter your name", "text", {required: true}, $name))
emailField = FormControl("Email", Input("email", "Enter your email", "email", {required: true, email: true}, $email))
roleField = FormControl("Role", Select("role", [SelectItem("engineer", "Engineer"), SelectItem("designer", "Designer"), SelectItem("pm", "PM")], null, {required: true}, $role))
submitBtn = Button("Submit")
```

For form + mutation patterns (create, refresh, reset), see the Action section example above.

IMPORTANT: Always add validation rules to form fields used with Mutations. Use OBJECT syntax: {required: true, email: true, minLength: 8}. The renderer shows error messages automatically and blocks submit when validation fails.)OUI";

constexpr std::string_view kEditModeSection = R"OUI(## Edit Mode

The runtime merges by statement name: same name = replace, new name = append.
Output ONLY statements that changed or are new. Everything else is kept automatically.

### Delete
To remove a component, re-declare its parent without that component in the parent's children array. The removed component and any statements only it referenced are automatically garbage-collected.

### Patch size guide
- Changing a title or label: 1 statement
- Adding a component: 2-3 statements (the new component + parent update)
- Removing a component: 1 statement (re-declare parent without the removed child)
- Adding a filter + wiring to query: 3-5 statements
- Restructuring into tabs: 5-10 statements

### Rules
- Reuse existing statement names exactly — do not rename
- Do NOT re-emit unchanged statements — the runtime keeps them
- A typical edit patch is 1-10 statements, not 20+
- If the existing code already satisfies the request, output only the root statement
- NEVER output the entire program as a patch. Only output what actually changes
- If you are about to output more than 10 statements, reconsider — most edits need fewer)OUI";

std::string streamingRules(const std::string& rootName, const Flags& flags) {
    std::vector<std::string> steps = {"1. `root = " + rootName + "(...)` — UI shell appears immediately"};
    if (flags.supportsExpressions) {
        steps.emplace_back("2. $variable declarations — state ready for bindings");
        if (flags.toolCalls) steps.emplace_back("3. Query statements — defaults resolve immediately so components render with data");
        const std::size_t n = steps.size();
        steps.push_back(std::to_string(n + 1) + ". Component definitions — fill in with data already available");
        steps.push_back(std::to_string(n + 2) + ". Data values — leaf content last");
    } else {
        steps.emplace_back("2. Component definitions — fill in as they stream");
        steps.emplace_back("3. Data values — leaf content last");
    }
    std::string out = R"OUI(## Hoisting & Streaming (CRITICAL)

openui-lang supports hoisting: a reference can be used BEFORE it is defined. The parser resolves all references after the full input is parsed.

During streaming, the output is re-parsed on every chunk. Undefined references are temporarily unresolved and appear once their definitions stream in. This creates a progressive top-down reveal — structure first, then data fills in.

**Recommended statement order for optimal streaming:**
)OUI";
    appendJoined(out, steps, "\n");
    out += "\n\nAlways write the root = " + rootName +
           "(...) statement first so the UI shell appears immediately, even before child data has streamed in.";
    return out;
}

constexpr std::string_view kInlineModeSection = R"OUI(## Inline Mode

You are in inline mode. You can respond in two ways:

### 1. Code response (when the user wants to CREATE or CHANGE the UI)
Wrap openui-lang code in triple-backtick fences. You can include explanatory text before/after:

Here's your dashboard:

```openui-lang
root = RootComp([header, content])
header = SomeHeader("Title")
content = SomeContent("Hello world")
```

I created a simple layout with a header.

### 2. Text-only response (when the user asks a QUESTION)
If the user asks "what is this?", "explain the chart", "how does this work", etc. — respond with plain text. Do NOT output any openui-lang code. The existing dashboard stays unchanged.

### Rules
- When the user asks for changes, output ONLY the changed/new statements in a fenced block
- When the user asks a question, respond with text only — NO code. The dashboard stays unchanged.
- The parser extracts code from fences automatically. Text outside fences is shown as chat.)OUI";

constexpr std::string_view kToolWorkflowSection = R"OUI(## Data Workflow

When tools are available, follow this workflow:
1. FIRST: Call the most relevant tool to inspect the real data shape before generating code
2. Use Query() for READ operations (data that should stay live) — NEVER hardcode tool results as literal arrays or objects
3. Use Mutation() for WRITE operations (create, update, delete) — triggered by button clicks via @Run(mutationRef)
4. Use the real data from step 1 as condensed Query defaults (3-5 rows) so the UI renders immediately
5. Use @-prefixed builtins (@Count, @Filter, @Sort, @Sum) on Query results for KPIs and aggregations — the runtime evaluates these live on every refresh
6. Hardcoded arrays are ONLY for static display data (labels, options) where no tool exists

WRONG — you called a tool and got data back, but you inlined the results:
```
openCount = 2
item1 = SomeComp("first item title")
item2 = SomeComp("second item title")
list = SomeList([item1, item2])
chart = SomeChart(["A", "B"], [12, 8])
```
This is static — it shows stale data and won't update. Creating item1, item2, item3... manually is ALWAYS wrong when a tool exists.

RIGHT — use Query() for live data, Mutation() for writes, @builtins to derive values:
```
data = Query("tool_name", {}, {rows: []})
openCount = @Count(@Filter(data.rows, "field", "==", "value"))
list = @Each(data.rows, "item", SomeComp(item.title, item.field))
createResult = Mutation("create_tool", {title: $title})
submitBtn = Button("Create", Action([@Run(createResult), @Run(data), @Reset($title)]))
```
Everything derives from the Query — when data refreshes, the entire dashboard updates automatically.)OUI";

std::string importantRules(const std::string& rootName, const Flags& flags) {
    std::vector<std::string> verifyLines = {
        "1. root = " + rootName + "(...) is the FIRST line (for optimal streaming).",
        "2. Every referenced name is defined. Every defined name (other than root) is reachable from root.",
    };
    if (flags.toolCalls) verifyLines.emplace_back("3. Every Query result is referenced by at least one component.");
    if (flags.bindings) {
        verifyLines.push_back(std::string(flags.toolCalls ? "4" : "3") + ". Every $binding appears in at least one component or expression.");
    }
    if (flags.toolCalls && flags.bindings) verifyLines.emplace_back("5. Every visible filter $binding appears in at least one Query args object.");
    std::string out =
        "## Important Rules\n"
        "- Choose components that best represent the content (tables for comparisons, charts for trends, forms for input, etc.)\n"
        "\n"
        "## Final Verification\n"
        "Before finishing, walk your output and verifyLines:\n";
    appendJoined(out, verifyLines, "\n");
    return out;
}

// ─── Tools ─────────────────────────────────────────────────────────────────

// jsonSchemaTypeStr(): a tool argument or result type.
std::string jsonSchemaTypeStr(const Value& schema) {
    const Value* type = get(schema, "type");
    const std::string t = type && type->isString() ? type->asString() : std::string();
    if (t == "string") {
        const Value* enumVals = get(schema, "enum");
        if (truthy(enumVals)) {
            std::vector<std::string> alts;
            for (const Value& v : itemsOf(enumVals)) alts.push_back("\"" + js::toString(v) + "\"");
            return joined(alts, " | ");
        }
        return "string";
    }
    if (t == "number" || t == "integer") return "number";
    if (t == "boolean") return "boolean";
    if (t == "array") {
        const Value* items = get(schema, "items");
        if (truthy(items)) return jsonSchemaTypeStr(*items) + "[]";
        return "any[]";
    }
    if (t == "object") {
        const Value* props = get(schema, "properties");
        if (truthy(props) && !entriesOf(props).empty()) {
            const Value* required = get(schema, "required");
            std::vector<std::string> fields;
            for (const auto& [k, v] : entriesOf(props)) {
                fields.push_back(k + (includes(required, k) ? "" : "?") + ": " + jsonSchemaTypeStr(v));
            }
            return "{" + joined(fields, ", ") + "}";
        }
        return "object";
    }
    return "any";
}

// defaultForSchema(): the minimal Query default for a tool's output schema.
Value defaultForSchema(const Value& schema) {
    const Value* type = get(schema, "type");
    const std::string t = type && type->isString() ? type->asString() : std::string();
    if (t == "string") return Value("");
    if (t == "number" || t == "integer") return Value(0);
    if (t == "boolean") return Value(false);
    if (t == "array") return Value(Array());
    if (t == "object") {
        const Value* props = get(schema, "properties");
        Object result;
        if (truthy(props)) {
            for (const auto& [k, v] : entriesOf(props)) result.set(k, defaultForSchema(v));
        }
        return Value(std::move(result));
    }
    return Value();
}

std::string renderToolSignature(const Value& tool) {
    std::string args;
    if (const Value* input = get(tool, "inputSchema"); truthy(input)) {
        const Value* props = get(*input, "properties");
        const Value* required = get(*input, "required");
        if (truthy(props) && !entriesOf(props).empty()) {
            std::vector<std::string> parts;
            for (const auto& [k, v] : entriesOf(props)) {
                parts.push_back(k + (includes(required, k) ? "" : "?") + ": " + jsonSchemaTypeStr(v));
            }
            args = joined(parts, ", ");
        }
    }
    std::string returnType;
    if (const Value* output = get(tool, "outputSchema"); truthy(output)) returnType = " → " + jsonSchemaTypeStr(*output);
    std::string line = "- " + text(get(tool, "name")) + "(" + args + ")" + returnType;
    if (const Value* d = get(tool, "description"); truthy(d)) line += "\n  " + js::toString(*d);
    return line;
}

std::string renderToolsSection(const Array& tools) {
    std::vector<std::string> lines;
    std::vector<const Value*> specTools;
    std::vector<std::string> stringTools;
    for (const Value& tool : tools) {
        if (tool.isString()) {
            stringTools.push_back(tool.asString());
        } else {
            specTools.push_back(&tool);
        }
    }
    lines.emplace_back("## Available Tools");
    lines.emplace_back("");
    lines.emplace_back(
        "Use these with Query() for read operations or Mutation() for write operations. The LLM decides which is appropriate based on the tool's purpose.");
    lines.emplace_back("");
    for (const std::string& t : stringTools) lines.push_back("- " + t);
    for (const Value* t : specTools) lines.push_back(renderToolSignature(*t));

    std::vector<const Value*> withOutput;
    for (const Value* t : specTools) {
        if (truthy(get(*t, "outputSchema"))) withOutput.push_back(t);
    }
    if (!withOutput.empty()) {
        lines.emplace_back("");
        lines.emplace_back("### Default values for Query results");
        lines.emplace_back("");
        lines.emplace_back("Use these shapes as minimal Query defaults:");
        for (const Value* t : withOutput) {
            lines.push_back("- " + text(get(*t, "name")) + ": `" + json::write(defaultForSchema(*get(*t, "outputSchema"))) + "`");
        }
    }
    lines.emplace_back("");
    lines.emplace_back(
        "CRITICAL: Use ONLY the tools listed above in Query() and Mutation() calls. Do NOT invent or guess tool names. If the user asks for functionality that doesn't match any available tool, use realistic mock data instead of fabricating a tool call.");
    return joined(lines, "\n");
}

// ─── Component signatures ──────────────────────────────────────────────────

// formatSig(): `signature — description`; without a description, the signature alone.
std::string formatSig(const Value& comp) {
    const Value* d = get(comp, "description");
    if (truthy(d)) return text(get(comp, "signature")) + " — " + js::toString(*d);
    const Value* sig = get(comp, "signature");
    return sig ? joinPart(*sig) : std::string();
}

std::string componentSignatures(const Object& spec, const Flags& flags) {
    const Value* componentsValue = spec.find("components");
    const auto components = entriesOf(componentsValue);
    std::vector<std::string> lines = {
        "## Component Signatures",
        "",
        "Arguments marked with ? are optional. Sub-components can be inline or referenced; prefer references for better streaming.",
    };
    if (flags.usesActionExpression) {
        std::vector<std::string> allSteps;
        for (const BuiltinLine* s : builtinSteps(flags)) allSteps.push_back("@" + std::string(s->name));
        for (const auto& entry : entriesOf(spec.find("actions"))) allSteps.push_back("@" + entry.first);
        lines.push_back("Props typed `ActionExpression` accept one @step, or Action([@steps...]) for several. See the Action section for available steps (" +
                        joined(allSteps, ", ") + ").");
        bool restricted = false;
        for (const auto& entry : components) restricted = restricted || hasRestrictedSlot(get(entry.second, "signature"));
        if (restricted) lines.emplace_back("Props typed like `@OpenUrl | @ToAssistant` accept only the steps listed.");
    }
    bool usesBindings = flags.bindings;
    for (const auto& entry : components) usesBindings = usesBindings || signatureIncludes(get(entry.second, "signature"), "$binding");
    if (usesBindings) lines.emplace_back("Props marked `$binding<type>` accept a `$variable` reference for two-way binding.");

    const Value* groups = spec.find("componentGroups");
    if (groups && groups->isArray() && !groups->asArray().empty()) {
        std::vector<std::string> grouped;
        auto isGrouped = [&grouped](const std::string& n) {
            for (const std::string& g : grouped) {
                if (g == n) return true;
            }
            return false;
        };
        for (const Value& group : groups->asArray()) {
            lines.emplace_back("");
            lines.push_back("### " + text(get(group, "name")));
            for (const Value& nameValue : itemsOf(get(group, "components"))) {
                const std::string name = js::toString(nameValue);
                if (isGrouped(name)) continue;
                const Value* comp = componentsValue ? get(*componentsValue, name) : nullptr;
                if (!truthy(comp)) continue;
                grouped.push_back(name);
                lines.push_back(formatSig(*comp));
            }
            const Value* notes = get(group, "notes");
            if (hasLength(notes) && notes->isArray()) {
                for (const Value& note : notes->asArray()) lines.push_back(joinPart(note));
            }
        }
        std::vector<const Object::Entry*> ungrouped;
        for (const auto& entry : components) {
            if (!isGrouped(entry.first)) ungrouped.push_back(&entry);
        }
        if (!ungrouped.empty()) {
            lines.emplace_back("");
            lines.emplace_back("### Other");
            for (const Object::Entry* entry : ungrouped) lines.push_back(formatSig(entry->second));
        }
    } else {
        lines.emplace_back("");
        for (const auto& entry : components) lines.push_back(formatSig(entry.second));
    }
    return joined(lines, "\n");
}

// ─── Assembly (generatePrompt) ─────────────────────────────────────────────

std::string generatePrompt(const Object& spec) {
    const Value* rootValue = spec.find("root");
    const std::string rootName = nullish(rootValue) ? std::string("Root") : js::toString(*rootValue);
    const Value* tools = spec.find("tools");
    const bool hasTools = hasLength(tools);

    Flags flags;
    flags.toolCalls = flag(spec.find("toolCalls"), hasTools);
    flags.bindings = flag(spec.find("bindings"), flags.toolCalls);
    flags.supportsExpressions = flags.toolCalls || flags.bindings;
    for (const auto& entry : entriesOf(spec.find("components"))) {
        const Value* sig = get(entry.second, "signature");
        if (signatureIncludes(sig, "ActionExpression") || hasRestrictedSlot(sig)) flags.usesActionExpression = true;
    }

    std::vector<std::string> parts;
    const Value* preamble = spec.find("preamble");
    parts.push_back(nullish(preamble) ? std::string(kPreamble) : js::toString(*preamble));
    parts.emplace_back("");
    parts.push_back(syntaxRules(rootName, flags));
    parts.emplace_back("");
    parts.push_back(componentSignatures(spec, flags));

    std::vector<std::string> customFunctions;
    for (const auto& entry : entriesOf(spec.find("functions"))) customFunctions.push_back(functionLine(entry.second));
    if (flag(spec.find("builtinFunctions"), flags.supportsExpressions)) {
        parts.emplace_back("");
        parts.push_back(builtinFunctionsSection(customFunctions, flags.toolCalls));
    } else if (!customFunctions.empty()) {
        parts.emplace_back("");
        parts.push_back("## Built-in Functions\n\n" + joined(customFunctions, "\n"));
    }

    if (flags.toolCalls) {
        parts.emplace_back("");
        parts.emplace_back(kQuerySection);
        parts.emplace_back("");
        parts.emplace_back(kMutationSection);
    }

    std::vector<std::string> customActions;
    for (const auto& entry : entriesOf(spec.find("actions"))) customActions.push_back("- " + functionLine(entry.second));
    if (flags.usesActionExpression) {
        parts.emplace_back("");
        parts.push_back(actionSection(flags, customActions));
    } else if (!customActions.empty()) {
        parts.emplace_back("");
        parts.push_back(std::string(kActionHeader) +
                        "\n\nPass one step, or Action([...]) with several steps, as a button's action.\n\nAvailable steps:\n" +
                        joined(customActions, "\n"));
    }

    if (flags.toolCalls && flags.bindings) {
        parts.emplace_back("");
        parts.emplace_back(kInteractiveFiltersSection);
    }
    if (flags.toolCalls) {
        parts.emplace_back("");
        parts.emplace_back(kToolWorkflowSection);
    }
    if (hasTools && tools->isArray()) {
        parts.emplace_back("");
        parts.push_back(renderToolsSection(tools->asArray()));
    }

    parts.emplace_back("");
    parts.push_back(streamingRules(rootName, flags));

    std::vector<const Value*> allExamples;
    for (const Value& ex : itemsOf(spec.find("examples"))) allExamples.push_back(&ex);
    for (const Value& ex : itemsOf(spec.find("toolExamples"))) allExamples.push_back(&ex);
    if (!allExamples.empty()) {
        parts.emplace_back("");
        parts.emplace_back("## Examples");
        parts.emplace_back("");
        for (const Value* ex : allExamples) {
            parts.push_back(joinPart(*ex));
            parts.emplace_back("");
        }
    }

    if (truthy(spec.find("editMode"))) {
        parts.emplace_back("");
        parts.emplace_back(kEditModeSection);
    }
    if (truthy(spec.find("inlineMode"))) {
        parts.emplace_back("");
        parts.emplace_back(kInlineModeSection);
    }

    parts.push_back(importantRules(rootName, flags));

    const Value* rules = spec.find("additionalRules");
    if (hasLength(rules) && rules->isArray()) {
        parts.emplace_back("");
        for (const Value& rule : rules->asArray()) parts.push_back("- " + js::toString(rule));
    }
    return joined(parts, "\n");
}

Value stringList(const std::vector<std::string>& items) {
    Array out;
    out.reserve(items.size());
    for (const std::string& s : items) out.emplace_back(s);
    return Value(std::move(out));
}

std::optional<std::vector<std::string>> readStringList(const Value* v) {
    if (!v || !v->isArray()) return std::nullopt;
    std::vector<std::string> out;
    for (const Value& item : v->asArray()) {
        if (!item.isString()) return std::nullopt;
        out.push_back(item.asString());
    }
    return out;
}

// ─── validateChatLibrary ───────────────────────────────────────────────────

bool isPlainObject(const Value* v) { return v && v->isObject(); }

// REF_PATTERN = /^#\/\$defs\/(.+)$/ ('.' stops at line terminators)
bool refName(const std::string& ref, std::string& name) {
    constexpr std::string_view prefix = "#/$defs/";
    if (ref.compare(0, prefix.size(), prefix) != 0 || ref.size() == prefix.size()) return false;
    name = ref.substr(prefix.size());
    std::size_t pos = 0;
    while (pos < name.size()) {
        const char32_t c = js::decodeUtf8(name, pos);
        if (c == U'\n' || c == U'\r' || c == U'\u2028' || c == U'\u2029') return false;
    }
    return true;
}

bool hasName(const std::vector<std::string>& names, const std::string& n) {
    for (const std::string& s : names) {
        if (s == n) return true;
    }
    return false;
}

void collectRefIssues(const Value* node, const std::string& path, const std::vector<std::string>& defNames, std::vector<LibraryIssue>& issues) {
    if (!node) return;
    if (node->isArray()) {
        const Array& items = node->asArray();
        for (std::size_t i = 0; i < items.size(); ++i) collectRefIssues(&items[i], path + "/" + std::to_string(i), defNames, issues);
        return;
    }
    if (!node->isObject()) return;
    if (const Value* ref = node->find("$ref"); ref && ref->isString()) {
        std::string name;
        if (!refName(ref->asString(), name) || !hasName(defNames, name)) {
            issues.push_back({"unresolved-ref",
                              "Unresolvable $ref \"" + ref->asString() + "\" at " + path +
                                  " — refs must be \"#/$defs/<name>\" pointing at a component in $defs.",
                              path});
        }
    }
    for (const auto& [key, value] : node->asObject()) {
        if (key == "$ref") continue;
        collectRefIssues(&value, path + "/" + key, defNames, issues);
    }
}

std::optional<Object> pickCloudPromptOptions(const Value* options) {
    if (!options || !js::truthy(*options)) return std::nullopt;
    Object picked;
    for (const char* key : {"examples", "preamble", "additionalRules"}) {
        if (const Value* v = get(*options, key); truthy(v)) picked.set(key, *v);
    }
    if (picked.empty()) return std::nullopt;
    return picked;
}

}  // namespace

// ─── Public API ────────────────────────────────────────────────────────────

Value toolSpec(std::string name, std::string description, Value inputSchema, Value outputSchema) {
    Object tool;
    tool.set("name", Value(std::move(name)));
    if (!description.empty()) tool.set("description", Value(std::move(description)));
    tool.set("inputSchema", std::move(inputSchema));
    tool.set("outputSchema", std::move(outputSchema));
    return Value(std::move(tool));
}

PromptOptions PromptOptions::fromJson(const Value& options) {
    PromptOptions out;
    auto readBool = [&options](const char* key, std::optional<bool>& slot) {
        if (const Value* v = get(options, key); v && v->isBool()) slot = v->asBool();
    };
    readBool("toolCalls", out.toolCalls);
    readBool("bindings", out.bindings);
    readBool("builtinFunctions", out.builtinFunctions);
    readBool("editMode", out.editMode);
    readBool("inlineMode", out.inlineMode);
    if (const Value* v = get(options, "tools"); v && v->isArray()) out.tools = v->asArray();
    if (const Value* v = get(options, "preamble"); v && v->isString()) out.preamble = v->asString();
    out.examples = readStringList(get(options, "examples"));
    out.toolExamples = readStringList(get(options, "toolExamples"));
    out.additionalRules = readStringList(get(options, "additionalRules"));
    return out;
}

Value PromptOptions::toJson() const {
    Object o;
    if (preamble) o.set("preamble", Value(*preamble));
    if (additionalRules) o.set("additionalRules", stringList(*additionalRules));
    if (examples) o.set("examples", stringList(*examples));
    if (toolExamples) o.set("toolExamples", stringList(*toolExamples));
    if (tools) o.set("tools", Value(*tools));
    if (editMode) o.set("editMode", Value(*editMode));
    if (inlineMode) o.set("inlineMode", Value(*inlineMode));
    if (toolCalls) o.set("toolCalls", Value(*toolCalls));
    if (bindings) o.set("bindings", Value(*bindings));
    if (builtinFunctions) o.set("builtinFunctions", Value(*builtinFunctions));
    return Value(std::move(o));
}

std::string generateSystemPrompt(const Value& librarySpec, const Value& promptOptions) {
    Object merged = librarySpec.isObject() ? librarySpec.asObject() : Object();
    if (promptOptions.isObject()) {
        for (const auto& [key, value] : promptOptions.asObject()) merged.set(key, value);
    }
    return generatePrompt(merged);
}

std::string generateSystemPrompt(const Value& librarySpec, const PromptOptions& options) {
    return generateSystemPrompt(librarySpec, options.toJson());
}

std::vector<LibraryIssue> validateChatLibrary(const Value& library) {
    std::vector<LibraryIssue> issues;
    if (!library.isObject()) return {{"invalid-shape", "chatLibrary must be an object.", ""}};
    const Value* root = library.find("root");
    const Value* schema = library.find("schema");
    const Value* groups = library.find("componentGroups");
    if (root && !root->isUndefined() && (!root->isString() || root->asString().empty())) {
        issues.push_back({"invalid-shape", "chatLibrary.root, when present, must be a non-empty string.", "root"});
    }
    if (!isPlainObject(schema)) {
        issues.push_back({"invalid-shape", "chatLibrary.schema must be an object with a $defs map of component schemas.", "schema"});
        return issues;
    }
    const Value* defs = schema->find("$defs");
    if (!isPlainObject(defs) || defs->asObject().empty()) {
        issues.push_back({"invalid-shape", "chatLibrary.schema.$defs must be a non-empty object keyed by component name.", "schema/$defs"});
        return issues;
    }
    std::vector<std::string> defNames;
    for (const auto& entry : defs->asObject()) defNames.push_back(entry.first);
    if (root && root->isString() && !root->asString().empty() && !hasName(defNames, root->asString())) {
        issues.push_back({"root-not-found",
                          "Root component \"" + root->asString() + "\" was not found in schema.$defs. Available components: " +
                              joined(defNames, ", ") + ".",
                          "root"});
    }
    for (const auto& [name, def] : defs->asObject()) {
        const std::string defPath = "$defs/" + name;
        if (!def.isObject()) {
            issues.push_back({"invalid-shape", defPath + " must be an object component schema.", defPath});
            continue;
        }
        const Value* properties = def.find("properties");
        if (properties && !properties->isUndefined() && !properties->isObject()) {
            issues.push_back({"invalid-shape", defPath + "/properties must be an object.", defPath + "/properties"});
        }
        const Value* required = def.find("required");
        if (required && !required->isUndefined()) {
            bool valid = required->isArray();
            if (valid) {
                for (const Value& r : required->asArray()) valid = valid && r.isString();
            }
            if (!valid) {
                issues.push_back({"invalid-required", defPath + "/required must be an array of property names.", defPath + "/required"});
            } else {
                for (const Value& r : required->asArray()) {
                    if (properties && properties->isObject() && properties->find(r.asString())) continue;
                    issues.push_back({"invalid-required",
                                      defPath + " lists required property \"" + r.asString() + "\" that is not in properties.",
                                      defPath + "/required"});
                }
            }
        }
        collectRefIssues(properties, defPath + "/properties", defNames, issues);
    }
    for (const Value& group : itemsOf(groups)) {
        const Value* gname = get(group, "name");
        const Value* comps = get(group, "components");
        if (!group.isObject() || !gname || !gname->isString() || !comps || !comps->isArray()) {
            issues.push_back({"invalid-shape", "Each componentGroups entry must be {name: string, components: string[], notes?: string[]}.",
                              "componentGroups"});
            continue;
        }
        for (const Value& comp : comps->asArray()) {
            if (comp.isString() && hasName(defNames, comp.asString())) continue;
            issues.push_back({"unknown-group-component",
                              "Component group \"" + gname->asString() + "\" references unknown component \"" + js::toString(comp) + "\".",
                              "componentGroups"});
        }
    }
    return issues;
}

PromptResult generateCloudConfig(const Value* library, const Value& promptOptions, const std::string& instructions) {
    constexpr std::string_view kMarker = "]]>openui:config\n";
    Object config;
    const Value* optionsValue = promptOptions.isNullish() ? nullptr : &promptOptions;
    if (library && js::truthy(*library)) {
        const std::vector<LibraryIssue> issues = validateChatLibrary(*library);
        if (!issues.empty()) {
            std::vector<std::string> messages;
            for (const LibraryIssue& i : issues) messages.push_back(i.message);
            return {{}, "[generateSystemPrompt] Invalid library: " + joined(messages, " ")};
        }
        Object chatLibrary;
        for (const auto& [key, value] : library->asObject()) {
            if (key != "components" && key != "promptOptions") chatLibrary.set(key, value);
        }
        const std::optional<Object> fromSpec = pickCloudPromptOptions(library->find("promptOptions"));
        const std::optional<Object> fromOption = pickCloudPromptOptions(optionsValue);
        if (fromSpec && fromOption && json::write(Value(*fromSpec)) != json::write(Value(*fromOption))) {
            return {{},
                    "[generateSystemPrompt] Different promptOptions cannot be set both inside the spec (your library's `promptOptions` export) and at the root (the `promptOptions` option). Please drop one."};
        }
        config.set("chatLibrary", Value(std::move(chatLibrary)));
        if (fromOption) {
            config.set("systemPromptOptions", Value(*fromOption));
        } else if (fromSpec) {
            config.set("systemPromptOptions", Value(*fromSpec));
        }
    } else {
        if (optionsValue && js::truthy(*optionsValue) && pickCloudPromptOptions(optionsValue)) {
            return {{}, "[generateSystemPrompt] promptOptions requires a library — the built-in library ignores it."};
        }
        config.set("libraryVersion", Value("0.1.0"));
    }
    std::string block(kMarker);
    block += json::write(Value(std::move(config)));
    if (!instructions.empty()) block += "\n" + instructions;
    return {std::move(block), {}};
}

PromptResult generateCloudConfig(const CloudConfigRequest& request) {
    return generateCloudConfig(request.library, request.promptOptions ? request.promptOptions->toJson() : Value(), request.instructions);
}

}  // namespace ashlar
