# Claims and their evidence

Every public statement about Ashlar, tagged by how it is backed:

- **REPRODUCIBLE**: a script in this repository recomputes it; the output is committed under `results/`.
- **VERIFIED-LIVE**: observed against a live service; the recording or log is committed.
- **SAMPLE**: shown in the demo with sample data, labelled as such in the UI and in the files.
- **NOT CLAIMED**: things we deliberately do not claim.

| Claim | Tier | Evidence | Reproduce with |
|---|---|---|---|
| Passes all official OpenUI Lang conformance fixtures (<!--n:conformance.l1-->59/59<!--/n--> L1, <!--n:conformance.l2-->12/12<!--/n--> L2, <!--n:conformance.validation-->19/19<!--/n--> validation) | REPRODUCIBLE | `results/conformance.json` | `core/build/Release/ashlar-conformance` |
| <!--n:diff.states-->2,805,101<!--/n--> streamed states identical to `@openuidev/lang-core` 1.3.1 | REPRODUCIBLE | `results/differential.json`, `results/differential-llm.json` | `tools/reference` (`npm run corpus`), then `ashlar-diff` |
| System prompts byte-identical to lang-core (<!--n:prompts.passed-->847/847<!--/n-->) | REPRODUCIBLE | `results/prompts.json` | `npm run prompts` in `tools/reference`, then `ashlar-prompts` |
| <!--n:coverage.components-->86/86<!--/n--> standard components render natively | REPRODUCIBLE | `results/coverage.json` | Unreal automation `Ashlar.Renderer.Coverage` |
| 0 widget re-creations while streaming; streamed tree equals batch tree | REPRODUCIBLE | `results/streaming.json` | `Ashlar.Renderer.Streaming` |
| Caret, text and focus survive streaming | REPRODUCIBLE | automation test | `Ashlar.Renderer.CaretSurvivesStreaming` |
| Text stays inside its cards at every chunk of a stream | REPRODUCIBLE | automation test (a Slate frame after every chunk of the kitchen sinks and the replays) | `Ashlar.Renderer.TextStaysInCardsWhileStreaming` |
| Real model streams, replayed with their recorded chunk boundaries, match the reference with 0 mismatches | VERIFIED-LIVE | `tools/llm-capture/out/captures/`, `results/llm-capture.json` (<!--n:capture.calls-->144<!--/n--> calls, <!--n:capture.valid-->87.5%<!--/n--> of answers with no errors at all) | `tools/llm-capture` with your own key |
| The demo conversations are real model output | VERIFIED-LIVE | `unreal/AshlarDemo/Replays/*.json` (model, timing and chunks as received) | `Ashlar.Capture` console command |
| Monid discovery and inspect in the demo conversations | VERIFIED-LIVE | Monid's ranked `discover/endpoints` and `inspect` answers in the tool rounds of `unreal/AshlarDemo/Replays/monid-*.json` | `Ashlar.Capture` with `MONID_API_KEY` set |
| Monid **runs** in the demo conversations: real Reddit posts (`sft /free/reddit/subreddit-posts`, 3 runs, $0), real news results (`tinyfish /free/search`, $0), a real text-to-3D model (`tripo /text-to-model/h-series`, $0.20, 202 then 54 polls over 100 s) | VERIFIED-LIVE | `"monidSource": "live"`; every run and poll as Monid answered (run ids, cost, status, provider status) in `monid` of those files; `Ashlar.Chat.Monid.LiveReplays` plays each one back through the client | `Ashlar.Capture`, `Ashlar.Pick`, `Ashlar.CaptureSave` with `MONID_API_KEY` set |
| The plugin against the live API: inspect and a free run, with `maxCost`, `Idempotency-Key`, `X-Monid-Tenant` and a receipt | VERIFIED-LIVE | `Ashlar.Chat.Live.Monid` in `results/unreal-tests.json` | `unreal/test.ps1` with `MONID_API_KEY` set (skipped without) |
| The lantern placed in the demo level is the model that run generated | VERIFIED-LIVE | `assets` in `monid-lantern-3d.json`: the generated GLB (49 MB, 1.48M triangles) reduced to 40k triangles by Tripo's own `/model/convert-advanced` (a second Monid run, $0.10), with both run ids, sizes and SHA-256. The file ships in `AshlarDemo-Win64.zip`, not in git (Tripo and Monid terms, not MIT) | `tools/replays/localize_assets.py` |
| Failover from a rate-limited free tier to the regular endpoint | REPRODUCIBLE | scripted Monid responses, `Ashlar.Chat.Monid.Failover`; no recorded conversation shows one (the live news search did not hit the limit) | Unreal automation |
| Reference deviations from spec §4 (streaming vs batch) | REPRODUCIBLE | `core/README.md` → Known spec deviations, with minimal programs | `npm run summarize` in `tools/reference` |

**NOT CLAIMED**

- Platforms other than Windows (Win64).
- Pixel-identical output to the React components; Ashlar follows their tokens and layout rules natively, it does not render HTML.
- Exact ICU collation in `@Sort` for scripts outside Latin, Greek and Cyrillic.
- That text-to-3D takes seconds: the lantern replay plays its recorded 100 s Tripo run (54 polls) 12x faster, about 9 s (`"monidPlaybackSpeed": 12` in `monid-lantern-3d.json`); live it takes as long as Tripo does.
- That every model answer is valid OpenUI Lang: invalid statements are dropped as the spec requires and reported back to the model.
