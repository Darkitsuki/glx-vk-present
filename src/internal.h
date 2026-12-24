#ifndef GLX_VK_INTERNAL_H
#define GLX_VK_INTERNAL_H

#define _GNU_SOURCE
#define GL_GLEXT_PROTOTYPES
#define VK_USE_PLATFORM_XLIB_KHR

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <dlfcn.h>
#include <pthread.h>

#include <X11/Xlib.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/glx.h>
#include <GL/glxext.h>
#include <vulkan/vulkan.h>

#define SHIM_INTERNAL __attribute__((visibility("hidden")))

#define MAX_SLOTS       3
#define MAX_SURFACES    16
#define MAX_CONTEXTS    32
#define MAX_GLX_WINDOWS 64
#define MAX_LOGGED_PASS 32

/* -------------------------------------------------------------------------- */
/* Real GLX / GL function pointer typedefs                                    */
/* -------------------------------------------------------------------------- */

typedef Bool (*PFN_glXMakeCurrent)(Display *, GLXDrawable, GLXContext);
typedef Bool (*PFN_glXMakeContextCurrent)(Display *, GLXDrawable, GLXDrawable, GLXContext);
typedef void (*PFN_glXSwapBuffers)(Display *, GLXDrawable);
typedef void (*PFN_glXDestroyContext)(Display *, GLXContext);
typedef __GLXextFuncPtr (*PFN_glXGetProcAddress)(const GLubyte *);
typedef int (*PFN_glXQueryContext)(Display *, GLXContext, int, int *);
typedef GLXFBConfig *(*PFN_glXChooseFBConfig)(Display *, int, const int *, int *);
typedef int (*PFN_glXGetFBConfigAttrib)(Display *, GLXFBConfig, int, int *);
typedef GLXPbuffer (*PFN_glXCreatePbuffer)(Display *, GLXFBConfig, const int *);
typedef void (*PFN_glXDestroyPbuffer)(Display *, GLXPbuffer);
typedef GLXWindow (*PFN_glXCreateWindow)(Display *, GLXFBConfig, Window, const int *);
typedef void (*PFN_glXDestroyWindow)(Display *, GLXWindow);
typedef GLXDrawable (*PFN_glXGetCurrentDrawable)(void);
typedef GLXDrawable (*PFN_glXGetCurrentReadDrawable)(void);
typedef GLXContext (*PFN_glXGetCurrentContext)(void);
typedef Display *(*PFN_glXGetCurrentDisplay)(void);
typedef void (*PFN_glXSwapIntervalEXT)(Display *, GLXDrawable, int);
typedef int (*PFN_glXSwapIntervalMESA)(unsigned int);
typedef int (*PFN_glXSwapIntervalSGI)(int);

typedef void (APIENTRY *PFN_glGetIntegerv)(GLenum, GLint *);
typedef void (APIENTRY *PFN_glDrawBuffer)(GLenum);
typedef void (APIENTRY *PFN_glReadBuffer)(GLenum);
typedef void (APIENTRY *PFN_glViewport)(GLint, GLint, GLsizei, GLsizei);
typedef void (APIENTRY *PFN_glScissor)(GLint, GLint, GLsizei, GLsizei);
typedef void (APIENTRY *PFN_glFlush)(void);
typedef GLenum (APIENTRY *PFN_glGetError)(void);
typedef const GLubyte *(APIENTRY *PFN_glGetString)(GLenum);
typedef void (APIENTRY *PFN_glGenTextures)(GLsizei, GLuint *);
typedef void (APIENTRY *PFN_glDeleteTextures)(GLsizei, const GLuint *);
typedef void (APIENTRY *PFN_glBindTexture)(GLenum, GLuint);
typedef void (APIENTRY *PFN_glTexParameteri)(GLenum, GLenum, GLint);

typedef void *(*PFN_dlsym)(void *, const char *);

/* -------------------------------------------------------------------------- */
/* Configuration, fault-injection & shared state types                        */
/* -------------------------------------------------------------------------- */

typedef enum {
    PM_OVERRIDE_AUTO = 0,
    PM_OVERRIDE_FIFO_LATEST_READY,
    PM_OVERRIDE_MAILBOX,
    PM_OVERRIDE_IMMEDIATE,
    PM_OVERRIDE_FIFO
} PresentModeOverride;

