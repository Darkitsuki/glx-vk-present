# glx-vk-present

[![CI](https://github.com/Darkitsuki/glx-vk-present/actions/workflows/ci.yml/badge.svg)](https://github.com/Darkitsuki/glx-vk-present/actions/workflows/ci.yml)

Zero-host-copy **GLX -> Vulkan Present** `LD_PRELOAD` shim (`libglx_vk_present.so`) for Linux / XWayland NVIDIA Hybrid PRIME systems.

Recreates NVIDIA Windows' *"Layered on DXGI"* presentation model on Linux by isolating OpenGL/GLX rendering onto an offscreen external-memory interop ring buffer (eliminating GPU-to-CPU host readback) and presenting through **Vulkan Xlib WSI** via a GPU-side `vkCmdBlitImage` Y-flip with explicit synchronization (`GL_EXT_memory_object_fd` + `GL_EXT_semaphore_fd`).
> **Call for Wave 2 Testers (`v0.2.0`):** Running an NVIDIA Turing (GTX 16 / RTX 20), Ada (RTX 40), or Blackwell (RTX 50) GPU? Help verify `glx-vk-present` in ~1–2 minutes (Linux or non-destructive Live USB) — see [Discussion #1](https://github.com/Darkitsuki/glx-vk-present/discussions/1).
---

## Motivation & Architecture

Legacy OpenGL applications (such as **LWJGL 2 / Minecraft 1.12.2 + Forge + OptiFine**) present through GLX over XWayland, which can suffer from presentation stalls and poor pacing on hybrid-GPU Wayland compositors. Translating the entire OpenGL pipeline to Vulkan (e.g., Mesa Zink) solves presentation but can add `>1 GB` of VRAM overhead on 4 GB laptop GPUs.

`glx-vk-present` keeps native NVIDIA OpenGL rendering intact while moving **only presentation** to Vulkan WSI:

```text
App (GLX / LWJGL 2 / dlopen("libGL.so.1") + dlsym)
  │
  ├── glXCreateWindow / glXMake[Context]Current
  │     ├─ Maps GLX 1.3 GLXWindow -> underlying X11 Window
  │     ├─ Isolates GLXContext onto a compatible 1x1 GLXPbuffer
  │     └─ Redirects logical FBO 0 -> interop_fbo[cur] (GL_RGBA8 + GL_DEPTH24_STENCIL8)
  │
  ├── OpenGL renders directly on NVIDIA GPU (zero-host-copy optimal-tiled VkImage)
  │
  └── glXSwapBuffers
        ├─ 1. vkWaitForFences(fence[cur]) + vkAcquireNextImageKHR()
        ├─ 2. Record vkCmdBlitImage (Y-flip GL bottom-left -> Vulkan top-left)
        ├─ 3. glSignalSemaphoreEXT(sem_gl_done[cur], TRANSFER_SRC) + glFlush() -> vkResetFences() + vkQueueSubmit()
        ├─ 4. vkQueuePresentKHR (FIFO_LATEST_READY_EXT / IMMEDIATE / MAILBOX / FIFO)
        └─ 5. Advance slot -> glWaitSemaphoreEXT(sem_vk_done[next], COLOR_ATTACHMENT) + rebind FBO 0
```

---

## Features

- **Zero-Host-Copy External Memory & Semaphore Interop:** Exports optimal-tiled `VkImage` ring buffers (`VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT`, honoring `VkMemoryDedicatedRequirements` / `GL_DEDICATED_MEMORY_OBJECT_EXT`) and binary semaphores (`VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT`) into OpenGL with `glFlush()` (never `glFinish()`), avoiding GPU-to-CPU host readback while performing a GPU-side `vkCmdBlitImage` Y-flip into the Vulkan swapchain image.
- **Automatic Native GLX Fallback:** On unrecoverable interop or Vulkan errors (in `glXMake[Context]Current`, `glXSwapBuffers`, or swapchain recreation), tears down the failed Vulkan surface, latches per-surface native pass-through (`shim_disabled`), rebinds the context directly to the X11 drawable, restores logical FBO/buffer bindings, and forwards subsequent `glXSwapBuffers` / `glXSwapInterval*` calls natively.
- **LWJGL 2 / `dlopen` Compatibility:** Safe `dlsym` interposition (lock-free `dlvsym` resolution, `_Thread_local` re-entrancy guard, `dladdr` driver-caller bypass, and `RTLD_LOCAL` handle capture) plus GLX 1.3 `GLXWindow -> X11 Window` mapping (`glXCreateWindow`, `glXDestroyWindow`, `glXGetCurrentDrawable`, `glXGetCurrentReadDrawable`).
- **Complete FBO 0 Interception:** Independent per-context `GL_READ_FRAMEBUFFER` / `GL_DRAW_FRAMEBUFFER` tracking across `glBindFramebuffer`, `glBindFramebufferEXT`, `glBindFramebufferARB`, `glDrawBuffer`, `glDrawBuffers`, `glDrawBuffersARB`, `glReadBuffer`, `glGetIntegerv` (`GL_FRAMEBUFFER_BINDING`, `GL_DRAW_FRAMEBUFFER_BINDING`, `GL_READ_FRAMEBUFFER_BINDING`, `GL_DRAW_BUFFER`, `GL_DRAW_BUFFER0`, `GL_READ_BUFFER`), and `glGetFramebufferAttachmentParameteriv` / `EXT`, with a `GL_DEPTH24_STENCIL8` renderbuffer recreated on resize.
- **Multi-Window, Multi-Context & Thread Handoff:** Two-tier locking (`g_registry_lock` for fast in-memory table metadata + parallel per-surface `g_surface_locks[]` / `surf_lock` for Vulkan/interop/swap state, strictly ordered `g_registry_lock -> surf_lock` with `ref_count`/`tearing_down` slot pinning) so blocking Vulkan/X11/GLX calls never hold a global lock, paired with `_Thread_local` active bindings for lock-free GL state hooks and zero-churn cross-thread `glXMakeCurrent` handoffs (e.g., Forge splash screen thread -> main render thread).
- **Dynamic Swap-Interval & Present Modes:** Hooks `glXSwapIntervalEXT`, `glXSwapIntervalMESA`, and `glXSwapIntervalSGI`; auto-enables `VK_EXT_present_mode_fifo_latest_ready` when advertised with graceful `FIFO` fallback.
- **Zero-Stall Hot Path & Built-In Profiler:** Reactive resize on `VK_ERROR_OUT_OF_DATE_KHR` / `VK_SUBOPTIMAL_KHR` (no per-frame X11 round-trip), no per-frame `glGetError()`, configurable queue depth (`GLX_VK_SLOTS=2|3`), process filtering (`GLX_VK_ONLY_COMM`), atomic file logging (`GLX_VK_LOG`), and an opt-in `GLX_VK_PROFILE=1` per-stage micro-profiler.

---

## Project Layout

| Path | Role |
| :--- | :--- |
| `src/internal.h` | Shared structs (`WindowSurface`, `ContextEntry`, `SavedGlxBinding`), `SHIM_INTERNAL` hidden-visibility macro, lock declarations, and compile-gated fault-injection macros |
| `src/config_log.c` | Env-var config parsing, `g_registry_lock`, atomic file/stderr logging, profiler formatting, and fault-injection counters |
| `src/vk_surface.c` | Vulkan instance/device/surface/swapchain/interop-ring lifecycle, parallel `g_surface_locks[]` (`surf_lock`/`surf_unlock`), and `WindowSurface` / `GLXWindow` tables |
| `src/gl_interop.c` | Thread-safe GL extension resolution, external memory/semaphore import, native GL state restoration, and exported GL FBO/buffer hooks |
| `src/glx_hooks.c` | `dlsym` interposition, `glXGetProcAddress*`, GLX lifecycle/swap hooks, and native GLX fallback orchestration |
| `probe.c` | Standalone GL/Vulkan external-memory & semaphore extension + device UUID probe |
| `test_glx.c` | Automated harness (baseline, Stage 2, `dlsym`/GLX 1.3, fault-injection, multi-window contention, and concurrent lifecycle stress modes) |
| `test_tsan_registry.c` | Host-only CPU ThreadSanitizer (`make test-tsan`) harness exercising registry and lifecycle concurrency without an X server or GPU driver |
| `run-with-shim.sh` | Portable NVIDIA PRIME offload + `LD_PRELOAD` launcher wrapper |
| `Makefile` | Builds `probe`, `libglx_vk_present.so`, `test_glx`, compile-gated `libglx_vk_present_fi.so`, and `test-tsan` |
| `.github/workflows/ci.yml` | GPU-free CI (`-Werror` builds, zero-fault & 24-hook ABI symbol checks, `make test-tsan`, `shellcheck`, `cppcheck`, portability check) |

---

## Requirements & Build

### Dependencies
- Linux `x86_64` with `gcc`, `make`, and `pkg-config`
- Development headers/libraries: `gl`, `x11`, `vulkan` (`libGL`, `libX11`, `libvulkan`)
- GPU driver supporting:
  - OpenGL: `GL_EXT_memory_object`, `GL_EXT_memory_object_fd`, `GL_EXT_semaphore`, `GL_EXT_semaphore_fd`
  - Vulkan: `VK_KHR_surface`, `VK_KHR_xlib_surface`, `VK_KHR_swapchain`, `VK_KHR_external_memory_fd`, `VK_KHR_external_semaphore_fd` (optional: `VK_EXT_present_mode_fifo_latest_ready`)

### Build & Extension Probe

```bash
make
```

This produces `libglx_vk_present.so`, `probe`, and `test_glx`. Verify driver interop support on an NVIDIA PRIME laptop with:

```bash
env -u __EGL_VENDOR_LIBRARY_FILENAMES -u MESA_VK_DEVICE_SELECT \
  __NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia __VK_LAYER_NV_optimus=NVIDIA_only \
  ./probe
```

---

## Usage & Environment Variables

Use the included portable launcher `./run-with-shim.sh` (sets NVIDIA PRIME offload variables and prepends `libglx_vk_present.so` to `LD_PRELOAD`):

```bash
# Quick test with debug logging
GLX_VK_DEBUG=1 ./run-with-shim.sh ./test_glx --seconds 3

# Launch a multi-process game launcher (intercept only the JVM, log profiler to file)
GLX_VK_ONLY_COMM=java \
GLX_VK_PROFILE=1 \
GLX_VK_LOG=/tmp/glx-vk.log \
__GL_THREADED_OPTIMIZATIONS=1 \
./run-with-shim.sh <launcher-or-game-command>
```

| Environment Variable | Values / Default | Description |
| :--- | :--- | :--- |
| `GLX_VK_PRESENT_MODE` | `auto` *(default)*, `fifo_latest_ready`, `mailbox`, `immediate`, `fifo` | Overrides Vulkan swapchain present mode. In `auto`: `swap_interval == 0` prefers `MAILBOX -> IMMEDIATE -> FIFO_LATEST_READY_EXT -> FIFO`; `swap_interval >= 1` prefers `FIFO_LATEST_READY_EXT -> FIFO`. |
| `GLX_VK_SLOTS` | `2` or `3` *(default: `3`)* | Interop ring buffer depth (clamped to `2..3`) to trade latency vs. throughput. |
| `GLX_VK_ONLY_COMM` | Comma-separated names *(default: unset / all)* | Matches `/proc/self/comm`; non-matching processes run in silent pure pass-through (ideal for Electron/shell wrappers launching `java`). |
| `GLX_VK_LOG` | File path *(default: unset)* | Appends `[glx-vk][pid=... comm=...]` log and `[prof]` lines atomically (`O_APPEND \| O_CLOEXEC`, mode `0644`). |
| `GLX_VK_DEBUG` | `1` *(default: `0`)* | Enables verbose lifecycle, resize, `dlsym`, and teardown diagnostics. |
| `GLX_VK_PROFILE` | `1` *(default: `0`)* | Emits one `[prof]` per-stage timing summary (`gl_sig`, `fence`, `acq`, `sub`, `pres`, `gl_wait`, `dt`, `swap`) every `2.0s`. Zero overhead when unset/0. |
| `GLX_VK_CHECK_GL_ERRORS` | `1` *(default: `0`)* | **Diagnostic-only mode:** polls `glGetError()` inside interop sync, `glXMakeCurrent`, and `glXSwapBuffers`, which consumes the application's OpenGL error queue and can stall NVIDIA threaded GL. Leave unset/`0` in production so the application's OpenGL error queue is preserved intact. |
| `GLX_VK_DISABLE` | `1` *(default: `0`)* | Forces pure pass-through without Vulkan or pbuffer initialization. |

---

## Test Suite (`test_glx`)

`test_glx` accepts `--seconds N` (default `3`; `0` = interactive until `q`/`Esc`/close), `--width W` (default `800`), `--height H` (default `600`), plus:

```bash
# Baseline rotating triangle + live window resize
GLX_VK_DEBUG=1 ./run-with-shim.sh ./test_glx --seconds 3

# Stage 2: offscreen FBO -> split READ/DRAW glBlitFramebuffer to FBO 0,
# FBO 0 attachment/buffer queries, glXSwapIntervalEXT(1 <-> 0), pthread handoff
GLX_VK_DEBUG=1 ./run-with-shim.sh ./test_glx --test-stage2 --seconds 3

# LWJGL 2 simulation: dlopen("libGL.so.1", RTLD_LAZY|RTLD_LOCAL) + dlsym()
# with GLX 1.3 glXCreateWindow / glXMakeContextCurrent / glXSwapBuffers + profiler
GLX_VK_PROFILE=1 GLX_VK_ONLY_COMM=test_glx ./run-with-shim.sh ./test_glx --test-dlsym --seconds 3

# Multi-window contention benchmark: 2 independent X11 Displays/Windows on 2 pthreads
# (Win A swap_interval=1 with optional --win-a-load N; Win B swap_interval=0)
./run-with-shim.sh ./test_glx --test-multi-window --seconds 3
GLX_VK_PRESENT_MODE=fifo ./run-with-shim.sh ./test_glx --test-multi-window --seconds 3
./run-with-shim.sh ./test_glx --test-multi-window --win-a-load 200 --seconds 3

# Bounded stress suite: continuous resize (60x), non-current glXDestroyContext (40x),
# window create/destroy slot reuse (24x > MAX_SURFACES), and /proc/self/fd leak check
GLX_VK_DEBUG=1 ./run-with-shim.sh ./test_glx --test-stress

# Cross-thread glXDestroyContext deferral (GLX 1.4): concurrent Thread B destroy while
# Thread A renders/rebinds/switches + concurrent ctx3 slot isolation + FD leak check
GLX_VK_DEBUG=1 ./run-with-shim.sh ./test_glx --test-cross-thread-destroy

# Transactional rollback on failed switch/unbind while destroy_pending + FD leak check
GLX_VK_DEBUG=1 ./run-with-shim.sh ./test_glx --test-cross-thread-destroy-failed-unbind

# P1 concurrent lifecycle stress (>32 contexts, >16 surfaces, glXDestroyWindow mid-swap,
# multi-context same-window P1-B guard, 4-thread interleaving + 10s watchdog, FD leak check)
GLX_VK_DEBUG=1 GLX_VK_ONLY_COMM=test_glx ./run-with-shim.sh ./test_glx --test-concurrent-stress

# Host-only ThreadSanitizer (TSan) registry & lifecycle stress (no X server / GPU required)
make test-tsan
```

### Fault-Injection Tests

Build the compile-gated fault-injection library (`-DGLX_VK_ENABLE_FAULT_INJECT`) to verify transient `OUT_OF_DATE` recovery and native GLX fallback paths. Production `libglx_vk_present.so` compiles all fault hooks out to `(0)` with zero hot-path overhead.

```bash
make libglx_vk_present_fi.so
```

`test_glx` supports `--test-fault`, `--test-fault-handoff` (two-context handoff), `--test-concurrent-stress-fi` (P1-A `shim_disabled` failed-`MakeCurrent` detach), and `--frames N` (default `25`), controlled by `GLX_VK_FAULT_POINT` (`acquire_out_of_date_zero_geom`, `acquire_double_out_of_date`, `acquire_surface_lost`, `queue_submit_fail`, `sync_interop_makecurrent`, `handoff_ring_refresh`, `recreate_create_sc_fail`, `recreate_sync_interop_fail`, `present_surface_lost`, `sync_interop_swap`), `GLX_VK_FAULT_AT` (1-indexed hit count, default `1`), and `GLX_VK_FAULT_COUNT` (consecutive triggers, `-1` for persistent, default `1`):

```bash
# Single-context vkQueueSubmit failure -> clean fallback to native GLX
env -u __EGL_VENDOR_LIBRARY_FILENAMES -u MESA_VK_DEVICE_SELECT \
  __NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia __VK_LAYER_NV_optimus=NVIDIA_only \
  LD_PRELOAD="$PWD/libglx_vk_present_fi.so" \
  GLX_VK_DEBUG=1 GLX_VK_FAULT_POINT=queue_submit_fail GLX_VK_FAULT_AT=5 GLX_VK_FAULT_COUNT=1 \
  timeout 5s ./test_glx --test-fault --frames 25

# Two-context handoff ring refresh failure -> native fallback on both contexts
env -u __EGL_VENDOR_LIBRARY_FILENAMES -u MESA_VK_DEVICE_SELECT \
  __NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia __VK_LAYER_NV_optimus=NVIDIA_only \
  LD_PRELOAD="$PWD/libglx_vk_present_fi.so" \
  GLX_VK_DEBUG=1 GLX_VK_FAULT_POINT=handoff_ring_refresh GLX_VK_FAULT_AT=1 GLX_VK_FAULT_COUNT=1 \
  timeout 5s ./test_glx --test-fault-handoff
```

### Runtime Validation (`VK_LAYER_KHRONOS_validation` + SyncVal) & Compatibility

Core Vulkan validation and Synchronization Validation (SyncVal) were verified with `vulkan-validation-layers 1.4.370.0-1` across 10 lifecycle scenarios (baseline + resize, Stage 2 cross-thread handoff + swap-interval switching, `dlsym`/GLX 1.3, `--test-gl-error-preserve`, multi-window `auto`/`fifo`, `--test-stress`, `--test-cross-thread-destroy`, `--test-cross-thread-destroy-failed-unbind`, and `--test-concurrent-stress`): **30,614 presented frames**, **0 `VUID-*` errors**, **0 `SYNC-*` hazards**, **0 warnings**, and **0 unexpected fallbacks**, alongside headless `make test-tsan` (0 data races, 0 suppressions). See [docs/validation.md](docs/validation.md) for settings, loader proof, and reproduction commands.

For verified hardware/compositor configurations, open `v0.2.0` test targets (A-05), and the contributor test checklist, see [docs/compatibility.md](docs/compatibility.md).

---

## Benchmarks & Engineering Findings

### Testbed
- **OS / Compositor:** Arch Linux, Hyprland + XWayland
- **GPU:** Hybrid PRIME — Intel Iris Xe iGPU + NVIDIA GeForce RTX 3050 Ti Laptop GPU (4 GB)
- **Drivers:** `nvidia-open-dkms 620.85.02`, Vulkan `1.4.357` (headers `1.4.370`), Mesa `26.3.2`

### Synthetic Harness (`test_glx`)
- Runs at **`~1,440–3,230 FPS`** under `VK_PRESENT_MODE_FIFO_LATEST_READY_EXT` with `gl_errors=0`, `vk_errors=0`.
- Verified live Hyprland tiled resize (`800x600 -> 943x1022`), split read/draw FBO blit, `glXSwapIntervalEXT(1 <-> 0)` present-mode switching, `pthread` cross-thread context handoff, and GLX 1.3 `GLXWindow` + `dlsym` interposition.

### Multi-Window Contention (`g_lock` vs. Per-Surface `surf_lock`)
3-trial medians on the single testbed above (144 Hz display, `--seconds 3`, all runs `gl_errors=0`; reproducible via `./run-with-shim.sh ./test_glx --test-multi-window --seconds 3`):

| Mode | Window | Global `g_lock` Avg FPS | Per-Surface `surf_lock` Avg FPS | Tail Latency (`g_lock` -> `surf_lock`) | 1% Low FPS (`g_lock` -> `surf_lock`) |
| :--- | :--- | :---: | :---: | :---: | :---: |
| `GLX_VK_PRESENT_MODE=fifo` (`load=1`) | Win A (`si=1`) | `3.0` | **`144.0`** *(48×)* | max `1007.7` -> **`9.72 ms`** | `1.0` -> **`107.3`** |
| `GLX_VK_PRESENT_MODE=fifo` (`load=1`) | Win B (`si=0`) | `2.0` | **`144.0`** *(72×)* | max `1038.2–3049.4` -> **`9.73 ms`** | `1.0` -> **`107.0`** |
| `GLX_VK_PRESENT_MODE=auto` (`--win-a-load 200`) | Win A (`si=1`) | `966.0` | **`1307.5`** *(+35%)* | p99 `4.69` -> **`2.87 ms`** | `170.3` -> **`266.4`** *(+56%)* |
| `GLX_VK_PRESENT_MODE=auto` (`--win-a-load 200`) | Win B (`si=0`) | `1688.0` | **`1709.1`** *(+1.3%)* | p99 `4.11` -> **`2.71 ms`** | `211.4` -> **`261.7`** *(+24%)* |

### Real-World Workload: Minecraft 1.12.2 (RLCraft 2.10 + OptiFine + Shaders, 1920x1080)
- **Workload:** RLCraft 2.10 (209 mods, Forge `14.23.5.2860`, OptiFine HD U G5 + shaders), same-location village camera rotation.
- **Shim Hot-Path Overhead (`GLX_VK_PROFILE=1`):** **`0.42–0.55 ms/frame`** (`gl_sig=0.05 ms`, `fence=0.00 ms`, `acq=0.00 ms`, `sub=0.04 ms`, `pres=0.32 ms`, `gl_wait=0.02 ms`); `240.0 FPS` (`dt=4.17 ms`, `swap=0.23 ms`) in menu.

| Backend | Avg / Min FPS | Frame Time | GPU Load / Power | VRAM | Notes |
| :--- | :---: | :---: | :---: | :---: | :--- |
| Native NVIDIA GLX (no shim) | `70 / 18 fps` | — | `~45%` | — | Severe camera stutter |
| **`glx-vk-present`** + `__GL_THREADED_OPTIMIZATIONS=1` | **`84 / 34 fps`** | **`11.8 ms`** | `82% / 64.8 W` | **`1.9–2.4 GB`** | `+20–30%` avg FPS & `>1 GB` less VRAM than Zink; `0.45 ms` swap overhead |
| Mesa Zink (`26.3.2`) | `71 / 48 fps` | `15.3 ms` | `84% / 69.1 W` | `2.0–3.4 GB` | Tighter 1% low / smoother camera feel |

**Engineering Takeaway:** Moving presentation from GLX to explicit-sync Vulkan WSI reduces presentation overhead to `~0.45 ms/frame` while avoiding Zink's `>1 GB` VRAM overhead. The remaining `~28 ms` micro-spikes (`34` vs. `48` min FPS) are isolated to legacy OpenGL 2.1/3.x frontend synchronization inside `libnvidia-glcore` rather than WSI presentation.

---

## Troubleshooting

- **Check driver interop first:** Run `./probe` under your NVIDIA PRIME offload environment to verify `GL_EXT_memory_object_fd`, `GL_EXT_semaphore_fd`, Vulkan external-FD extensions, and matching GL/Vulkan device UUIDs.
- **Filter multi-process launchers:** Set `GLX_VK_ONLY_COMM=<process>` (e.g., `GLX_VK_ONLY_COMM=java`) so Electron/browser/shell parent launchers stay in silent pass-through while only the target OpenGL process is shimmed.
- **A/B compare against native GLX:** Set `GLX_VK_DISABLE=1` to bypass Vulkan and pbuffer initialization completely without changing your launcher command.
- **Capture diagnostics & timings:** Set `GLX_VK_DEBUG=1 GLX_VK_LOG=/tmp/glx-vk.log` to record lifecycle, resize, and native-fallback events atomically (add `GLX_VK_PROFILE=1` for 2-second per-stage swap timing summaries).
- **GL error polling is diagnostic-only:** Only set `GLX_VK_CHECK_GL_ERRORS=1` when diagnosing shim interop errors—it calls `glGetError()` internally, which consumes the application's OpenGL error queue. Production paths (`GLX_VK_CHECK_GL_ERRORS=0`, the default) preserve the application's error queue intact.
- **Direct State Access (DSA) apps:** OpenGL 4.5+ DSA FBO entrypoints (`glBlitNamedFramebuffer`, `glClearNamedFramebuffer*`) are not yet hooked; standard `glBindFramebuffer` + `glBlitFramebuffer` paths are covered.

---

## Known Limitations

- **Multithreaded Xlib (`XInitThreads()`):** Applications that use Xlib concurrently from multiple threads must initialize Xlib threading support by calling `XInitThreads()` before any other Xlib function. The shim intentionally does not call `XInitThreads()` itself because Xlib requires it before the application's first Xlib call.
- Direct State Access (DSA) FBO entrypoints (e.g., `glBlitNamedFramebuffer`, `glClearNamedFramebuffer*`) are not yet hooked; standard `glBindFramebuffer` + `glBlitFramebuffer` paths are covered.
- Targets X11 / XWayland (`VK_KHR_xlib_surface`) only.
- Developed and tested on NVIDIA's Linux open-kernel / proprietary driver stack.

---

## License

MIT — see [LICENSE](LICENSE).
