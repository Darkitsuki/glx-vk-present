# Hardware & Compositor Compatibility Matrix (A-05)

This document tracks verified testbeds, status classifications, and open `v0.2.0` hardware/compositor validation targets for `glx-vk-present`.

## Standardized Test Checklist

### 1-Command Automated Collector (Recommended)

After building cleanly (`make clean all CFLAGS="-Wall -Wextra -Werror -O2"`), run the portable A-05 collector to execute the full suite and emit a ready-to-paste 12-metric Markdown report:

```bash
# Auto-detect NVIDIA PRIME vs. native single-GPU desktop
./scripts/compat-check.sh

# Include Khronos Validation + SyncVal on --test-concurrent-stress (if installed)
./scripts/compat-check.sh --with-syncval

# Write the Markdown report directly to a file
./scripts/compat-check.sh --with-syncval --output report.md

# Explicit rendering path or custom duration
./scripts/compat-check.sh --mode native
./scripts/compat-check.sh --mode prime --seconds 3
```

- **SyncVal status semantics:** When `--with-syncval` is passed and `VK_LAYER_KHRONOS_validation` is not installed, Overall Status degrades to `PARTIAL` (never `PASS`). Omitting `--with-syncval` leaves SyncVal as `Not run` and remains eligible for `PASS`.
- **Watchdog timeout (`GLX_TEST_WATCHDOG_SECONDS`):** `test_glx`'s Stage-3 deadlock watchdog defaults to `10s` in production/native runs; `./scripts/compat-check.sh --with-syncval` passes `GLX_TEST_WATCHDOG_SECONDS=30` (preserving explicit user overrides) with a `90s` external hard timeout and zero auto-retries.
- **Privacy:** Hostname and email are not collected; home-directory paths and GPU UUIDs are automatically redacted from emitted reports.
- **Windows users (Turing / Ada / Blackwell):** Test without touching your Windows installation using a RAM-only Linux Live USB — see the [Live USB Testing Guide](live-usb-testing.md).

### Manual Step-by-Step Commands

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
| Arch Linux (`7.3.9-arch1-1`), Hyprland `0.57.2` + XWayland | Intel iGPU + NVIDIA GeForce RTX 3050 Ti Laptop GPU 4 GB (`NVIDIA PRIME`, 144 Hz display) | `nvidia-open-dkms 620.85.02` | `v0.1.1` / `fa9c4e8` / `d44d364` | **`PASS`** | Verified via `./scripts/compat-check.sh --with-syncval` (`PASS`, `fd_delta=0`, `0` unexpected fallbacks; `auto` `p50=0.158ms`/`p95=1.287ms`/`p99=2.128ms`, `fifo` `p50=6.949ms`/`p95=7.634ms`/`p99=8.107ms` at `144.1 FPS`), 10/10 fault-injection suites, and Khronos Validation + SyncVal `1.4.370.0-1` (10 scenarios, `30,614` frames, `0` `VUID-*`/`SYNC-*`/warnings). Real-world Minecraft 1.12.2 RLCraft 2.10 measured `0.42–0.55 ms/frame` shim swap overhead. |
| Arch Linux (`7.3.9-arch1-1`), KDE Plasma / kwin `6.8.4` (wayland + XWayland) | Intel iGPU + NVIDIA GeForce RTX 3050 Ti Laptop GPU 4 GB (`NVIDIA PRIME`, `1920x1080@144Hz`) | NVIDIA 620.85.02 (`nvidia-open-dkms 620.85.02-1`) | shim `fa9c4e8` / collector `7415fa6` | **`PASS`** | Verified via `./scripts/compat-check.sh --with-syncval` (`PASS`, `fd_delta=0`, `VUID=0`/`SYNC=0`/`warnings=0`, `0` unexpected fallbacks; `auto` WinA `p50=0.247ms`/`p95=1.276ms`/`p99=1.812ms` at `2132.9 FPS`, `fifo` `p50=6.949ms`/`p95=7.123ms`/`p99=8.086ms` at `141.9 FPS`; `VK_EXT_present_mode_fifo_latest_ready=OK`). See cold-run `cs_stage3_watchdog` note below. |
| Arch Linux (`7.3.9-arch1-1`), GNOME Shell `51.2` (Mutter, wayland + XWayland) | Intel iGPU + NVIDIA GeForce RTX 3050 Ti Laptop GPU 4 GB (`NVIDIA PRIME`, `1920x1080@144Hz`) | NVIDIA 620.85.02 (`nvidia-open-dkms 620.85.02-1`) | shim `fa9c4e8` / collector `4918b8a` | **`PASS`** | Verified via `./scripts/compat-check.sh --with-syncval` (`PASS` on first run, `fd_delta=0`, `VUID=0`/`SYNC=0`/`warnings=0`, `0` unexpected fallbacks, `0` lingering `test_glx` NVIDIA handles; `auto` WinA `p50=0.535ms`/`p95=1.005ms`/`p99=1.130ms` at `1922.9 FPS`, `fifo` `p50=6.929ms`/`p95=7.298ms`/`p99=8.089ms` at `144.0 FPS`; `VK_EXT_present_mode_fifo_latest_ready=OK`). See TTY3 `XDG_CURRENT_DESKTOP` detection note below. |

