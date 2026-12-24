# Runtime Validation (`VK_LAYER_KHRONOS_validation` + SyncVal)

This document records the **A-04** runtime validation pass verifying `glx-vk-present` under Khronos Core Validation and Synchronization Validation (SyncVal).

## Test Environment

- **Date:** `2026-12-25`
- **Commit / Release:**
  - **A-04 historical baseline (`01`–`06`):** `7ef19f1` (`v0.1.1`)
  - **v0.2.0 lifecycle & P1 concurrent validation (`07`–`10` & TSan):** `fa9c4e8` (with `c41c951` for docs)
- **OS / Compositor:** Arch Linux, Hyprland + XWayland
- **GPU / Driver:** Hybrid PRIME — Intel iGPU + NVIDIA GeForce RTX 3050 Ti Laptop GPU (4 GB), `nvidia-open-dkms 620.85.02`
- **Validation Layer:** `vulkan-validation-layers 1.4.370.0-1`
  - Library: `/usr/lib/libVkLayer_khronos_validation.so`
  - Manifest: `/usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json` (`api_version`: `"1.4.370"`, `implementation_version`: `"1"`)

## Layer Settings & Reproduction

Write `/tmp/glx_vk_layer_settings.txt` with the verified `1.4.370` keys:

```ini
khronos_validation.validate_core = true
khronos_validation.validate_sync = true
khronos_validation.syncval_full_validation = true
khronos_validation.syncval_record_time_validation = true
khronos_validation.debug_action = VK_DBG_LAYER_ACTION_LOG_MSG
khronos_validation.report_flags = error,warn
khronos_validation.log_filename = stdout
```

> **Notes for `vulkan-validation-layers 1.4.370`:**
> - `syncval_full_validation` replaces `syncval_submit_time_validation` (marked `DEPRECATED` in `1.4.370`).
> - `log_filename = stdout` streams validation messages directly to stdout (setting `"stderr"` creates a literal `./stderr` file in `1.4.370`).

### 1. Confirm Layer Activation (`VK_LOADER_DEBUG=layer`)

```bash
timeout 15s env \
  VK_LOADER_DEBUG=layer \
  VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation \
  VK_LAYER_SETTINGS_PATH=/tmp/glx_vk_layer_settings.txt \
  GLX_VK_DEBUG=1 \
  ./run-with-shim.sh ./test_glx --seconds 1
```

Verbatim loader activation proof confirming instance and device layer insertion:

```text
[Vulkan Loader] DEBUG | LAYER:  Loading layer library libVkLayer_khronos_validation.so
[Vulkan Loader] INFO | LAYER:   Insert instance layer "VK_LAYER_KHRONOS_validation" (/usr/lib/libVkLayer_khronos_validation.so)
[Vulkan Loader] INFO | LAYER:   Inserted device layer "VK_LAYER_KHRONOS_validation" (/usr/lib/libVkLayer_khronos_validation.so)
```

### 2. Run the 10-Scenario Validation Matrix

```bash
COMMON_ENV="VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_SETTINGS_PATH=/tmp/glx_vk_layer_settings.txt GLX_VK_DEBUG=1"

timeout 15s env $COMMON_ENV ./run-with-shim.sh ./test_glx --seconds 2
timeout 15s env $COMMON_ENV ./run-with-shim.sh ./test_glx --test-stage2 --seconds 2
timeout 15s env $COMMON_ENV ./run-with-shim.sh ./test_glx --test-dlsym --seconds 2
timeout 15s env $COMMON_ENV ./run-with-shim.sh ./test_glx --test-gl-error-preserve
timeout 15s env $COMMON_ENV GLX_VK_PRESENT_MODE=auto ./run-with-shim.sh ./test_glx --test-multi-window --seconds 2
timeout 15s env $COMMON_ENV GLX_VK_PRESENT_MODE=fifo ./run-with-shim.sh ./test_glx --test-multi-window --seconds 2
timeout 45s env $COMMON_ENV ./run-with-shim.sh ./test_glx --test-stress --stress-resizes 15 --stress-contexts 12 --stress-windows 18
timeout 30s env $COMMON_ENV ./run-with-shim.sh ./test_glx --test-cross-thread-destroy
timeout 30s env $COMMON_ENV ./run-with-shim.sh ./test_glx --test-cross-thread-destroy-failed-unbind
timeout 45s env $COMMON_ENV GLX_VK_ONLY_COMM=test_glx ./run-with-shim.sh ./test_glx --test-concurrent-stress
```

## Validation Matrix Results

Across all 10 lifecycle scenarios (**30,614 total presented frames**): **0 `VUID-*` errors**, **0 `SYNC-*` hazards**, **0 validation warnings**, **0 `vk_errors`/`gl_errors`**, and **0 unexpected native GLX fallbacks**.

