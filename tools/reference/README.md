# Reference oracle

Ground truth for Ashlar's OpenUI Lang parser and evaluator. It runs OpenUI Lang programs
through the official TypeScript implementation, `@openuidev/lang-core` **1.3.1** (exact pin,
with `zod` 4.6.7), and writes the canonical summary of the result after every streamed chunk.
The C++ port reads the same chunks, prints the same summary, and diffs.

The summary is the one the official conformance runner uses
(`packages/lang-core/src/__tests__/conformance.test.ts` in thesysdev/openui, fixtures README
"How the tree is summarized"), ported line for line in [`src/summary.mjs`](src/summary.mjs) and
made deterministic. The self-check proves the port: every Level 1 conformance fixture passes.

```sh
npm install
npm run selfcheck        # 59/59 fixture cases, batch + streamed, must pass first
npm run corpus           # out/large/*.jsonl, out/sample.jsonl, out/manifest.json (~9 min, ~2.8 GB)
npm run summarize -- prog.oui --library=chat --chunking=chars --pretty
npm run verify           # every record well-formed and canonical; 1 in 50 re-streamed and compared
npm run harvest -- <path-to-openui-checkout>   # refresh data/harvested.json
npm run prompts          # out/prompts.jsonl: system prompts, cloud config blocks, authored specs (~1 s, 6.7 MB)
```

Node 20+ (generated with Node 24.13, ICU 77.1).

## Self-check

`npm run selfcheck` runs every case in `spec/fixtures/1.0` (58 program cases, 1 validation
case) and compares with `expected.json` by the fixtures README rules (`errors` as a multiset,
`unresolved`/`orphans` as sets, the rest exactly, `errorObjects` and `state` when listed,
roundtrip for `*-roundtrip-*`). Each program case is checked as a batch parse and streamed in 22
ways (its own `chunks.json` if any, one character per chunk, 20 random chunkings), each after
the stream ends: 1,280 checks. Current result: **59/59 pass**.

The vendored fixtures are LF upstream; a Windows checkout with `core.autocrlf=true` turns them
into CRLF, which changes multi-line string literals (`grammar/004`), so fixture files are read
with CRLF folded to LF.

## Record format

One JSON object per line:

```json
{"id":"fixture/streaming/001-worked-example/fixture","library":"spec/fixtures/1.0/library.json","chunks":["root = Card(..."],"states":[{...},{...}],"final":{...}}
```

| Field | Meaning |
| --- | --- |
| `id` | `<program id>/<chunking>`; chunking is `chars`, `random-<k>`, `fixture` (a fixture's own `chunks.json`) or `recorded` (a sidecar's chunks) |
| `library` | Repo-relative LibrarySpec: `spec/fixtures/1.0/library.json`, `spec/libraries/openui-chat.spec.json` or `spec/libraries/openui-playground.spec.json` |
| `chunks` | The stream, in order. Joined, they are the program text |
| `states[i]` | Summary after `push(chunks[i])` with the stream open |
| `final` | Summary after the host ends the stream (`getResult(true)`, the same as pushing the last chunk with `complete = true`) |
| `batch` | Present only when a batch parse of the joined text differs from `final` (see below) |

A summary:

```json
{"errorObjects":[{"code":"no-root","component":"Card","path":null,"severity":null,"source":"parser","statementId":"root"}],
 "errors":[{"code":"no-root","statementId":"root"}],
 "incomplete":false,"orphans":[],
 "root":{"props":{"children":[{"props":{"title":"Hi"},"type":"CardHeader"}]},"type":"Card"},
 "state":{"$q":""},"unresolved":["kpis"]}
```

- `root`: the evaluated tree, `{ "type", "props" }` per component, props that are null or
  absent left out; actions `{ "actions": [{ "action", "args" }] }`; bindings
  `{ "$binding": "$name" }`; `null` when nothing renders.
