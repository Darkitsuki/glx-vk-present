# Changelog

All notable changes to `glx-vk-present` are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [0.1.1] - 2026-12-25

### Fixed & Hardened
- **Preserve application OpenGL error queue (`A-01`):** Removed unconditional `real_glGetError()` draining and polling from production paths (`init_vulkan_surface()`, `sync_context_interop()`, and `make_current_common()`), replacing them with non-destructive GL extension token (`GL_EXT_memory_object`, `GL_EXT_memory_object_fd`, `GL_EXT_semaphore`, `GL_EXT_semaphore_fd`), entrypoint, non-zero object handle, and FBO completeness checks; gated all remaining diagnostic `real_glGetError()` checks strictly behind `GLX_VK_CHECK_GL_ERRORS=1`.
- **Validate `VkSurfaceCapabilitiesKHR` during swapchain creation (`A-02`):** Verify `VK_IMAGE_USAGE_TRANSFER_DST_BIT` support, dynamically select `compositeAlpha` from `supportedCompositeAlpha` (`OPAQUE` -> `INHERIT` -> `PRE_MULTIPLIED` -> `POST_MULTIPLIED`), log capability masks under `GLX_VK_DEBUG=1`, and fall back cleanly to native GLX when unsupported.
- **Harden Vulkan two-step enumerate/query & allocation paths (`A-03`):** Added step-1/step-2 `VkResult` checks, bounded 3-attempt `VK_INCOMPLETE` retry loops, zero-count rejection, `NULL` allocation checks, and leak-free cleanup across the 5 `VkResult`-returning enumerate/query APIs (`vkGetSwapchainImagesKHR`, `vkEnumeratePhysicalDevices`, `vkEnumerateDeviceExtensionProperties`, `vkGetPhysicalDeviceSurfaceFormatsKHR`, and `vkGetPhysicalDeviceSurfacePresentModesKHR`). Separately hardened `void`-returning `vkGetPhysicalDeviceQueueFamilyProperties()` to reject zero queue-family counts, check `calloc` for `NULL`, verify the post-query element count, validate `vkGetPhysicalDeviceSurfaceSupportKHR()` return status, and free resources cleanly on invalid data.
- **Synchronize `VkApplicationInfo` version (`A-06`):** Updated `applicationVersion` and `engineVersion` to `VK_MAKE_VERSION(0, 1, 1)` to match the `v0.1.1` release.

### Added
- **GL error-preservation regression test (`test_glx --test-gl-error-preserve`):** Verifies pre-existing application `GL_INVALID_ENUM` errors survive initial pbuffer-to-window `glXMakeCurrent`, `glXSwapBuffers`, `glXSwapIntervalEXT` mode switches, and two-context handoffs without triggering false fallback, followed by clean normal frames.

## [0.1.0] - 2026-12-25

### Added
- **Zero-host-copy GLX-to-Vulkan presentation shim (`libglx_vk_present.so`):** Isolates OpenGL/GLX rendering onto an offscreen external-memory (`VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT` + `GL_EXT_memory_object_fd`) optimal-tiled ring buffer with explicit binary semaphore sync (`VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT` + `GL_EXT_semaphore_fd`), presenting via Vulkan Xlib WSI (`vkCmdBlitImage` Y-flip).
- **LWJGL 2 & GLX 1.3 compatibility:** Safe `dlsym` interposition (`dlvsym` resolution, `_Thread_local` re-entrancy guard, `dladdr` driver-caller bypass, `RTLD_LOCAL` handle capture) and `GLXWindow -> X11 Window` mapping (`glXCreateWindow`, `glXDestroyWindow`, `glXGetCurrentDrawable`, `glXGetCurrentReadDrawable`).
- **Complete FBO 0 interception:** Independent per-context `GL_READ_FRAMEBUFFER` / `GL_DRAW_FRAMEBUFFER` tracking across `glBindFramebuffer{,EXT,ARB}`, `glDrawBuffer`, `glDrawBuffers{,ARB}`, `glReadBuffer`, `glGetIntegerv`, and `glGetFramebufferAttachmentParameteriv{,EXT}`, backed by a `GL_DEPTH24_STENCIL8` renderbuffer.
- **Dynamic swap-interval & present-mode control:** Hooks `glXSwapInterval{EXT,MESA,SGI}` with automatic `VK_EXT_present_mode_fifo_latest_ready` negotiation and graceful `FIFO` fallback, plus `GLX_VK_PRESENT_MODE`, `GLX_VK_SLOTS`, `GLX_VK_ONLY_COMM`, `GLX_VK_LOG`, `GLX_VK_DEBUG`, `GLX_VK_PROFILE`, `GLX_VK_CHECK_GL_ERRORS`, and `GLX_VK_DISABLE`.
- **Modular 5-file `src/` architecture:** Split the shim into `src/internal.h`, `src/config_log.c`, `src/vk_surface.c`, `src/gl_interop.c`, and `src/glx_hooks.c` with strict `SHIM_INTERNAL` hidden visibility preserving an exact 24-symbol exported `LD_PRELOAD` ABI.
- **Compile-gated fault-injection target (`libglx_vk_present_fi.so`):** Zero-overhead in production builds (`#ifdef GLX_VK_ENABLE_FAULT_INJECT`), with `GLX_VK_FAULT_POINT`, `GLX_VK_FAULT_AT`, and `GLX_VK_FAULT_COUNT` plus `test_glx --test-fault` / `--test-fault-handoff` covering 10 failure scenarios.
- **Multi-window contention benchmark (`test_glx --test-multi-window`):** Two independent X11 `Display`/window `pthread`s (`--win-a-load N`, barrier-synchronized start, warmup exclusion) reporting `avg_fps`, `p50`/`p95`/`p99`/`max`, and `1% low` FPS.
- **GPU-free GitHub Actions CI (`.github/workflows/ci.yml`):** Enforces `-Wall -Wextra -Werror -O2` builds for production and fault-injection targets, verifies zero fault symbols in `libglx_vk_present.so`, runs `shellcheck` and `cppcheck`, and checks portability against hardcoded home-directory paths.
- **Standalone tools & docs:** Extension/UUID `probe`, portable `run-with-shim.sh` launcher, `README.md`, and MIT `LICENSE`.

