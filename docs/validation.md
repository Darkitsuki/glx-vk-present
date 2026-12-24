# Runtime Validation (`VK_LAYER_KHRONOS_validation` + SyncVal)

This document records the **A-04** runtime validation pass verifying `glx-vk-present` under Khronos Core Validation and Synchronization Validation (SyncVal).

## Test Environment

- **Date:** `2026-12-25`
- **Commit / Release:** `7ef19f1` (`v0.1.1`)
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

### 2. Run the 9-Scenario Validation Matrix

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
```

## Validation Matrix Results

Across all 9 lifecycle scenarios (**30,043 total presented frames**): **0 `VUID-*` errors**, **0 `SYNC-*` hazards**, **0 validation warnings**, **0 `vk_errors`/`gl_errors`**, and **0 native GLX fallbacks**.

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

### Failed-Unbind Fault-Injection Rollback (`unbind_makecurrent_fail`)

Under `libglx_vk_present_fi.so` with `GLX_VK_FAULT_POINT=unbind_makecurrent_fail GLX_VK_FAULT_AT=1 GLX_VK_FAULT_COUNT=1` (`--test-cross-thread-destroy-failed-unbind --expect-failed-unbind`), both failed-switch (`gen=2`) and failed-unbind (`gen=3`) transactional rollbacks completed with exit `0`: `failed_switch_ok=1`, `failed_unbind_ok=1`, `frames=36` (`win1` `frames_presented=29`), `fd_baseline=33 -> fd_after=33` (`fd_delta=0`), `errors=0`, `vk_errors=0`, `gl_errors=0`, and `0` native GLX fallbacks.

### Production Stress Run (`--test-stress`)

Full default stress verification (`timeout 30s env GLX_VK_DEBUG=1 ./run-with-shim.sh ./test_glx --test-stress`) completed with exit `0`: `resizes=60`, `contexts=40` (non-current `glXDestroyContext` while `ctx1` remains current across both FBO `0` and an app-owned FBO), `windows=24` (`> MAX_SURFACES=16`), `frames=296` (`win1` `frames_presented=168`, `resizes=60`), `fd_baseline=65 -> fd_after=65` (`fd_delta=0`), `errors=0`, `vk_errors=0`, `gl_errors=0`, and `0` native GLX fallbacks.

## Scope & Known Limitations

- **Single-hardware coverage:** Results above are from a single testbed (Arch Linux, Hyprland + XWayland, NVIDIA Hybrid PRIME RTX 3050 Ti Laptop); broader distro/compositor/driver matrix testing is still pending.
- **Cross-API SyncVal boundary:** Khronos Synchronization Validation tracks Vulkan-side command buffers, image layout transitions, pipeline barriers, fences, queues, and WSI semaphores; it does not inspect OpenGL-side memory or semaphore internals across the external-FD (`VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT` / `VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT`) boundary.