- `errors`: `{ code, statementId }` for every parser error (`meta.errors`) and every runtime error
  the evaluation reported.
- `errorObjects`: the structural fields of the section 8.3 error object for the same errors:
  `source`, `code`, `statementId`, `component`, `path`, `severity` (`message` and `hint` never).
- `unresolved`, `orphans`: names. `incomplete`: the text ended inside a string or bracket.
- `state`: the state declarations' defaults (`ParseResult.stateDeclarations`).
- If lang-core throws, the summary is `{ "exception": "parse" | "evaluate", "name": "<Error class>" }`
  (no record in the current corpus has one).

How a summary is computed, at every point: the parse result (streaming parser's current result,
or batch) is evaluated with a **fresh** state store initialized from that result's state
defaults, no query has returned (a query reference reads its evaluated defaults, a mutation
reads `{ "status": "idle", "data": null, "error": null }`), `@Upper` is the only custom function
(fixture library). Queries and mutations never run.

### Canonical form (what the C++ side must reproduce byte for byte, or compare structurally)

- **Key order:** every object's keys sorted by Unicode code point, at every depth (summary,
  props, data objects, state). Array order is kept.
- **Sets:** `unresolved` and `orphans` de-duplicated and sorted by code point.
- **Errors:** a multiset (duplicates kept), sorted by `statementId` (null first), then `code`,
  then `source`, `component`, `path`, `severity`. `errors` is in the same order as
  `errorObjects`. Absent fields are `null`, never left out.
- **Values:** JSON as `JSON.stringify` writes it. Numbers are JS doubles in shortest
  round-trip form (`1e+21`, `1e-7`, `0.5`); `-0` is written `0`; `NaN` and `±Infinity` become
  `null`; integers past 2^53 have already lost precision. `undefined` inside a data object or
  array becomes `null`. Strings: non-ASCII is raw UTF-8, control characters are `\uXXXX`
  except `\b \f \n \r \t`, and U+2028/U+2029 are escaped as `\u2028`/`\u2029` (unlike
  `JSON.stringify`) so a reader that splits lines on them, like Node's `readline`, never cuts a
  record. Split records on `\n` only.
- **Integer-like keys** sort as strings too (`"10"` before `"9"`); JavaScript objects put them
  first in numeric order, so re-serializing a parsed record in JS does not give the canonical
  text back (`src/verify.mjs` compares the canonical text instead).
- **Errors while streaming are not filtered.** lang-core reports `no-root` and other parser
  errors on every intermediate result; a renderer hides them until the stream ends, the oracle
  records them as they are.
- **`@Sort` collation:** strings compare with `localeCompare` and no locale, which follows the
  process's default ICU locale. The oracle pins it to `en-US` (ICU 77.1), so string sorts use
  ICU en-US collation (`a, b, B, é, Z`), not code point order.

### Chunking

Chunk boundaries are Unicode code point boundaries, never inside a surrogate pair: `chars` is
one code point per chunk; `random-<k>` draws chunk lengths from 1–8 (70%), 9–40 (25%) and
41–200 (5%) code points with a seeded PRNG. Program text is exact: CR, LF, BOM and every
other character are as written.

### `batch`

"Streaming equals parsing" does not hold in lang-core 1.3.1 for every input. Where the stream's
end result differs from a batch parse of the same text, the record carries both. Seen in the
corpus: a mismatched closer on an earlier line (`Stack(]` then `root = Stack([])`: streaming
reports `incomplete: false`, batch `true`), and an incomplete pending statement that redefines
a completed name (`root = "" … root = Stack([…` cut short: streaming keeps the completed
`root`, batch takes the later one). A port that matches lang-core matches `final` for the
streaming parser and `batch` (or `final` when absent) for the batch parser.

## Corpus

