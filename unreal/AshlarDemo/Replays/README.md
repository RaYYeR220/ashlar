# Recorded model streams

Real streamed answers, recorded from an OpenAI-compatible chat endpoint by
`tools/llm-capture` with the standard system prompt of the file's library. They let the demo play
a generation without a key or a network: push `chunks[i]` into the runtime at `deltaTimesMs[i]`
and the panel builds exactly as it did live, with the model's own token boundaries and pacing.

The `game-*` and `pg-*` files stream to a program with no error and a rendered root in the reference
oracle (`@openuidev/lang-core` 1.3.1).

| File | Library | Model | Shows |
| --- | --- | --- | --- |
| `game-lantern-forge.json` | chat | claude-haiku-5-5 | crafting form: material select, size radios, glow slider, Forge |
| `game-sword-compare.json` | chat | qwen-4-35b-a3b | three swords: stat table and a horizontal bar chart |
| `game-quest-log.json` | chat | claude-haiku-5-5 | quest steps, side-quest table, follow-ups |
| `game-settings.json` | chat | qwen-4-35b-a3b | settings in tabs: quality select, FOV slider, toggles |
| `game-shop.json` | chat | claude-haiku-5-5 | blacksmith price table |
| `game-inventory.json` | chat | claude-haiku-5-5 | inventory table |
| `game-leaderboard.json` | chat | claude-haiku-5-5 | arena leaderboard table and bar chart |
| `game-patch-notes.json` | chat | qwen-4-35b-a3b | patch notes in collapsible sections |
| `pg-game-loadout.json` | playground | qwen-4-35b-a3b | loadout tabs, form, stat radar, table |
| `pg-game-graphics.json` | playground | claude-haiku-5-5 | graphics settings form: selects, radios, sliders, switches |
| `game-new-game.json` | chat | qwen-4-35b-a3b | new game setup form with Start |
| `game-bestiary.json` | chat | claude-haiku-5-5 | bestiary entry: lore, drops table, weakness radar |
| `monid-reddit-pulse.json` | unreal | claude-haiku-5-5 | Monid discover + inspect, then a Query over the free Reddit API bound to a subreddit picker, a table and a chart |
| `monid-lantern-3d.json` | unreal | claude-haiku-5-5 | Monid discover (3 searches) + inspect, a text-to-3D Mutation behind Generate, ModelPreview, @PlaceInWorld |
| `monid-news-search.json` | unreal | claude-haiku-5-5 | TinyFish free web search through Monid; the free tier is rate limited and the run fails over to the regular endpoint |
| `editor-level-overview.json` | editor | claude-haiku-5-5 | editor_level_stats + editor_list_actors on the template level, a chart and a table with focus buttons (Mutation) |
| `hero-creation.json` | unreal | claude-haiku-5-5 | character creation: a hero name input first, then class option cards, a stats table and a bar chart; no tool calls. Plays at a quarter of its recorded pace (`playbackSpeed` 0.25) so there is time to type into the name field while the rest streams in |

The `monid-*`, `editor-*` and `hero-creation` files are whole conversation turns recorded by the plugin
(`Ashlar.Capture`, `-AshlarEditorCapture`) with the system prompt the plugin builds. Their Monid
run responses are samples (`"monidSource": "sample"`, written by `tools/replays/monid_samples.py`
to the shapes of Monid's API reference) because no Monid key was available when they were
recorded; discovery results in their tool rounds are real public-catalog responses.

## Format

One JSON object per file:

| Field | Meaning |
| --- | --- |
| `id` | `<promptId>__<model>` |
| `promptId`, `user` | the prompt and the user message that was sent |
| `history` | earlier turns sent before `user` (`[]` here: every replay is a first turn) |
| `library` | `chat` (`spec/libraries/openui-chat.spec.json`, root `Card`) or `playground` (`spec/libraries/openui-playground.spec.json`, root `Stack`) |
| `systemPromptHash` | SHA-256 of the system prompt; the prompt itself is `tools/llm-capture/system-prompts/<library>-<first 12 hex>.txt` |
| `model`, `responseModel`, `responseId` | model requested, model the endpoint reported, completion id |
| `params` | `max_tokens`, `temperature`, `reasoning_effort` |
| `chunks` | every non-empty `choices[0].delta.content` of the SSE stream, in order, unchanged; joined they are the program text |
| `deltaTimesMs` | for each chunk, milliseconds from sending the request to receiving that chunk (same length as `chunks`) |
| `ttftMs`, `totalMs` | first chunk, end of stream, from sending the request |
| `sseEvents`, `reasoningChunks` | SSE `data:` events received, deltas that carried only reasoning text (0: reasoning was off) |
| `finishReason`, `usage`, `costUsd` | as the endpoint reported them; cost from its list prices |
| `capturedAt`, `error` | ISO time of the capture; `null` when the stream ended cleanly |
| `toolRounds` | plugin captures: `[{atMs, calls: [{id, name, arguments}], results, summaries}]`, the model's tool rounds before the answer (`atMs` from the start of the turn) |
| `monid` | `[{method, path, provider?, endpoint?, input?, status, delayMs, body}]`: Monid HTTP exchanges replayed for the program's runs (matched by endpoint, then input) |
| `monidSource` | `live` (recorded) or `sample` |
| `after` | the replay this one follows (answers only right after that answer) |
| `order` | suggestion order (lower first; negative hides it) |
| `playbackSpeed` | playback speed of this replay, multiplied with the player's (1 when absent); `deltaTimesMs` stay as recorded |

Several chunks can share a timestamp: the endpoint sent their events in one network read.