typedef enum {
    FP_NONE = 0,
    FP_SYNC_INTEROP_MAKECURRENT,
    FP_HANDOFF_RING_REFRESH,
    FP_SYNC_INTEROP_SWAP,
    FP_ACQUIRE_OUT_OF_DATE_ZERO_GEOM,
    FP_ACQUIRE_DOUBLE_OUT_OF_DATE,
    FP_ACQUIRE_OUT_OF_DATE_CREATE_SC_FAIL,
    FP_ACQUIRE_SURFACE_LOST,
    FP_QUEUE_SUBMIT_FAIL,
    FP_PRESENT_SURFACE_LOST,
    FP_RECREATE_CREATE_SC_FAIL,
    FP_RECREATE_SYNC_INTEROP_FAIL,
    FP_UNBIND_MAKECURRENT_FAIL
} FaultPoint;

typedef struct WindowSurface {
    bool in_use;
    bool initialized;
    bool shim_disabled;
    bool tearing_down;
    bool logged_teardown;

    Display *dpy;
    Window win;
    int ref_count;
    GLXContext last_ctx;

    uint32_t width;
    uint32_t height;
    uint32_t sc_width;
    uint32_t sc_height;
    uint64_t interop_gen;

    /* Vulkan core */
    VkInstance instance;
    VkPhysicalDevice phys_dev;
    VkDevice device;
    uint32_t queue_family;
    VkQueue queue;
    VkSurfaceKHR surface;
    VkSurfaceFormatKHR surface_format;

    /* Present mode & swap interval */
    bool fifo_latest_ready_dev_enabled;
    bool has_mailbox;
    bool has_immediate;
    bool has_fifo_latest_ready;
    int swap_interval;
    VkPresentModeKHR present_mode;

    PFN_vkGetMemoryFdKHR pfn_vkGetMemoryFdKHR;
    PFN_vkGetSemaphoreFdKHR pfn_vkGetSemaphoreFdKHR;

    /* Swapchain */
    VkSwapchainKHR swapchain;
    VkImage *sc_images;
    uint32_t sc_image_count;

    /* Commands & per-slot sync */
    VkCommandPool cmd_pool;
    VkCommandBuffer cmd[MAX_SLOTS];
    VkFence vk_fence[MAX_SLOTS];
    VkSemaphore vk_sem_image_avail[MAX_SLOTS];
    VkSemaphore vk_sem_render_finished[MAX_SLOTS];

    /* Vulkan interop ring (exported to ContextEntry via OPAQUE_FD) */
    VkImage interop_img[MAX_SLOTS];
    VkDeviceMemory interop_mem[MAX_SLOTS];
    VkDeviceSize interop_mem_size[MAX_SLOTS];
    bool interop_dedicated[MAX_SLOTS];
    VkSemaphore vk_sem_gl_done[MAX_SLOTS];
    VkSemaphore vk_sem_vk_done[MAX_SLOTS];

    bool slot_in_use[MAX_SLOTS];
    uint32_t cur;
    uint64_t last_geom_check_ns;

    /* Opt-in swap profiler (GLX_VK_PROFILE=1) */
    struct {
        bool started;
        uint64_t window_start_ns;
        uint64_t last_entry_ns;
        uint64_t frames;
        uint64_t dt_sum_ns;
        uint64_t dt_max_ns;
        uint64_t swap_sum_ns;
        uint64_t swap_max_ns;
        uint64_t gl_sig_sum_ns;
        uint64_t fence_sum_ns;
        uint64_t acq_sum_ns;
        uint64_t sub_sum_ns;
        uint64_t pres_sum_ns;
        uint64_t gl_wait_sum_ns;
    } prof;

    /* Telemetry */
    uint64_t frames_presented;
    uint64_t resize_count;
    uint64_t mode_switches;
    uint64_t gl_errors;
    uint64_t vk_errors;
} WindowSurface;

typedef struct ContextEntry {
    bool in_use;
    Display *dpy;
    GLXContext ctx;
    GLXPbuffer pbuf;

    /* Cross-thread current-ownership & deferred destruction (guarded by g_registry_lock) */
    bool is_current;
    pthread_t owner_tid;
    bool destroy_pending;
    bool driver_destroyed;

    WindowSurface *surf;
    uint64_t surface_gen;
    bool has_gl_interop;
    bool viewport_initialized;

    /* Per-context imported GL interop objects */
    GLuint gl_mem[MAX_SLOTS];
    GLuint gl_tex[MAX_SLOTS];
    GLuint gl_rbo[MAX_SLOTS];
    GLuint gl_fbo[MAX_SLOTS];
    GLuint gl_sem_gl_done[MAX_SLOTS];
    GLuint gl_sem_vk_done[MAX_SLOTS];

    /* Independent read/draw FBO 0 & buffer state tracking */
    GLuint logical_draw_fbo;
    GLuint logical_read_fbo;
    GLenum logical_draw_buf;
    GLenum logical_read_buf;
} ContextEntry;

