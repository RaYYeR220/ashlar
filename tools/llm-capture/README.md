# Real model streams

Records real streamed answers from an OpenAI-compatible chat endpoint (Venice by default), with
every SSE delta exactly as it arrived and its arrival time. The captures feed two things:

- the differential corpus: each one becomes `tools/reference/programs/llm/<library>__<id>.oui`
  with a sidecar holding the recorded deltas, so the oracle and the C++ port are compared on what
  models actually stream, split where models actually split it;
- key-less replay in the Unreal demo: `unreal/AshlarDemo/Replays/*.json`.

```sh
# from this folder; Node 20+, uses tools/reference's node_modules (run npm install there first)
node src/capture.mjs --model=qwen-4-35b-a3b --dry-run       # calls left and worst-case cost
node src/capture.mjs --model=qwen-4-35b-a3b                  # every prompt without a capture yet
node src/capture.mjs --model=claude-haiku-5-5 --ids=game-shop,game-inventory
node src/validate.mjs [--model=<id>] [--write]               # oracle check; --write -> results/llm-capture.json
node src/export.mjs --programs --replays                     # corpus programs + Unreal replay fixtures
```

Key: `LLM_API_KEY` or `VENICE_API_KEY`, or `--key-file=<file>` with a `VENICE_API_KEY=` line (only
that line is read). Base URL: `LLM_BASE_URL`. Requests go out with `stream: true`,
`stream_options.include_usage`, `max_tokens` 1500 (the script refuses more), temperature 0.7,
reasoning off (`reasoning_effort: "none"` where the model takes it, and Venice's
`disable_thinking`), and without Venice's own system prompt.

Caps: `--budget` (USD, default 2) and `--max-calls` (default 150) hold across runs: every paid
call is appended to `out/ledger.jsonl` with its cost (from `usage` and the endpoint's list
prices), and a call is not sent when the ledger plus its worst case would pass the budget.
Failed requests are logged and never retried.

## System prompts

`generateSystemPrompt` from lang-core 1.3.1 with the library's LibrarySpec and the official
prompt options of that library (`openuiChatPromptOptions` for `chat`, `openuiPromptOptions` for
`playground`, vendored in [`data/prompt-options.json`](data/prompt-options.json) from
`@openuidev/react-ui` at thesysdev/openui@1934a26, MIT). The captures were recorded when the
vendored LibrarySpecs predated the card-block components those options use (`ContextCardBlock`,
`IconText`, `EntityList`, `OptionCards`, ...), so examples and rules that name a component the
spec lacked were left out: chat kept 1 of 5 examples and 27 of 40 rules, playground 4 of 6 and 10
of 15. The exact prompts sent are in [`system-prompts/`](system-prompts), named by library and
hash. The specs are now the react-ui 0.20.7 ones (`spec/libraries/`), which define every component
the options name, so a new capture gets the full official prompt; the recorded captures are
validated against the current specs.

## Prompts

[`prompts.json`](prompts.json): 119 asks, 89 for `chat` and 30 for `playground`: dashboards,
comparisons, forms (sign-ups, bookings, surveys), tables, every chart type, step guides, FAQs,
explainers, carousels and galleries, tabs, code answers, 22 game panels (crafting, shop,
inventory, quest log, settings, leaderboard, patch notes, loadout, HUD, ...) and 8 follow-ups that
are sent with the earlier exchange as history.

## Results

`results/llm-capture.json` (run `validate.mjs --write`). A capture is valid when the oracle's
summary after the last delta has no error, and renders when it has a root. Checked against the
current specs (react-ui 0.20.7); the answers were generated with the earlier prompts (above).

| Model | Calls | Valid | Root renders | TTFT median | Tokens/s median |
| --- | --- | --- | --- | --- | --- |
| qwen-4-35b-a3b (all prompts) | 119 | 85.7% | 99.2% | 686 ms | 257 |
| claude-haiku-5-5 (game prompts) | 22 | 95.5% | 100% | 1002 ms | 264 |
| deepseek-v4-flash-0731 (pilot) | 3 | 100% | 100% | 1003 ms | 182 |
| **all** | **144** | **87.5%** | **99.3%** | 708 ms | 259 |

Spend: $0.058 for all 144 calls. Errors by capture: `type-mismatch` 14 (props of the wrong
type: chart and `Button` variants, `Slider` defaults, `ListItem` images, Carousel slides, `Table`
columns, layout arguments on `Card`/`Stack`, and one game HUD whose `Tag` icons are emoji strings,
which the 0.20.7 `Tag` takes as an `Icon` component), `null-required` 3 (two answers cut at 1500 tokens
inside a `Col`, one with an unbalanced string in a code sample), `excess-args` 2. Six answers hit
the 1500-token cap; one answered in plain Markdown (renders nothing, no error). Median: 174
deltas a call, 8 characters a delta.

### Differential

`npm run corpus -- --only=programs` in `tools/reference` turns the 144 captures into 432 programs
(each answer plus 2 mutants) and 1,562 records (per-character, 5 random chunkings, and the
`/recorded` chunking with the model's own deltas). `ashlar-diff` on that source
(`results/differential-llm.json`): 1,562 records, 921,812 states, **0 mismatches**. The 144
`/recorded` records alone: 31,258 states, 0 mismatches.

## Files

- `src/capture.mjs`: streaming client and recorder; `src/validate.mjs`: oracle check and
  statistics; `src/export.mjs`: corpus programs and replay fixtures; `src/lib.mjs`: system prompts
  and the oracle (imports `tools/reference/src`).
- `out/captures/<promptId>__<model>.json`: one capture per call (format in
  `unreal/AshlarDemo/Replays/README.md`); `out/index.jsonl`: one line per capture;
  `out/ledger.jsonl`: one line per paid call.