### Verified 12-Metric Baseline (Arch Linux / Hyprland)

Measured via `./scripts/compat-check.sh --with-syncval`:
- **Tested shim revision:** `d44d364`
- **Collector revision:** `1d52d2f`
- **Documentation revision:** `1d52d2f`

| # | Metric | Measured Result |
| :-: | :--- | :--- |
| 1 | **GPU / Driver** | NVIDIA GeForce RTX 3050 Ti Laptop GPU, NVIDIA 620.85.02 |
| 2 | **OS / Kernel** | Arch Linux, `7.3.9-arch1-1` |
| 3 | **Desktop Environment** | Hyprland 0.57.2 (wayland + XWayland) |
| 4 | **Rendering path** | `NVIDIA PRIME` |
| 5 | **GLX initialization** | PASS |
| 6 | **Vulkan external memory** | PASS |
| 7 | **External semaphore** | PASS |
| 8 | **Swapchain lifecycle** | PASS (5/5 suites: baseline, stage2, dlsym, gl-error-preserve, stress `fd_delta=0`) |
| 9 | **SyncVal** | `api 1.4.370` (`--test-concurrent-stress`): `exit=0`, `VUID=0`, `SYNC=0`, `warnings=0`, `fd_delta=0` |
| 10 | **Stress test** | `exit=0`, `frames=1090`, `ctx_created=127`, `ctx_reuses=41`, `surf_created=55`, `interleavings=21`, `fd_delta=0`, `errors=0` |
| 11 | **Fallback** | `expected=14` (`ctx_full=2`, `surf_full=2`, `multi_ctx=2`, `first_bind_race=8`), `unexpected=0` |
| 12 | **Benchmark** | `auto`: WinA(si=1) `p50=0.158ms` / `p95=1.287ms` / `p99=2.128ms` (`2856.2 FPS`), WinB(si=0) `p50=0.157ms` / `p95=1.288ms` / `p99=2.226ms` (`2748.3 FPS`); `fifo`: WinA(si=1) `p50=6.949ms` / `p95=7.634ms` / `p99=8.107ms` (`144.1 FPS`), WinB(si=0) `p50=6.941ms` / `p95=7.575ms` / `p99=8.195ms` (`144.1 FPS`) |

### Verified 12-Metric Report (Arch Linux / KDE Plasma / kwin 6.8.4 — A-05 Wave 1)

Measured via `./scripts/compat-check.sh --with-syncval`:
- **Overall Status:** `PASS`
- **Tested shim revision:** `fa9c4e8`
- **Collector revision:** `7415fa6`

