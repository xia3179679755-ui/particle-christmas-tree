# 🎄 Particle Christmas Tree · Android

A 3D Christmas tree computed in real time with WebGL2, packaged as a native Android APK.

[![Live Preview](https://img.shields.io/badge/%E2%96%B6%20LIVE%20PREVIEW-try%20it%20now-2ea44f?style=for-the-badge&logo=googlechrome&logoColor=white)](https://xia3179679755-ui.github.io/particle-christmas-tree/)
[![Download APK](https://img.shields.io/badge/%E2%AC%87%20DOWNLOAD-APK%2012.4%20MB-blue?style=for-the-badge&logo=android&logoColor=white)](https://github.com/xia3179679755-ui/particle-christmas-tree/releases/latest/download/particle-christmas-tree.apk)

[![Android](https://img.shields.io/badge/Android-7.0%2B-3DDC84?logo=android&logoColor=white&style=flat-square)](https://developer.android.com)
[![WebGL2](https://img.shields.io/badge/WebGL-2.0-990000?style=flat-square)](https://www.khronos.org/webgl/)
[![WebAssembly](https://img.shields.io/badge/WebAssembly-SIMD128-654FF0?logo=webassembly&logoColor=white&style=flat-square)](https://webassembly.org/)
[![C](https://img.shields.io/badge/C-freestanding-A8B9CC?logo=c&logoColor=white&style=flat-square)](https://en.wikipedia.org/wiki/C_(programming_language))
[![License](https://img.shields.io/badge/License-MIT-yellow?style=flat-square)](LICENSE)

[![Offline](https://img.shields.io/badge/runtime-0%20network-success?style=flat-square)](#fully-offline)
[![Particles](https://img.shields.io/badge/particles-5100-ff69b4?style=flat-square)](#particle-budget)
[![Kernel](https://img.shields.io/badge/kernel-C%20%E2%86%92%20WASM-654FF0?style=flat-square)](#why-the-kernel-is-written-in-c)
[![Gesture](https://img.shields.io/badge/gesture-MediaPipe-0097A7?style=flat-square)](#gesture-control)

**English** · [简体中文](README.zh-CN.md)

---

## What it is

Not a sprite, not a video, not a pre-rendered frame sequence. The whole tree is **5100 independent particles**, each recomputing position, rotation, scale and colour every frame, then composing a 4×4 matrix for the GPU.

So it can:

- **Breathe** — particles damped-interpolate between the tree shape and a scattered volume
- **Explode** — the tree bursts into a nebula, brighter the further a particle travels
- **Follow** — open your palm and the tree turns with your wrist
- **Hold photos** — imported pictures become gold-framed polaroids threaded along the spiral

Two input paths: touch and camera gestures. Runs fully offline.

## Live preview

**Play it right in your browser — nothing to install:**

### ▶ https://xia3179679755-ui.github.io/particle-christmas-tree/

Everything runs locally in the page: three.js, the MediaPipe hand model and the WASM kernel all load from the same origin. Camera gestures need a user gesture first — tap **Enable gestures** inside the app and the browser will then ask for permission.

The preview ships the same code that runs inside the APK.

---

## Demo

| Clustered | Scattered |
|:---:|:---:|
| <img src="https://raw.githubusercontent.com/xia3179679755-ui/particle-christmas-tree/main/docs/preview/tree-main.jpg" width="280"> | <img src="https://raw.githubusercontent.com/xia3179679755-ui/particle-christmas-tree/main/docs/preview/tree-scatter.jpg" width="280"> |

| Photo focus | Control panel |
|:---:|:---:|
| <img src="https://raw.githubusercontent.com/xia3179679755-ui/particle-christmas-tree/main/docs/preview/tree-focus.jpg" width="280"> | <img src="https://raw.githubusercontent.com/xia3179679755-ui/particle-christmas-tree/main/docs/preview/tree-ui.jpg" width="280"> |

<sub>Captured on a 430×932 phone viewport.</sub>

## Three states

Three buttons at the bottom, or the matching gesture:

| Button | Gesture | Effect |
|:---:|---|---|
| 🎄 Cluster | Fist | Particles converge into a tree, slowly rotating |
| ✨ Scatter | Open palm | Particles burst into a shell, following hand direction |
| 🔍 View photo | Thumb-index pinch | Focus a random uploaded photo, pushed toward the camera |

Touch fallback: drag to rotate, double-tap to toggle between clustered and scattered.

## Particle budget

| Layer | Count | Implementation |
|---|---:|---|
| Tree ornaments | 1500 | `InstancedMesh`, 5 material batches (green box / gold box / gold sphere / red sphere / candy cane) |
| Stardust | 2000 | GPU Point + soft-bokeh shader |
| Garland | 360 | Same, distributed along the tree spiral, warm tone |
| Starfield | 240 | Same, pinned to the sky sphere |
| Snow | 1000 | GPU Point, independent fall and horizontal sway |
| **Total** | **5100** | All driven by the WASM kernel |

Ornaments are batched with `InstancedMesh`, cutting draw calls from thousands to single digits; stardust, garland, starfield and snow use point sprites — one vertex per particle instead of the dozens a geometry needs.

## Why the kernel is written in C

5100 particles need their matrices rebuilt every frame. Doing that in JS strangles the main thread — the `Object3D.updateMatrix()` path allocates temporary objects and makes a lot of method calls.

So the core simulation moved into **WebAssembly compiled from freestanding C**: no libc, trigonometry implemented as minimax polynomials, memory grown manually via `__builtin_wasm_memory_grow`. `zig cc` emits `wasm32-freestanding` directly, in both scalar and SIMD128 builds, and the runtime picks one after probing with `WebAssembly.validate`.

| Approach | Relative speed | Artifact |
|---|---:|---:|
| Plain JS + `Object3D.updateMatrix()` | 1.00× | — |
| Rust → WASM | ~5.8× | 30.7 KB |
| **C → WASM (adopted)** | **~6.3–6.9×** | **13.8 KB** |
| C → WASM + SIMD128 | faster | 14.3 KB |

> Benchmark: Chromium + three.js r160, 412×915 viewport, workload of 1500 ornaments + 2360 point sprites + 1000 snowflakes = **4860** (the 240 starfield points are a separate Points system outside the kernel main loop).
> Main-thread frame callback: JS 0.90 ms (p95 1.50) → kernel 0.60 ms (p95 1.00), a **33% reduction**.
> Both paths lock at 60 fps; the real gain is headroom on the main thread and fewer dropped frames on low-end devices.

A Rust implementation with identical matrix semantics lives in [`src/kernel-rust/`](src/kernel-rust/) for comparison: it shows what the same algorithm costs in artifact size and code volume when written in Rust rather than C.

### What the kernel owns

`kernel.c` contains three subsystems sharing one linear memory, with **zero-copy on the JS side** — everything is a TypedArray view, no serialisation, no GC pressure:

| Subsystem | Scale | Responsibility |
|---|---:|---|
| `Sim` | 1500 | Position / rotation / scale damped interpolation, column-major 4×4 matrix composition, per-instance shimmer colouring |
| `PointSim` | 2000 + 360 + 240 | Point-sprite positions and colours for stardust, garland, starfield |
| `SnowSim` | 1000 | xorshift32 deterministic pseudo-random + fast sin snowfall |

Matrix composition replicates three.js `Matrix4.compose(position, quaternion, scale)` and `Euler(order="XYZ")`, with per-element error of **8.9e-6** (the f32 precision floor). Tests compare element by element so a refactor cannot introduce a shift too subtle to see.

## Languages and why each one

Five languages, each owning one layer of the problem. Nothing is here by accident.

| Language | What it owns | Why this language |
|---|---|---|
| **C** (freestanding, → WASM) | The simulation kernel: position / rotation / scale interpolation, 4×4 matrix composition, per-instance colour, point-sprite and snow physics. 5100 particles every frame. | This runs 60 times a second inside a browser sandbox. C compiles to the smallest, most predictable machine code of any option: 13.8 KB of binary, no runtime, no garbage collector, no hidden allocation. Writing it freestanding (no libc, hand-rolled trig, manual memory growth) keeps the artifact small enough to load instantly and gives the compiler total freedom to optimise the hot loop. |
| **GLSL** (inline in the page) | Every pixel on screen: bright-pass extraction, Dual-Kawase downsample / upsample, ACES tonemapping, photo pass-through and sharpening, soft-bokeh point sprites, sparkle and snowflakes. | Shading is inherently parallel — one invocation per pixel or vertex. A CPU language cannot express that; GLSL executes on thousands of GPU lanes at once, and it is the only language the graphics pipeline accepts. |
| **JavaScript** (ES Module) | Orchestration: the Three.js scene graph, the WASM memory bridge, gesture state machine, IndexedDB album, touch input, UI behaviour. | This is the only language a browser can execute natively. It owns everything that must react to events — pointer moves, camera frames, user taps — and it talks to the WASM kernel through zero-copy TypedArray views rather than by copying data. |
| **HTML + CSS** | Structure and presentation: layout, responsive breakpoints, the control panel, safe-area insets, the state overlay. | Interface layout is a declarative, accessibility-aware problem. Native HTML gives semantics, focus order and screen-reader support for free; CSS handles responsive scaling and animation without a single line of imperative code. |
| **Python + Shell + Node.js** | Build and verification only, never shipped: driving `zig cc`, comparing matrices element by element against Three.js semantics, benchmarking the three implementations, repacking the APK. | These run once on a developer machine, so readability and auditability matter far more than speed. Python reads and rewrites zip archives and binary blobs clearly; shell wires the toolchain together; Node.js lets the regression tests load the actual WASM binaries and measure real timings. None of it reaches the user. |
| **Rust** (comparison track) | The same simulation kernel, written independently to compare languages. | Keeping a second implementation of one algorithm makes the cost of a language choice measurable instead of assumed: same semantics, different artifact size, different code volume. It is not shipped in the app. |

### Why the hot path is C and not JavaScript

The kernel recomputes 5100 transforms per frame. In JavaScript each transform goes through `Object3D.updateMatrix()`: an Euler-to-quaternion conversion, a matrix build, and property copies — all with temporary objects the garbage collector must eventually reclaim. That path measured **6.3–6.9× slower** than the same arithmetic in C compiled to WASM, and it allocates on every frame.

### Why compile to WASM instead of using a native library

One binary, every platform. The same 13.8 KB module runs inside the Android WebView, on desktop browsers, and on iOS — no per-architecture NDK build, no JNI bridge, no platform-specific memory model. The cost is a sandboxed memory space, which is exactly what the design wants: the kernel owns contiguous buffers and JS reads them through views.

### Why two WASM builds

The scalar build runs anywhere WebAssembly runs. The SIMD128 build vectorises the float maths across 4 lanes. The app probes with `WebAssembly.validate` at startup and loads whichever the device supports, so newer hardware gets the faster path and older hardware still works.

---

## Rendering: a hand-written post-processing pipeline

three.js `UnrealBloomPass` (multiple passes and render targets) is too heavy on mobile. Instead: a single HDR target plus a four-level Dual-Kawase mip chain.

```text
Main scene (HalfFloat RT, MSAA×2)
   │  alpha channel as a marker: scene = 1.0, photo = 0.0
   ├─> bright pass       extract emissive regions only
   ├─> Kawase downsample ×4
   ├─> Kawase upsample   ×4
   └─> composite         blend ACES tonemapped scene with raw photo colour by alpha
                          single output to screen
```

Key design: **photos travel an alpha = 0 pass-through channel** and never enter ACES tone mapping. Imported pictures keep their original colour while the tree carries a cinematic warm grade — the two never muddy each other, and neither blows out.

## Photos

Imported photos are kept as originals in the app-private IndexedDB, so they survive a restart.

Three clarity tiers switch at runtime and re-upload the texture:

| Tier | Max edge | Use case |
|---|---:|---|
| Original | 4096 | Few photos, best quality (4K, no second-generation loss + sharpening) |
| HD | 2048 | Balanced sharpness and VRAM |
| Lite | 1024 | Many photos, memory-friendly |

Each tier carries its own sharpening strength, mip bias and anisotropy.

## Gesture control

MediaPipe HandLandmarker, GPU delegate, model bundled in the package:

| Gesture | Detection | Action |
|---|---|---|
| Open palm | Fingertip extension ratio > 1.7 | Scatter and rotate with hand position |
| Fist | Extension ratio < 1.5 | Converge back into a tree |
| Thumb-index pinch | Pinch ratio < 0.35 (exit threshold 0.52) | Focus a photo |

Pinch uses separate enter and exit thresholds so recognition jitter near the boundary does not cause flicker.

Camera permission is only requested when you tap "Enable gestures"; leaving it off does not affect touch or the buttons.

## Fully offline

There are **no remote requests at all**: three.js, MediaPipe, the hand model and the WASM kernel all ship inside the APK. Everything works with the network off.

The state panel does not pull in any icon font either — its two icons are CSS `::before` glyphs (`content: "◉"` / `"●"`), so no font request exists to make.

## Architecture

```text
src/
├── app/index.html          # Single-file app: HTML + CSS + GLSL + ES Module
│                           #   Three.js scene / post-processing / WASM bridge
│                           #   MediaPipe gestures / IndexedDB album / mobile panel
├── kernel/kernel.c         # Core: C/WASM simulation kernel (Sim + PointSim + SnowSim)
└── kernel-rust/            # Same kernel in Rust, for language comparison
    ├── lib.rs
    └── Cargo.toml

vendor/
├── particle-kernel.wasm.b64        # Prebuilt kernel: scalar (base64)
└── particle-kernel-simd.wasm.b64   # Prebuilt kernel: SIMD128 (base64)

scripts/
├── decode-wasm.py          # kernel base64 → binary
├── decode-images.py        # preview base64 → images
├── build-kernel.sh         # zig cc → both wasm builds, syncs base64 copies
├── test-kernel.mjs         # matrix semantics / colour / hidden-state regression
├── test-kernel-scale.mjs   # full-scale slot bounds and position convergence
├── bench.mjs               # JS vs WASM scalar vs SIMD benchmark
├── test-all.sh  /  bench.sh
└── repack.py               # APK repack (replaces web assets)

android/                    # Capacitor project configuration
```

## Quick start

### 1. Prepare external assets

Four external assets are excluded from version control because of their size:

| Asset | Source | Destination |
|---|---|---|
| three.js r160 | `npm i three@0.160.0`, take `build/three.module.js` | `src/app/vendor/` |
| three.js addons | same package, `examples/jsm/environments/RoomEnvironment.js` | `src/app/vendor/three-addons/` |
| MediaPipe Tasks Vision | `npm i @mediapipe/tasks-vision@0.10.3`, take the whole `wasm/` directory | `src/app/vendor/mediapipe/` |
| Hand landmark model | official MediaPipe `hand_landmarker.task` | `src/app/models/` |

The prebuilt kernels ship as **base64 text** in `vendor/` so a text-only channel can carry binaries. Decode them first:

```bash
python scripts/decode-wasm.py    # vendor/*.wasm.b64 → vendor/*.wasm
```

Or just build them (next step); `build-kernel.sh` syncs the base64 copies automatically.

### 2. Run the web build

```bash
cd src/app
python -m http.server 8080
# open http://localhost:8080/index.html
```

> Camera gestures need a secure context. `localhost` and `127.0.0.1` count as secure origins in Chrome; a LAN IP needs HTTPS.

### 3. Rebuild the kernel

```bash
# needs zig 0.13.x: https://ziglang.org/download/
ZIG=/path/to/zig bash scripts/build-kernel.sh
```

Artifacts land in `vendor/`, one scalar build and one SIMD128 build.

### 4. Tests and benchmark

```bash
bash scripts/test-all.sh     # correctness regression, both wasm builds
bash scripts/bench.sh        # performance benchmark; needs three.js, see the script
```

### 5. Build the APK

```bash
cd android
npm install
npm run sync          # sync src/app into the Capacitor webDir
npx cap add android   # first time only
npx cap sync android
cd android && ./gradlew assembleRelease
```

## Download

**Install directly — no build required:**

| Build | Size | Download |
|---|---:|---|
| Android APK (universal) | 12.4 MB | **[⬇ Download particle-christmas-tree.apk](https://github.com/xia3179679755-ui/particle-christmas-tree/releases/latest/download/particle-christmas-tree.apk)** |

Checksum:

```
SHA-256  72f0f878b282d954da6ca6113705ebef595ff2ea1231ad12fc198ae5999a258a
```

All versions are listed under [Releases](https://github.com/xia3179679755-ui/particle-christmas-tree/releases).

| Item | Value |
|---|---|
| Package | `com.codex.particlechristmastree` |
| Version | 1.0 |
| Minimum OS | Android 7.0 (API 24) |
| Permissions | Camera (only when gestures are enabled), network |
| Storage | No public storage; photos live in app-private IndexedDB |

> Allow "install unknown apps" once for your file manager or browser.
> If overwriting an older build reports a signature conflict, uninstall it first (photos will be cleared).

## Performance tuning

| Technique | How |
|---|---|
| Matrix composition offloaded | all 5100 instance matrices computed in WASM in one pass; JS only does a bulk memcpy |
| Batched rendering | same-material ornaments merged into InstancedMesh, draw calls down to single digits |
| Point sprites instead of geometry | stardust / garland / snow use GPU Points + soft-bokeh, one vertex per particle |
| Adaptive pixel ratio | render resolution capped at 3.0 DPR; bloom runs at its own reduced resolution (540 px short edge) |
| Frame pacing cap | high-refresh displays still submit at 60 FPS, avoiding pointless redraws and heat |
| Frustum culling disabled | InstancedMesh bounds cannot describe animated positions, so the per-frame test is pure waste |
| Deterministic randomness | snow uses xorshift32 instead of `Math.random()`, removing frame-to-frame jitter |

Runtime inspection (press `S` for the state panel, or use the console):

```js
window.__particleKernel   // { ready, simd, frames, lastVisible, fallback }
```

## Known limitations

- `detectForVideo` is synchronous inside WebView, so gesture recognition competes with rendering; a frame budget guards it (24 fps detection by default)
- Photos live in IndexedDB and are cleared when the app is uninstalled
- If the kernel is unavailable the app falls back to the plain JS path — same visuals and features, slightly lower performance
- Gesture accuracy drops in low or backlit conditions; a cluttered background can confuse fist and open-palm detection

## Contributing

Issues and PRs are welcome. After changing kernel logic, run `bash scripts/test-all.sh` first — it compares matrices element by element against three.js semantics, so a refactor cannot slip in a shift too subtle to notice.

## License

MIT — see [LICENSE](LICENSE). © 2026 Lily Sterling

Third-party components: three.js (MIT), MediaPipe Tasks Vision (Apache-2.0), Capacitor (MIT).