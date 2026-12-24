# Hardware & Compositor Compatibility Matrix (A-05)

This document tracks verified testbeds, status classifications, and open `v0.2.0` hardware/compositor validation targets for `glx-vk-present`.

## Standardized Test Checklist

Build cleanly (`make clean all CFLAGS="-Wall -Wextra -Werror -O2"`), then run:

```bash
# 1. Extension & GL/Vulkan UUID probe
env -u __EGL_VENDOR_LIBRARY_FILENAMES -u MESA_VK_DEVICE_SELECT \
  __NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia __VK_LAYER_NV_optimus=NVIDIA_only \
  ./probe

# 2. Core, regression, and concurrent lifecycle stress suites
GLX_VK_DEBUG=1 ./run-with-shim.sh ./test_glx --seconds 2
GLX_VK_DEBUG=1 ./run-with-shim.sh ./test_glx --test-stage2 --seconds 2
GLX_VK_DEBUG=1 ./run-with-shim.sh ./test_glx --test-dlsym --seconds 2
GLX_VK_DEBUG=1 ./run-with-shim.sh ./test_glx --test-gl-error-preserve
GLX_VK_DEBUG=1 ./run-with-shim.sh ./test_glx --test-stress
GLX_VK_DEBUG=1 GLX_VK_ONLY_COMM=test_glx ./run-with-shim.sh ./test_glx --test-concurrent-stress

# 3. Multi-window contention & frame-time benchmark (auto & fifo)
./run-with-shim.sh ./test_glx --test-multi-window --seconds 2
GLX_VK_PRESENT_MODE=fifo ./run-with-shim.sh ./test_glx --test-multi-window --seconds 2
```

- **Recommended:** Run the `VK_LAYER_KHRONOS_validation` + SyncVal matrix documented in [docs/validation.md](validation.md).

## Status Taxonomy (P2 – A-05)

Every compatibility entry and contributor report MUST use one of these 4 status levels. **Never classify missing required Vulkan/GL extensions or platform capabilities as `FAIL`**—those belong under `UNSUPPORTED`.

| Status | Definition |
| :--- | :--- |
| **`PASS`** | All requirements met: checklist exits `0` with `gl_errors=0`, `vk_errors=0`, `fd_delta <= 2` in stress tests, `0` unexpected native GLX fallbacks, `0` SyncVal `VUID-*`/`SYNC-*` errors (when run), and clean GPU teardown (`lsof /dev/nvidia* 2>/dev/null \| grep -c test_glx` == `0` for Hybrid PRIME D3cold). |
| **`PARTIAL`** | Runs with documented limits or intentional fallback (e.g., optional `VK_EXT_present_mode_fifo_latest_ready` absent, compositor-specific resize quirk, or an explicit `GLX_VK_PRESENT_MODE` override required). |
| **`FAIL`** | Functional bug or correctness violation on a supported stack (e.g., initialization or swap failure/crash/hang, unexpected native GLX fallback, non-zero `gl_errors`/`vk_errors`, SyncVal `VUID-*`/`SYNC-*` hazard, or FD leak `fd_delta > 2`). |
| **`UNSUPPORTED`** | Missing required Vulkan/GL extension or platform capability (e.g., missing `GL_EXT_memory_object_fd`, `GL_EXT_semaphore_fd`, `VK_KHR_external_memory_fd`, `VK_KHR_external_semaphore_fd`, mismatched GL/Vulkan device UUIDs, or non-X11/XWayland environment). |

## Verified Configurations

| OS / Compositor | GPU / Rendering Path | Driver | Shim Version / Commit | Status | Notes |
| :--- | :--- | :--- | :--- | :---: | :--- |
| Arch Linux, Hyprland + XWayland | Intel iGPU + NVIDIA GeForce RTX 3050 Ti Laptop GPU 4 GB (`NVIDIA PRIME`, 144 Hz display) | `nvidia-open-dkms 620.85.02` | `v0.1.1` / `fa9c4e8` | **`PASS`** | Baseline suites, 10/10 fault-injection suites, `--test-gl-error-preserve`, `--test-multi-window` (`144.0 FPS` `FIFO`; `p99 2.71–2.87 ms` in `auto` under load), `--test-stress` (`fd_delta=0`), `--test-concurrent-stress` (`fd_delta=0`, `errors=0`), and Khronos Validation + SyncVal `1.4.370.0-1` (10 scenarios, `30,614` frames, `0` `VUID-*`/`SYNC-*`/warnings, `0` unexpected fallbacks). Real-world Minecraft 1.12.2 RLCraft 2.10 measured `0.42–0.55 ms/frame` shim swap overhead. |