typedef struct {
    bool in_use;
    Display *dpy;
    GLXWindow glx_win;
    Window x11_win;
} GlxWindowMapEntry;

typedef struct {
    GLXDrawable draw;
    GLXDrawable read;
} LoggedPassthroughEntry;

typedef struct {
    Display       *dpy;
    GLXContext     ctx;
    GLXDrawable    draw;
    GLXDrawable    read;
    ContextEntry  *tls_ctx;
    ContextEntry  *tls_active_ce;
    WindowSurface *tls_draw_surf;
    WindowSurface *tls_read_surf;
    GLXDrawable    tls_draw_drawable;
    GLXDrawable    tls_read_drawable;
} SavedGlxBinding;

static inline uint64_t mono_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static inline bool surf_is_initialized(const WindowSurface *surf) {
    return __atomic_load_n(&surf->initialized, __ATOMIC_ACQUIRE);
}

static inline void surf_set_initialized(WindowSurface *surf, bool v) {
    __atomic_store_n(&surf->initialized, v, __ATOMIC_RELEASE);
}

static inline bool surf_is_shim_disabled(const WindowSurface *surf) {
    return __atomic_load_n(&surf->shim_disabled, __ATOMIC_ACQUIRE);
}

static inline void surf_set_shim_disabled(WindowSurface *surf, bool v) {
    __atomic_store_n(&surf->shim_disabled, v, __ATOMIC_RELEASE);
}

static inline uint32_t surf_load_cur(const WindowSurface *surf) {
    return __atomic_load_n(&surf->cur, __ATOMIC_ACQUIRE);
}

static inline void surf_store_cur(WindowSurface *surf, uint32_t cur) {
    __atomic_store_n(&surf->cur, cur, __ATOMIC_RELEASE);
}

static inline void surf_inc_gl_errors(WindowSurface *surf) {
    __atomic_fetch_add(&surf->gl_errors, 1, __ATOMIC_RELAXED);
}

static inline uint64_t surf_load_gl_errors(const WindowSurface *surf) {
    return __atomic_load_n(&surf->gl_errors, __ATOMIC_RELAXED);
}

/* -------------------------------------------------------------------------- */
/* Compile-gated fault-injection hooks (zero overhead in production builds)   */
/* -------------------------------------------------------------------------- */

#ifdef GLX_VK_ENABLE_FAULT_INJECT
SHIM_INTERNAL extern FaultPoint g_fault_point;
SHIM_INTERNAL extern int g_fault_at;
SHIM_INTERNAL extern int g_fault_count;

SHIM_INTERNAL bool fault_hit_locked(FaultPoint fp);
SHIM_INTERNAL bool fault_recreate_hit_locked(FaultPoint fp);
SHIM_INTERNAL void fault_arm_recreate(void);

#define FAULT_HIT(fp)          (__builtin_expect(g_fault_point == (fp), 0) && fault_hit_locked(fp))
#define FAULT_RECREATE_HIT(fp) (__builtin_expect(g_fault_point == (fp), 0) && fault_recreate_hit_locked(fp))
#define FAULT_IS(fp)           (__builtin_expect(g_fault_point == (fp), 0))
#else
#define FAULT_HIT(fp)          (0)
#define FAULT_RECREATE_HIT(fp) (0)
#define FAULT_IS(fp)           (0)
#endif

/* -------------------------------------------------------------------------- */
/* Cross-TU internal globals (strictly hidden visibility)                     */
/* -------------------------------------------------------------------------- */

/* src/config_log.c */
SHIM_INTERNAL extern pthread_once_t g_init_once;
SHIM_INTERNAL extern pthread_mutex_t g_registry_lock;
SHIM_INTERNAL extern bool g_debug;
SHIM_INTERNAL extern bool g_disable;
SHIM_INTERNAL extern bool g_profile;
SHIM_INTERNAL extern bool g_check_gl_errors;
SHIM_INTERNAL extern uint32_t g_slot_count;
SHIM_INTERNAL extern PresentModeOverride g_pm_override;
SHIM_INTERNAL extern int g_pending_swap_interval;

/* src/vk_surface.c */
SHIM_INTERNAL extern WindowSurface g_surfaces[MAX_SURFACES];

