# Ashlar demo: the Workshop

The demo project opens on **Workshop** (`Content/Maps/Workshop`), a dark stone workshop at dusk
lit with Lumen. The chat is on the right; every answer streams into it and, at the same time, onto
the **stage screen**: a glass panel floating behind the bench that renders the same OpenUI program
with its own runtime and lights the room with its own pixels. "Place in level" puts a generated
prop on the bench's marked spot, where it settles; a model with an emissive material also gets a light that warms the room.

![A Monid live-data answer in the chat and on the stage screen](../../docs/media/level/hero-reddit.png)

| The stage screen, close | "Place in level": the generated lantern lit on the bench |
|---|---|
| ![Monid Reddit pulse on the stage screen](../../docs/media/level/screen-reddit.png) | ![The lantern on the bench, its light warming the stone](../../docs/media/level/lantern-close.png) |
| ![Game UI inside the game: a playground loadout screen](../../docs/media/level/game-loadout.png) | ![The ModelPreview card and the placed lantern](../../docs/media/level/lantern-lit.png) |

![The workshop](../../docs/media/level/wide.png)

Frame time on an RTX 4060 at 1920x1080 (`perf:` step, Lumen GI and reflections, virtual shadow
maps, volumetric fog, TSR): 9.0 ms a frame (GPU 7.2 ms) on the hero shot with the chat open,
11.8 ms (GPU 9.8 ms) on the wide shot with the lantern lit.

## Run

```powershell
./build.ps1    # from unreal/
& "$env:UE_ROOT\Engine\Binaries\Win64\UnrealEditor.exe" AshlarDemo\AshlarDemo.uproject -game -windowed -ResX=1920 -ResY=1080
```

Without a key the chat answers from the recorded conversations in `Replays/` (the chips are the
prompts that have one). Keys and providers work as described in `../README.md`.

The same level as a standalone Shipping build: `../../tools/package/package-demo.ps1` writes
`AshlarDemo-Win64.zip` (`AshlarDemo.exe`, the replays, programs, fonts and the lantern staged with it).
It starts in Replay mode with no setup. `-AshlarShots` with `-AshlarScript` or `-AshlarSteps` works there
too; the `~` console, `-ExecCmds` and the `exec:` step do not (Shipping compiles console commands out).

| Input | |
|---|---|
| Right mouse (hold) over the level | look around; WASD / QE move while held |
| `F` | back to the hero shot |
| `1` ... `9` | camera shots in order (hero, screen, bench, lantern, wide) |
| `H` | slide the chat in or out |
| `R` | reset: a fresh conversation, an idle stage screen, an empty bench |

The mouse works on the stage screen as on the chat: its buttons, pickers and follow-ups are live
(a follow-up clicked on the screen continues the conversation).

## Director

Console commands (`~`) and `-ExecCmds` drive the level for capture:

| Command | |
|---|---|
| `Ashlar.Demo.Play <replay> [speed]` | plays a recorded answer: chat and Unreal replays go through the conversation (chat and stage), playground replays play on the stage screen |
| `Ashlar.Demo.Camera <shot> [seconds]` | eases to a named shot (`0` cuts); each shot drifts slowly while it is live |
| `Ashlar.Demo.Press <label>` | presses a button of the latest answer in the chat and on the stage (one shared tool call) |
| `Ashlar.Demo.Hud show\|hide\|toggle [seconds]` | slides the chat in or out |
| `Ashlar.Demo.Run <sequence>` | runs a money-shot sequence: `hero`, `lantern`, `game`, `wide`, `studio` (all of them) |
| `Ashlar.Demo.Reset` | fresh conversation, idle stage, empty spots |
| `Ashlar.Demo.Shots` | lists the shots and sequences |

Replay ids are file names without `.json` (`monid-reddit-pulse`, `game-settings`,
`pg-game-loadout`, ...).

### Money shots

| Sequence | What it shows |
|---|---|
| `hero` | `monid-reddit-pulse`: Monid discovery, then a live-data answer (picker, table, chart) streaming into the chat and onto the stage screen, which lights the bench; then the camera eases onto the screen |
| `lantern` | `monid-lantern-3d`: the text-to-3D Mutation behind Generate, the ModelPreview card, then "Place in level": the generated lantern drops onto the bench's amber mark (a model with an emissive material also lights the room through Lumen; the recorded Tripo lantern has none, so it adds no light) |
| `game` | game UI inside the game, on the stage screen: settings, a playground loadout screen, the arena leaderboard, the quest log |
| `wide` | the establishing shot of the room |