| Scenario | Command | Exit | `VUID-*` Errors | `SYNC-*` Hazards | Warnings | `vk_errors` / `gl_errors` | Teardown Summary |
| :--- | :--- | :---: | :---: | :---: | :---: | :---: | :--- |
| `01_baseline_resize` | `--seconds 2` | `0` | `0` | `0` | `0` | `0` / `0` | `frames_presented=6087`, `FIFO_LATEST_READY_EXT`, `resizes=1`, `mode_switches=0` |
| `02_stage2_swapinterval_handoff` | `--test-stage2 --seconds 2` | `0` | `0` | `0` | `0` | `0` / `0` | `frames_presented=5908`, `FIFO_LATEST_READY_EXT`, `resizes=1`, `mode_switches=2` |
| `03_dlsym_glxwin` | `--test-dlsym --seconds 2` | `0` | `0` | `0` | `0` | `0` / `0` | `frames_presented=6052`, `FIFO_LATEST_READY_EXT`, `resizes=1`, `mode_switches=0` |
| `04_gl_error_preserve` | `--test-gl-error-preserve` | `0` | `0` | `0` | `0` | `0` / `0` | `frames_presented=24`, `FIFO_LATEST_READY_EXT`, `resizes=0`, `mode_switches=2` |
| `05_multi_window_auto` | `GLX_VK_PRESENT_MODE=auto --test-multi-window --seconds 2` | `0` | `0` | `0` | `0` | `0` / `0` | Win1: `5809` (`FIFO_LATEST_READY_EXT`, `resizes=1`); Win2: `5324` (`IMMEDIATE`, `resizes=1`, `mode_switches=1`) |
| `06_multi_window_fifo` | `GLX_VK_PRESENT_MODE=fifo --test-multi-window --seconds 2` | `0` | `0` | `0` | `0` | `0` / `0` | Win1: `290` (`FIFO`, `resizes=1`); Win2: `290` (`FIFO`, `resizes=1`) |
| `07_stress_syncval` | `--test-stress --stress-resizes 15 --stress-contexts 12 --stress-windows 18` | `0` | `0` | `0` | `0` | `0` / `0` | `frames=110` (`win1` `frames_presented=53`, `resizes=15`), `fd_baseline=65 -> fd_after=65` (`fd_delta=0`), `errors=0` |
| `08_cross_thread_destroy` | `--test-cross-thread-destroy` | `0` | `0` | `0` | `0` | `0` / `0` | `cycles=4`, `frames=125` (cross-thread unbind, same-binding repeat while `destroy_pending`, direct context switch, concurrent `ctx3` slot isolation), `fd_baseline=33 -> fd_after=33` (`fd_delta=0`), `errors=0` |
| `09_cross_thread_destroy_failed_unbind` | `--test-cross-thread-destroy-failed-unbind` | `0` | `0` | `0` | `0` | `0` / `0` | `failed_switch_ok=1`, `frames=24` (`win1` `frames_presented=17`, rollback `gen=2`), `fd_baseline=33 -> fd_after=33` (`fd_delta=0`), `errors=0` |
| `10_concurrent_stress_syncval` | `--test-concurrent-stress` | `0` | `0` | `0` | `0` | `0` / `0` | `stages=4`, `ctx_created=127`, `ctx_destroyed=127`, `ctx_reuses=41`, `surf_created=55`, `surf_destroyed=55`, `interleavings=21`, `frames=571`, `fd_baseline=35 -> fd_after=35` (`fd_delta=0`), `errors=0` |

### P1 Concurrent Lifecycle Stress (`--test-concurrent-stress` & `--test-concurrent-stress-fi`)

- **Production Shim (`GLX_VK_DEBUG=1 GLX_VK_ONLY_COMM=test_glx ./run-with-shim.sh ./test_glx --test-concurrent-stress`):** 3 repeated runs + post-`P2-e` regression run all exited `0` (`frames=730 / 939 / 703 / 946`, `ctx_created=127`, `ctx_destroyed=127`, `ctx_reuses=41`, `surf_created=55`, `surf_destroyed=55`, `interleavings=21`, `fd_baseline=35 -> fd_after=35`, `fd_delta=0`, `errors=0`, `0` unexpected fallbacks on primary shim windows).
- **Native Baseline (`GLX_VK_DISABLE=1`):** exited `0` (`frames=261`, `fd_baseline=34 -> fd_after=34`, `fd_delta=0`, `errors=0`).
- **P1-A Fault-Injection Repro (`libglx_vk_present_fi.so`, `GLX_VK_FAULT_POINT=sync_interop_swap GLX_VK_FAULT_AT=3 GLX_VK_FAULT_COUNT=1`, `--test-concurrent-stress-fi`):** exited `0` (`p1a_failed_mc_ok=1`, `fill_windows=16`, `frames=23`, `fd_baseline=28 -> fd_after=28`, `fd_delta=0`, `errors=0`), confirming failed `glXMakeCurrent` on a `shim_disabled` surface preserves `ref_count` and prevents premature slot reclaim.