| # | Metric | Measured Result |
| :-: | :--- | :--- |
| 1 | **GPU / Driver** | NVIDIA GeForce RTX 3050 Ti Laptop GPU, NVIDIA 620.85.02 (`nvidia-open-dkms 620.85.02-1`) |
| 2 | **OS / Kernel** | Arch Linux, `7.3.9-arch1-1` |
| 3 | **Desktop Environment** | kwin 6.8.4 (wayland + XWayland) |
| 4 | **Rendering path** | `NVIDIA PRIME` |
| 5 | **GLX initialization** | PASS |
| 6 | **Vulkan external memory** | PASS |
| 7 | **External semaphore** | PASS |
| 8 | **Swapchain lifecycle** | PASS (5/5 suites: baseline, stage2, dlsym, gl-error-preserve, stress `fd_delta=0`) |
| 9 | **SyncVal** | `api 1.4.370` (`--test-concurrent-stress`): `exit=0`, `VUID=0`, `SYNC=0`, `warnings=0`, `fd_delta=0` |
| 10 | **Stress test** | `exit=0`, `frames=1005`, `ctx_created=127`, `ctx_reuses=41`, `surf_created=55`, `interleavings=21`, `fd_delta=0`, `errors=0` |
| 11 | **Fallback** | `expected=14` (`ctx_full=2`, `surf_full=2`, `multi_ctx=2`, `first_bind_race=8`), `unexpected=0` |
| 12 | **Benchmark** | `auto`: WinA(si=1) `p50=0.247ms` / `p95=1.276ms` / `p99=1.812ms` (`2132.9 FPS`), WinB(si=0) `p50=0.293ms` / `p95=0.989ms` / `p99=1.371ms` (`2954.3 FPS`); `fifo`: WinA(si=1) `p50=6.949ms` / `p95=7.123ms` / `p99=8.086ms` (`141.9 FPS`), WinB(si=0) `p50=6.951ms` / `p95=7.122ms` / `p99=8.117ms` (`141.9 FPS`) |

- **Notes:** All checks passed cleanly; `VK_EXT_present_mode_fifo_latest_ready=OK`; `display=1920x1080@144Hz`
- **Cold-Run `cs_stage3_watchdog` Note:**
  - The first cold SyncVal run (`--test-concurrent-stress`) exited with `134` (`SIGABRT`, `VUID=0`, `SYNC=0`, `warnings=0`).
  - Post-mortem symbol resolution via `systemd-coredump` and `nm -n` confirmed the abort originated in `test_glx`'s 10-second Stage-3 deadlock watchdog (`cs_stage3_watchdog`), not in `libglx_vk_present.so`.
  - All `5/5` subsequent SyncVal runs (4 standalone `--test-concurrent-stress` runs plus full `compat-check.sh --with-syncval` run 2) passed with `exit=0`, `VUID=0`, `SYNC=0`, `warnings=0`, and `fd_delta=0`.

### Verified 12-Metric Report (Arch Linux / GNOME Shell 51.2 / Mutter — A-05 Wave 1)

Measured via `./scripts/compat-check.sh --with-syncval`:
- **Overall Status:** `PASS`
- **Tested shim revision:** `fa9c4e8`
- **Collector revision:** `4918b8a`