`npm run corpus` writes `out/large/<source>.jsonl` (gitignored), the committed sample
`out/sample.jsonl` (a deterministic selection of small records from every source) and
`out/manifest.json` (counts per source, final error codes, mutation kinds, versions).
Generation is deterministic: the same inputs give byte-identical files.

| Source | What | Chunkings |
| --- | --- | --- |
| `fixtures` | Every Level 1 fixture program (`input.oui`, `chunks.json`, and the merged program of editing cases), fixture library | `chars`, 20 random, plus `fixture` |
| `harvest` | 791 programs harvested from thesysdev/openui (docs, examples, tests in every language, benchmarks, prompts), each on the chat or playground library, whichever knows more of its components | `chars` (up to 6,000 characters), 5 random |
| `mutations` | 2 mutants of every harvested program whose components are at least half known, and 12 of every fixture program: 1–3 stacked edits from 24 kinds (below) | `chars` (up to 4,000), 1 random |
| `schema` | 220 programs per standard library, generated from its JSON Schema: every component, positional arguments in key order, children inline or as statements, bindings, actions, state, Query/Mutation, `@Each`/`@Sort`, ternaries, a few wrong enums/types/arities | `chars` (up to 4,000), 1 random |
| `programs` | Every `*.oui` in [`programs/`](programs/README.md): 144 real model answers in `programs/llm/` with their recorded deltas, plus 2 mutants each | `chars` (up to 8,000), 5 random, `recorded` |

Mutation kinds: `truncate`, `drop-line`, `dup-line`, `reorder` (forward references),
`unterminated-string` (mid-program, at the end, mid-escape), `fence` (prose around, unclosed,
two blocks, code on the opener line, inline backticks, a non-program fence first), `comments`,
`unicode` (emoji ZWJ sequences, flags, CJK, combining marks, RTL, zero-width, BOM, NBSP,
U+2028, astral letters, NUL, a non-ASCII identifier), `crlf` (all, mixed, lone CR),
`long-string` (with escapes), `numbers` (`1e21`, `-0`, `.5`, `1.`, `0x1F`, `1_000`, `5e`,
`1e400`, …), `deep-nesting` (8–64 levels of arrays/objects/components, also left unclosed),
`ternary-split` (multi-line and nested), `state-binding` (Form, Input/TextArea/Select bound to
declared or undeclared state, `@Set`/`@Reset`), `query-mutation` (`Query`/`Mutation`,
plucks, `@Run`, `$name = Query`, query cycles, inline `Query`), `builtins` (`@Each`, `@Filter`,
`@Sort`, `@Sum`, `@Avg`, `@Round`, `@Min`, `@Max`, `@First`, `@Last`, `@Abs`, `@Floor`, `@Ceil`,
`@Count`, an unknown function), `actions`, `operators`, `stray-tokens`, `prose-lines`,
`entry-change` (no root, root not a component, renamed root, ternary root), `whitespace`,
`wrong-names`, `arg-count`.

### Counts (current `out/manifest.json`)

| Source | Programs | Records | States | Size | `batch` records |
| --- | ---: | ---: | ---: | ---: | ---: |
| fixtures | 63 | 1,327 | 17,285 | 5.0 MB | 0 |
| harvest | 791 | 4,740 | 359,609 | 289.0 MB | 18 |
| mutations | 2,084 | 4,148 | 1,040,249 | 714.1 MB | 22 |
| programs | 432 | 1,562 | 918,688 | 1389.5 MB | 2 |
| schema | 440 | 877 | 443,962 | 373.8 MB | 0 |
| **total** | 3,810 | 12,654 | **2,779,793** | 2.77 GB | 42 |

Libraries: the standard LibrarySpecs from `@openuidev/react-ui` 0.20.7 (84 chat, 82 playground
components; [`spec/README.md`](../../spec/README.md)). Sample: 187 records, 1.49 MB. "Programs" counts distinct program texts (each mutant is one). No summary in the corpus is an exception.

## Prompt corpus