### Capturing a take

Each sequence is deterministic (recorded chunks on their recorded clock), so a take is the
sequence plus a screen recorder on the game window:

```powershell
$ue = "$env:UE_ROOT\Engine\Binaries\Win64\UnrealEditor.exe"
& $ue AshlarDemo\AshlarDemo.uproject -game -windowed -ResX=1920 -ResY=1080 -WinX=0 -WinY=0 -AshlarProvider=replay -ExecCmds="DisableAllScreenMessages,Ashlar.Demo.Run lantern"
ffmpeg -f gdigrab -framerate 60 -i title="AshlarDemo (64-bit Development PCD3D_SM5)" -c:v libx264 -crf 16 lantern.mp4
```

Scripted screenshots of every money shot, with a frame-time sample:

```powershell
& $ue AshlarDemo\AshlarDemo.uproject -game -windowed -ResX=1920 -ResY=1080 -AshlarProvider=replay -AshlarShots=..\Saved\Shots -AshlarScript=studio
& $ue AshlarDemo\AshlarDemo.uproject -game -windowed -ResX=1920 -ResY=1080 -AshlarProvider=replay -AshlarShots=..\Saved\Shots -AshlarSteps="camera:lantern@0;wait:2;shot:lantern"
```

`-AshlarSteps` takes the director's steps separated by `;`: `play:<replay>[@speed]`,
`ask:<prompt>` (as if typed into the chat and sent), `camera:<shot>[@seconds]`, `hud:show|hide`,
`press:<label>`, `type:<text>` (waits for the first text field of the latest answer, clicks it and
types the text a character every 0.12 s, all through Slate's input routing, so it can run while
the answer streams), `wait:<s>`, `idle` (until nothing streams), `reset`, `exec:<console command>`,
`shot:<name>`, `perf:<seconds>` (frame, game, render and GPU time to the log and `perf.txt`).

Typing while an answer streams, scripted (`hero-creation` plays at a quarter of its recorded pace,
its `playbackSpeed`):

```powershell
& $ue AshlarDemo\AshlarDemo.uproject -game -windowed -ResX=1600 -ResY=900 -AshlarProvider=replay -AshlarShots=..\Saved\Shots -AshlarSteps="play:hero-creation;type:Kestrel;shot:hero-typing;idle;shot:hero-done"
```

## How the level is made

Everything in `Content/Workshop` and `Content/Maps/Workshop` is generated by
`Scripts/build_workshop.py` (meshes from `Scripts/workshop_meshes.py`): no sample, template or
marketplace content. Rebuild it with the editor's Python commandlet:

```powershell
& "$env:UE_ROOT\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" AshlarDemo\AshlarDemo.uproject -run=pythonscript -script="$PWD\AshlarDemo\Scripts\build_workshop.py"
```

- **Meshes**: rounded boxes with real bevels (the bench, the ashlar blocks of the back wall, the
  light strips), lathed shapes (a ceramic vessel, a metal sphere, the inlaid ring), built as
  vertex buffers and turned into static meshes with Geometry Script.
- **Materials**: `M_Studio` (lit, a slow world-space variation of tone and roughness, instanced
  per surface), `M_Emissive` (strips, the mark), `M_DuskSky` (the window), `M_StageScreen` (the
  widget's pixels as light on dark glass, with a hairline edge).
- **Light**: Lumen GI and reflections, virtual shadow maps, volumetric fog, manual exposure
  (physical light units); a softbox over the bench, washers grazing the stone wall from the floor
  and the ceiling, cool dusk through a slit window, the stage screen (a rect light textured with
  the screen's own pixels) and, once a model with an emissive material is placed, its light. Such a
  model is lit by the room on lighting channel 1 and lights the room on channel 0, so its own body
  does not shadow the glow.

The C++ side (`Source/AshlarDemo`):

| Class | |
|---|---|
| `AAshlarAssistantGameMode` | the chat, the director (commands, sequences, scripted shots), placement |
| `AAshlarStageScreen` | the stage screen: a world-space widget with the conversation's library and views, fed the same chunks as the chat, its glow light |
| `FAshlarSharedTools` | in front of Monid: the chat and the stage run each answer's queries, one run is sent and both get it |
| `AAshlarPlacementSpot` | the marked spot: fits a placed model to it, settles it, gives a glowing model a light |
| `AAshlarShotCamera` | a named cine camera with a slow drift |
| `AAshlarDemoPlayerController` | free look, director keys |