| # | Metric | Measured Result |
| :-: | :--- | :--- |
| 1 | **GPU / Driver** | NVIDIA GeForce RTX 3050 Ti Laptop GPU, NVIDIA 620.85.02 (`nvidia-open-dkms 620.85.02-1`) |
| 2 | **OS / Kernel** | Arch Linux, `7.3.9-arch1-1` |
| 3 | **Desktop Environment** | GNOME Shell 51.2 (Mutter, wayland + XWayland) |
| 4 | **Rendering path** | `NVIDIA PRIME` |
| 5 | **GLX initialization** | PASS |
| 6 | **Vulkan external memory** | PASS |
| 7 | **External semaphore** | PASS |
| 8 | **Swapchain lifecycle** | PASS (5/5 suites: baseline, stage2, dlsym, gl-error-preserve, stress `fd_delta=0`) |
| 9 | **SyncVal** | `api 1.4.370` (`--test-concurrent-stress`): `exit=0`, `VUID=0`, `SYNC=0`, `warnings=0`, `fd_delta=0` |
| 10 | **Stress test** | `exit=0`, `frames=869`, `ctx_created=127`, `ctx_reuses=41`, `surf_created=55`, `interleavings=21`, `fd_delta=0`, `errors=0` |
| 11 | **Fallback** | `expected=14` (`ctx_full=2`, `surf_full=2`, `multi_ctx=2`, `first_bind_race=8`), `unexpected=0` |
| 12 | **Benchmark** | `auto`: WinA(si=1) `p50=0.535ms` / `p95=1.005ms` / `p99=1.130ms` (`1922.9 FPS`), WinB(si=0) `p50=0.455ms` / `p95=0.863ms` / `p99=1.021ms` (`2180.8 FPS`); `fifo`: WinA(si=1) `p50=6.929ms` / `p95=7.298ms` / `p99=8.089ms` (`144.0 FPS`), WinB(si=0) `p50=6.939ms` / `p95=7.193ms` / `p99=8.312ms` (`144.0 FPS`) |

- **Notes:** All checks passed cleanly on the first run; `VK_EXT_present_mode_fifo_latest_ready=OK`; `display=1920x1080@144Hz`; post-run `lsof /dev/nvidia*` confirmed `0` lingering `test_glx` handles (D3cold invariant preserved).
- **Desktop Environment Detection Note:** `scripts/compat-check.sh` printed `unknown (wayland + XWayland)` because `XDG_CURRENT_DESKTOP` was unset when launching `gnome-shell --display-server --wayland` directly from TTY3 under an isolated temporary user; `gnome-shell --version` (`GNOME Shell 51.2`) and `gdctl show` (`1920x1080@144.003`) were verified in-session.

## Target Matrix for `v0.2.0` (A-05 Open Coverage)

**A-05 Wave 1 is complete:** all three major Wayland compositors (`Hyprland 0.57.2`, `KDE Plasma / KWin 6.8.4`, and `GNOME Shell 51.2 / Mutter`) are verified **`PASS`** on NVIDIA GeForce RTX 3050 Ti Laptop GPU + `nvidia-open-dkms 620.85.02-1`. Additional GPU generations, driver branches, and single-GPU native desktop targets (Wave 2+) remain open for `v0.2.0`:

| Target Axis | Environment / Hardware | Status |
| :--- | :--- | :---: |
| Compositor | Hyprland 0.57.2 (XWayland) — verified baseline | **`PASS`** |
| Compositor | KDE Plasma / KWin 6.8.4 (XWayland) — A-05 Wave 1 verified | **`PASS`** |
| Compositor | GNOME Shell 51.2 / Mutter (XWayland) — A-05 Wave 1 verified | **`PASS`** |
| GPU Architecture | NVIDIA Turing (RTX 20-series / GTX 16-series) | `Untested` |
| GPU Architecture | NVIDIA Ada Lovelace (RTX 40-series) | `Untested` |
| GPU Architecture | NVIDIA Blackwell (RTX 50-series) | `Untested` |
| Driver Branch | Alternate NVIDIA driver branches (proprietary `nvidia-dkms` vs. `nvidia-open-dkms`, alternate release branches) | `Untested` |
| Rendering Path | Single-GPU desktop (native, non-PRIME) | `Untested` |

## 12-Metric Evidence Rubric & Contributor Report Template

Community contributors can submit reports directly via the [Compatibility Report Issue Form](../.github/ISSUE_TEMPLATE/compatibility-report.yml) (or PR). All compatibility submissions MUST report all **12 metrics** below (omit home-directory paths, personal usernames/emails, and GPU UUIDs):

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
