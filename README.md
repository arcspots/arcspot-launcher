# ARCSPOT Launcher

A graphics layer, frame profiler, frame capture tool and launcher for **GTA IV** (Complete Edition, Steam), written from scratch in C++, C# and Rust.

The layer sits between the game and Direct3D 9. It measures every frame on the CPU and the GPU, works out which one is holding the frame rate back, and draws its own overlay, menu and image effects inside the game.

| Effects off | Effects on (70, 40, 10, 5) |
|---|---|
| [![GTA IV with the overlay and menu open, effects off](docs/imagens/sem-efeitos.jpg)](docs/imagens/sem-efeitos.jpg) | [![The same street with the effects on, brighter and sharper](docs/imagens/com-efeitos.jpg)](docs/imagens/com-efeitos.jpg) |

In the game, on Vulkan with a GTX 1050 at 1920x1080: version 1.0.0 on the left, 1.4.0 on the right. Effects on: sharpness 70, brightness 40, contrast 10, saturation 5. The shots come from different sessions, with different traffic and options turned on, so they compare the look, not the speed. The layer's own GPU timer puts the effects at 0.39 ms per frame. The readout in the top corner is MSI Afterburner, which isn't part of this project.

## What it does

- **Overlay:** FPS, 1% low, frame time, time spent waiting in `Present`, and the layer's own cost.
- **Benchmark recording:** one key starts and stops a run. Results go to CSV with the mods, graphics API and resolution used, plus a report of which game threads and other programs used the CPU.
- **API X-ray:** counts the game's calls to the 134 Direct3D 9 device functions and times 39 of them. When it is off, the game uses a function table with no counters in it.
- **Frame timeline:** records up to 300 frames or 5 seconds, pass by pass, on the CPU and the GPU, and opens in [Perfetto](https://ui.perfetto.dev).
- **Frame capture and replay:** saves one whole frame (commands, textures, buffers, shaders and the state left by earlier frames), redraws it outside the game, compares the image pixel by pixel and times it over and over.
- **Frame analysis:** a separate Rust tool reads a captured frame in well under a second and writes a page with the draws and triangles of each pass, what each pass reads, who uses its output, and which passes nobody uses.
- **Bottleneck diagnosis:** reads the timeline and reports whether the GPU, the CPU or the display is the limit, or says it can't tell.
- **Image effects:** sharpness, brightness, contrast and saturation in a single HLSL pass.
- **Resolution scaling:** the game renders at a lower resolution and the layer upscales it with a Catmull-Rom filter.
- **Launcher:** finds the game, turns mods on and off, and lists past measurements.

## One frame, replayed

A street frame captured in the game and redrawn 268 times without it, on the same GTX 1050 and the same DXVK build that the game uses:

| Median | As captured | Without redundant calls |
|---|---|---|
| Submitting the calls (CPU, one thread) | 2.54 ms | 2.46 ms |
| GPU, first to last timestamp | 17.23 ms | 17.20 ms |

The replayed image is identical to the game's, pixel for pixel. The replayer can also leave out whole passes and measure what they cost: without the 1,161 draws of the small water reflection map, not a single pixel of this frame changes by more than 1/255, and the frame takes 1.77 ms less (10%). Two things follow. Removing redundant calls is not worth it: 3.7% of the calls, 0.08 ms. And this frame keeps the GPU side busy for about 17 ms even without any game logic, so lowering the CPU cost alone would not raise the frame rate much here.

## When the profiler blamed the wrong processor

Version 0.8.0 looked at a real recording (1920x1080, Vulkan, GTX 1050) and said: *GPU-bound, the CPU has headroom*. The data said otherwise.

| Median per frame | Time |
|---|---|
| Render thread busy | 21.3 ms of a 21.3 ms frame |
| GPU, first to last timestamp | 20.5 ms |
| GPU, estimated without waiting for commands | about 17 ms |

The render thread had no headroom at all. The GPU looked full because the time between two GPU timestamps **includes the time it sits waiting for the CPU to send work**.

Version 0.8.1 estimates the GPU time without those waits. When both sides look full, it uses the whole recording to decide: how often the game waits in `Present`, and how closely the GPU time follows the pace of the commands. If that doesn't settle it, the report says both.

The rule was tuned on only three recordings, so its threshold is a reasonable guess, not a proven constant. Excerpts of all three are in [`testes/dados`](testes/dados) and run as regression tests. The full story, with six other bugs, is in [DEFEITOS.md](docs/DEFEITOS.md) (Portuguese).

## How it works

```mermaid
flowchart LR
    L["ArcspotLauncher.exe<br/>C#"] -- installs --> A
    G["GTAIV.exe"] -- Direct3D 9 calls --> A["z_arcspot.asi<br/>C++, 32-bit"]
    A --> F["FusionFix d3d9.dll"]
    F --> D["Direct3D 9 or Vulkan"]
    A -- "benchmark CSV" --> L
    A -- "quadro.arcq" --> R["ArcspotRepetir.exe<br/>replay, compare, time"]
    A -- "quadro.arcq" --> N["arcspot-analisar.exe<br/>Rust, pass graph"]
```

- **A private wrapper object instead of a shared vtable hook.** An early version patched the function table that every device in the process shares. Another program hooked it too, and the two called each other until the stack ran out. Now only the game sees the layer's object.
- **Generated thunks.** Five device functions are handled by the layer. The rest go through 19-byte x86 stubs generated at startup.
- **Leave the game's state alone.** The overlay is copied without touching any render state. The effects save, change and restore only what they need.
- **A replay has to prove itself.** The capture stores the image the game produced. Timings only count if the replayed image matches it, and the replay also has to give the same image on its first and last pass.
- **Never stall for the GPU timer.** Timestamp queries rotate through four slots and are read a few frames later.
- **Fail open.** If an effect or the scaler fails, the game carries on with its own image and the reason goes to a log.

## Tests

The tests need neither the game nor a GPU. They compile the layer's real source files as 32-bit code against a fake Windows and a fake Direct3D 9 device, then compare the device state before and after every frame. The layer also runs under AddressSanitizer and UndefinedBehaviorSanitizer.

```bash
sudo apt install g++-multilib mono-mcs mono-runtime glslang-tools
testes/testar.sh
```

A second suite uses real Direct3D 9 implementations: a small game is captured and replayed under Wine and under [DXVK](https://github.com/doitsujin/dxvk), and the images must be identical.

```bash
testes/testar_real.sh [path to DXVK's 32-bit d3d9.dll]
```

The Rust analyzer has its own tests, which also cut a capture at every byte and corrupt each byte in turn:

```bash
cd analisador && cargo test
```

CI runs all of them, the first two on Linux, builds the 32-bit binaries on Windows and keeps them as a download on each run.

## Status

Current version: **1.5.0**.

| | |
|---|---|
| Overlay, effects, X-ray and timeline | Used in the game |
| Frame capture and replay (1.0.2) | Confirmed in the game: a street frame (6,706 draws, 41,112 calls) replayed outside it on the same GTX 1050 matches in 100% of its pixels, over 268 timed replays |
| Capture test program | Identical images on Wine and DXVK, up to 9,525 draws |
| Corrected diagnosis (0.8.1) | Confirmed on a street recording: names the CPU as the limit, busy for all 17.0 ms of the median frame |
| Skipping the water reflection (1.2.0) | Two frames captured in the game, replayed through the layer: same image, and 1,159 of 6,706 draws skipped when no water is visible. In the game, at 42 FPS and limited by the GPU, it cut 0.42 ms of a 23.9 ms frame |
| Skipping shadow draws that paint nothing (1.3.1) | Three captured frames, replayed through the layer: images equal up to rounding, with 1,220 of 3,103, 251 of 1,092 and 1,510 of 6,107 shadow draws skipped. Not yet measured in the game |
| Frame analyzer (Rust) | Three frames captured in the game: size, format, draws and calls of every pass match what the C++ replayer reads |
| Resolution scaling | Passes the automated tests; not yet confirmed in the game |

## Build and run

You need Windows, Visual Studio with "Desktop development with C++", GTA IV on Steam and [FusionFix](https://github.com/ThirteenAG/GTAIV.EFLC.FusionFix).

1. Run `compilar.bat`. The output goes to `pronto`.
2. In the launcher, turn on **Painel de FPS e efeitos** and click **JOGAR**.
3. In the game, **F8** toggles the overlay, **F7** opens the menu and **F9** starts and stops a benchmark.

Single-player only: the launcher refuses a folder that contains the `GTRFClient.asi` multiplayer client. No game code or assets are bundled, and no game files are replaced.

## Roadmap

1. **Draw optimization:** a captured street frame shows redundant commands (3.7%) and identical draws (2.4%) are not worth chasing. About half of its draws go to four 256x256 shadow maps, so shadows matter: draws whose bounding box misses the map can be skipped (off by default), and what is left there comes next. The water reflection is already skipped when an occlusion query says no water is visible (off by default).
2. **Own renderer:** translate Direct3D 9 to Vulkan, first on a captured frame and then live.
3. **New graphics:** better shadows and temporal upscaling.

Only the reflection step of the first item is built. The details are in the [technical plan](docs/PLANO.md) (Portuguese).

## Code map

The code, comments and in-game text are in Portuguese.

| Folder | Contents |
|---|---|
| [`camada`](camada) | The graphics layer (C++17, HLSL) |
| [`repetidor`](repetidor) | The frame replayer (C++17) |
| [`analisador`](analisador) | The frame analyzer (Rust) |
| [`launcher`](launcher) | The launcher (C#, Windows Forms) |
| [`testes`](testes) | Tests, the fake Direct3D 9 device and recorded data |
| [`docs`](docs) | [Manual](docs/MANUAL.md), [architecture](docs/ARQUITETURA.md), [technical plan](docs/PLANO.md) and [bugs and lessons](docs/DEFEITOS.md) |

Version history: [MUDANCAS.md](MUDANCAS.md).

## License

Released under the [MIT License](LICENSE). GTA IV belongs to Rockstar Games and Take-Two Interactive; this project is not affiliated with them.
