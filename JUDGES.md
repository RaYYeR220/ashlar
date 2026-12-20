# Review Ashlar in five minutes

## 1. See it (1 minute)

- Video: https://youtu.be/CbB3lt-5D6Q
- Screenshots: `docs/media/level/` (the demo scene), `docs/media/components/` (kitchen-sink programs mid-stream and final), `docs/media/product/` (conversation with Monid, 3D preview, Editor tab), `docs/media/primitives/` (native charts and controls, light and dark).

## 2. Run it without a key (2 minutes)

1. Download `AshlarDemo-Win64.zip` from the [latest release](https://github.com/RaYYeR220/ashlar/releases/latest), unzip, run `AshlarDemo.exe`. It starts in **Replay** mode: recorded model answers play back with their original timing, so nothing needs a key, an account or a network connection.
2. Click a suggestion chip and watch the answer build on the right-hand panel and on the screen in the room while it streams. Start with the chip that begins *Character creation screen for a fantasy RPG*.
3. Type while it streams: in the answer to the chip that begins *Character creation screen for a fantasy RPG*, the **Hero Name** field arrives first. Click into it and type a name while the class cards, the stats table and the chart stream in below it: the text and caret stay put. This replay plays at a quarter of its recorded pace so there is time to type (`"playbackSpeed": 0.25` in `unreal/AshlarDemo/Replays/hero-creation.json`; its recorded chunk times are unchanged, and every other replay plays at its recorded pace).
4. Press **New chat**, click the chip that begins *Generate a 3D lantern prop*, press **Generate** (the recorded Tripo run through Monid took 100 s; the replay plays it 12x faster, about 9 s), then press **Place in level** under the 3D preview: the model that run generated lands on the bench and lights the room.

With your own key, set a provider in Project Settings → Plugins → Ashlar (or the `THESYS_API_KEY` / `OPENAI`-compatible variables) and the same panel talks to a live model.

## 3. Check the claims against the judging criteria

| Criterion | Evidence | Reproduce |
|---|---|---|
| **Spec coverage** | All official conformance fixtures pass: <!--n:conformance.l1-->59/59<!--/n--> Level 1, <!--n:conformance.l2-->12/12<!--/n--> Level 2 (interactions), <!--n:conformance.validation-->19/19<!--/n--> validation. <!--n:coverage.components-->86/86<!--/n--> standard components rendered natively, <!--n:coverage.enums-->189/189<!--/n--> enum values exercised. System prompts byte-identical to lang-core: <!--n:prompts.passed-->847/847<!--/n-->. | `results/conformance.json`, `results/coverage.json`, `results/prompts.json`; `core/build.ps1` runs the core suites |
| **Streaming** | <!--n:diff.states-->2,805,101<!--/n--> streamed states equal `@openuidev/lang-core` 1.3.1 (<!--n:diff.mismatches-->0<!--/n--> mismatches), including real model streams with their recorded chunk boundaries. In the real Slate renderer: <!--n:streaming.recreations-->0<!--/n--> widget re-creations across <!--n:streaming.programs-->212<!--/n--> streamed programs, the streamed widget tree equals the batch-rendered tree (<!--n:streaming.mismatches-->0<!--/n--> mismatches), caret and focus survive the stream. | `results/differential.json`, `results/differential-llm.json`, `results/streaming.json`; Unreal automation `Ashlar.Renderer.Streaming`, `Ashlar.Renderer.CaretSurvivesStreaming` |
| **Code quality** | Core: dependency-free C++20, no exceptions or RTTI, builds standalone with CMake and inside Unreal unchanged; <!--n:tests.unreal-->55/55<!--/n--> Unreal automation tests; a differential harness against the reference implementation; plugin split into focused modules. | `core/README.md`, `unreal/README.md`, `tools/reference/README.md` |
| Reads OpenUI Lang | The core parses the full grammar of spec §1 and follows §2–§9. | `core/include/ashlar/` |
| Renders while streaming | Each delta is parsed incrementally (completed statements cached, the pending tail re-parsed) and reconciled into existing widgets. | `Ashlar.Renderer.Streaming` |
| Installable by others | Prebuilt plugin `Ashlar-UE5.8-Win64.zip`, unzipped into a brand-new C++ project and a brand-new Blueprint project: the plugin's tests pass in both (<!--n:install.tests-->56/56<!--/n--> and <!--n:install.bp.tests-->55/55<!--/n-->). Install steps in the README; the demo as a Shipping build (`AshlarDemo-Win64.zip`). | README → Install; `tools/package/install-test.ps1`, `results/install-test.json` |
| Best Use of Monid | Model-side discovery (`monid_discover`, `monid_inspect`) and UI-side `Query`/`Mutation` bindings to `monid_run` with `maxCost`, `Idempotency-Key`, `X-Monid-Tenant`, budget checks, failover and receipts. The three Monid conversations in the demo are recorded live: real Reddit posts, real news results, a real Tripo text-to-3D run and the GLB it made. | README → Monid; `unreal/AshlarDemo/Replays/monid-*.json` (`"monidSource": "live"`); `Ashlar.Chat.Monid.*` and `Ashlar.Chat.Live.Monid` tests |

## 4. Where to look in the code

- `core/src/parser.cpp` (batch parser and `StreamingParser`: completed statements are cached, only the pending tail is re-parsed), `core/src/statements.cpp` (statement boundaries), `core/src/materialize.cpp` (resolution and the evaluated tree), `core/src/runtime.cpp` (state, forms, queries, actions).
- `unreal/Plugins/Ashlar/Source/AshlarRenderer/Private/AshlarReconciler.cpp`: keyed reconciliation.
- `unreal/Plugins/Ashlar/Source/AshlarRenderer/Private/Views/`: one file per component family.
- `unreal/Plugins/Ashlar/Source/AshlarChat/Private/AshlarMonidTools.cpp`: the Monid tool provider.

See [CLAIMS.md](CLAIMS.md) for how each public claim is backed.
