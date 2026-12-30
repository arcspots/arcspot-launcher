# ARCSPOT Launcher

[![CI](https://github.com/arcspots/arcspot-launcher/actions/workflows/ci.yml/badge.svg)](https://github.com/arcspots/arcspot-launcher/actions) [![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

A graphics layer, frame profiler, frame capture tool, Vulkan renderer and launcher for **GTA IV** (Complete Edition, Steam), written from scratch in C++, C# and Rust.

The layer sits between the game and Direct3D 9. It measures every frame on the CPU and the GPU, works out which one is holding the frame rate back, and draws its own overlay, menu and image effects inside the game. It can also save a whole frame and redraw it without the game, and that is the road to the current goal: **a renderer of its own, straight on Vulkan**.

**Contents:** [Where the project is](#where-the-project-is) · [The own Vulkan renderer](#the-own-vulkan-renderer) · [What it does](#what-it-does) · [How it works](#how-it-works) · [What was measured](#what-was-measured) · [Build and run](#build-and-run) · [Tests](#tests) · [Code map](#code-map)

| Effects off | Effects on (70, 40, 10, 5) |
|---|---|
| [![GTA IV with the overlay and menu open, effects off](docs/imagens/sem-efeitos.jpg)](docs/imagens/sem-efeitos.jpg) | [![The same street with the effects on, brighter and sharper](docs/imagens/com-efeitos.jpg)](docs/imagens/com-efeitos.jpg) |

In the game, on Vulkan with a GTX 1050 at 1920x1080: version 1.0.0 on the left, 1.4.0 on the right. Effects on: sharpness 70, brightness 40, contrast 10, saturation 5. The shots come from different sessions, with different traffic and options turned on, so they compare the look, not the speed. The layer's own GPU timer puts the effects at 0.39 ms per frame. The readout in the top corner is MSI Afterburner, which isn't part of this project.

## Where the project is

Current version: **1.8.3**. Every change is listed in [MUDANCAS.md](MUDANCAS.md) (Portuguese).

| Milestone | State | What it gives |
|---|---|---|
| **1.0** Record and replay a frame | Done, confirmed in the game | A frame that can be redrawn and timed without the game, with a pixel-by-pixel check |
| **2.0** Less work per frame | Measured, mostly decided | Which draws can be skipped, and what that is worth in milliseconds |
| **3.0** Own Vulkan renderer | **In progress, step 3 of 3 built, waiting for its first run in the game** | The game drawn with no DXVK in the path |
| **4.0** New graphics | Planned | Better shadows and temporal upscaling, on top of 3.0 |

What has been confirmed, and where:

| Part | Evidence |
|---|---|
| Overlay, effects, X-ray and timeline | Used in the game |
| Frame capture and replay | A street frame (6,706 draws, 41,112 calls) replayed outside the game on the same GTX 1050 matches in 100% of its pixels, over 268 timed replays |
| Own Vulkan renderer, captured frames | On the game's GTX 1050, a street frame matches the Direct3D 9 replay to within 2/255 in 99.98% of its points and takes 12% less time with four cores. On a software GPU, five captured frames match DXVK on that same GPU to within 4/255 in every pixel |
| Own Vulkan renderer, live | Two test games get the same answers as from DXVK, and images equal up to rounding. **Not yet run inside GTA IV** |
| Bottleneck diagnosis | Confirmed on a street recording: names the CPU as the limit, busy for all 17.0 ms of the median frame |
| Skipping the water reflection | Same image in two captured frames. In the game, at 42 FPS and limited by the GPU, it cut 0.42 ms of a 23.9 ms frame |
| Skipping shadow draws that paint nothing | Same image in three captured frames, up to rounding. In the game, at 33 FPS and limited by the CPU: no gain, so it stays off by default |
| Frame analyzer | Size, format, draws and calls of every pass match the C++ reader. Used on the game's PC |
| Resolution scaling | Passes the automated tests; not yet confirmed in the game |

## The own Vulkan renderer

Today the game's Direct3D 9 calls become Vulkan through [DXVK](https://github.com/doitsujin/dxvk), which FusionFix ships. The goal of 3.0 is to do that work here, knowing exactly what GTA IV asks for. A captured frame is the test bench: the image the game produced is stored next to the calls that made it.

```mermaid
flowchart LR
    Q["quadro.arcq<br/>one captured frame"] --> D["Direct3D 9 replay<br/>through DXVK"]
    Q --> T["Shader translator<br/>D3D9 bytecode to SPIR-V"]
    Q --> E["State, textures, targets"]
    T --> V["Own renderer<br/>Vulkan 1.3"]
    E --> V
    D --> C["Compare images,<br/>time both"]
    V --> C
    Q -- "the game's own image" --> C
```

| Step | State |
|---|---|
| 1. Draw a captured frame straight on Vulkan | Done in 1.6.0, corrected and timed in 1.6.1 |
| 2. Record commands on several threads | Done in 1.7.0. On the GTX 1050 it is the first version faster than DXVK |
| 3. Run live inside the game, as an option, with today's path as the fallback | Off by default. First run in GTA IV with 1.8.0: it held to the end, but slow and with distorted images. 1.8.1 fixed the speed and 1.8.2 the images, both confirmed in the game. Small stutters remain; 1.8.3 goes after them |

What step 1 already does:

- **Translates every shader in the five captured frames:** 809 of 809 (shaders shared by two frames count twice), all shader model 3, written straight to SPIR-V with no outside compiler and all accepted by `spirv-val`.
- **Draws the whole frame:** up to 9,505 draws, four render targets at once, instancing, stencil, alpha test, clip planes, and the old draws that have no shader.
- **Says what it can't do.** An unknown instruction, format or state is reported by name instead of drawn wrong in silence.

**Image, on the same software GPU (Mesa llvmpipe).** Version 1.6.1 against the Direct3D 9 replay through DXVK:

| Captured frame | Draws | Largest difference, out of 255 |
|---|---|---|
| Stairwell | 532 | 0 |
| Apartment | 600 | 2 |
| Car by the sea | 2,415 | 4 |
| Street | 6,706 | 3 |
| Heavy street | 9,505 | 1 |

**Time, on the GTX 1050.** Medians of alternated runs:

| Captured frame, version | | CPU | GPU | Total |
|---|---|---|---|---|
| Street, 1.7.0 | Direct3D 9 through DXVK | 4.6 ms | 20.9 ms | 21.5 ms |
| (10,353 draws, 99 runs) | Own renderer, one core | 7.7 ms | 21.3 ms | 21.9 ms |
| | **Own renderer, four cores** | **3.0 ms** | **18.5 ms** | **18.8 ms** |
| Street by day, 1.6.1 | Direct3D 9 through DXVK | 3.8 ms | 17.3 ms | 17.9 ms |
| (7,745 draws) | Own renderer | 6.7 ms | 17.8 ms | 19.0 ms |
| Heavy street, 1.6.0 | Direct3D 9 through DXVK | 4.4 ms | 24.5 ms | 25.0 ms |
| | Own renderer | 10.4 ms | 26.4 ms | 28.0 ms |
| Apartment, 1.6.0 | Direct3D 9 through DXVK | 0.4 ms | 11.8 ms | 12.5 ms |
| | Own renderer | 1.2 ms | 11.5 ms | 12.6 ms |

With four cores it takes 12% less time than DXVK on that street; on one core it is still a little slower. DXVK's CPU number leaves out its second thread, so the total is the fair comparison. These are frames replayed without the game, so they don't turn into FPS. What the earlier results led to:

- **Less work per draw.** It sent about 2 KB of shader constants per draw, mostly unused. Now each shader gets only the ones it reads: 5.2 MB per heavy frame instead of 19.9 MB. State that did not change is no longer sent again.
- **A 1/128 pixel shift.** The image differed from the game's along edges (96.7% of the apartment's points within 2/255). Every full-screen pass was shifted by 1/128 of a pixel, and the error added up from pass to pass.
- **Several cores (1.7.0).** One thread walks the calls and only keeps track of state. Every 600 draws or so it hands a slice to another thread, which records it with its own command buffer and memory. The slices go to the GPU in order. In all six captured frames the image is the same as with one core, give or take rounding, and the validation layer is silent. On a 4-core test machine, with the driver left out, the work for the heavy street drops from about 1.9 ms to 1.0 ms.

**Live, inside the game (1.8.0).** `arcspot_motor.dll` is the renderer dressed as a complete Direct3D 9: device, textures, buffers, state blocks, queries and `Reset`. The game's thread only writes down what was asked; other threads record it and hand it to the GPU in order.

- **It is an option, off by default,** and today's path stays ready behind it. If the renderer can't open, or can't create the device, the game carries on through DXVK. If it stops halfway, a message explains why, the game closes and the option turns itself off. If the game closes before 600 frames, the next start goes back to the usual path.
- **Checked without the game.** The six captured frames come out the same through the DLL as through the offline renderer. A test game that rewrites buffers mid-frame, reads targets back, loads textures from another thread, counts pixels and resets the device gets the same answers as from DXVK.
- **Lighter for the drawing thread.** On the test machine, replaying the heavy street's 9,505 draws keeps that thread busy for 1.8 ms, against 3.9 ms through DXVK. Whether that becomes FPS in GTA IV is still to be measured.
- **First run in GTA IV (1.8.0, GTX 1050).** It ran to the end of the session, with distorted images, at 32.8 FPS and limited by the CPU. There is no run without it at the same spot, so this says nothing about gain. Two defects came out of it, both fixed in 1.8.1. A buffer with two pieces locked at once was uploaded before the game finished writing it. And the Visual Studio build looked up every call by name: 9.6 ms on the drawing thread for the heavy street, against 1.9 ms without the lookup.
- **Second run (1.8.1).** 47.6 FPS with 1% lows of 41.4, the drawing thread busy 49% of the time and the GPU now the limit. Again, there is no run without the renderer at the same spot. The images were still distorted, and a captured frame showed why: GTA IV draws from a vertex buffer it still has open. Once a frame had been captured, the renderer sent that buffer to the GPU only when the game closed it, so a full-screen pass was drawn with old vertices. 1.8.2 keeps those buffers in memory the GPU reads directly. Reproduced and fixed outside the game.
- **Third run (1.8.2).** The distortion is gone. What remains are small stutters. The most likely source is pipelines built on first use, with the frame waiting. 1.8.3 writes down every pipeline the game uses and builds them in the background the next time it starts, and logs each slow frame with what the renderer was doing. Not yet measured in the game.
- **A random game as a test.** It draws thousands of random calls per frame, changes buffers and textures between them and loads from another thread. Every frame has to match DXVK exactly.
- **Known gaps.** No multisampling yet, and a material never seen in any session can still delay a frame while its pipeline is built.

**How much it could give in the game.** A timeline at 30 FPS with 15,911 draws per frame (GTX 1050, scene not recorded) shows the drawing thread busy for all 31.5 ms. At most 13.9 ms of that is spent inside Direct3D and DXVK, measuring cost included; that is the part this renderer can shrink. About 16 ms is the game's own work between calls, which it can't touch. The GPU needs about 25.5 ms there, so even a renderer that cost nothing would stop near 39 FPS. A second timeline, at 43.5 FPS with 10,567 draws, has 22.4 ms on the drawing thread, at most 9.4 ms of it inside Direct3D and DXVK, and a ceiling near 52 FPS. These are ceilings, not forecasts.

## What it does

**In the game**

| | |
|---|---|
| Overlay | FPS, 1% low, frame time, time spent waiting in `Present`, and the layer's own cost |
| Benchmark recording | One key starts and stops a run. Results go to CSV with the mods, graphics API and resolution used, plus which game threads and other programs used the CPU |
| API X-ray | Counts the calls to the 134 Direct3D 9 device functions and times 39 of them. When it is off, the game uses a function table with no counters in it |
| Frame timeline | Up to 300 frames or 5 seconds, pass by pass, on the CPU and the GPU. Opens in [Perfetto](https://ui.perfetto.dev) |
| Bottleneck diagnosis | Reads the timeline and says whether the GPU, the CPU or the display is the limit, or that it can't tell |
| Image effects | Sharpness, brightness, contrast and saturation in a single HLSL pass |
| Resolution scaling | The game renders smaller and the layer upscales it with a Catmull-Rom filter |

**Outside the game**

| | |
|---|---|
| Frame replay | Redraws a captured frame (commands, textures, buffers, shaders and earlier state), compares it pixel by pixel and times it over and over, on Direct3D 9 and on the own renderer |
| Frame analysis | A Rust tool that writes a page with the draws and triangles of each pass, what it reads, who uses its output, and which passes nobody uses |
| Launcher | Finds the game, turns mods on and off, and lists past measurements |

## How it works

```mermaid
flowchart LR
    L["ArcspotLauncher.exe<br/>C#"] -- installs --> A
    G["GTAIV.exe"] -- Direct3D 9 calls --> A["z_arcspot.asi<br/>C++, 32-bit"]
    A --> F["FusionFix d3d9.dll"]
    F --> D["Direct3D 9 or Vulkan"]
    A -. "option, off by default" .-> M["arcspot_motor.dll<br/>own renderer"]
    A -- "benchmark CSV" --> L
    A -- "quadro.arcq" --> R["ArcspotRepetir.exe<br/>replay, compare, time"]
    R --> D3["Direct3D 9 replay"]
    R --> V["Own Vulkan renderer"]
    A -- "quadro.arcq" --> N["arcspot-analisar.exe<br/>Rust, pass graph"]
```

- **A private wrapper object instead of a shared vtable hook.** An early version patched the function table that every device in the process shares. Another program hooked it too, and the two called each other until the stack ran out. Now only the game sees the layer's object.
- **Generated thunks.** Five device functions are handled by the layer. The rest go through 19-byte x86 stubs generated at startup.
- **Leave the game's state alone.** The overlay is copied without touching any render state. The effects save, change and restore only what they need.
- **A replay has to prove itself.** The capture stores the image the game produced. Timings only count if the replayed image matches it, and the replay also has to give the same image on its first and last pass.
- **Never stall for the GPU timer.** Timestamp queries rotate through four slots and are read a few frames later.
- **Fail open.** If an effect or the scaler fails, the game carries on with its own image and the reason goes to a log.

## What was measured

### One frame, replayed

A street frame captured in the game and redrawn 268 times without it, on the same GTX 1050 and the same DXVK build that the game uses:

| Median | As captured | Without redundant calls |
|---|---|---|
| Submitting the calls (CPU, one thread) | 2.54 ms | 2.46 ms |
| GPU, first to last timestamp | 17.23 ms | 17.20 ms |

The replayed image is identical to the game's, pixel for pixel. The replayer can also leave out whole passes and measure what they cost: without the 1,161 draws of the small water reflection map, not a single pixel of this frame changes by more than 1/255, and the frame takes 1.77 ms less (10%). Two things follow. Removing redundant calls is not worth it: 3.7% of the calls, 0.08 ms. And this frame keeps the GPU side busy for about 17 ms even without any game logic, so lowering the CPU cost alone would not raise the frame rate much here.

### When the profiler blamed the wrong processor

Version 0.8.0 looked at a real recording (1920x1080, Vulkan, GTX 1050) and said: *GPU-bound, the CPU has headroom*. The data said otherwise.

| Median per frame | Time |
|---|---|
| Render thread busy | 21.3 ms of a 21.3 ms frame |
| GPU, first to last timestamp | 20.5 ms |
| GPU, estimated without waiting for commands | about 17 ms |

The render thread had no headroom at all. The GPU looked full because the time between two GPU timestamps **includes the time it sits waiting for the CPU to send work**.

Version 0.8.1 estimates the GPU time without those waits. When both sides look full, it uses the whole recording to decide: how often the game waits in `Present`, and how closely the GPU time follows the pace of the commands. If that doesn't settle it, the report says both.

The rule was tuned on only three recordings, so its threshold is a reasonable guess, not a proven constant. Excerpts of all three are in [`testes/dados`](testes/dados) and run as regression tests. The full story, with six other bugs, is in [DEFEITOS.md](docs/DEFEITOS.md) (Portuguese).

### Who uses the CPU

Since 1.5.0, a benchmark recording also says which threads and programs used the CPU. Two recordings in the game, at 1920x1080 on Vulkan, 39 minutes apart (the scene was not recorded):

| | 38.6 s, effects off | 51.2 s, effects on |
|---|---|---|
| Frame rate | 40.0 FPS | 49.3 FPS |
| Waiting in `Present`, per frame | 0.01 ms | 0.01 ms |
| Game thread that draws | busy 89% of the time | 36% |
| DXVK thread that turns calls into Vulkan (`dxvk-cs`) | 90% of one core | 31% |
| Busiest other game thread | 63% | 66% |

The limit is not always the same. In the first, the two threads on each side of the Direct3D 9 calls are nearly full, and the own renderer could take work off the second one. In the second, no thread is full: the one that draws spends most of the frame waiting, outside `Present`, and this recording can't say for what. A lighter `dxvk-cs` would probably change little there, so any gain has to be measured scene by scene.

## Build and run

You need Windows, Visual Studio with "Desktop development with C++", GTA IV on Steam and [FusionFix](https://github.com/ThirteenAG/GTAIV.EFLC.FusionFix).

1. Run `compilar.bat`. The output goes to `pronto`.
2. In the launcher, turn on **Painel de FPS e efeitos** and click **JOGAR**.
3. In the game, **F8** toggles the overlay, **F7** opens the menu and **F9** starts and stops a benchmark.

Single-player only: the launcher refuses a folder that contains the `GTRFClient.asi` multiplayer client. No game code or assets are bundled, and no game files are replaced.

## Tests

The tests need neither the game nor a GPU. They compile the layer's real source files as 32-bit code against a fake Windows and a fake Direct3D 9 device, then compare the device state before and after every frame. The layer also runs under AddressSanitizer and UndefinedBehaviorSanitizer.

```bash
sudo apt install g++-multilib mono-mcs mono-runtime glslang-tools
testes/testar.sh
```

`testar.sh` also checks the shader translator: hand-written shaders, with every bit flipped in turn, and `spirv-val` on the result.

A second suite uses real Direct3D 9 implementations: a small game is captured and replayed under Wine and under [DXVK](https://github.com/doitsujin/dxvk), and the images must be identical. The same frame then goes through the own renderer with the Vulkan validation layer on: it must be silent, and at least 99.9% of the points must be within 2/255.

```bash
testes/testar_real.sh [path to DXVK's 32-bit d3d9.dll]
```

The Rust analyzer has its own tests, which also cut a capture at every byte and corrupt each byte in turn:

```bash
cd analisador && cargo test
```

CI runs all of them, the first two on Linux, builds the 32-bit binaries on Windows and keeps them as a download on each run.

## Code map

The code, comments and in-game text are in Portuguese.

| Folder | Contents |
|---|---|
| [`camada`](camada) | The graphics layer (C++17, HLSL) |
| [`repetidor`](repetidor) | The frame replayer on Direct3D 9, and the report (C++17) |
| [`motor`](motor) | The own Vulkan renderer: shader translator, SPIR-V writer, state and memory (C++17) |
| [`analisador`](analisador) | The frame analyzer (Rust) |
| [`launcher`](launcher) | The launcher (C#, Windows Forms) |
| [`testes`](testes) | Tests, the fake Direct3D 9 device and recorded data |
| [`terceiros`](terceiros) | The Khronos Vulkan headers, the only third-party code here |
| [`docs`](docs) | [Manual](docs/MANUAL.md), [architecture](docs/ARQUITETURA.md), [technical plan](docs/PLANO.md) and [bugs and lessons](docs/DEFEITOS.md), in Portuguese |

## License

Released under the [MIT License](LICENSE). The Vulkan headers in `terceiros/vulkan` are from Khronos, under the [Apache License 2.0](terceiros/vulkan/LICENSE.txt). GTA IV belongs to Rockstar Games and Take-Two Interactive; this project is not affiliated with them.