## Target Matrix for `v0.2.0` (A-05 Open Coverage)

| Target Axis | Environment / Hardware | Status |
| :--- | :--- | :---: |
| Compositor | Hyprland (XWayland) — verified baseline | **`PASS`** |
| Compositor | KDE Plasma / KWin (XWayland) | `Untested` |
| Compositor | GNOME / Mutter (XWayland) | `Untested` |
| GPU Architecture | NVIDIA Turing (RTX 20-series / GTX 16-series) | `Untested` |
| GPU Architecture | NVIDIA Ada Lovelace (RTX 40-series) | `Untested` |
| GPU Architecture | NVIDIA Blackwell (RTX 50-series) | `Untested` |
| Driver Branch | Alternate NVIDIA driver branches (proprietary `nvidia-dkms` vs. `nvidia-open-dkms`, alternate release branches) | `Untested` |
| Rendering Path | Single-GPU desktop (native, non-PRIME) | `Untested` |

## 12-Metric Evidence Rubric & Contributor Report Template

All contributor compatibility submissions via PR or Issue MUST report all **12 metrics** below (omit home-directory paths, personal usernames/emails, and GPU UUIDs):

| # | Metric | Required Evidence |
| :-: | :--- | :--- |
| 1 | **GPU / Driver** | Exact GPU model and driver package/version |
| 2 | **OS / Kernel** | Distribution and exact kernel version (`uname -r`) |
| 3 | **Desktop Environment** | Compositor / DE (`Hyprland`, `KDE Plasma / KWin`, `GNOME / Mutter`, etc.) |
| 4 | **Rendering path** | `NVIDIA PRIME` or `native` |
| 5 | **GLX initialization** | `PASS` / `FAIL` |
| 6 | **Vulkan external memory** | `PASS` / `FAIL` / `UNSUPPORTED` (`GL_EXT_memory_object_fd` + `VK_KHR_external_memory_fd`) |
| 7 | **External semaphore** | `PASS` / `FAIL` / `UNSUPPORTED` (`GL_EXT_semaphore_fd` + `VK_KHR_external_semaphore_fd`) |
| 8 | **Swapchain lifecycle** | `PASS` / `FAIL` (create, resize, present-mode switch, teardown) |
| 9 | **SyncVal** | `VUID` / `SYNC` / warning counts (plus `vulkan-validation-layers` version, or `N/A` if not run) |
| 10 | **Stress test** | `--test-concurrent-stress`: exit code, frames, `fd_delta` |
| 11 | **Fallback** | Expected vs. unexpected native GLX fallback count and reason (if any) |
| 12 | **Benchmark** | Frame-time `p50` / `p95` / `p99` (e.g., from `--test-multi-window` or real workload) |

### Copy-Paste Report Template

```markdown
- **Overall Status:** <PASS | PARTIAL | FAIL | UNSUPPORTED>
- **Shim Commit / Tag:** <short SHA or tag>
1. **GPU / Driver:** <exact GPU model>, <driver package & version>
2. **OS / Kernel:** <distro>, `<uname -r>`
3. **Desktop Environment:** <Hyprland | KDE Plasma / KWin | GNOME / Mutter | ...> + XWayland
4. **Rendering path:** <NVIDIA PRIME | native>
5. **GLX initialization:** <PASS | FAIL>
6. **Vulkan external memory:** <PASS | FAIL | UNSUPPORTED>
7. **External semaphore:** <PASS | FAIL | UNSUPPORTED>
8. **Swapchain lifecycle:** <PASS | FAIL>
9. **SyncVal:** <layer version — VUID=..., SYNC=..., warnings=... | N/A>
10. **Stress test (`--test-concurrent-stress`):** `exit=...`, `frames=...`, `fd_delta=...`
11. **Fallback:** `expected=...`, `unexpected=...` (<notes if non-zero>)
12. **Benchmark:** `p50=... ms`, `p95=... ms`, `p99=... ms` (<workload / mode>)
- **Notes / Quirks:** <any compositor, driver, or present-mode observations>
```
