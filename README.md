# Ashlar

**OpenUI, native in Unreal Engine 5.8.** Ask your game or your editor a question and the answer is a real Slate screen (inventory, crafting panel, live dashboard, settings menu) built widget by widget while the model is still writing. No browser, no WebView, no JavaScript.

Every one of <!--n:diff.states-->2,805,101<!--/n--> streamed states we replayed matches OpenUI's own TypeScript parser, and all <!--n:coverage.components-->86/86<!--/n--> standard components render natively.

![Ashlar in a UE 5.8 scene](docs/media/level/hero.png)

- **Renders while it streams.** A half-written answer is already UI. Completed statements are frozen and never rebuilt, so a player can type into a field while the rest of the screen is still arriving. In <!--n:streaming.programs-->212<!--/n--> streamed programs, <!--n:streaming.recreations-->0<!--/n--> widgets were ever re-created.
- **The whole language, natively in C++.** Parser, streaming parser, evaluator, reactive state, forms and validation, queries and mutations, actions, edit merge and the system-prompt generator are a dependency-free C++20 port of `@openuidev/lang-core` 1.3. It passes every official conformance fixture: <!--n:conformance.l1-->59/59<!--/n--> Level 1, <!--n:conformance.l2-->12/12<!--/n--> Level 2 interactions, <!--n:conformance.validation-->19/19<!--/n--> validation cases.
- **Both standard libraries.** `openuiChatLibrary` (84 components) and `openuiLibrary` (82) from `@openuidev/react-ui` 0.20.7, drawn with OpenUI's own design tokens, in light and dark.
- **In the game and in the editor.** The same renderer runs as a HUD panel, on a screen inside the 3D world, and as a docked Unreal Editor tab that answers questions about the open level.
- **Live data and actions through Monid.** A generated screen can bind a table or chart to any of Monid's 4,600+ endpoints with OpenUI's own `Query`/`Mutation` statements, with a cost cap, a session budget and a receipt for every call.

> Video (1 min): https://youtu.be/CbB3lt-5D6Q

## Contents

