# Ashlar core

A C++20 port of `@openuidev/lang-core` 1.3: the OpenUI Lang parser, streaming parser,
evaluator, state store, queries and mutations, actions runtime, form validation, edit merge,
serializer, system prompt generation and library authoring. It has no dependencies, builds without exceptions or RTTI, and is the layer
the Unreal Engine (Slate) renderer sits on. The public API is host-agnostic: nothing in it
knows about a UI toolkit.

The port follows lang-core stage for stage (fence and comment stripping, implicit closing,
lexer, statement splitter, Pratt parser, materializer with schema validation, evaluator,
renderer runtime) and is checked two ways: against the official conformance fixtures, and
against lang-core itself on a corpus of 1.9 million streamed states.

## Results

| Check | Result | Source |
| --- | --- | --- |
| Conformance, Level 1 (program cases: batch, streamed, merged, roundtrip) | **59 / 59** | `results/conformance.json` |
| Conformance, Level 2 (`interactions.json` replayed on a mounted runtime) | **12 / 12** | `results/conformance.json` |
| Validation sub-cases (`state/005-validation-rules`) | **19 / 19** | `results/conformance.json` |
| Differential vs lang-core 1.3.1 on the react-ui 0.20.7 libraries (84 chat, 82 playground components): 11,092 streams, 1,883,289 summaries (every streamed state, `final`, `batch`) | **0 mismatches** | `results/differential.json` |
| System prompts, cloud config blocks and authored LibrarySpecs vs lang-core 1.3.1: 393 records (286 prompts: 8 libraries × 32-41 option sets, the standard libraries' official prompt options included; 85 cloud blocks incl. 24 rejections; 5 specs built in code, JSON Schema included; 17 definitions `createLibrary`/`extend` reject) | **847 / 847 byte-identical** | `results/prompts.json` |
| Unit tests (JS number/string semantics, loose equality, collation incl. 4,000 ICU-sorted pairs, lexer, JSON, memoization, node keys, query and mutation lifecycle, render errors, reference behaviours, library authoring, a wrong-type sweep: every prop and argument of every component in the three libraries given ~40 wrongly typed values, then rendered, actions triggered, bindings written, validated, serialized; 15,101 runs in Release, sampled in Debug; nothing may abort) | 190 / 190 | `ashlar-unit-tests` |

Every Level 1 program case is checked as a batch parse and again streamed one character at a
time (streaming must equal parsing); streaming cases also run their own `chunks.json`.

The differential runner compares **byte for byte** after canonicalization (keys in code point
order, errors sorted by statement id, code, source, component, path, severity; `unresolved`
and `orphans` as sorted sets), exactly the form `tools/reference/src/summary.mjs` writes. With
no mismatches there is nothing to set aside as a collation difference; the runner would count
those separately (records calling `@Sort` on non-ASCII text).

Benchmark (`results/bench.json`, Release, chat library, one code point per chunk; each
chunk's fastest time over 7 streams, since the build machine was shared and loaded):

| Program | Chunks | Parse µs/chunk (median / p99) | Render µs/chunk (median / p99) | Whole stream, parse | Whole stream, render |
| --- | ---: | ---: | ---: | ---: | ---: |
| `dashboard.oui` | 1,877 | 24 / 43 | 63 / 140 | 44 ms | 120 ms |
| `signup.oui` | 1,617 | 21 / 37 | 27 / 87 | 32 ms | 64 ms |
| `tickets.oui` | 1,245 | 20 / 36 | 47 / 73 | 23 ms | 51 ms |

"Parse" is `StreamingParser::push`; "render" is `Runtime::render` (parse, evaluate, and the
keyed node index with change flags), what a renderer pays per chunk. Each push tokenizes and
parses only the pending tail; completed statements are parsed once and cached. Resolving
references and validating against the schema then runs over the whole program on every push,
as in lang-core.

## Build and test

Requirements: MSVC 14.44 (VS 2022), CMake 3.20+, Ninja.

```powershell
core\build.ps1            # Release + Debug; ctest in both (unit, conformance, diff sample, diff smoke, prompts); bench
core\build.ps1 -Large     # also replay the full reference corpus (tools/reference/out/large)
core\build.ps1 -NoTests   # build only
```

`ctest --test-dir core/build/Release` runs the same five tests. The smoke test feeds the
differential runner a corpus with one deliberately wrong record and expects it to be caught.

The executables land in `core/build/<Config>/`:

| Executable | What it does |
| --- | --- |
| `ashlar-conformance [--fixtures dir] [--case filter] [-v]` | Runs `spec/fixtures/1.0`, prints a table, writes `results/conformance.json` |
| `ashlar-diff [--large \| --corpus file-or-dir[,...]] [--out file] [--show N] [--expect N]` | Replays reference JSONL corpora, writes `results/differential.json` (`--large`) or `results/differential-sample.json` |
| `ashlar-bench [--repeat N]` | Streams `tests/data/bench/*.oui`, writes `results/bench.json` |
| `ashlar-prompts [--corpus file] [--show N]` | Replays `tools/reference/out/prompts.jsonl` (prompts, cloud blocks, authored specs, rejected definitions), writes `results/prompts.json` |
| `ashlar-unit-tests` | Unit tests |

Every public class and function is marked `ASHLAR_API` (`include/ashlar/export.h`), empty by
default; a shared-library build (an Unreal module that other modules link) defines it as its
export/import macro.

The library is compiled with the flags an Unreal module uses: `/W4 /WX /we4456 /we4457
/we4458 /we4459 /EHs-c- /GR- /D_HAS_EXCEPTIONS=0`. No `throw`/`try`, no `dynamic_cast` or
`typeid`, no `<iostream>` or `<regex>`, no global mutable state, no static locals with
constructors, no threads, and no identifiers Unreal defines as macros (`check`, `verify`,
`min`, `max`, ...). Every public header compiles on its own (the `ashlar_header_check`
target builds one translation unit per header). The only code built with exceptions is the
optional `ashlar_regex_std` library (`src/regex_std.cpp`), the default `pattern` engine for
standalone builds; Unreal injects its own `RegexEngine`.

## Layout

| Path | Contents |
| --- | --- |
| `include/ashlar/ashlar.h` | Umbrella header |
| `include/ashlar/export.h` | `ASHLAR_API` |
| `include/ashlar/value.h`, `json.h`, `js.h` | Values, JSON, and the ECMAScript semantics the spec requires (Number::toString, ToNumber, IsLooselyEqual, `localeCompare`) |
| `include/ashlar/library.h` | `Library::fromSpecJson`: components, positional props, bindable props, functions, actions |
| `include/ashlar/parser.h` | `parse()`, `StreamingParser`, `ParseResult` |
| `include/ashlar/evaluator.h` | `evaluate()`, `evaluateRoot()`, `EvalEnv` |
| `include/ashlar/runtime.h`, `render_tree.h` | The renderer runtime and the keyed render tree |
| `include/ashlar/store.h`, `query_manager.h`, `tools.h` | State store, queries and mutations, the host's tools |
| `include/ashlar/validation.h` | Validation rules, `FormValidator`, the `RegexEngine` hook |
| `include/ashlar/merge.h`, `serialize.h`, `message.h`, `summary.h` | Edit merge, serializer, message protocol, canonical summary |
| `include/ashlar/prompt.h` | `generateSystemPrompt`, `PromptOptions`, `generateCloudConfig`, `validateChatLibrary` |
| `include/ashlar/authoring.h` | `Schema`, `LibraryBuilder`, `AuthoredLibrary` (create, extend, toSpec, prompt, toLibrary) |
| `src/` | Implementation, one concern per file: `lexer`, `statements` (boundaries, implicit closing), `preprocess` (fences, comments), `expressions`, `materialize`, `schema_check`, `parser` (entry, statement cache), `builtins`, `evaluator`, `collation`, ... |
| `tools/` | Conformance, differential and benchmark runners |
| `tests/` | Unit tests; `tests/data/` holds the benchmark programs and a smoke corpus |

## Using it

```cpp
#include <ashlar/ashlar.h>

auto lib = ashlar::Library::fromSpecJson(chatSpecJson).library;   // shared_ptr<Library>
lib->setFunction("Upper", [](const ashlar::Object& args) {        // a library's custom function
    return ashlar::FunctionResult::success(ashlar::Value("..."));
});

ashlar::ToolMap tools;                                             // or your own ToolProvider
tools.set("list_tickets", [](const ashlar::Value& args, ashlar::ToolCompletion done) {
    startRequest(args, [done](ashlar::Value rows) { done(ashlar::ToolResult::ok(rows)); });
});

ashlar::RuntimeOptions options;
options.tools = &tools;
options.callbacks.onAction = [](const ashlar::ActionEvent& e) { /* e.type, e.params, e.formState */ };
options.callbacks.onError = [](const ashlar::ErrorList& errors) { /* section 8.3 objects */ };
ashlar::Runtime runtime(lib, options);
runtime.subscribe([&] { needsRender = true; });   // store or query changed: render again later

// While the model streams: pass the whole text so far.
const ashlar::RenderTree& tree = runtime.render(textSoFar, /*isStreaming*/ true);
firstFrame ? runtime.mount() : runtime.commit();
for (const ashlar::RenderNode& node : tree.nodes) {
    if (node.added || node.selfChanged) rebuildWidget(node.key, *node.element);  // keyed reconciliation
}
for (const std::string& gone : tree.removed) destroyWidget(gone);
```

What a Slate renderer uses:

- **Feeding text**: `Runtime::render(text, isStreaming)` with the full response so far; it
  diffs the text internally, so completed statements are never parsed again. When the model
  finishes, render with `isStreaming = false`: queries run, errors are reported. Then
  `mount()` once and `commit()` after every render. `isStreaming()` tells components to
  disable interaction. (Without a runtime: `StreamingParser::push/end/reset`, or `parse()`.)
- **Keeping a node**: `RenderNode::element` points into the tree and dangles after the next
  render. `RenderNode::snapshot` (`shared_ptr<const NodeSnapshot>`) is owned and immutable:
  `key`, `element` (a `Value` of kind Element sharing the tree's payload), `childKeys`, and
  the checked readers `typeName()`, `props()`, `prop(name)`. A widget keeps it across frames;
  a node that did not change keeps the previous render's snapshot (same pointer).
- **Reading model data**: props and arguments are whatever the model wrote. `asString()`,
  `asArray()`, ... are unchecked (the kind must be known; on a mismatch the process aborts,
  since nothing can throw). On model data use the checked forms: `asStringPtr()`,
  `asArrayPtr()`, `asObjectPtr()`, `asElementPtr()`, `asActionPtr()`, `asBindingPtr()`,
  `asExprPtr()`, `getIf<T>()` (null on a mismatch), `asStringOr(fallback)`,
  `asStringViewOr(fallback)`, `asNumberOr(fallback)`, `asBoolOr(fallback)`. The core itself
  only uses the unchecked forms after a kind check or on data it built.
- **The tree**: `RenderTree::root` is the evaluated element tree (`Element{typeName,
  statementId, componentId, props}`); props are plain values, `ActionPlan` for actions and
  `Binding` for two-way bindings. `RenderTree::nodes` lists every element in pre-order with a
  stable `key` (parent key + prop path + component id, e.g. `root/children[1]:root.0`),
  parent/children indexes, and `added`, `changed` (subtree renders differently) and
  `selfChanged` (own props changed, children compared by key) against the previous render;
  `removed` lists keys that disappeared. `revision` increases when anything changed, and a
  render with unchanged inputs returns the same tree without evaluating again.
- **Bindings**: a bindable prop holding a `$variable` is a `Binding`; read it with
  `bindingValue(binding)` and write user input with `writeBinding(binding, value)`.
- **Form fields**: `setFieldValue(formName, componentType, name, value)` and
  `fieldValue(formName, name)` store `{value, componentType}` under the form (or page-level
  when `formName` is empty); `applyDefault` persists a component's default once streaming is
  over. `FormValidator` with `parseStructuredRules(rulesProp)` validates fields.
- **Actions**: `triggerAction(label, formName, actionProp)` runs a plan in order (`@Set`,
  `@Reset`, `@Run` with mutations awaited and a failure stopping the plan, `@ToAssistant`,
  `@OpenUrl`, custom actions) and delivers `ActionEvent{type, params, humanFriendlyMessage,
  formState, formName}` to `onAction`, with form state read when each step runs.
- **Tools**: implement `ToolProvider::callTool(name, args, done)` and call `done` on the game
  thread, now or later (`ToolResult::ok`, `NotFound`, `Error`, `McpError`). Completions that
  arrive during a runtime call are deferred to its end, like promise continuations. Query
  refresh timers: call `tick(nowMs)`; `nextTimer()` says when one is due.
- **Errors**: `onError` gets the section 8.3 error list (parser, runtime, query, mutation,
  render), never the same list twice, an empty list on recovery. Report a widget that failed
  to build with `setRenderError(nodeKey, component, message)`.

### A library authored in code, its prompt and its cloud config

```cpp
using ashlar::Schema;
const Schema vec3 = Schema::object({{"x", Schema::number()}, {"y", Schema::number()}, {"z", Schema::number()}})
                        .named("Vec3");                                  // tagSchemaId: `Vec3` in signatures and $defs
auto built = ashlar::LibraryBuilder()
    .component("Stack", "A column.", {{"children", Schema::array(Schema::unionOf(
        {Schema::component("Viewport"), Schema::component("Slider")}))}}, "Layout")
    .component("Viewport", "Renders a 3D asset.", {
        {"asset", Schema::string()},
        {"at", vec3.optional()},
        {"onPick", Schema::unionOf({Schema::actionRef("Focus"), Schema::actionRef("OpenUrl")}).optional()}}, "Scene")
    .component("Slider", "A number on a track.", {
        {"name", Schema::string()},
        {"value", Schema::number().withDefault(0).bindable()}}, "Scene")  // value?: $binding<number>
    .function("Distance", "Distance between two points.", {{"a", vec3}, {"b", vec3}}, Schema::number())
    .action("Focus", "Move the camera to an actor.", {{"target", Schema::string().optional()}})
    .groupNotes("Scene", {"- One viewport per screen."})
    .root("Stack").id("scene")
    .build();                                     // {library, error}: error where createLibrary throws
const ashlar::AuthoredLibrary& lib = *built.library;

ashlar::PromptOptions options;                    // every lang-core option; unset ones take its defaults
options.tools = ashlar::Array{ashlar::Value("list_actors")};
options.editMode = true;
std::string systemPrompt = lib.prompt(options);   // == library.prompt(options) in lang-core
ashlar::Value spec = lib.toSpec();                // == library.toSpec(), JSON Schema included
std::string specJson = lib.toSpecJson();          // JSON.stringify(spec, null, 2): prompt.spec.json
auto runtimeLibrary = lib.toLibrary();            // for Runtime / parse()

// A LibrarySpec read from disk works the same way:
std::string prompt2 = ashlar::generateSystemPrompt(spec, options);
// OpenUI Gateway cloud mode: the `]]>openui:config` system message
ashlar::PromptResult cloud = ashlar::generateCloudConfig({&spec, std::nullopt, "Answer briefly."});

// lib.extend({add: [{component, slots: {"Stack"}}], overrides, remove, functions, actions})
ashlar::LibraryExtension ext;
ext.add.push_back({{"Light", "A light.", {{"kind", Schema::enumOf({"point", "spot"})}}}, std::vector<std::string>{"Stack"}});
auto extended = lib.extend(ext);                  // Stack(children: (Viewport | Slider | Light)[])
```

The prompt, the spec JSON and every `extend` or `createLibrary` error message are byte for byte
what lang-core writes for the same library defined with zod (`tools/reference/src/prompts.mjs`
builds each corpus library both ways). That includes the JSON Schema details zod decides:
`$defs` in first-visit order, a `tagSchemaId` name that collides with a component or another
type staying inline, `extend` dropping the `$defs` name of a type it had to rebuild, a function
written against a component that `extend` later replaced keeping the old one inline, bare type
unions compacted to `type: [...]`.

## Known differences from the TypeScript reference

The port reproduces lang-core's observable behaviour, including where lang-core departs from
the spec prose (next section). Where the C++ port itself differs:

- **`@Sort` collation.** lang-core compares strings with ICU's `localeCompare`. Ashlar has no
  ICU; `src/collation.cpp` approximates the root/en-US collation with three levels: base
  character (whitespace < ASCII punctuation in ICU root order, listed below < other symbols
  < digits < Latin letters < Greek < Cyrillic < other scripts by code point), then accents
  (Latin-1 and Latin Extended-A decompose to base letter plus accent; combining marks
  U+0300..U+036F add one; ß, æ, œ, ĳ expand), then case (lowercase first). Against Node 24 /
  ICU 77 (`localeCompare(b, "en-US")`) it agrees on all 4,000 pairs of
  `tests/data/collation-pairs.json` (ASCII, accented Latin, punctuation, digits, Greek,
  Cyrillic) and on 3,662 of 4,000 pairs drawn from a deliberately hard set (currency and math
  symbols, ligatures, superscripts, Latin Extended-B, CJK, emoji), where symbol order and
  other scripts differ. ICU contractions and tailorings are not reproduced. The ASCII
  punctuation order (exactly ICU's):

  ```text
  _ - , ; : ! ? . ' " ( ) [ ] { } @ * / \ & # % ` ^ + < = > | ~ $
  ```
- **Sorting inconsistent comparators.** `@Sort` replays V8's algorithm for arrays under 64
  elements (natural run + binary insertion), so even mixed numbers-and-text arrays order as in
  Node. Longer arrays use a stable merge sort, which agrees with V8 whenever the comparisons
  are consistent.
- **JavaScript objects.** Values carry `undefined` where lang-core has it (a missing field
  read in an expression), and a component instance, action plan or binding reads its lang-core
  fields under member access. Inherited JavaScript properties (`o.constructor`,
  `"s".toUpperCase`) are not modelled: they read as undefined.
- **A custom function with no implementation** evaluates to null (lang-core builds a stray
  element named after the function).
- **Serializer.** Action plans are written as action calls (`@ToAssistant("Hi")`,
  `Action([...])`) and bindings as their `$name`, so an evaluated tree parses back to the same
  tree; lang-core writes them as object literals.
- **Out of scope here:** OpenUI Cloud script bundles (`]]>openui:scripts`), the built-in MCP
  client (a host adapts MCP behind `ToolProvider` and reports `ToolResult::McpError`),
  telemetry.
- **Authoring covers the zod kinds libraries use:** string, number, boolean, any, enum,
  literal, array, object, union, record, optional, nullable, default, plus component refs,
  `action()`, action refs, `reactive()` (`bindable()`) and `tagSchemaId` (`named()`). Not
  modelled: checks (`.min()`, `.regex()`, `.int()`), tuples, intersections, `z.lazy`,
  discriminated unions and numeric record keys. Components refer to each other by name and a
  name the library cannot resolve is an error (lang-core would inline a component defined
  outside the library). Schemas are values: `named()` and `bindable()` return the marked type,
  where zod marks the object in place.
- **Prompts from malformed specs.** `generateSystemPrompt` reads the spec with JavaScript's
  rules (`??`, truthiness, `String()`), but where lang-core would throw (a spec without
  `components`, a group list that is not an array) it writes a prompt from what is there. Render errors are reported when `setRenderError` is called, or by the
  pending commit when a newer render is waiting (lang-core defers the same check to a
  microtask).
- **Asynchrony and lifetime.** Single-threaded: tool completions run on the host's thread,
  deferred to the end of the runtime call they arrive in. Listeners must not re-enter the
  runtime synchronously; mark the view dirty and render on the next frame. A host may destroy
  the Runtime from inside a callback (lang-core relies on the garbage collector there): every
  call that reaches host code holds the implementation until it returns.

## Known spec deviations in the reference (lang-core 1.3.1)

Ashlar reproduces these, because the reference corpus is generated by lang-core; they are
listed so they can be reported upstream.

Minimal programs (test library `spec/fixtures/1.0/library.json`, streamed one character per
chunk, then `end()`; check with `npm run summarize -- <file> --library=fixtures --chunking=chars`
in `tools/reference`):

| Program | Streamed result after `end()` | Batch `parse()` |
|---|---|---|
| `t = Text("hi"]`<br>`root = Stack([t])` | `incomplete: false` | `incomplete: true` |
| `$s = {k: 1)`<br>`root = Stack([Text("x")])` | `incomplete: false` (and `$s` is `{"k": 1, "?": null}` in both) | `incomplete: true` |
| `root = Stack([a])`<br>`a = Text("one")`<br>`root = Stack([a, b` (no final newline) | the completed `root` wins, `unresolved: []` | the later `root` wins, `unresolved: ["b"]` |

1. **Streaming does not always equal parsing** (language.md section 4). 40 of the 11,092
   corpus records carry a separate `batch` summary; two causes:
   - **Unbalanced closer completes a line while streaming** (34 records). The streaming scanner only counts bracket depth, so a statement like `$s = {k: 1)` or `Stack(]` completes at its newline; the batch parser's implicit closing matches bracket types, skips the mismatched closer, and so finds an open bracket at the end of the text: `final` has `incomplete: false`, `batch` has `incomplete: true` (the trees agree).
     - `harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#1/chars`
     - `harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#1/random-0`
     - `harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#1/random-1`
     - `harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#1/random-2`
     - `harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#1/random-3`
     - `harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#1/random-4`
     - `harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#2/chars`
     - `harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#2/random-0`
     - `harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#2/random-1`
     - `harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#2/random-2`
     - `harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#2/random-3`
     - `harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#2/random-4`
     - `harvest/packages/kotlin-lang/openui-lang/src/test/resources/lang-core/reference.mjs#1/chars`
     - `harvest/packages/kotlin-lang/openui-lang/src/test/resources/lang-core/reference.mjs#1/random-0`
     - `harvest/packages/kotlin-lang/openui-lang/src/test/resources/lang-core/reference.mjs#1/random-1`
     - `harvest/packages/kotlin-lang/openui-lang/src/test/resources/lang-core/reference.mjs#1/random-2`
     - `harvest/packages/kotlin-lang/openui-lang/src/test/resources/lang-core/reference.mjs#1/random-3`
     - `harvest/packages/kotlin-lang/openui-lang/src/test/resources/lang-core/reference.mjs#1/random-4`
     - `mutation/harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#1/0:actions/chars`
     - `mutation/harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#1/0:actions/random-0`
     - `mutation/harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#1/1:arg-count/chars`
     - `mutation/harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#1/1:arg-count/random-0`
     - `mutation/harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#2/0:builtins+long-string+wrong-names/chars`
     - `mutation/harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#2/0:builtins+long-string+wrong-names/random-0`
     - `mutation/harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#2/1:deep-nesting/chars`
     - `mutation/harvest/packages/kotlin-lang/openui-lang/src/test/kotlin/com/openui/lang/NestingLimitTest.kt#2/1:deep-nesting/random-0`
     - `mutation/harvest/packages/kotlin-lang/openui-lang/src/test/resources/lang-core/reference.mjs#1/0:actions/chars`
     - `mutation/harvest/packages/kotlin-lang/openui-lang/src/test/resources/lang-core/reference.mjs#1/0:actions/random-0`
     - `mutation/harvest/packages/swift-lang/Tests/OpenUILangTests/LangCore/streaming-reference.mjs#4/1:entry-change+deep-nesting/chars`
     - `mutation/harvest/packages/swift-lang/Tests/OpenUILangTests/LangCore/streaming-reference.mjs#4/1:entry-change+deep-nesting/random-0`
     - `mutation/fixture/entry/006-ternary-root-multiline/3:stray-tokens/chars`
     - `mutation/fixture/entry/006-ternary-root-multiline/3:stray-tokens/random-0`
     - `mutation/fixture/evaluation/006-member-pluck-and-null/4:stray-tokens/chars`
     - `mutation/fixture/evaluation/006-member-pluck-and-null/4:stray-tokens/random-0`
   - **A truncated redefinition loses to the completed statement** (6 records). When the stream ends inside a statement that redefines a completed name (`root = ""` ... `root = Stack([Stack([Fragi`), the streaming parser keeps the completed definition, because a pending statement that needed implicit closing never replaces a completed one, even at the end. A batch parse takes the later definition (language.md section 4, rule 7, and "streaming equals parsing").
     - `mutation/harvest/packages/angular-lang/src/lib/slots.spec.ts#2/1:entry-change+builtins/chars`
     - `mutation/harvest/packages/angular-lang/src/lib/slots.spec.ts#2/1:entry-change+builtins/random-0`
     - `mutation/harvest/packages/kotlin-lang/openui-compose/src/test/resources/onerror-parity/reference.mjs#3/0:entry-change/chars`
     - `mutation/harvest/packages/kotlin-lang/openui-compose/src/test/resources/onerror-parity/reference.mjs#3/0:entry-change/random-0`
     - `mutation/harvest/packages/vue-lang/src/__tests__/errorBoundary.test.ts#6/0:dup-line+entry-change+truncate/chars`
     - `mutation/harvest/packages/vue-lang/src/__tests__/errorBoundary.test.ts#6/0:dup-line+entry-change+truncate/random-0`
2. **Unresolved references inside computed arrays are kept as null** (section 2.3 says they
   are left out "in value positions and computed expressions alike"): `@Count([a, b])` with
   `b` unresolved is 2, not 1. Only arrays in value positions drop them.
3. **A nested `@Each` with the same loop variable does not shadow the outer one** (section
   3.5): the outer element is substituted into the inner template, including the inner
   `varName` argument.
4. **Member access on a component instance** returns lang-core's object fields (`type`,
   `typeName`, `props`, ...); section 3.1 says it gives null.
5. **Missing optional function arguments do not take their defaults** at runtime (section
   3.6); only absent or null *required* arguments are filled from the schema default.
6. **The `url` rule** follows `new URL()`, which accepts any absolute URL with a scheme
   (`mailto:x`, `a:b`) - section 5.4 asks for a scheme and a host. Ashlar approximates the
   WHATWG parser: special schemes (`http`, `https`, `ws`, `wss`, `ftp`) need a valid host.
7. **The previous query result is not always kept while refetching** (section 6.1). When the
   arguments change twice while the first refetch is in flight, the result shown before the
   changes is forgotten (lang-core overwrites its previous cache key), so the query shows its
   defaults until the newest fetch lands.
