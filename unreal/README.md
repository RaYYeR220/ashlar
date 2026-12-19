# Ashlar for Unreal Engine

A native Unreal Engine 5.8 renderer for OpenUI Lang: a model streams a small UI program, and
Ashlar turns it into real Slate widgets while it streams. Every component of OpenUI's two
standard libraries (openui-chat and openui-playground from react-ui 0.20.7, 86 components) has
a native view; a keyed reconciler applies each streamed chunk in place, so a widget is built
once per node and a half-typed field keeps its text, caret and focus while the rest of the
answer arrives. This folder holds the plugin (language core bridge, renderer, theme,
primitives, network clients), a demo project with a gallery and kitchen-sink programs, and the
build, screenshot and test scripts.

| Finished | Mid-stream |
|---|---|
| ![Launch report](../docs/media/components/report-light.png) | ![Launch report, 38% streamed](../docs/media/components/report-stream38-light.png) |
| ![Studio dashboard (playground)](../docs/media/components/studio-dark.png) | ![Studio dashboard, 55% streamed](../docs/media/components/studio-stream55-light.png) |
| ![Trip planner](../docs/media/components/trip-dark.png) | ![Beta signup form](../docs/media/components/signup-light.png) |

The primitives on their own (`Charts` ... `Layout` pages of the gallery):

| Light | Dark |
|---|---|
| ![Charts](../docs/media/primitives/charts-light.png) | ![Charts II](../docs/media/primitives/chartsii-dark.png) |
| ![Forms](../docs/media/primitives/forms-light.png) | ![Controls](../docs/media/primitives/controls-dark.png) |
| ![Content](../docs/media/primitives/content-light.png) | ![Layout](../docs/media/primitives/layout-dark.png) |

## Layout

```
unreal/
  build.ps1  shot.ps1  test.ps1
  AshlarDemo/                    C++ demo project (uses ../Plugins via AdditionalPluginDirectories)
    Source/AshlarDemo/           gallery game mode, SAshlarGallery, SAshlarStreamPage, console commands
    Programs/                    kitchen-sink OpenUI Lang programs (every component, every enum value)
    Replays/                     recorded model streams (real chunks) for key-less replay
  Plugins/Ashlar/
    Resources/Fonts/             Inter, JetBrains Mono (OFL); Lucide icon font + code points (ISC)
    Resources/Libraries/         openui-chat and openui-playground LibrarySpecs (copies of spec/libraries)
    Source/AshlarLang/           the OpenUI Lang core (../core, compiled in place) + its engine bridge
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
    Source/AshlarEditor/         editor module: Window > Tools > Ashlar tab
```

## Build, run, test

Requires UE 5.8 (`D:\Epic\UE_5.8\UE_5.8` by default, or set `UE_ROOT`) and Visual Studio 2022.

```powershell
./build.ps1             # AshlarDemoEditor Win64 Development
./build.ps1 -Game       # also the standalone game target
./shot.ps1              # gallery pages in light and dark -> Saved/Shots/*.png
./shot.ps1 -Pages charts,forms -Themes dark
./shot.ps1 -Renderer    # the kitchen-sink programs, finished and mid-stream (report@38, studio@55)
./test.ps1              # automation tests -> ../results/unreal-tests.json, coverage.json, streaming.json
```

Run the gallery interactively:

```powershell
& "$env:UE_ROOT\Engine\Binaries\Win64\UnrealEditor.exe" AshlarDemo\AshlarDemo.uproject -game -windowed -ResX=1600 -ResY=900
```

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

Text fields are controlled the way streaming needs: `SetValue` with the value it last received is
a no-op even if the user has typed since, so re-applying unchanged props never touches text, caret,
selection or focus; a new value is applied at once, or when the user leaves the field.

Charts are painted in `OnPaint` (boxes, anti-aliased lines, triangle meshes with smoothed edges for
areas and arcs), use react-ui's default OCEAN ramp and its distribution rule, draw dashed grids,
tick labels, legends (side legend for pie and radial when there is room) and a hover tooltip, and
grow into place with a 400 ms ease-out whenever data arrives.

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
- `FAshlarMonidClient`: `Discover`, `Inspect`, `Run` with `maxCost`, `Idempotency-Key`,
  `X-Monid-Tenant`, async (202) polling, typed `FAshlarMonidReceipt` (provider, endpoint, run id,
  status, cost, latency) and a session budget that refuses a call before sending it when its
  ceiling could exceed what is left. It runs on `IAshlarHttpTransport`, so tests use recorded
  responses.

Settings live in Project Settings > Plugins > Ashlar (`UAshlarSettings`): endpoint, model, the
names of the environment variables holding keys (`THESYS_API_KEY`, `MONID_API_KEY`), theme, Monid
session budget and per-call ceiling. Keys are never stored in config.

## Tests

`./test.ps1` runs the `Ashlar.*` automation tests headless (29 tests, all passing) and writes
`results/unreal-tests.json`; the renderer tests also write `results/coverage.json` and
`results/streaming.json`.

| Check | Result | Source |
| --- | --- | --- |
| Components with a native view (openui-chat 84 + openui-playground 82, union) | **86 / 86** | `results/coverage.json` |
| Kitchen-sink programs, parsed by lang-core and by the core | 4 programs, 0 errors, all 86 components | `AshlarDemo/Programs/*.oui` |
| Enum values exercised by the kitchen sinks | **189 / 189** | `results/coverage.json` |
| Props read by the views while rendering the kitchen sinks | 288 / 311 (the rest are listed per component, with notes) | `results/coverage.json` |
| Streamed programs (kitchen sinks in 2 chunkings, 12 recorded model streams, 187 reference sample records) | 207 programs, 13,142 chunks | `results/streaming.json` |
| Views created again for a key that already had one | **0** (1,146 created, 11,202 updates, 967 re-slots, 320 moves, 1 revival) | `results/streaming.json` |
| Streamed final widget tree differs from rendering the whole text at once | **0** (logical tree and Slate host tree compared) | `results/streaming.json` |
| Reconcile cost per chunk (headless Development editor) | median 13.5 µs, p99 648 µs (runtime render: 130 / 888 µs) | `results/streaming.json` |
| Level 2 conformance interactions, clicked and typed through the real widgets | **12 / 12** | `Ashlar.Renderer.FixtureInteractions` |
| Typing during a stream keeps widget, text, caret and keyboard focus | pass | `Ashlar.Renderer.CaretSurvivesStreaming` |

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
  charged, discover parsing, money units, BLOCKED runs.
- `Ashlar.Markdown.*`: blocks, inline markup, streaming tolerance, in-place widget updates.
- `Ashlar.Charts.*`: normalisation, axis scales, formatting, palette, curves, in-place updates.
- `Ashlar.Widgets.*`: text input and text area keep text and caret across prop updates; select keeps
  its value when options change.
- `Ashlar.Lang.*`: loads `spec/libraries/openui-chat.spec.json` with `ashlar::Library::fromSpecJson`,
  streams a program into `ashlar::Runtime::render` one character at a time and checks the keyed
  tree (stable root key, node types, props, UTF-8, memoized re-render, no errors); the ICU regex
  engine directly and through the core's `pattern` validation rule.

## Fonts

Inter (rsms/inter v4.1) and JetBrains Mono (v2.304) are included under the SIL Open Font License;
see `Plugins/Ashlar/Resources/Fonts/*-OFL.txt`. The Lucide icon font (lucide-static 1.94.0) is
included under the ISC license; see `Plugins/Ashlar/Resources/Fonts/Lucide-LICENSE.txt`.