### Fixed & Hardened
- **Vulkan fence & semaphore lifecycle in `glXSwapBuffers()`:** Reordered swap stages (`vkWaitForFences` -> bounded `vkAcquireNextImageKHR` with transient skip on `0x0` geometry / repeated `OUT_OF_DATE` -> command buffer recording -> `glSignalSemaphoreEXT` + `glFlush` -> `vkResetFences` immediately before `vkQueueSubmit`), eliminating permanent fence deadlocks and orphaned signaled semaphores on early returns.
- **Swapchain retirement & recreate safety:** Destroyed retired `oldSwapchain` handles when `vkCreateSwapchainKHR()` fails; converted `recreate_surface_and_sync_ctx()` to return `bool` with defensive WSI semaphore recreation after `vkDeviceWaitIdle` so failed recreates never submit `VK_NULL_HANDLE` resources.
- **Unified automatic native GLX fallback (`shim_disabled`):** On unrecoverable errors in `make_current_common()`, `glXSwapBuffers()`, or swapchain recreation, cleanly tears down Vulkan resources, latches per-surface native pass-through, rebinds the context directly to the real X11 drawable, restores logical FBO/draw/read buffer bindings (or prior GLX binding if native rebind fails), clears TLS bindings, and forwards subsequent `glXSwapBuffers` / `glXSwapInterval*` calls natively.
- **Multi-threaded initialization safety:** Serialized `query_x11_window()` (`XSetErrorHandler`) with a leaf mutex (`g_xerr_lock`) and guarded `resolve_gl_ext_procs()` with an atomic + leaf mutex (`g_ext_proc_lock`).

### Performance
- **Zero-stall swap hot path:** Removed per-frame X11 geometry round-trips in favor of reactive `VK_ERROR_OUT_OF_DATE_KHR` / `VK_SUBOPTIMAL_KHR` handling with a 250 ms throttled fallback and disabled per-frame `glGetError()` polling by default (`~0.42–0.55 ms/frame` measured swap overhead in Minecraft 1.12.2 RLCraft).
- **Two-tier locking (`g_registry_lock` + per-surface `g_surface_locks[]`):** Replaced the single global `g_lock` mutex so blocking Vulkan/WSI/X11/GLX calls never hold the registry lock, eliminating 1–3 s multi-window `FIFO` head-of-line stalls (`3.0`/`2.0` -> `144.0`/`144.0` FPS, max `< 9.8 ms`) and improving heavy-load `auto` multi-window performance (`+35%` avg FPS / `+56%` 1% low on Win A, `-34%` to `-39%` `p99` across both windows).

### Known Limitations
- OpenGL 4.5+ Direct State Access (DSA) FBO entrypoints (e.g., `glBlitNamedFramebuffer`, `glClearNamedFramebuffer*`) are not yet hooked.
- Targets X11 / XWayland (`VK_KHR_xlib_surface`) only.
- Developed and tested on NVIDIA Linux open-kernel / proprietary drivers.