- [Install](#install)
- [Use it](#use-it)
- [How it works](#how-it-works)
- [Proof](#proof)
- [Monid](#monid)
- [Custom components](#custom-components)
- [Honest limits](#honest-limits)
- [Repository layout](#repository-layout)

## Install

Requirements: Unreal Engine 5.8 on Windows (Win64), a Blueprint or C++ project.

**Prebuilt plugin** (no compiling the core yourself):

1. Download `Ashlar-UE5.8-Win64.zip` from the [latest release](https://github.com/RaYYeR220/ashlar/releases/latest).
2. Unzip it into your project's `Plugins/` folder, so you have `YourProject/Plugins/Ashlar/Ashlar.uplugin`.
3. Open the project and enable **Ashlar** under Edit → Plugins if it isn't already. A Blueprint project loads the prebuilt binaries; a C++ project builds the plugin along with your code (the language core ships inside it, in `Source/ThirdParty/AshlarCore`).
4. Project Settings → Plugins → Ashlar: pick a provider (OpenUI Gateway, any OpenAI-compatible endpoint, or Replay) and the name of the environment variable that holds the key.

The prebuilt zip carries no debug symbols (`.pdb`), which keeps the download small; a C++ project compiles the plugin with its own code and has symbols for it.

**From source:** `Ashlar-UE5.8-source.zip` is the same plugin without binaries, for C++ projects. In a clone, `tools/package/package-plugin.ps1` builds both zips; the included demo project `unreal/AshlarDemo/AshlarDemo.uproject` uses the plugin in place. `unreal/build.ps1` builds the demo; `core/build.ps1` builds and tests the core on its own with CMake.

**Try it without a key:** download `AshlarDemo-Win64.zip`, unzip it and run `AshlarDemo.exe` (a Shipping build of the demo level). Replay mode plays recorded model streams with their original timing (one, the character creation screen, at a quarter of its pace so there is time to type into it while it streams), so every screen in the video works offline.

The release zip is checked on its own: `tools/package/install-test.ps1` unzips it into a brand-new C++ project and a brand-new Blueprint project and runs the plugin's tests in each (in the C++ project also the C++ example below, as a test): <!--n:install.tests-->56/56<!--/n--> and <!--n:install.bp.tests-->55/55<!--/n--> passing ([`results/install-test.json`](results/install-test.json)).

## Use it

Blueprint: add an **Ashlar Widget** to any UMG layout, or drop an **Ashlar Panel Actor** into a level for a screen in the world. Then create a conversation, bind the widget and send a message:

```
Create Ashlar Conversation (Library: Chat, With Monid: true) → Bind Widget(AshlarWidget) → Send("Show my inventory sorted by weight")
```

The conversation builds the system prompt from the active library, streams each answer into the widget, turns button presses into the next user turn exactly as the OpenUI spec describes (§6.3), and feeds runtime errors back to the model (§6.2).

C++, if you bring your own model client:

```cpp
TSharedRef<SAshlarSurface> Surface = SNew(SAshlarSurface)
    .Library(EAshlarLibrary::Chat)
    .OnHostEvent_Lambda([](const FAshlarHostEvent& Event)
    {
        // continue_conversation, open_url or a custom action
    });

Surface->AppendChunk(Delta);   // for every streamed delta
Surface->EndStream();          // when the model is done
```

## How it works

```mermaid
flowchart LR
  M[Model<br/>OpenUI Gateway or any<br/>OpenAI-compatible API] -- SSE deltas --> C
  subgraph Ashlar plugin
    C[AshlarChat<br/>conversation, replay,<br/>Monid tools] --> R
    R[AshlarRenderer<br/>keyed reconciler,<br/>86 component views] --> P[AshlarRuntime<br/>Slate primitives, charts,<br/>OpenUI design tokens]
    L[AshlarLang<br/>C++20 port of lang-core:<br/>parser, evaluator, runtime] --> R
    S[AshlarScene<br/>ModelPreview, PlaceInWorld,<br/>GLB loader] --> R
  end
  R --> U[HUD panel · in-world screen · Editor tab]
```

1. **AshlarLang** parses the text so far. Completed statements are parsed once and cached; only the pending tail is re-parsed on every delta (spec §4). Evaluation, state, forms, queries and actions follow the spec and the official runtime.
2. **AshlarRenderer** walks the evaluated tree. Every element has a stable key, so the reconciler creates a widget only for new keys, updates changed props in place, re-slots children only when their order changes and removes what disappeared. That is why focus, caret and scroll position survive streaming.
3. **AshlarRuntime** draws each component natively: charts painted in `OnPaint`, markdown as rich text, form controls that keep user input, all styled from OpenUI's `react-ui` tokens converted to Slate.

## Proof

Every number below is read from `results/*.json` by `tools/readme/render.mjs`; none is typed by hand.

| What | Result | How to reproduce |
|---|---|---|
| Official conformance fixtures | <!--n:conformance.l1-->59/59<!--/n--> Level 1, <!--n:conformance.l2-->12/12<!--/n--> Level 2, <!--n:conformance.validation-->19/19<!--/n--> validation | `core/build.ps1`, or `core/build/Release/ashlar-conformance` |
| Streamed states identical to `@openuidev/lang-core` 1.3.1 | <!--n:diff.states-->2,805,101<!--/n--> states in <!--n:diff.streams-->12,654<!--/n--> streams, <!--n:diff.mismatches-->0<!--/n--> mismatches | `tools/reference` generates the corpus, `ashlar-diff` replays it |
| … of which real model streams (recorded SSE chunk boundaries) | <!--n:diff.llm.states-->921,812<!--/n--> states, 0 mismatches | `tools/llm-capture` |
| System prompts byte-identical to lang-core | <!--n:prompts.passed-->847/847<!--/n--> | `core/build/Release/ashlar-prompts` |
| Components rendered natively | <!--n:coverage.components-->86/86<!--/n--> (enum values <!--n:coverage.enums-->189/189<!--/n-->) | `results/coverage.json` |
| Widgets re-created while streaming | <!--n:streaming.recreations-->0<!--/n--> of <!--n:streaming.widgets-->1,189<!--/n--> in <!--n:streaming.programs-->212<!--/n--> programs, <!--n:streaming.chunks-->13,654<!--/n--> chunks | Unreal automation `Ashlar.Renderer.Streaming` |
| Streamed widget tree equals the batch-rendered tree | <!--n:streaming.mismatches-->0<!--/n--> mismatches | same test |
| Cost per streamed chunk | parse <!--n:bench.parse.median-->24<!--/n--> µs, reconcile <!--n:streaming.reconcile.median-->14<!--/n--> µs (median) | `ashlar-bench`, `results/streaming.json` |
| Unreal automation tests | <!--n:tests.unreal-->55/55<!--/n--> | `UnrealEditor-Cmd … -ExecCmds="Automation RunTests Ashlar;Quit"` |

The differential corpus streams every fixture one character at a time and in random chunkings, every OpenUI Lang program found in the official repository, mutations a model could produce (truncation, reordering, stray brackets, fences, unicode, CRLF), programs generated from the component schemas, and <!--n:capture.calls-->144<!--/n--> real model answers with their recorded chunk boundaries. See [JUDGES.md](JUDGES.md) for a five-minute review path and [CLAIMS.md](CLAIMS.md) for the evidence behind each claim.

**Found along the way:** the reference implementation itself does not always satisfy spec §4 ("at stream end, the result MUST equal a batch parse"). Three minimal repros are in `core/README.md` and reported upstream as [thesysdev/openui#2029](https://github.com/thesysdev/openui/issues/2029); Ashlar reproduces the reference's behaviour so the comparison stays exact.

## Monid

Monid gives an agent one key for thousands of paid data and tool endpoints. Ashlar wires it in at two levels:

- **The model finds the tool.** Before writing UI, the model can call `monid_discover` and `monid_inspect` (both free) to pick an endpoint and read its input schema and price.
- **The generated screen uses it.** The program binds data with OpenUI's own statements, for example `posts = Query("monid_run", {provider: "sft", endpoint: "/free/reddit/subreddit-posts", input: {subreddit: $sub}}, [], 300)`. Changing `$sub` in a dropdown re-runs the query; a `Mutation` behind a button generates a 3D model.

Every run carries a `maxCost` cap, an `Idempotency-Key` per user action and an `X-Monid-Tenant` per player, is checked against the session budget before it is sent, falls over once to the endpoint's free or alternative listing when it is rate limited or the provider fails, and leaves a receipt (provider, endpoint, cost, latency, run id) both in the tool result and in a cost strip under the answer.

The three Monid conversations in the demo were recorded live against `api.monid.ai` (`"monidSource": "live"` in `unreal/AshlarDemo/Replays/`), and Replay mode plays their real responses through the same client:

| Conversation | Endpoint the model chose | Live runs recorded |
|---|---|---|
| What is r/unrealengine talking about this week? | `sft /free/reddit/subreddit-posts` | 3 (one per picker option), 10 real posts each, $0, 4.9 to 14.1 s |
| Generate a 3D lantern prop | `tripo /text-to-model/h-series`, textured, chosen within the $0.25 cap from inspect's price options | 1: 202, then 54 polls, $0.20, 100 s; the model it returned (reduced to 40k triangles by Tripo) is the lantern you place on the bench |
| Unreal Engine 5.8 news | `tinyfish /free/search` | 1: 10 news results, $0, 4.8 s |

## Custom components

Describe Unreal-native components with the core's `LibraryBuilder` and merge them into a standard library; the prompt and spec JSON then include them exactly as lang-core's `extend()` would:

```cpp
using ashlar::Schema;

auto Additions = ashlar::LibraryBuilder()
    .component("ModelPreview", "An interactive 3D preview of a GLB model",
               {{"src", Schema::string()}, {"title", Schema::string().optional()}})
    .build();

// Accept ModelPreview wherever a Card accepts children.
ashlar::Value Spec = AshlarSpec::Extend(ChatSpec, *Additions.library, {{TEXT("Card"), TEXT("children")}});

Registry->Register<FModelPreviewView>(TEXT("ModelPreview"));
```

`ModelPreview` (orbitable 3D preview of a GLB loaded at runtime) and the `@PlaceInWorld` action ship with the plugin in the `AshlarScene` module.

## Honest limits

- Windows (Win64) only; other platforms are untested.
- `@Sort` approximates ICU collation; it matches Node for Latin, Greek and Cyrillic text and can differ for CJK, symbols and emoji.
- 288 of 311 component props are read; the unread ones are listed with reasons in `results/coverage.json` (for example card-block responsive hints and scatter point size).
- Form fields stay editable while a stream is arriving (the React reference disables them); actions still wait for the stream to end.
- The Monid conversations are recordings: Replay mode answers runs from them (a subreddit the picker did not record answers "no recording"), and the lantern replay plays its 100 s Tripo run 12x faster. Live runs need your own `MONID_API_KEY`.
- The lantern GLB is Tripo's 40k-triangle reduction of the 1.48M-triangle model the recorded run generated (a second Monid run, `/model/convert-advanced`); it ships in `AshlarDemo-Win64.zip` and is not in git, because generated models come under Tripo's and Monid's terms rather than MIT.
- Failover to a free tier's regular endpoint is tested with scripted responses only; none of the recorded runs was rate limited.

## Repository layout

| Path | What it is |
|---|---|
| `core/` | C++20 port of `@openuidev/lang-core`, standalone CMake build, conformance/differential/prompt/bench tools |
| `unreal/Plugins/Ashlar/` | The plugin: AshlarLang, AshlarRuntime, AshlarRenderer, AshlarChat, AshlarScene, AshlarEditor |
| `unreal/AshlarDemo/` | Demo project: workshop level, gallery, kitchen-sink programs, recorded replays |
| `spec/` | OpenUI Lang specification, official fixtures and standard library specs (vendored, MIT) |
| `tools/reference/` | TypeScript oracle on `@openuidev/lang-core` 1.3.1 that generates the differential corpus |
| `tools/llm-capture/` | Records real model streams with their chunk boundaries |
| `tools/package/` | Release packaging: the plugin zips, the install test in fresh projects, the Shipping build of the demo |
| `results/` | Machine-written results every number in this README comes from |

## License

MIT. Third-party: OpenUI specification, fixtures and design tokens (MIT, Thesys Inc.), Inter (SIL OFL 1.1), Lucide icons (ISC), cgltf (MIT). See `THIRD_PARTY_NOTICES.md`.