/* src/glx_hooks.c */
SHIM_INTERNAL extern PFN_glGetIntegerv    real_glGetIntegerv;
SHIM_INTERNAL extern PFN_glDrawBuffer     real_glDrawBuffer;
SHIM_INTERNAL extern PFN_glReadBuffer     real_glReadBuffer;
SHIM_INTERNAL extern PFN_glGetError       real_glGetError;
SHIM_INTERNAL extern PFN_glGetString      real_glGetString;
SHIM_INTERNAL extern PFN_glGenTextures    real_glGenTextures;
SHIM_INTERNAL extern PFN_glDeleteTextures real_glDeleteTextures;
SHIM_INTERNAL extern PFN_glBindTexture    real_glBindTexture;
SHIM_INTERNAL extern PFN_glTexParameteri  real_glTexParameteri;

SHIM_INTERNAL extern _Thread_local int            tls_in_dlsym;
SHIM_INTERNAL extern _Thread_local ContextEntry  *tls_ctx;
SHIM_INTERNAL extern _Thread_local WindowSurface *tls_draw_surf;
SHIM_INTERNAL extern _Thread_local WindowSurface *tls_read_surf;

/* src/gl_interop.c */
SHIM_INTERNAL extern PFNGLSIGNALSEMAPHOREEXTPROC    real_glSignalSemaphoreEXT;
SHIM_INTERNAL extern PFNGLWAITSEMAPHOREEXTPROC      real_glWaitSemaphoreEXT;
SHIM_INTERNAL extern PFNGLGETUNSIGNEDBYTEI_VEXTPROC real_glGetUnsignedBytei_vEXT;

/* -------------------------------------------------------------------------- */
/* Cross-TU internal functions (strictly hidden visibility)                   */
/* -------------------------------------------------------------------------- */

/* src/config_log.c */
SHIM_INTERNAL void log_always(const char *fmt, ...);
SHIM_INTERNAL void log_msg(const char *fmt, ...);
SHIM_INTERNAL void log_err(const char *fmt, ...);
SHIM_INTERNAL void log_close(void);
SHIM_INTERNAL const char *present_mode_str(VkPresentModeKHR m);
SHIM_INTERNAL void init_config_once(void);
SHIM_INTERNAL void prof_emit_and_reset(WindowSurface *surf, uint64_t now_ns);

/* src/vk_surface.c */
SHIM_INTERNAL void surf_lock(WindowSurface *surf);
SHIM_INTERNAL void surf_unlock(WindowSurface *surf);
SHIM_INTERNAL void record_glx_window_locked(Display *dpy, GLXWindow glx_win, Window x11_win);
SHIM_INTERNAL bool remove_glx_window_locked(Display *dpy, GLXWindow glx_win, Window *out_x11_win);
SHIM_INTERNAL Window resolve_x11_window_locked(Display *dpy, GLXDrawable drawable, bool *out_mapped);
SHIM_INTERNAL WindowSurface *find_surface_locked(Display *dpy, Window win);
SHIM_INTERNAL WindowSurface *alloc_surface_locked(Display *dpy, Window win);
SHIM_INTERNAL bool create_swapchain(WindowSurface *surf, uint32_t req_w, uint32_t req_h);
SHIM_INTERNAL void destroy_vk_interop_ring(WindowSurface *surf);
SHIM_INTERNAL bool create_vk_interop_ring(WindowSurface *surf, uint32_t w, uint32_t h);
SHIM_INTERNAL bool init_vulkan_surface(WindowSurface *surf, uint32_t w, uint32_t h);
SHIM_INTERNAL bool recreate_wsi_semaphores_locked(WindowSurface *surf);
SHIM_INTERNAL bool recreate_surface_and_sync_ctx(WindowSurface *surf, ContextEntry *ce,
                                                 uint32_t w, uint32_t h, bool reset_wsi_sems);
SHIM_INTERNAL void teardown_surface_vk_locked(WindowSurface *surf);
SHIM_INTERNAL void teardown_surface_locked(WindowSurface *surf);
SHIM_INTERNAL void apply_swap_interval_locked(WindowSurface *surf, int interval);

/* src/gl_interop.c */
SHIM_INTERNAL void resolve_gl_ext_procs(void);
SHIM_INTERNAL void destroy_context_gl_interop(ContextEntry *ce, bool ctx_is_current);
SHIM_INTERNAL void bind_logical_fbos_for_context(ContextEntry *ce, const WindowSurface *surf);
SHIM_INTERNAL bool sync_context_interop(ContextEntry *ce, WindowSurface *surf);
SHIM_INTERNAL void restore_native_gl_state(const ContextEntry *ce);

/* src/glx_hooks.c */
SHIM_INTERNAL void *resolve_gl_sym(const char *name);
SHIM_INTERNAL void init_shim_once(void);

/* Exported GL hook not always declared in <GL/glext.h> */
void APIENTRY glBindFramebufferARB(GLenum target, GLuint framebuffer);

#endif /* GLX_VK_INTERNAL_H */
