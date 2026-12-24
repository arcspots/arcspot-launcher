# ARCSPOT Launcher

A graphics layer, frame profiler and launcher for **GTA IV** (Complete Edition, Steam), written from scratch in C++ and C#.

The layer sits between the game and Direct3D 9. It measures every frame on the CPU and the GPU, works out which one is holding the frame rate back, and draws its own overlay, menu and image effects inside the game.

## What it does

- **Overlay:** FPS, 1% low, frame time, time spent waiting in `Present`, and the layer's own cost.
- **Benchmark recording:** one key starts and stops a run. Results go to CSV with the mods, graphics API and resolution used.
- **API X-ray:** counts the game's calls to the 134 Direct3D 9 device functions and times 39 of them. When it is off, the game uses a function table with no counters in it.
- **Frame timeline:** records up to 300 frames or 5 seconds, pass by pass, on the CPU and the GPU, and opens in [Perfetto](https://ui.perfetto.dev).
- **Bottleneck diagnosis:** reads the timeline and reports whether the GPU, the CPU or the display is the limit, or says it can't tell.
- **Image effects:** sharpness, brightness, contrast and saturation in a single HLSL pass.
- **Resolution scaling:** the game renders at a lower resolution and the layer upscales it with a Catmull-Rom filter.
- **Launcher:** finds the game, turns mods on and off, and lists past measurements.

## When the profiler blamed the wrong processor

Version 0.8.0 looked at a real recording (1920x1080, Vulkan, GTX 1050) and said: *GPU-bound, the CPU has headroom*. The data said otherwise.

| Median per frame | Time |
|---|---|
| Render thread busy | 21.3 ms of a 21.3 ms frame |
| GPU, first to last timestamp | 20.5 ms |
| GPU, estimated without waiting for commands | about 17 ms |

The render thread had no headroom at all. The GPU looked full because the time between two GPU timestamps **includes the time it sits waiting for the CPU to send work**.

Version 0.8.1 estimates the GPU time without those waits. When both sides look full, it uses the whole recording to decide: how often the game waits in `Present`, and how closely the GPU time follows the pace of the commands. If that doesn't settle it, the report says both.

The rule was tuned on only three recordings, so its threshold is a reasonable guess, not a proven constant. Excerpts of all three are in [`testes/dados`](testes/dados) and run as regression tests. The full story, with five other bugs, is in [DEFEITOS.md](docs/DEFEITOS.md) (Portuguese).

## How it works

```mermaid
flowchart LR
    L["ArcspotLauncher.exe<br/>C#"] -- installs --> A
    G["GTAIV.exe"] -- Direct3D 9 calls --> A["z_arcspot.asi<br/>C++, 32-bit"]
    A --> F["FusionFix d3d9.dll"]
    F --> D["Direct3D 9 or Vulkan"]
    A -- "benchmark CSV" --> L
```

- **A private wrapper object instead of a shared vtable hook.** An early version patched the function table that every device in the process shares. Another program hooked it too, and the two called each other until the stack ran out. Now only the game sees the layer's object.
- **Generated thunks.** Five device functions are handled by the layer. The rest go through 19-byte x86 stubs generated at startup.
- **Leave the game's state alone.** The overlay is copied without touching any render state. The effects save, change and restore only what they need.
- **Never stall for the GPU timer.** Timestamp queries rotate through four slots and are read a few frames later.
- **Fail open.** If an effect or the scaler fails, the game carries on with its own image and the reason goes to a log.

## Tests

The tests need neither the game nor a GPU. They compile the layer's real source files as 32-bit code against a fake Windows and a fake Direct3D 9 device, then compare the device state before and after every frame. The layer also runs under AddressSanitizer and UndefinedBehaviorSanitizer.

```bash
sudo apt install g++-multilib mono-mcs mono-runtime glslang-tools
testes/testar.sh
```

CI runs these tests on Linux, builds the 32-bit binaries on Windows and keeps them as a download on each run.

## Status

Current version: **0.8.1**.

| | |
|---|---|
| Overlay, effects, X-ray and timeline | Used in the game |
| Corrected diagnosis (0.8.1) | Passes the automated tests; not yet confirmed in the game |
| Resolution scaling | Passes the automated tests; not yet confirmed in the game |

## Build and run

You need Windows, Visual Studio with "Desktop development with C++", GTA IV on Steam and [FusionFix](https://github.com/ThirteenAG/GTAIV.EFLC.FusionFix).

1. Run `compilar.bat`. The output goes to `pronto`.
2. In the launcher, turn on **Painel de FPS e efeitos** and click **JOGAR**.
3. In the game, **F8** toggles the overlay, **F7** opens the menu and **F9** starts and stops a benchmark.

Single-player only: the launcher refuses a folder that contains the `GTRFClient.asi` multiplayer client. No game code or assets are bundled, and no game files are replaced.

## Roadmap

1. **Capture and replay:** save one frame's commands and redraw them outside the game, for a repeatable benchmark.
2. **Draw optimization:** remove redundant commands and batch similar draws. The 1920x1080 recording has about 9,600 draws per frame.
3. **Own renderer:** translate Direct3D 9 to Vulkan, first on a captured frame and then live.
4. **New graphics:** better shadows and temporal upscaling.

These are plans; none of them is built yet.

## Code map

The code, comments and in-game text are in Portuguese.

| Folder | Contents |
|---|---|
| [`camada`](camada) | The graphics layer (C++17, HLSL) |
| [`launcher`](launcher) | The launcher (C#, Windows Forms) |
| [`testes`](testes) | Tests, the fake Direct3D 9 device and recorded data |
| [`docs`](docs) | [Manual](docs/MANUAL.md), [architecture](docs/ARQUITETURA.md) and [bugs and lessons](docs/DEFEITOS.md) |

Version history: [MUDANCAS.md](MUDANCAS.md).

## License

No license has been chosen yet. GTA IV belongs to Rockstar Games and Take-Two Interactive; this project is not affiliated with them.
