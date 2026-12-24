# Hardware & Compositor Compatibility Matrix (A-05)

This document tracks verified testbeds and open `v0.2.0` hardware/compositor validation targets for `glx-vk-present`.

## Standardized Test Checklist & Pass Criteria

Build cleanly (`make clean all CFLAGS="-Wall -Wextra -Werror -O2"`), then run:

```bash
# 1. Extension & GL/Vulkan UUID probe
env -u __EGL_VENDOR_LIBRARY_FILENAMES -u MESA_VK_DEVICE_SELECT \
  __NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia __VK_LAYER_NV_optimus=NVIDIA_only \
  ./probe

# 2. Core & regression suites
GLX_VK_DEBUG=1 ./run-with-shim.sh ./test_glx --seconds 2
GLX_VK_DEBUG=1 ./run-with-shim.sh ./test_glx --test-stage2 --seconds 2
GLX_VK_DEBUG=1 ./run-with-shim.sh ./test_glx --test-dlsym --seconds 2
GLX_VK_DEBUG=1 ./run-with-shim.sh ./test_glx --test-gl-error-preserve
GLX_VK_DEBUG=1 ./run-with-shim.sh ./test_glx --test-stress

# 3. Multi-window contention (auto & fifo)
./run-with-shim.sh ./test_glx --test-multi-window --seconds 2
GLX_VK_PRESENT_MODE=fifo ./run-with-shim.sh ./test_glx --test-multi-window --seconds 2
```

- **Optional (recommended):** Run the `VK_LAYER_KHRONOS_validation` + SyncVal matrix documented in [docs/validation.md](validation.md).
- **Result Definitions:**
  - **`PASS`:** All commands above exit `0` with `gl_errors=0`, `vk_errors=0`, `fd_delta <= 2` in `--test-stress`, `0` unexpected native GLX fallbacks, and clean GPU teardown (`lsof /dev/nvidia* 2>/dev/null | grep -c test_glx` == `0` for Hybrid PRIME D3cold).
  - **`PARTIAL`:** Core presentation works, but one or more optional features (e.g., `VK_EXT_present_mode_fifo_latest_ready`, multi-window `fifo` pacing, or a specific compositor resize path) degrades or requires an override.
  - **`FAIL`:** Shim fails to initialize, triggers unexpected native GLX fallback, reports non-zero `gl_errors`/`vk_errors`, leaks FDs (`fd_delta > 2`), or hangs.

## Verified Configurations

| OS / Compositor | GPU / Topology | Driver | Shim Version / Commit | Result | Notes |
| :--- | :--- | :--- | :--- | :---: | :--- |
| Arch Linux, Hyprland + XWayland | Intel iGPU + NVIDIA GeForce RTX 3050 Ti Laptop GPU 4 GB (Hybrid PRIME, 144 Hz display) | `nvidia-open-dkms 620.85.02` | `v0.1.1` + `main` (`glXDestroyContext` fix / `--test-stress`) | **`PASS`** | All baseline suites, 10/10 fault-injection suites, `--test-gl-error-preserve`, `--test-multi-window` (144.0 FPS `FIFO`), `--test-stress` (`resizes=60`, `contexts=40`, `windows=24`, `fd_delta=0`), and Khronos Validation + SyncVal `1.4.370.0-1` (7 scenarios, `29,894` frames, `0` errors/hazards). Real-world Minecraft 1.12.2 RLCraft 2.10 measured `0.42–0.55 ms/frame` shim swap overhead. |

## Target Matrix for `v0.2.0` (A-05 Open Coverage)

The following environments are tracked as open validation targets for `v0.2.0` and have **not** been tested yet:

| Target Axis | Environment / Hardware | Status |
| :--- | :--- | :---: |
| GPU Architecture | NVIDIA Turing (RTX 20-series / GTX 16-series) | `Untested` |
| GPU Architecture | NVIDIA Ada Lovelace (RTX 40-series) | `Untested` |
| GPU Architecture | NVIDIA Blackwell (RTX 50-series) | `Untested` |
| Driver Branch | Proprietary `nvidia-dkms` vs. `nvidia-open-dkms` | `Untested` |
| Compositor | KDE Plasma / KWin (XWayland) | `Untested` |
| Compositor | GNOME / Mutter (XWayland) | `Untested` |
| GPU Topology | Single-GPU desktop (non-PRIME) | `Untested` |

## Contributor Report Template

To add a verified row via PR or Issue, run the checklist above and paste the following (omit personal usernames, home-directory paths, and GPU UUIDs):

```markdown
- **OS / Compositor:** <distro>, <compositor> + XWayland
- **GPU / Topology:** <GPU model> (<single-GPU desktop | Hybrid PRIME>, <refresh rate> Hz)
- **Driver:** <nvidia-open-dkms | nvidia-dkms> <version>
- **Shim Commit:** <short SHA or tag>
- **Checklist Result:** <PASS | PARTIAL | FAIL>
  - `--test-stress`: `resizes=... contexts=... windows=... frames=... fd_delta=... errors=...`
  - `--test-multi-window` (`fifo`): WinA `... FPS`, WinB `... FPS`, `gl_errors=...`
  - Validation Layers + SyncVal *(optional)*: `<version> — VUID=..., SYNC=..., warnings=...`
- **Notes / Quirks:** <any compositor or present-mode observations>
```