`npm run prompts` writes `out/prompts.jsonl` (committed): what lang-core 1.3.1 generates for the
model side, for `ashlar-prompts` to reproduce byte for byte.

| Record | Input | Output |
| --- | --- | --- |
| `{id, library, options, prompt}` | `generateSystemPrompt({ library: spec, promptOptions: options })` | the system prompt |
| `{id, library, cloud, prompt \| error}` | `generateSystemPrompt({ cloud: true, library?, promptOptions?, instructions? })` | the `]]>openui:config` block, or the message lang-core throws |
| `{id, authored, spec}` | a library built in code with zod, `createLibrary` and `library.extend()` | `JSON.stringify(library.toSpec(), null, 2)` |
| `{id, failure, error}` | a definition `createLibrary` or `extend` rejects | the error message |

Libraries: the three LibrarySpecs (`library` is the repo path), and five built in code from
[`data/prompt-libraries.json`](data/prompt-libraries.json) (`authored:<name>`): `travel` and
`named-types` are the Swift and Kotlin ports' shared fixtures (their prompts equal those
fixtures' `expected-prompt.txt`), `workshop` an Unreal-style library using every schema kind,
`workshop-extended` that library after `extend()` with every verb (slots, override, remove,
functions, actions), `bare` one without root or groups. The definitions use a small JSON schema
language (`{"t": "object", "shape": ...}`) that both sides read: the oracle turns it into zod
schemas, `ashlar-prompts` into `ashlar::Schema`. Cloud records with `libraryJson` carry their
library inline (invalid ones, for `validateChatLibrary`).

Option sets: each option on and off on its own (`toolCalls`, `bindings`, `builtinFunctions`,
`editMode`, `inlineMode`), tools as names, as ToolSpecs (every JSON Schema type the tool section
prints, integer-like property keys, no description, no output schema) and mixed, empty lists,
custom and empty `preamble`, `examples`, `toolExamples`, `additionalRules`, non-ASCII text, and
combinations (`toolCalls` without `bindings` and the reverse, everything on, everything off). A
LibrarySpec that carries its own `tools` (as the Swift and Kotlin fixtures pass it) is covered too.
The two standard libraries also get their official prompt options
([`spec/libraries/prompt-options.json`](../../spec/libraries/prompt-options.json):
`openuiChatPromptOptions`, `openuiPromptOptions`), the way the chat templates call
`generateSystemPrompt({ library, promptOptions })`: alone, examples or rules only, with tools,
edit mode, a preamble, `@openuidev/assistant-ui`'s instructions, the other library's options, and
as cloud blocks. Current: 393 records (286 prompts, 85 cloud blocks incl. 24 rejections, 5 specs,
17 rejected definitions).
Generation from a spec JSON needs nothing beyond lang-core: `generateSystemPrompt` takes the
LibrarySpec object as `library`, exactly as the CLI's `--spec` output and the Gateway use it.

## Files

- `src/summary.mjs`: the canonical summary (`evaluateResult`, `canonicalSummary`, `stringify`,
  `summarizeText`, `summarizeStream`).
- `src/library.mjs`: builds the library from a LibrarySpec JSON as the conformance runner does
  (schema for parsing; prop keys with the reactive mark on `$binding<` props for evaluation).
- `src/selfcheck.mjs`, `src/corpus.mjs`, `src/verify.mjs`, `src/cli.mjs`, `src/harvest.mjs`.
- `src/prompts.mjs` and `data/prompt-libraries.json`: the prompt corpus.
- `src/mutate.mjs`, `src/schema-gen.mjs`, `src/textutil.mjs`, `src/chunking.mjs`, `src/rng.mjs`.
- `src/env.mjs`: pins `@Sort` collation to en-US, turns lang-core telemetry off, counts
  lang-core's `[openui]` console warnings instead of printing them.
- `data/harvested.json`: the harvested programs with their source paths (MIT, thesysdev/openui).