### Host-Only ThreadSanitizer (`make test-tsan`)

- **Harness (`test_tsan_registry.c`):** Unity-built under `gcc -fsanitize=thread -g -O1 -Wall -Wextra -Werror` with headless CPU-only X11/GLX/GL/Vulkan stubs (no X server or GPU driver), wired into GitHub Actions CI (`make test-tsan` with `TSAN_OPTIONS="halt_on_error=1:second_deadlock_stack=1"`).
- **Coverage & Result:** 5 concurrent scenarios (`>32` contexts + P2-a first-bind race, `>16` surfaces + `glXDestroyWindow` mid-swap, cross-thread destroy + `target_busy` rollback, P1-B same-window guard + P1-A `shim_disabled` failed-`MakeCurrent`, and concurrent `glXSwapInterval*` + GL hot-path hooks + teardown): `48` total worker-thread instances spawned across sequential scenario groups (max `4` concurrent workers at a time, joined between groups), `~1,800` ops (`1,836 / 1,791 / 1,847`), 3/3 runs `EXIT=0`, **0 data races**, **0 TSan suppressions**.
- **Scope:** Because the harness uses CPU-only X11/GLX/GL/Vulkan stubs, it verifies shim logic and registry/lifecycle concurrency rather than internal NVIDIA driver, Xlib runtime, or Vulkan ICD thread safety.
- **Real Race Caught & Fixed (`P2-e`):** Initial TSan execution caught a real data race on `g_surfaces[i].shim_disabled` (`glXSwapBuffers` write under `surf_lock` at `src/glx_hooks.c:1702` vs. `alloc_surface_locked` read under `g_registry_lock` at `src/vk_surface.c:106`). Fixed cleanly with `__atomic_*` accessors in `src/internal.h` (`surf_is_initialized`/`surf_set_initialized`, `surf_is_shim_disabled`/`surf_set_shim_disabled`, `surf_load_cur`/`surf_store_cur`, `surf_inc_gl_errors`/`surf_load_gl_errors`).

### Failed-Unbind Fault-Injection Rollback (`unbind_makecurrent_fail`)

Under `libglx_vk_present_fi.so` with `GLX_VK_FAULT_POINT=unbind_makecurrent_fail GLX_VK_FAULT_AT=1 GLX_VK_FAULT_COUNT=1` (`--test-cross-thread-destroy-failed-unbind --expect-failed-unbind`), both failed-switch (`gen=2`) and failed-unbind (`gen=3`) transactional rollbacks completed with exit `0`: `failed_switch_ok=1`, `failed_unbind_ok=1`, `frames=36` (`win1` `frames_presented=29`), `fd_baseline=33 -> fd_after=33` (`fd_delta=0`), `errors=0`, `vk_errors=0`, `gl_errors=0`, and `0` native GLX fallbacks.

### Production Stress Run (`--test-stress`)

Full default stress verification (`timeout 30s env GLX_VK_DEBUG=1 ./run-with-shim.sh ./test_glx --test-stress`) completed with exit `0`: `resizes=60`, `contexts=40` (non-current `glXDestroyContext` while `ctx1` remains current across both FBO `0` and an app-owned FBO), `windows=24` (`> MAX_SURFACES=16`), `frames=296` (`win1` `frames_presented=168`, `resizes=60`), `fd_baseline=65 -> fd_after=65` (`fd_delta=0`), `errors=0`, `vk_errors=0`, `gl_errors=0`, and `0` native GLX fallbacks.

## Scope & Known Limitations

- **Single-hardware coverage:** Results above are from a single testbed (Arch Linux, Hyprland + XWayland, NVIDIA Hybrid PRIME RTX 3050 Ti Laptop); broader distro/compositor/driver matrix testing is still pending.
- **Failed-transition test scope:** Rollback coverage distinguishes three distinct failure modes:
  1. *Shim-level rejected switch (`target_busy`):* tested directly in `--test-cross-thread-destroy-failed-unbind` when switching to a context already current on another thread.
  2. *Fault-injected driver-call result (`unbind_makecurrent_fail`):* tested under `libglx_vk_present_fi.so` by forcing `res = False` before calling `real_glXMakeCurrent(None, NULL)`.
  3. *Actual GLX driver failure:* an unsolicited `False` return from `real_glXMakeCurrent` on a valid native driver call is not yet deterministically reproduced on the native NVIDIA driver.
- **Cross-API SyncVal boundary:** Khronos Synchronization Validation tracks Vulkan-side command buffers, image layout transitions, pipeline barriers, fences, queues, and WSI semaphores; it does not inspect OpenGL-side memory or semaphore internals across the external-FD (`VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT` / `VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT`) boundary.
