# Ashlar for Unreal Engine

A native Unreal Engine 5.8 renderer for OpenUI Lang: a model streams a small UI program, and
Ashlar turns it into real Slate widgets while it streams. Every component of OpenUI's two
standard libraries (openui-chat and openui-playground from react-ui 0.20.7, 86 components) has
a native view; a keyed reconciler applies each streamed chunk in place, so a widget is built
once per node and a half-typed field keeps its text, caret and focus while the rest of the
answer arrives. Around the renderer sits the product: a conversation loop with the model (the
OpenUI Gateway, any OpenAI-compatible endpoint, or recorded replays with no key at all), Monid
as the live data and action layer of the generated UI, Unreal-native components (a 3D model
preview and placing a model in the level), and an Unreal Editor tab where the open level is a
tool. This folder holds the plugin, a demo project (the in-game assistant, a gallery and
kitchen-sink programs), and the build, screenshot and test scripts.

| In the game: Monid data bound into a table and a chart, with its receipt | A 3D prop generated through Monid, previewed and placed in the level |
|---|---|
| ![Reddit pulse through Monid's free API](../docs/media/product/chat-monid-dark.png) | ![ModelPreview and Place in level](../docs/media/product/model-preview-light.png) |
| ![TinyFish free news search through Monid, ten live results](../docs/media/product/chat-news-light.png) | ![The same, dark](../docs/media/product/model-preview-dark.png) |

The editor tab, docked next to Details, answering about the open level with its own tools:

![Ashlar tab in the Unreal Editor](../docs/media/product/editor-tab.png)

The renderer on the kitchen-sink programs:

| Finished | Mid-stream |
|---|---|
| ![Launch report](../docs/media/components/report-light.png) | ![Launch report, 38% streamed](../docs/media/components/report-stream38-light.png) |
| ![Studio dashboard (playground)](../docs/media/components/studio-dark.png) | ![Studio dashboard, 55% streamed](../docs/media/components/studio-stream55-light.png) |
| ![Trip planner](../docs/media/components/trip-dark.png) | ![Beta signup form](../docs/media/components/signup-light.png) |
| ![Studio dashboard, 480 px wide](../docs/media/components/studio-narrow-light.png) | ![Launch report, 480 px wide: card blocks in one column](../docs/media/components/report-narrow-light.png) |

The primitives on their own (`Charts` ... `Layout` pages of the gallery; `Edges` puts the charts
on data that does not fit: long and many category labels, one point, negative values):

| Light | Dark |
|---|---|
| ![Charts](../docs/media/primitives/charts-light.png) | ![Charts II](../docs/media/primitives/chartsii-dark.png) |
| ![Forms](../docs/media/primitives/forms-light.png) | ![Controls](../docs/media/primitives/controls-dark.png) |
| ![Content](../docs/media/primitives/content-light.png) | ![Layout](../docs/media/primitives/layout-dark.png) |
| ![Edges: long labels, many categories, one point, negatives](../docs/media/primitives/edges-light.png) | ![Edges, dark](../docs/media/primitives/edges-dark.png) |

## Layout

```
unreal/
  build.ps1  shot.ps1  test.ps1
  AshlarDemo/                    C++ demo project (uses ../Plugins via AdditionalPluginDirectories)
    Source/AshlarDemo/           assistant game mode (default), gallery game mode, SAshlarGallery, console commands
    Programs/                    kitchen-sink OpenUI Lang programs (every component, every enum value)
    Replays/                     recorded conversations (real model chunks, tool rounds, Monid exchanges)
  Plugins/Ashlar/
    Resources/Fonts/             Inter, JetBrains Mono (OFL); Lucide icon font + code points (ISC)
    Resources/Libraries/         openui-chat and openui-playground LibrarySpecs, official prompt options (copies of spec/libraries)
    Resources/Models/            lantern.glb, the test and sample model (tools/models/make_lantern.py)
    Content/Materials/           M_AshlarModel, the runtime model material (built by Ashlar.BuildModelMaterial)
    Source/AshlarLang/           the OpenUI Lang core (../core, compiled in place; a packaged plugin carries
                                 a copy in Source/ThirdParty/AshlarCore) + its engine bridge
    Source/AshlarRenderer/
      Public/                    registry, reconciler, view interface, SAshlarSurface, UAshlarWidget, AAshlarPanelActor
      Private/Views/             one file per component family (layout, content, media, charts, table,
                                 forms, selection, actions, disclosure, building blocks, card blocks)
      Private/Tests/             coverage, streaming harness, caret, interactions, validation, boundary
    Source/AshlarRuntime/
      Public/Theme/              tokens (generated), FAshlarStyle, style tables, paint helpers
      Public/Widgets/            Slate primitives
      Public/Charts/             chart data + pure chart math
      Public/Markdown/           markdown parser
      Public/Image/              image cache
      Public/Net/                SSE parser/client, chat client, Monid client, HTTP transport
      Private/Tests/             automation tests
    Source/AshlarChat/           conversation, replay, prompt building, tool hub, Monid tools, SAshlarChatPanel, UAshlarConversation
    Source/AshlarScene/          glTF/GLB loader (cgltf, MIT), model viewport, ModelPreview view, AAshlarModelActor, Unreal library
    Source/AshlarEditor/         editor module: the Ashlar tab, level and asset tools, model material builder
```

## Build, run, test

Requires UE 5.8 (`D:\Epic\UE_5.8\UE_5.8` by default, or set `UE_ROOT`) and Visual Studio 2022.

```powershell
./build.ps1             # AshlarDemoEditor Win64 Development
./build.ps1 -Game       # also the standalone game target
./shot.ps1              # gallery pages in light and dark -> Saved/Shots/*.png
./shot.ps1 -Pages charts,forms -Themes dark
./shot.ps1 -Renderer    # the kitchen-sink programs, finished and mid-stream (report@38, studio@55)
./shot.ps1 -Pages report~480,report+800 -ResX 1920 -ResY 1080   # framed 480px wide, scrolled 800px down
./shot.ps1 -Assistant monid,model,news   # the in-game assistant on its recorded conversations
./test.ps1              # automation tests -> ../results/unreal-tests.json, coverage.json, streaming.json
```

Packaging (`../tools/package/`): `package-plugin.ps1` writes `Ashlar-UE5.8-Win64.zip` (prebuilt
binaries and source; the release is built with `-NoSymbols`, no `.pdb` files) and `Ashlar-UE5.8-source.zip`, `install-test.ps1` installs the zip in a new C++
project and a new Blueprint-only project and runs the tests there (`results/install-test.json`),
`package-demo.ps1` makes the Shipping build of the demo, `AshlarDemo-Win64.zip`.

Run the assistant (the project's default game mode) or the gallery:

```powershell
& "$env:UE_ROOT\Engine\Binaries\Win64\UnrealEditor.exe" AshlarDemo\AshlarDemo.uproject -game -windowed -ResX=1600 -ResY=900
& "$env:UE_ROOT\Engine\Binaries\Win64\UnrealEditor.exe" AshlarDemo\AshlarDemo.uproject "/Engine/Maps/Templates/Template_Default?game=/Script/AshlarDemo.AshlarGalleryGameMode" -game -windowed
```

With no key set the assistant runs in Replay mode (labelled in its header): the suggestion
chips are prompts with a recorded answer, and anything else gets a clear "no recorded answer".
`-AshlarProvider=replay|gateway|compatible|auto` overrides the provider. In the editor, open
Window > Ashlar.

The `Report`, `Trip`, `Signup` and `Studio` pages stream the kitchen-sink programs into an
`SAshlarSurface` at about 70 tokens a second (`Replay stream`), with live reconcile counters.
Console commands: `Ashlar.Page <name|index>` (`Ashlar.Page report@40` holds a program 40% into
its stream), `Ashlar.Theme light|dark|toggle`, `Ashlar.Replay`
(chart build-in), `Ashlar.Showcase 1|0` (pinned tooltips, open menu, focused input), and
`Ashlar.ChatSmoke <base-url> <key-env-var> <model> [max-tokens]` for a live streaming check against
any OpenAI-compatible endpoint.

Tests run headless the same way the scripts do:

```powershell
UnrealEditor-Cmd.exe AshlarDemo\AshlarDemo.uproject -nullrhi -unattended -ExecCmds="Automation RunTests Ashlar;Quit"
```

## Conversations

`FAshlarConversation` (plain C++, `AshlarChat`) runs the turns; `SAshlarChatPanel` shows them,
and `UAshlarConversation` is the same for Blueprints and UMG (bind an `UAshlarWidget`, call
`Send`).

```cpp
FAshlarConversationConfig Config = FAshlarConversationConfig::FromSettings(
    AshlarUnrealLibrary::MakeProfile(),          // openui-chat + ModelPreview + @PlaceInWorld
    { TEXT("unreal") }, Replays);               // replay libraries this conversation answers from
TSharedRef<FAshlarToolHub> Tools = MakeShared<FAshlarToolHub>();
Tools->Add(Monid);                              // FAshlarMonidTools
TSharedRef<FAshlarConversation> Chat = FAshlarConversation::Create(Config, Tools);
Chat->AttachMonid(Monid);                       // receipts are attributed to turns
SNew(SAshlarChatPanel).Conversation(Chat).Monid(Monid).OnHostEvent_Lambda(...);   // custom actions
```

- **Provider.** `Auto` (default) uses the OpenUI Gateway when `THESYS_API_KEY` is set, else
  the OpenAI-compatible endpoint when its key is set (Venice by default), else Replay. In
  Gateway cloud mode the system message is the `]]>openui:config` block from the core's
  `generateCloudConfig` (the Gateway writes the prompt and Autofix validates); otherwise the
  system prompt is the core's `generateSystemPrompt` over the profile's LibrarySpec, the
  library's official prompt options (`Resources/Libraries/prompt-options.json`), the program
  tools (`PromptOptions.tools`) and the tool sets' rules.
- **Tool rounds.** Before it writes UI the model may call functions (up to `MaxToolRounds`,
  3): `tool_calls` are accumulated from the stream, run through the tool hub, and sent back as
  `tool` messages; prose written before a tool call is dropped. Each call shows as a step line
  above the answer.
- **The answer** streams chunk by chunk into its own `SAshlarSurface`; earlier answers stay live.
- **Actions.** A `continue_conversation` event becomes the next user turn as prompt.md 6.3
  says: stored as `]]>openui:content` + `]]>openui:context` `["User clicked: <message>",
  formState, context]`, and sent as `<message>\ncontext and form values = <that JSON>`.
- **Errors.** The surface's error list (language.md 8.3 objects) is kept with the answer and
  sent with the next request (prompt.md 6.2).
- **Storage.** Answers are stored as `]]>openui:content?library=<id>` ... `]]>openui:end`; a
  regenerated answer appends a new content section (the last one wins); a cancelled one has no
  `end` line. The model sees the programs only.
- **Cancel, regenerate, transcript.** The transcript (JSON: stored messages, model texts,
  steps, receipts, errors, timing, the Monid budget) goes to `Saved/Ashlar/Transcripts`.

### Replay

Replays (`AshlarDemo/Replays/*.json`, format in its README) are whole assistant turns: the
model's chunks with their arrival times, the tool rounds (calls, results, summaries) and the
Monid HTTP exchanges its program made. `FAshlarReplayPlayer` plays them on the recorded clock
(times divided by `ReplaySpeed`, and by the file's own `playbackSpeed` when it has one), so the
surface gets the same chunks at the same pace as the live stream. `hero-creation` is the one
slowed replay (0.25, its recorded times unchanged): it leaves time to type into its name field
while the rest of the answer streams in. A prompt is matched to a replay exactly (normalized), then by shared words; a
replay with `after` answers only right after that replay's answer (a follow-up). Replayed Monid
runs go through the real client against the recorded exchanges (`FAshlarReplayHttpTransport`,
matched by endpoint and input), so budget, headers, polling, failover and receipts behave as
live.

`Ashlar.Capture <file> <prompt>` records a live turn into a replay (in game or editor), and
`-AshlarEditorCapture=<file>` does it from the editor's scripted screenshot. The file is saved when
the answer ends; runs made after that (a query that is still running, an option picked with
`Ashlar.Pick <value|#index>`, a button pressed) are added by `Ashlar.CaptureSave [exit]`, which waits
for Monid runs in flight. The three Monid conversations were recorded that way with
`claude-haiku-5-5` (Venice) and a Monid key, for example:

```powershell
$env:MONID_API_KEY = '...'
& $ue AshlarDemo\AshlarDemo.uproject -game -AshlarProvider=compatible -AshlarShots=..\Saved\Shots `
  -AshlarSteps="exec:Ashlar.Capture monid-reddit-pulse What is r/unrealengine talking about this week? ...;idle;wait:30;exec:Ashlar.Pick #1;wait:28;exec:Ashlar.Pick #2;wait:28;exec:Ashlar.CaptureSave exit;wait:400"
```

Their `monid` exchanges are Monid's answers as received (`"monidSource": "live"`), less a polled
run's `caller` field; files a run generated are stored in `Replays/assets/` by
`tools/replays/localize_assets.py` and served as `ashlar-replay://assets/<file>`. A replay's
`monidPlaybackSpeed` plays its exchanges and polls faster (the lantern's 100 s Tripo run, 12x).

## Monid

`FAshlarMonidTools` (`AshlarChat`) is a tool set for both callers:

| Tool | Caller | What it does |
|---|---|---|
| `monid_discover(query, tags?, limit?)` | model | ranked cards from `POST /v1/discover/endpoints` (price, tags, health, p50/p95, alternatives, free-tier limits); without a key, Monid's public catalog (`GET /public/v1/endpoints`) |
| `monid_inspect(provider, endpoint)` | model | input schema, `summary` (the output's field names), price with its tier and variant options (`priceOptions`: "Texture: $0.10 when texture=true"), health (`POST /v1/inspect`) |
| `monid_run(provider, endpoint, input, maxCost?)` | program | `Query("monid_run", ...)` binds live data (re-runs when a `$variable` in `input` changes); `Mutation("monid_run", ...)` behind `@Run` for paid actions |

A run returns `{rows, count, modelUrl?, output, receipt}`: `rows` is the first list of records in
the provider's output (what tables and charts bind to; a field holding an object of one value,
like the free social tools' `author: {handle}`, reads as that value), `modelUrl` a generated
GLB/glTF if any, `output` the provider's output unchanged. Input fields a program writes flat go
where the endpoint's schema puts them (`queryParams` for a GET search, `body` for a POST tool).
The system prompt tells the model the per-run ceiling, so it picks priced options that fit it.

- **Cost ceiling.** `maxCost` is the program's value capped by `MonidMaxCostPerCallUsd`
  (written with at most 6 decimals); an endpoint whose known per-call price is above it is
  refused before sending.
- **Budget.** The session budget (`MonidSessionBudgetUsd`) reserves each run's ceiling before
  the request leaves; a run that could exceed it is refused with the reason, and the refusal
  gets a receipt too. The header shows spent of budget with a meter.
- **Idempotency-Key** on every run: the same request in the same turn within 30 s (one user
  action, a re-render, a double click) reuses its key, so Monid returns the same run and never
  charges twice; a new request or a later action gets a new key.
- **X-Monid-Tenant**: one tenant per player (`Saved/Ashlar/player-tenant.txt`) or editor
  install, unless the settings name one; polls carry it too.
- **Async runs** (202) are polled on `GET /v1/runs/{id}` until they settle.
- **Failover.** A run that is rate limited, times out or whose provider fails (429/5xx) is
  retried once on the card's alternative (free tier and regular price share the input), and
  the receipt says `failover from <endpoint>: <reason>`. Budget refusals and requests Monid
  rejects (400 `VALIDATION_FAILED` or `MAX_COST_EXCEEDED`, 401/402/403/404) never fail over.
- **Timeouts.** Monid holds a synchronous run open until the provider answers (the free Reddit
  tools take 5 to 17 s), so `POST /v1/run` gets 90 s; discover and inspect 30 s.
- **Receipts** (provider, endpoint, cost, latency, run id, tenant, health, failover) are in the
  tool result the program reads and in the cost strip under each answer
  (`monid · sft /free/reddit/subreddit-posts · $0 · 1.1 s · run 01J...  ok`).
- **No key**: discovery uses the public catalog; runs are refused with "Monid runs need a key";
  in Replay mode runs are answered from recordings and labelled `monid · replay`.

## Unreal-native components

`AshlarUnrealLibrary::MakeProfile()` extends openui-chat with pieces authored with the core's
`LibraryBuilder`, so their signatures, JSON Schema and prompt lines are the core's own:

```
ModelPreview(src?: string, title?: string)   interactive 3D view of a GLB/glTF (drag to orbit, scroll to zoom)
@PlaceInWorld(src: string, label?: string)   host event: put the model in the level
```

`AshlarSpec::Extend` merges them into the LibrarySpec read from disk (components, groups,
actions, `$defs`) and adds `ModelPreview` to `Card(children: ...)`, in the schema union and in
the signature (checked against the core's own `extend` in a test). The core can only extend
libraries authored in code; a `AuthoredLibrary::fromSpec` would let hosts extend a spec read
from disk without this merge.

- **GLB at runtime.** `AshlarGltf::Parse` reads GLB (or glTF with data URIs) with cgltf
  (`Private/ThirdParty/cgltf`, MIT, v1.15): every mesh node in world space, positions,
  normals (computed when missing), UVs, vertex colors, PBR factors, emissive and the base color
  image decoded with ImageWrapper; converted to Unreal space like the engine's glTF importer
  (`(x, z, y) * 100`). `FAshlarModelLoader` loads http(s), local files and
  `ashlar-sample://<name>` (the plugin's `Resources/Models`) and `ashlar-replay://<path>` (a file
  stored with the replays, such as a model a recorded run generated), parses off the game thread and
  caches by URL.
- **Mesh.** `AshlarModelMesh::Build` fills a `UProceduralMeshComponent`, one section per
  primitive, with `M_AshlarModel` instances (base color texture x factor x vertex color,
  metallic, roughness, emissive).
- **Viewport.** `SAshlarModelViewport` renders the model in its own `FPreviewScene` (key light,
  sky light, a dark studio dome and floor) through a `USceneCaptureComponent2D` into a render
  target painted with rounded corners; supersampled, captured only when something changed, it
  turns slowly until touched.
- **Placing.** `AAshlarModelActor::Spawn(World, Url, Location)` loads the model and stands it on
  its lowest point. The game puts it in front of the camera; the editor puts it in front of the
  level viewport inside an undoable transaction and selects it.

## Editor tab

Window > Ashlar opens the tab docked next to Details (a layout extension of the level editor).
It hosts the same conversation over the Unreal profile, with Monid and the open level as tools
(`FAshlarEditorTools`):

| Tool | Caller | |
|---|---|---|
| `editor_list_actors(class?, nameContains?, limit?)` | model, program | rows of label, name, class, folder, x, y, z, selected, hidden |
| `editor_level_stats()` | model, program | actors, lights, static meshes, triangles, selection, rows of class counts |
| `editor_find_assets(type, nameContains?, limit?)` | model, program | asset registry rows (name, path, class) in the project, `/Ashlar` and engine shapes |
| `editor_select_actor(name)` | program (Mutation) | selects by label |
| `editor_focus_actor(name)` | program (Mutation) | selects and frames it in the viewport |

`editor-level-overview` is a recorded editor conversation (live, on the template level), so the
tab works key-less too. Scripted screenshot: `UnrealEditor.exe AshlarDemo.uproject
-AshlarEditorShot=<png> -AshlarEditorPrompt="..." -AshlarEditorShotExit`.

## Settings

Project Settings > Plugins > Ashlar (`UAshlarSettings`, `DefaultGame.ini` `[/Script/AshlarRuntime.AshlarSettings]`).
Keys are never stored: only the names of the environment variables that hold them.

| Setting | Default | |
|---|---|---|
| `Provider` | `Auto` | `Auto`, `Gateway`, `OpenAICompatible`, `Replay` (`-AshlarProvider=` overrides) |
| `EndpointBaseUrl`, `ModelId`, `ApiKeyEnvVar` | `https://api.thesys.dev/v1`, `google/gemini-4-hydrogen-free`, `THESYS_API_KEY` | OpenUI Gateway |
| `bGatewayCloudMode` | true | send the `]]>openui:config` block instead of a written prompt |
| `CompatibleBaseUrl`, `CompatibleModelId`, `CompatibleApiKeyEnvVar` | `https://api.venice.ai/api/v1`, `claude-haiku-5-5`, `VENICE_API_KEY` | any OpenAI-compatible endpoint |
| `CompatibleExtraBodyJson` | Venice: no Venice system prompt, no thinking | merged into each request body |
| `MaxTokens`, `Temperature`, `MaxToolRounds` | 1500, 0.4, 3 | |
| `StreamIdleTimeoutSeconds` | 60 | |
| `ReplayDirectory`, `ReplaySpeed` | `Replays`, 1 | relative to the project |
| `Theme` | Light | games and widgets |
| `EditorTheme` | FollowEditor | the editor tab: `FollowEditor` (dark on the editor's panel greys), `Light`, `Dark` |
| `MonidBaseUrl`, `MonidApiKeyEnvVar` | `https://api.monid.ai`, `MONID_API_KEY` | |
| `MonidTenant` | empty (one per player / editor install) | `X-Monid-Tenant` |
| `MonidSessionBudgetUsd`, `MonidMaxCostPerCallUsd` | 1.00, 0.30 | |
| `bMonidPreferFree` | true | steer discovery to Monid's free endpoints |

Console commands (chat): `Ashlar.Ask <prompt>`, `Ashlar.Capture <file> <prompt>`
(`-AshlarCaptureExit` quits after saving), `Ashlar.CaptureSave [exit]` (saves the last capture again
once its Monid runs have finished), `Ashlar.Pick <value|label|#index>` (picks an option in the first
Select of the latest answer), `Ashlar.Transcript`; editor: `Ashlar.BuildModelMaterial`.

## The language core in Unreal

`AshlarLang` compiles `core/` (the C++20 port of lang-core) without copying it.
`AshlarLang.Build.cs` adds `core/include` to the public include path and generates one
wrapper per `core/src/*.cpp` under `Private/Core/` (not checked in) that `#include`s the
original, so UBT builds the core with the module's flags: C++20, no exceptions, no RTTI,
precise floating point (the core's ECMAScript number semantics break under `/fp:fast`, the
default for game targets). `core/` stays the single source of truth and keeps building with
CMake. `regex_std.cpp` (std::regex, needs exceptions) is left out; `FAshlarRegexEngine`
implements `ashlar::RegexEngine` with ICU through `FRegexPattern`/`FRegexMatcher`.

The core marks its public API with `ASHLAR_API`; `AshlarLang` defines it as `ASHLARLANG_API`,
so in editor builds (one DLL per module) the core is exported from `AshlarLang` and other
modules link it directly (each generated wrapper includes `HAL/Platform.h` first, which
defines `DLLEXPORT`). `AshlarLang::ToFString` / `ToUtf8` convert between the core's UTF-8
strings and `FString`.

The modules stay layered: `AshlarLang` is the language, `AshlarRuntime` is plain Slate
primitives with no knowledge of the language, and `AshlarRenderer` is the only module that
knows both.

## The renderer

```
text chunks -> ashlar::Runtime::render -> RenderTree (keyed nodes, added/changed/selfChanged, removed)
            -> FAshlarReconciler::Apply -> IAshlarComponentView per node (from FAshlarComponentRegistry)
            -> SAshlarNodeHost per node (reveal, error chip) -> SAshlarSurface / UAshlarWidget / AAshlarPanelActor
```

**Registry.** `FAshlarComponentRegistry::CreateStandard()` maps every component name of both
standard libraries to a view factory. Components that draw nothing on their own (Series, Slice,
SelectItem, TabItem, Col, the card items, ...) are registered as data: their nearest widget
ancestor reads their props, and widgets below them (a tab's content, a table cell's button, a
card item's `lhs`) are handed to that ancestor as children with a path (`items[1]` then
`content[0]`).

**Views.** `IAshlarComponentView` has `Create` (once per node key), `Update` (own props changed,
or a data child's), `SetChildren` (child widgets changed in set or order), `OnStateChanged`
(the store changed: bound values live in the store, not in props), `OnStreamingChanged` and
`OnRemoved`. Views read props through checked accessors (`FAshlarProps`), never assume a kind,
and apply everything in place through the primitives' setters.

**Reconciler.** One pass over `RenderTree::nodes` per render: create views for new keys, update
nodes whose own props changed, update the widget ancestor of a changed data node, re-slot views
whose child list changed, destroy keys that left. A key never gets a second view. Two cases
the key scheme alone would lose are kept too: when a statement lands before a sibling that was
written earlier, the sibling's key shifts (`children[0]` -> `children[1]`) and the reconciler
moves its view to the new key; and a node that drops out for a chunk while streaming (a pending
statement that stops parsing) is parked and revived with its state. New nodes fade and rise in
over 160 ms (spec section 10 allows pacing the reveal). A view that fails (`Context.Fail`) is
reported through the runtime as `render-error`, keeps its last good widget, and shows a chip if
it never built; a component with no view shows an "Unknown component" chip (section 10).

**Forms and actions.** Fields resolve state like lang-core's `resolveStateField`: a `$binding`
is read and written through the runtime, otherwise the field lives under its form (or
page-level) as `{value, componentType}`. Validation follows react-lang's `useFormValidation`:
fields with rules register once the stream ends, text fields validate on blur and the others on
change, and a primary button inside a form validates the whole form before its action runs.
Errors and hints show under each field (FormControl). Buttons, list items, follow-ups, table
action cells and card blocks call `triggerAction` with react-ui's labels and contexts; actions
wait while the answer streams. One deliberate difference from react-ui: fields stay editable
while streaming (react-ui disables them), which is what makes typing during a stream possible.

**Surface.** `SAshlarSurface` owns the runtime, library, registry, reconciler and widgets:

```cpp
TSharedRef<SAshlarSurface> Surface = SNew(SAshlarSurface)
    .Library(EAshlarLibrary::Chat)                     // or .CustomLibrary(lib)
    .OnHostEvent_Lambda([](const FAshlarHostEvent& E) { /* E.Type, E.HumanFriendlyMessage, E.ParamsJson */ })
    .OnOpenUrl_Lambda([](const FString& Url) { return false; })   // links and @OpenUrl
    .AllowLaunchUrl(true);                             // else: open http(s) in the browser
Surface->AppendChunk(Delta);   // as the model streams; rendering is coalesced to once per frame
Surface->EndStream();          // queries run, actions enable, sections settle
Surface->SetToolProvider(MakeShared<MyTools>());   // Query()/Mutation(); completions marshalled to the game thread
```

`UAshlarWidget` is the same surface for UMG (`SetProgram`, `AppendChunk`, `EndStream`, `Reset`,
`Library`, `Theme`, `OnHostEvent`, `OnErrors`). `AAshlarPanelActor` puts it on a world-space
`UWidgetComponent` (1280x800 by default); the component receives hardware input, so the mouse
works on the panel when the cursor is shown; for VR controllers or a gamepad add a
`UWidgetInteractionComponent` to the pawn.

**Custom components.** Build a library with `ashlar::LibraryBuilder` (or load a LibrarySpec),
register a view per component, and pass both to the surface:

```cpp
class FGaugeView : public IAshlarComponentView
{
public:
    TSharedRef<SWidget> Create(const FAshlarNode& Node, FAshlarViewContext& Context) override
    {
        SAssignNew(Text, STextBlock);
        Update(Node, Context);
        return Text.ToSharedRef();
    }
    void Update(const FAshlarNode& Node, FAshlarViewContext& Context) override
    {
        Text->SetText(Node.Props().Text("label"));
    }
    TSharedPtr<STextBlock> Text;
};

TSharedRef<FAshlarComponentRegistry> Registry = FAshlarComponentRegistry::CreateStandard();
Registry->Register<FGaugeView>(TEXT("Gauge"));
Registry->RegisterData(TEXT("GaugeStop"));          // read by its parent, no widget
SNew(SAshlarSurface).CustomLibrary(Built.library->toLibrary()).Registry(Registry);
```

`Registry->MissingFrom(Library)` lists the components that would fall back to the diagnostic
chip. `Ashlar.Renderer.ErrorBoundaryAndCustomComponents` is a complete example.

**Icons.** react-ui names Lucide icons; the plugin bundles the Lucide icon font (ISC) with its
code points and resolves names the way react-ui does (kebab, Pascal or camel case, reordered
words, shorter prefixes, then the category's fallback icon, then `circle-dot`).

## Theme

`Public/Theme/AshlarTokens.generated.h` is generated by `tools/tokens/gen-tokens.mjs` from
react-ui's own `openui-defaults.scss`: 76 colors per theme (oklch converted to sRGB), spacing,
radii, font sizes and the text styles (weight, size, line height, letter spacing). Nothing in the
plugin copies a hex value from the theme by hand.

`FAshlarStyle` builds two complete `FSlateStyleSet`s (`AshlarLight`, `AshlarDark`) from those
tokens and keeps both registered. Widgets read colors through palette-member attributes
(`FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary)`) or resolve them while painting,
so `FAshlarStyle::SetTheme()` repaints everything in place: no widget is recreated and no focus,
caret or scroll position is lost.

In the Unreal Editor the Ashlar tab follows the editor (`EditorTheme`, default `FollowEditor`):
OpenUI's dark theme with its three surface tokens taken from the editor's own style colors
(`FStyleColors::Panel` for the canvas, `Header` for cards, `Dropdown` for menus) through
`FAshlarStyle::SetSurfaces`, so the tab sits on the same greys as Details next to it.

Registered styles include one text style per OpenUI type token (`Ashlar.Text.BodySm`,
`Ashlar.Text.HeadingMd`, ...), button styles for every variant, size and destructive state
(`Ashlar.Button.Primary.M`, `Ashlar.Button.Secondary.Destructive.S`, ...), the editable text
styles, a thin scroll bar, markdown run styles, and rounded-box brushes per radius token
(`Ashlar.Box.M`, `Ashlar.Box.Sunk.2xl`, ...). Component colors per state live in
`AshlarWidgetStyles` (button, field, tone and surface tables), mirroring the react-ui SCSS.
Inter is bundled for every weight OpenUI uses (its 560 "medium" maps to Inter Medium); code uses
JetBrains Mono.

## Primitives

Every primitive takes plain data (no dependency on the language core) and exposes setters that
update the existing widget, so a reconciler can apply streamed props without recreating anything.

| OpenUI component | Widget | Update in place |
|---|---|---|
| BarChart, HorizontalBarChart, LineChart, AreaChart, RadarChart, PieChart, RadialChart, SingleStackedBarChart, ScatterChart | `SAshlarChart` + `FAshlarChartData` | `SetData` (animates from what is shown), `SetHeight`, `SetPinnedHover` |
| TextContent, MarkDownRenderer | `SAshlarMarkdown` | `SetMarkdown` (keeps unchanged blocks, grows the last one) |
| Image, ImageBlock | `SAshlarImage`, `FAshlarImageCache` | `SetUrl` (no-op when unchanged), `SetFit`, `SetAspectRatio` |
| Input (incl. password) | `SAshlarTextInput` | `SetValue`, `SetPlaceholder`, `SetPassword`, `SetSize`, `SetError` |
| TextArea | `SAshlarTextArea` | `SetValue`, `SetPlaceholder`, `SetRows`, `SetError` |
| Select | `SAshlarSelect` | `SetOptions`, `SetValue`, `SetPlaceholder`, `SetSize`, `SetOpen` |
| DatePicker (single, range) | `SAshlarDatePicker`, `SAshlarCalendar` | `SetSelection`, `SetMode`, `SetPlaceholder` |
| Slider (continuous, discrete, range) | `SAshlarSlider` | `SetValues`, `SetRange`, `SetFormat` |
| CheckBoxGroup, RadioGroup, SwitchGroup | `SAshlarChoiceGroup` | `SetItems`, `SetSelected`, `SetVariant` |
| Button, IconButton | `SAshlarButton` | `SetText`, `SetVariant`, `SetSize`, `SetDestructive`, `SetIcon` |
| Tag, TagBlock | `SAshlarTag` | `SetText`, `SetTone`, `SetSize`, `SetIcon` |
| Callout, TextCallout | `SAshlarCallout` | `SetTitle`, `SetDescription`, `SetTone` |
| CodeBlock | `SAshlarCodeBlock` | `SetCode`, `SetLanguage` |
| Separator | `SAshlarSeparator` | `SetOrientation` |
| Tabs | `SAshlarTabs` | `SetTab(id, label, content)`, `RemoveTab`, `SetActiveTab` |
| Accordion | `SAshlarAccordion` | `SetItem(id, title, content)`, `SetOpen` |
| Steps | `SAshlarSteps` | `SetSteps` |
| Carousel | `SAshlarCarousel` | `AddItem`, `ClearItems`, `ScrollBy` |
| Modal | `SAshlarModal` | `SetOpen`, `SetTitle`, `SetContent`, `SetSize` |
| Card, CardHeader | `SAshlarCard`, `SAshlarPanel` | `SetTitle`, `SetSubtitle`, `SetContent`, `SetVariant` |
| Table | `SAshlarTable` (`SAshlarTableGrid`, `AshlarTable::ColumnWidths`) | `SetTable` (keeps the grid when the cells are the same widgets) |
| Snippet, Overview, Context, Composite and Visual card blocks | `SAshlarCardGrid` | `SetItems`, `SetMaxPerRow`, `SetGap` |

Text fields are controlled the way streaming needs: `SetValue` with the value it last received is
a no-op even if the user has typed since, so re-applying unchanged props never touches text, caret,
selection or focus; a new value is applied at once, or when the user leaves the field.

Wrapped text is measured at the width it is about to be given. Slate measures every widget before
its parent arranges it, and an auto-wrapping `STextBlock` only learns its width when it is painted,
so a block that just streamed in (or whose box narrowed because a sibling arrived) would be
measured as one line and paint its other lines over its siblings and past the edge of its card for
a frame. After each render, `SAshlarSurface` arranges its content the way paint will, hands every
width-dependent widget its width (`FAshlarLayoutWidth`: `SAshlarWrapTextBlock`, the markdown's rich
text, chart legends; wrapping rows, card grids and tables pick theirs up from the arrangement) and
measures again, before the frame is painted. A new surface width (the first frame, a resize) does
the same in paint.

Charts are painted in `OnPaint` (boxes, anti-aliased lines, triangle meshes with smoothed edges for
areas and arcs), use react-ui's default OCEAN ramp and its distribution rule, draw dashed grids,
tick labels, legends (side legend for pie and radial when there is room) and a hover tooltip, and
grow into place with a 400 ms ease-out whenever data arrives. Nothing is drawn outside the chart:
category labels follow react-ui's condensed axis (`layoutXAxisLabels`): when a category is
narrower than its label needs, only every n-th label is drawn, each label is truncated with an
ellipsis to the room up to its neighbour and kept inside the plot, and hovering the plot or a
label shows the full name in the tooltip (wrapped, never cut). Y tick labels take at most a third
of the width, legends wrap into centred rows and cut a label only when it alone is wider than the
chart, radar axis labels get the room between their anchor and the chart's edge
(`radarLabelLayout`), and a pie or radial side legend with more rows than fit scrolls.

Tables size their columns from their content the way an HTML table does, with react-ui's
`white-space: nowrap` cells: numbers (a Col of type `number`, or values that all read as numbers)
are right-aligned and never cut, `action` columns and columns of elements are as wide as their
buttons or tags, and text columns share the rest, shrinking to a 120 px minimum with an ellipsis
and the full text on hover. Past the minimums the table scrolls sideways with react-ui's column
scroll buttons. Card blocks lay out like react-ui's `CardBlockLayout`: rows of up to two or three
equal-height cards, two columns at 768 px or less (an odd last card spans both), one at 480 px.

## Network

```cpp
// Streamed chat completion (OpenUI Gateway or any OpenAI-compatible server).
FAshlarChatCallbacks Callbacks;
Callbacks.OnDelta.BindLambda([](const FString& Delta) { /* feed the parser */ });
Callbacks.OnCompleted.BindLambda([](const FAshlarChatResult& Result) { /* finish reason, usage, tool calls */ });
TSharedRef<FAshlarChatStream, ESPMode::ThreadSafe> Stream = FAshlarChatClient::FromSettings().Stream(Request, MoveTemp(Callbacks));
Stream->Cancel();
```

- `FAshlarSseParser`: incremental SSE parsing; handles lines, CRLF pairs and UTF-8 sequences split
  across reads, BOM, comments, multi-line data, `id` and `retry`.
- `FAshlarSseClient`: `IHttpRequest::SetResponseBodyReceiveStreamDelegateV2`, parsing on the HTTP
  thread, ordered delivery on the game thread, activity and total timeouts, HTTP errors with the
  server's message, `[DONE]`, cancel; the terminal callback fires exactly once.
- `FAshlarChatClient`: messages, tools and accumulated `tool_calls`, per-delta callback, usage
  (`stream_options.include_usage`), finish reason, time to first token.
- `FAshlarMonidClient`: `Discover` (`POST /v1/discover/endpoints`: tags, alternatives, offers,
  health), `BrowsePublic` (the key-less public catalog), `Inspect`, `Run` with `maxCost`,
  `Idempotency-Key`, `X-Monid-Tenant` (per client or per run), async (202) polling, typed
  `FAshlarMonidReceipt` (provider, endpoint, run id, status, cost, latency, tenant, health,
  failover) and a session budget that refuses a call before sending it when its ceiling could
  exceed what is left. It runs on `IAshlarHttpTransport`, so tests use recorded responses.

Settings: see [Settings](#settings).

## Tests

`./test.ps1` runs the `Ashlar.*` automation tests headless (<!--n:tests.unreal-->55/55<!--/n--> passing) and writes
`results/unreal-tests.json`; the renderer tests also write `results/coverage.json` and
`results/streaming.json`. Outside this repository (a packaged plugin in another project) the tests
read the copies of `spec/`, the kitchen sinks and the replays that the plugin carries in
`Resources/TestData`, and write their JSON to the project's `Saved/Ashlar/`.

| Check | Result | Source |
| --- | --- | --- |
| Components with a native view (openui-chat 84 + openui-playground 82, union) | **86 / 86** | `results/coverage.json` |
| Kitchen-sink programs, parsed by lang-core and by the core | 4 programs, 0 errors, all 86 components | `AshlarDemo/Programs/*.oui` |
| Enum values exercised by the kitchen sinks | **189 / 189** | `results/coverage.json` |
| Props read by the views while rendering the kitchen sinks | <!--n:coverage.props-->290/311<!--/n--> (the rest are listed per component, with notes) | `results/coverage.json` |
| Streamed programs (kitchen sinks in 2 chunkings, 17 recorded model streams, 187 reference sample records) | <!--n:streaming.programs-->212<!--/n--> programs, <!--n:streaming.chunks-->13,654<!--/n--> chunks | `results/streaming.json` |
| Views created again for a key that already had one | **<!--n:streaming.recreations-->0<!--/n-->** (<!--n:streaming.widgets-->1,189<!--/n--> created) | `results/streaming.json` |
| Streamed final widget tree differs from rendering the whole text at once | **0** (logical tree and Slate host tree compared) | `results/streaming.json` |
| Reconcile cost per chunk (headless Development editor) | median <!--n:streaming.reconcile.median-->14<!--/n--> µs, p99 <!--n:streaming.reconcile.p99-->694<!--/n--> µs | `results/streaming.json` |
| Level 2 conformance interactions, clicked and typed through the real widgets | **12 / 12** | `Ashlar.Renderer.FixtureInteractions` |
| Typing during a stream keeps widget, text, caret and keyboard focus | pass | `Ashlar.Renderer.CaretSurvivesStreaming` |
| Text painted outside its card at any chunk of a stream (kitchen sinks and model replays, a Slate frame after every chunk, 560 and 960 px wide) | **0** frames | `Ashlar.Renderer.TextStaysInCardsWhileStreaming` |

Two reference sample records end with a different tree in the core itself when streamed than
when parsed at once (inline call ids in a pending ternary or entry statement); the harness lists
them as `coreStreamBatchDifferences` and does not count them against the renderer, whose
widgets follow the core's tree. Six widgets in the harness are intentionally off screen (table
rows on other pages).

- `Ashlar.Renderer.Coverage`: every component of both libraries has a view; records the props each
  view reads and the enum values the kitchen sinks use.
- `Ashlar.Renderer.Streaming`: the streaming-quality harness above.
- `Ashlar.Renderer.CaretSurvivesStreaming`: focuses an Input mid-stream (in a real window), types,
  moves the caret, streams the rest (siblings arrive, the Card and Form re-slot, a chart and a long
  text grow, the header is redefined) and checks the same widget, text, caret, focus and form state.
- `Ashlar.Renderer.TextStaysInCardsWhileStreaming`: streams the kitchen sinks and the model replays
  into a surface in a window, draws one Slate frame (prepass, then paint) after every chunk, and
  checks that every text block lies inside each panel around it (cards, option cards, callouts,
  chips), measured as painted: its box, grown to the height of its text laid out at the width it
  was painted at.
- `Ashlar.Renderer.FixtureInteractions`: `spec/fixtures/1.0/**/interactions.json` replayed with
  `SButton::SimulateClick` and typing into the rendered inputs; events, state and tool calls compared.
- `Ashlar.Renderer.FormValidation`: required and email errors under the field, no event until the
  form is valid, then one event with the form state.
- `Ashlar.Renderer.ErrorBoundaryAndCustomComponents`: a library built with `LibraryBuilder`, a view
  that fails (chip, `render-error`, recovery on the same widget), an unregistered component (chip).
- `Ashlar.Renderer.KeyedMovesAndBindings`: a statement written out of order keeps its widget under
  its new key; a button opens a Modal through a `$binding`.
- `Ashlar.Renderer.LibrariesInSync`: the bundled LibrarySpecs equal `spec/libraries`.

- `Ashlar.Net.Sse.*`: split lines at every offset, split UTF-8, fields, `[DONE]`, error bodies,
  ordered delivery, HTTP error, timeout and cancel through the client.
- `Ashlar.Net.Chat.*`: delta accumulation, fragmented tool calls, usage, error chunks, request body.
- `Ashlar.Net.Monid.*`: sync run and receipt, async polling, budget refusal, rejections not
  charged, discover parsing, money units, BLOCKED runs; `LiveShapes`: inspect and run bodies as
  api.monid.ai answered them (summary, tier price options, a free run's cost and billing, the
  run timeout).
- `Ashlar.Chat.Protocol`: the 6.3 user turn (context array, `context and form values =`), stored
  messages with `library=` and `end`, last content wins after a regenerate, 6.2 error feedback,
  the prompt hash.
- `Ashlar.Chat.Conversation.TurnsAndErrorFeedback`: replayed turns, the rendered answer's errors
  sent with the next turn, an action turn playing its follow-up replay, regenerate, a prompt
  with no recording failing visibly, the transcript.
- `Ashlar.Chat.Conversation.ToolLoop`: a model that calls two `monid_discover`s in one round
  (fragmented `tool_calls`), then writes UI: request messages, tool ids, steps, replay export.
- `Ashlar.Chat.Replay.*`: timing fidelity (every chunk and tool round within one frame of its
  recorded time, at speed 1 and 2, byte-identical text), matching and follow-ups, every
  committed replay file.
- `Ashlar.Chat.Monid.*`: headers (`Idempotency-Key` reused for the same action, new for new
  input; `X-Monid-Tenant`), body (`input.body`, `maxCost` ceiling), rows and receipt in the
  result; budget refusal before sending, the per-run ceiling, no-key refusal and public catalog
  discovery; 202 + polling to a GLB `modelUrl`; failover from a rate-limited free tier to the
  regular endpoint (two receipts, the failover noted, a new key); replayed runs through the
  recorded-exchange transport; `InputRouting`: flat fields of a GET endpoint sent as
  `queryParams`, a rejected request never failing over; `LiveReplays`: every run recorded in the
  live Monid replays played back through the client (receipts, rows, the generated model stored
  with the replays, no key in any replay file).
- `Ashlar.Chat.Live.Venice`: one real answer streamed from Venice into a surface with 0 errors
  (skipped without `VENICE_API_KEY`).
- `Ashlar.Chat.Live.Monid`: inspect and one free run (`sft /free/reddit/subreddit-posts`) against
  api.monid.ai, with rows and a receipt (skipped without `MONID_API_KEY`).
- `Ashlar.Scene.*`: the lantern GLB (sections, counts, image, materials, Unreal-space bounds,
  normals; broken and truncated files rejected), the procedural mesh and material, the library
  extension (signature patch equal to the core's `extend`, prompt lines, a program with
  `ModelPreview` and `@PlaceInWorld` rendering with 0 errors and firing the host event), and a
  `ModelPreview` loading its model.
- `Ashlar.Editor.*`: listing, filtering, stats, asset search and selection against a level built
  for the test and the editor's own level.
- `Ashlar.Markdown.*`: blocks, inline markup, streaming tolerance, in-place widget updates.
- `Ashlar.Charts.*`: normalisation, axis scales, formatting, palette, curves, in-place updates;
  category labels thinned and truncated into spans that stay inside the plot, fitted and wrapped
  text never wider than its box.
- `Ashlar.Widgets.*`: text input and text area keep text and caret across prop updates; select keeps
  its value when options change; table column widths (numbers and actions never cut, text down to
  its minimum, then scrolling); card grid rows and breakpoints.
- `Ashlar.Lang.*`: loads `spec/libraries/openui-chat.spec.json` with `ashlar::Library::fromSpecJson`,
  streams a program into `ashlar::Runtime::render` one character at a time and checks the keyed
  tree (stable root key, node types, props, UTF-8, memoized re-render, no errors); the ICU regex
  engine directly and through the core's `pattern` validation rule.

## Fonts

Inter (rsms/inter v4.1) and JetBrains Mono (v2.304) are included under the SIL Open Font License;
see `Plugins/Ashlar/Resources/Fonts/*-OFL.txt`. The Lucide icon font (lucide-static 1.94.0) is
included under the ISC license; see `Plugins/Ashlar/Resources/Fonts/Lucide-LICENSE.txt`.
