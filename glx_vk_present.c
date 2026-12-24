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

#define MAX_SLOTS       3
#define MAX_SURFACES    16
#define MAX_CONTEXTS    32
#define MAX_GLX_WINDOWS 64
#define MAX_LOGGED_PASS 32

/* -------------------------------------------------------------------------- */
/* Real GLX / GL function pointers                                            */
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

static PFN_glXMakeCurrent          real_glXMakeCurrent;
static PFN_glXMakeContextCurrent   real_glXMakeContextCurrent;
static PFN_glXSwapBuffers          real_glXSwapBuffers;
static PFN_glXDestroyContext       real_glXDestroyContext;
static PFN_glXGetProcAddress       real_glXGetProcAddress;
static PFN_glXGetProcAddress       real_glXGetProcAddressARB;
static PFN_glXQueryContext         real_glXQueryContext;
static PFN_glXChooseFBConfig       real_glXChooseFBConfig;
static PFN_glXGetFBConfigAttrib    real_glXGetFBConfigAttrib;
static PFN_glXCreatePbuffer           real_glXCreatePbuffer;
static PFN_glXDestroyPbuffer          real_glXDestroyPbuffer;
static PFN_glXCreateWindow            real_glXCreateWindow;
static PFN_glXDestroyWindow           real_glXDestroyWindow;
static PFN_glXGetCurrentDrawable      real_glXGetCurrentDrawable;
static PFN_glXGetCurrentReadDrawable  real_glXGetCurrentReadDrawable;
static PFN_glXGetCurrentContext       real_glXGetCurrentContext;
static PFN_glXGetCurrentDisplay       real_glXGetCurrentDisplay;
static PFN_glXSwapIntervalEXT         real_glXSwapIntervalEXT;
static PFN_glXSwapIntervalMESA     real_glXSwapIntervalMESA;
static PFN_glXSwapIntervalSGI      real_glXSwapIntervalSGI;

static PFNGLBINDFRAMEBUFFERPROC                        real_glBindFramebuffer;
static PFNGLBINDFRAMEBUFFEREXTPROC                     real_glBindFramebufferEXT;
static PFNGLGENFRAMEBUFFERSPROC                        real_glGenFramebuffers;
static PFNGLDELETEFRAMEBUFFERSPROC                     real_glDeleteFramebuffers;
static PFNGLFRAMEBUFFERTEXTURE2DPROC                   real_glFramebufferTexture2D;
static PFNGLFRAMEBUFFERRENDERBUFFERPROC                real_glFramebufferRenderbuffer;
static PFNGLCHECKFRAMEBUFFERSTATUSPROC                 real_glCheckFramebufferStatus;
static PFNGLGENRENDERBUFFERSPROC                       real_glGenRenderbuffers;
static PFNGLDELETERENDERBUFFERSPROC                    real_glDeleteRenderbuffers;
static PFNGLBINDRENDERBUFFERPROC                       real_glBindRenderbuffer;
static PFNGLRENDERBUFFERSTORAGEPROC                    real_glRenderbufferStorage;
static PFNGLDRAWBUFFERSPROC                            real_glDrawBuffers;
static PFNGLDRAWBUFFERSARBPROC                         real_glDrawBuffersARB;
static PFNGLGETFRAMEBUFFERATTACHMENTPARAMETERIVPROC    real_glGetFramebufferAttachmentParameteriv;
static PFNGLGETFRAMEBUFFERATTACHMENTPARAMETERIVEXTPROC real_glGetFramebufferAttachmentParameterivEXT;

static PFN_glGetIntegerv           real_glGetIntegerv;
static PFN_glDrawBuffer            real_glDrawBuffer;
static PFN_glReadBuffer            real_glReadBuffer;
static PFN_glViewport              real_glViewport;
static PFN_glScissor               real_glScissor;
static PFN_glFlush                 real_glFlush;
static PFN_glGetError              real_glGetError;
static PFN_glGetString             real_glGetString;
static PFN_glGenTextures           real_glGenTextures;
static PFN_glDeleteTextures        real_glDeleteTextures;
static PFN_glBindTexture           real_glBindTexture;
static PFN_glTexParameteri         real_glTexParameteri;

static PFNGLCREATEMEMORYOBJECTSEXTPROC      real_glCreateMemoryObjectsEXT;
static PFNGLDELETEMEMORYOBJECTSEXTPROC      real_glDeleteMemoryObjectsEXT;
static PFNGLMEMORYOBJECTPARAMETERIVEXTPROC  real_glMemoryObjectParameterivEXT;
static PFNGLIMPORTMEMORYFDEXTPROC           real_glImportMemoryFdEXT;
static PFNGLTEXTURESTORAGEMEM2DEXTPROC      real_glTextureStorageMem2DEXT;
static PFNGLTEXSTORAGEMEM2DEXTPROC          real_glTexStorageMem2DEXT;
static PFNGLGENSEMAPHORESEXTPROC            real_glGenSemaphoresEXT;
static PFNGLDELETESEMAPHORESEXTPROC         real_glDeleteSemaphoresEXT;
static PFNGLIMPORTSEMAPHOREFDEXTPROC        real_glImportSemaphoreFdEXT;
static PFNGLSIGNALSEMAPHOREEXTPROC          real_glSignalSemaphoreEXT;
static PFNGLWAITSEMAPHOREEXTPROC            real_glWaitSemaphoreEXT;
static PFNGLGETUNSIGNEDBYTEI_VEXTPROC       real_glGetUnsignedBytei_vEXT;

/* -------------------------------------------------------------------------- */
/* Configuration & logging                                                    */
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
    FP_RECREATE_SYNC_INTEROP_FAIL
} FaultPoint;

typedef void *(*PFN_dlsym)(void *, const char *);

static pthread_once_t g_cfg_once = PTHREAD_ONCE_INIT;
static pthread_once_t g_init_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static PFN_dlsym g_real_dlsym = NULL;
static void *g_dlopen_gl_handle = NULL;
static _Thread_local int tls_in_dlsym = 0;

static bool g_debug = false;
static bool g_disable = false;
static bool g_comm_filtered = false;
static bool g_profile = false;
static bool g_check_gl_errors = false;
static uint32_t g_slot_count = MAX_SLOTS;
static PresentModeOverride g_pm_override = PM_OVERRIDE_AUTO;
static int g_pending_swap_interval = 1;

#ifdef GLX_VK_ENABLE_FAULT_INJECT
static FaultPoint g_fault_point = FP_NONE;
static int g_fault_at = 1;
static int g_fault_count = 1;
static int g_fault_hits = 0;
static bool g_recreate_fault_armed = false;

static bool fault_hit_locked(FaultPoint fp) {
    if (g_fault_point != fp) return false;
    g_fault_hits++;
    if (g_fault_hits < g_fault_at) return false;
    if (g_fault_count >= 0 && g_fault_hits >= g_fault_at + g_fault_count) return false;
    return true;
}

static bool fault_recreate_hit_locked(FaultPoint fp) {
    if (g_fault_point != fp) return false;
    if (g_recreate_fault_armed) {
        g_recreate_fault_armed = false;
        return true;
    }
    return fault_hit_locked(fp);
}

#define FAULT_HIT(fp)          (__builtin_expect(g_fault_point == (fp), 0) && fault_hit_locked(fp))
#define FAULT_RECREATE_HIT(fp) (__builtin_expect(g_fault_point == (fp), 0) && fault_recreate_hit_locked(fp))
#define FAULT_IS(fp)           (__builtin_expect(g_fault_point == (fp), 0))
#else
#define FAULT_HIT(fp)          (0)
#define FAULT_RECREATE_HIT(fp) (0)
#define FAULT_IS(fp)           (0)
#endif

static inline uint64_t mono_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static pid_t g_pid = 0;
static char g_proc_comm[64] = "unknown";
static int g_log_fd = -1;

static PFN_dlsym get_real_dlsym(void) {
    PFN_dlsym fn = __atomic_load_n(&g_real_dlsym, __ATOMIC_ACQUIRE);
    if (fn) return fn;
    fn = (PFN_dlsym)dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.34");
    if (!fn) fn = (PFN_dlsym)dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.2.5");
    if (!fn) fn = (PFN_dlsym)dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.0");
    __atomic_store_n(&g_real_dlsym, fn, __ATOMIC_RELEASE);
    return fn;
}

static void write_all_fd(int fd, const char *buf, size_t len) {
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, buf + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        off += (size_t)n;
    }
}

static void log_vprintf(bool is_err, bool force_write, const char *fmt, va_list ap) {
    if (g_comm_filtered) return;
    bool to_file = (g_log_fd >= 0) && (force_write || is_err || g_debug);
    bool to_stderr = is_err || g_debug || (force_write && g_log_fd < 0);
    if (!to_file && !to_stderr) return;

    char buf[1024];
    int prefix_len = snprintf(
        buf, sizeof(buf),
        is_err ? "[glx-vk][pid=%d comm=%s] ERROR: " : "[glx-vk][pid=%d comm=%s] ",
        (int)g_pid, g_proc_comm
    );
    if (prefix_len < 0) return;
    size_t pos = (size_t)prefix_len;
    if (pos >= sizeof(buf) - 2) pos = sizeof(buf) - 2;

    int msg_len = vsnprintf(buf + pos, sizeof(buf) - pos - 1, fmt, ap);
    if (msg_len > 0) {
        size_t avail = sizeof(buf) - pos - 1;
        pos += ((size_t)msg_len < avail) ? (size_t)msg_len : avail;
    }
    buf[pos++] = '\n';

    if (to_file) write_all_fd(g_log_fd, buf, pos);
    if (to_stderr) write_all_fd(STDERR_FILENO, buf, pos);
}

static void log_always(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    log_vprintf(false, true, fmt, ap);
    va_end(ap);
}

static void log_msg(const char *fmt, ...) {
    if (!g_debug || g_comm_filtered) return;
    va_list ap;
    va_start(ap, fmt);
    log_vprintf(false, false, fmt, ap);
    va_end(ap);
}

static void log_err(const char *fmt, ...) {
    if (g_comm_filtered) return;
    va_list ap;
    va_start(ap, fmt);
    log_vprintf(true, true, fmt, ap);
    va_end(ap);
}

static const char *present_mode_str(VkPresentModeKHR m) {
    switch (m) {
        case VK_PRESENT_MODE_IMMEDIATE_KHR: return "IMMEDIATE";
        case VK_PRESENT_MODE_MAILBOX_KHR: return "MAILBOX";
        case VK_PRESENT_MODE_FIFO_KHR: return "FIFO";
        case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "FIFO_RELAXED";
#ifdef VK_EXT_present_mode_fifo_latest_ready
        case VK_PRESENT_MODE_FIFO_LATEST_READY_EXT: return "FIFO_LATEST_READY_EXT";
#endif
        default: return "OTHER";
    }
}

static void read_proc_comm(void) {
    g_pid = getpid();
    int fd = open("/proc/self/comm", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        ssize_t n = read(fd, g_proc_comm, sizeof(g_proc_comm) - 1);
        close(fd);
        if (n > 0) {
            g_proc_comm[n] = '\0';
            while (n > 0 && (g_proc_comm[n - 1] == '\n' || g_proc_comm[n - 1] == '\r')) {
                g_proc_comm[--n] = '\0';
            }
            if (n > 0) return;
        }
    }
    snprintf(g_proc_comm, sizeof(g_proc_comm), "unknown");
}

static bool comm_matches_filter(const char *comm, const char *filter) {
    if (!filter || filter[0] == '\0') return true;
    const char *p = filter;
    while (*p != '\0') {
        while (*p == ',' || *p == ' ' || *p == '\t') p++;
        if (*p == '\0') break;
        const char *start = p;
        while (*p != '\0' && *p != ',') p++;
        const char *end = p;
        while (end > start && (end[-1] == ' ' || end[-1] == '\t')) end--;
        size_t len = (size_t)(end - start);
        if (len > 0 && strlen(comm) == len && memcmp(comm, start, len) == 0) {
            return true;
        }
    }
    return false;
}

static void init_config_impl(void) {
    read_proc_comm();

    const char *only_comm = getenv("GLX_VK_ONLY_COMM");
    if (only_comm && only_comm[0] != '\0' && !comm_matches_filter(g_proc_comm, only_comm)) {
        g_disable = true;
        g_comm_filtered = true;
        return;
    }

    const char *dbg = getenv("GLX_VK_DEBUG");
    if (dbg && strcmp(dbg, "1") == 0) g_debug = true;

    const char *dis = getenv("GLX_VK_DISABLE");
    if (dis && strcmp(dis, "1") == 0) g_disable = true;

    const char *prof = getenv("GLX_VK_PROFILE");
    if (prof && strcmp(prof, "1") == 0) g_profile = true;

    const char *chk = getenv("GLX_VK_CHECK_GL_ERRORS");
    if (chk && strcmp(chk, "1") == 0) g_check_gl_errors = true;

    const char *slots_env = getenv("GLX_VK_SLOTS");
    if (slots_env && slots_env[0] != '\0') {
        int v = atoi(slots_env);
        if (v < 2) v = 2;
        if (v > MAX_SLOTS) v = MAX_SLOTS;
        g_slot_count = (uint32_t)v;
    }

    const char *log_path = getenv("GLX_VK_LOG");
    if (log_path && log_path[0] != '\0') {
        g_log_fd = open(log_path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    }

    const char *pm = getenv("GLX_VK_PRESENT_MODE");
    if (pm && pm[0] != '\0') {
        if (strcasecmp(pm, "auto") == 0) {
            g_pm_override = PM_OVERRIDE_AUTO;
        } else if (strcasecmp(pm, "fifo_latest_ready") == 0) {
            g_pm_override = PM_OVERRIDE_FIFO_LATEST_READY;
        } else if (strcasecmp(pm, "mailbox") == 0) {
            g_pm_override = PM_OVERRIDE_MAILBOX;
        } else if (strcasecmp(pm, "immediate") == 0) {
            g_pm_override = PM_OVERRIDE_IMMEDIATE;
        } else if (strcasecmp(pm, "fifo") == 0) {
            g_pm_override = PM_OVERRIDE_FIFO;
        } else {
            log_msg("unknown GLX_VK_PRESENT_MODE='%s', defaulting to auto", pm);
            g_pm_override = PM_OVERRIDE_AUTO;
        }
    }

    if (g_disable) {
        log_msg("GLX_VK_DISABLE=1 active: pure passthrough mode");
    } else if (g_debug || g_profile || g_log_fd >= 0) {
        log_always("activated (debug=%d profile=%d slots=%u present_mode=%s only_comm=%s)",
                   g_debug ? 1 : 0,
                   g_profile ? 1 : 0,
                   g_slot_count,
                   (pm && pm[0] != '\0') ? pm : "auto",
                   (only_comm && only_comm[0] != '\0') ? only_comm : "*");
    }

#ifdef GLX_VK_ENABLE_FAULT_INJECT
    const char *fp_env = getenv("GLX_VK_FAULT_POINT");
    if (fp_env && fp_env[0] != '\0') {
        if (strcmp(fp_env, "sync_interop_makecurrent") == 0) g_fault_point = FP_SYNC_INTEROP_MAKECURRENT;
        else if (strcmp(fp_env, "handoff_ring_refresh") == 0) g_fault_point = FP_HANDOFF_RING_REFRESH;
        else if (strcmp(fp_env, "sync_interop_swap") == 0) g_fault_point = FP_SYNC_INTEROP_SWAP;
        else if (strcmp(fp_env, "acquire_out_of_date_zero_geom") == 0) g_fault_point = FP_ACQUIRE_OUT_OF_DATE_ZERO_GEOM;
        else if (strcmp(fp_env, "acquire_double_out_of_date") == 0) g_fault_point = FP_ACQUIRE_DOUBLE_OUT_OF_DATE;
        else if (strcmp(fp_env, "acquire_out_of_date_create_sc_fail") == 0) g_fault_point = FP_ACQUIRE_OUT_OF_DATE_CREATE_SC_FAIL;
        else if (strcmp(fp_env, "acquire_surface_lost") == 0) g_fault_point = FP_ACQUIRE_SURFACE_LOST;
        else if (strcmp(fp_env, "queue_submit_fail") == 0) g_fault_point = FP_QUEUE_SUBMIT_FAIL;
        else if (strcmp(fp_env, "present_surface_lost") == 0) g_fault_point = FP_PRESENT_SURFACE_LOST;
        else if (strcmp(fp_env, "recreate_create_sc_fail") == 0) g_fault_point = FP_RECREATE_CREATE_SC_FAIL;
        else if (strcmp(fp_env, "recreate_sync_interop_fail") == 0) g_fault_point = FP_RECREATE_SYNC_INTEROP_FAIL;
        else log_err("unknown GLX_VK_FAULT_POINT='%s'", fp_env);
    }
    const char *fa_env = getenv("GLX_VK_FAULT_AT");
    if (fa_env && fa_env[0] != '\0') {
        int v = atoi(fa_env);
        if (v >= 1) g_fault_at = v;
    }
    const char *fc_env = getenv("GLX_VK_FAULT_COUNT");
    if (fc_env && fc_env[0] != '\0') {
        g_fault_count = atoi(fc_env);
    }
    if (g_fault_point != FP_NONE) {
        log_always("fault-inject active: point=%s at=%d count=%d",
                   fp_env ? fp_env : "unknown", g_fault_at, g_fault_count);
    }
#endif
}

static void init_config_once(void) {
    pthread_once(&g_cfg_once, init_config_impl);
}

__attribute__((constructor))
static void shim_constructor(void) {
    init_config_once();
}

static void *resolve_via_real_dlsym(const char *name) {
    PFN_dlsym r_dlsym = get_real_dlsym();
    if (!r_dlsym) return NULL;

    void *p = r_dlsym(RTLD_NEXT, name);
    if (!p) {
        void *h = __atomic_load_n(&g_dlopen_gl_handle, __ATOMIC_ACQUIRE);
        if (h) p = r_dlsym(h, name);
    }
    if (!p) {
        void *h = dlopen("libGL.so.1", RTLD_LAZY | RTLD_NOLOAD);
        if (h) {
            p = r_dlsym(h, name);
            dlclose(h);
        }
    }
    return p;
}

static void *resolve_glx_sym(const char *name) {
    void *p = resolve_via_real_dlsym(name);
    if (!p && real_glXGetProcAddressARB) {
        p = (void *)real_glXGetProcAddressARB((const GLubyte *)name);
    }
    return p;
}

static void *resolve_gl_sym(const char *name) {
    void *p = NULL;
    if (real_glXGetProcAddressARB) {
        p = (void *)real_glXGetProcAddressARB((const GLubyte *)name);
    } else if (real_glXGetProcAddress) {
        p = (void *)real_glXGetProcAddress((const GLubyte *)name);
    }
    if (!p) {
        p = resolve_via_real_dlsym(name);
    }
    return p;
}

static void resolve_core_syms(void) {
    tls_in_dlsym++;
    if (!real_glXGetProcAddress)     real_glXGetProcAddress     = (PFN_glXGetProcAddress)resolve_via_real_dlsym("glXGetProcAddress");
    if (!real_glXGetProcAddressARB)  real_glXGetProcAddressARB  = (PFN_glXGetProcAddress)resolve_via_real_dlsym("glXGetProcAddressARB");
    if (!real_glXMakeCurrent)        real_glXMakeCurrent        = (PFN_glXMakeCurrent)resolve_glx_sym("glXMakeCurrent");
    if (!real_glXMakeContextCurrent) real_glXMakeContextCurrent = (PFN_glXMakeContextCurrent)resolve_glx_sym("glXMakeContextCurrent");
    if (!real_glXSwapBuffers)        real_glXSwapBuffers        = (PFN_glXSwapBuffers)resolve_glx_sym("glXSwapBuffers");
    if (!real_glXDestroyContext)     real_glXDestroyContext     = (PFN_glXDestroyContext)resolve_glx_sym("glXDestroyContext");
    if (!real_glXQueryContext)       real_glXQueryContext       = (PFN_glXQueryContext)resolve_glx_sym("glXQueryContext");
    if (!real_glXChooseFBConfig)     real_glXChooseFBConfig     = (PFN_glXChooseFBConfig)resolve_glx_sym("glXChooseFBConfig");
    if (!real_glXGetFBConfigAttrib)  real_glXGetFBConfigAttrib  = (PFN_glXGetFBConfigAttrib)resolve_glx_sym("glXGetFBConfigAttrib");
    if (!real_glXCreatePbuffer)        real_glXCreatePbuffer        = (PFN_glXCreatePbuffer)resolve_glx_sym("glXCreatePbuffer");
    if (!real_glXDestroyPbuffer)       real_glXDestroyPbuffer       = (PFN_glXDestroyPbuffer)resolve_glx_sym("glXDestroyPbuffer");
    if (!real_glXCreateWindow)         real_glXCreateWindow         = (PFN_glXCreateWindow)resolve_glx_sym("glXCreateWindow");
    if (!real_glXDestroyWindow)        real_glXDestroyWindow        = (PFN_glXDestroyWindow)resolve_glx_sym("glXDestroyWindow");
    if (!real_glXGetCurrentDrawable)   real_glXGetCurrentDrawable   = (PFN_glXGetCurrentDrawable)resolve_glx_sym("glXGetCurrentDrawable");
    if (!real_glXGetCurrentReadDrawable) real_glXGetCurrentReadDrawable = (PFN_glXGetCurrentReadDrawable)resolve_glx_sym("glXGetCurrentReadDrawable");
    if (!real_glXGetCurrentContext)    real_glXGetCurrentContext    = (PFN_glXGetCurrentContext)resolve_glx_sym("glXGetCurrentContext");
    if (!real_glXGetCurrentDisplay)    real_glXGetCurrentDisplay    = (PFN_glXGetCurrentDisplay)resolve_glx_sym("glXGetCurrentDisplay");
    if (!real_glXSwapIntervalEXT)      real_glXSwapIntervalEXT      = (PFN_glXSwapIntervalEXT)resolve_glx_sym("glXSwapIntervalEXT");
    if (!real_glXSwapIntervalMESA)   real_glXSwapIntervalMESA   = (PFN_glXSwapIntervalMESA)resolve_glx_sym("glXSwapIntervalMESA");
    if (!real_glXSwapIntervalSGI)    real_glXSwapIntervalSGI    = (PFN_glXSwapIntervalSGI)resolve_glx_sym("glXSwapIntervalSGI");

    if (!real_glGetIntegerv)         real_glGetIntegerv         = (PFN_glGetIntegerv)resolve_gl_sym("glGetIntegerv");
    if (!real_glDrawBuffer)          real_glDrawBuffer          = (PFN_glDrawBuffer)resolve_gl_sym("glDrawBuffer");
    if (!real_glReadBuffer)          real_glReadBuffer          = (PFN_glReadBuffer)resolve_gl_sym("glReadBuffer");
    if (!real_glViewport)            real_glViewport            = (PFN_glViewport)resolve_gl_sym("glViewport");
    if (!real_glScissor)             real_glScissor             = (PFN_glScissor)resolve_gl_sym("glScissor");
    if (!real_glFlush)               real_glFlush               = (PFN_glFlush)resolve_gl_sym("glFlush");
    if (!real_glGetError)            real_glGetError            = (PFN_glGetError)resolve_gl_sym("glGetError");
    if (!real_glGetString)           real_glGetString           = (PFN_glGetString)resolve_gl_sym("glGetString");
    if (!real_glGenTextures)         real_glGenTextures         = (PFN_glGenTextures)resolve_gl_sym("glGenTextures");
    if (!real_glDeleteTextures)      real_glDeleteTextures      = (PFN_glDeleteTextures)resolve_gl_sym("glDeleteTextures");
    if (!real_glBindTexture)         real_glBindTexture         = (PFN_glBindTexture)resolve_gl_sym("glBindTexture");
    if (!real_glTexParameteri)       real_glTexParameteri       = (PFN_glTexParameteri)resolve_gl_sym("glTexParameteri");
    tls_in_dlsym--;
}

static void init_shim_once(void) {
    init_config_once();
    resolve_core_syms();
}

static void resolve_gl_ext_procs(void) {
    if (real_glBindFramebuffer) return;
    tls_in_dlsym++;
    real_glBindFramebuffer                        = (PFNGLBINDFRAMEBUFFERPROC)resolve_gl_sym("glBindFramebuffer");
    real_glBindFramebufferEXT                     = (PFNGLBINDFRAMEBUFFEREXTPROC)resolve_gl_sym("glBindFramebufferEXT");
    real_glGenFramebuffers                        = (PFNGLGENFRAMEBUFFERSPROC)resolve_gl_sym("glGenFramebuffers");
    real_glDeleteFramebuffers                     = (PFNGLDELETEFRAMEBUFFERSPROC)resolve_gl_sym("glDeleteFramebuffers");
    real_glFramebufferTexture2D                   = (PFNGLFRAMEBUFFERTEXTURE2DPROC)resolve_gl_sym("glFramebufferTexture2D");
    real_glFramebufferRenderbuffer                = (PFNGLFRAMEBUFFERRENDERBUFFERPROC)resolve_gl_sym("glFramebufferRenderbuffer");
    real_glCheckFramebufferStatus                 = (PFNGLCHECKFRAMEBUFFERSTATUSPROC)resolve_gl_sym("glCheckFramebufferStatus");
    real_glGenRenderbuffers                       = (PFNGLGENRENDERBUFFERSPROC)resolve_gl_sym("glGenRenderbuffers");
    real_glDeleteRenderbuffers                    = (PFNGLDELETERENDERBUFFERSPROC)resolve_gl_sym("glDeleteRenderbuffers");
    real_glBindRenderbuffer                       = (PFNGLBINDRENDERBUFFERPROC)resolve_gl_sym("glBindRenderbuffer");
    real_glRenderbufferStorage                    = (PFNGLRENDERBUFFERSTORAGEPROC)resolve_gl_sym("glRenderbufferStorage");
    real_glDrawBuffers                            = (PFNGLDRAWBUFFERSPROC)resolve_gl_sym("glDrawBuffers");
    real_glDrawBuffersARB                         = (PFNGLDRAWBUFFERSARBPROC)resolve_gl_sym("glDrawBuffersARB");
    real_glGetFramebufferAttachmentParameteriv    = (PFNGLGETFRAMEBUFFERATTACHMENTPARAMETERIVPROC)resolve_gl_sym("glGetFramebufferAttachmentParameteriv");
    real_glGetFramebufferAttachmentParameterivEXT = (PFNGLGETFRAMEBUFFERATTACHMENTPARAMETERIVEXTPROC)resolve_gl_sym("glGetFramebufferAttachmentParameterivEXT");

    real_glCreateMemoryObjectsEXT     = (PFNGLCREATEMEMORYOBJECTSEXTPROC)resolve_gl_sym("glCreateMemoryObjectsEXT");
    real_glDeleteMemoryObjectsEXT     = (PFNGLDELETEMEMORYOBJECTSEXTPROC)resolve_gl_sym("glDeleteMemoryObjectsEXT");
    real_glMemoryObjectParameterivEXT = (PFNGLMEMORYOBJECTPARAMETERIVEXTPROC)resolve_gl_sym("glMemoryObjectParameterivEXT");
    real_glImportMemoryFdEXT          = (PFNGLIMPORTMEMORYFDEXTPROC)resolve_gl_sym("glImportMemoryFdEXT");
    real_glTextureStorageMem2DEXT     = (PFNGLTEXTURESTORAGEMEM2DEXTPROC)resolve_gl_sym("glTextureStorageMem2DEXT");
    real_glTexStorageMem2DEXT         = (PFNGLTEXSTORAGEMEM2DEXTPROC)resolve_gl_sym("glTexStorageMem2DEXT");
    real_glGenSemaphoresEXT           = (PFNGLGENSEMAPHORESEXTPROC)resolve_gl_sym("glGenSemaphoresEXT");
    real_glDeleteSemaphoresEXT        = (PFNGLDELETESEMAPHORESEXTPROC)resolve_gl_sym("glDeleteSemaphoresEXT");
    real_glImportSemaphoreFdEXT       = (PFNGLIMPORTSEMAPHOREFDEXTPROC)resolve_gl_sym("glImportSemaphoreFdEXT");
    real_glSignalSemaphoreEXT         = (PFNGLSIGNALSEMAPHOREEXTPROC)resolve_gl_sym("glSignalSemaphoreEXT");
    real_glWaitSemaphoreEXT           = (PFNGLWAITSEMAPHOREEXTPROC)resolve_gl_sym("glWaitSemaphoreEXT");
    real_glGetUnsignedBytei_vEXT      = (PFNGLGETUNSIGNEDBYTEI_VEXTPROC)resolve_gl_sym("glGetUnsignedBytei_vEXT");
    tls_in_dlsym--;
}

/* -------------------------------------------------------------------------- */
/* Multi-window & multi-context tables + TLS current bindings                 */
/* -------------------------------------------------------------------------- */

typedef struct WindowSurface {
    bool in_use;
    bool initialized;
    bool shim_disabled;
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

static WindowSurface          g_surfaces[MAX_SURFACES];
static ContextEntry           g_contexts[MAX_CONTEXTS];
static GlxWindowMapEntry      g_glx_windows[MAX_GLX_WINDOWS];
static LoggedPassthroughEntry g_logged_pass[MAX_LOGGED_PASS];
static int                    g_logged_pass_count = 0;

static _Thread_local ContextEntry  *tls_ctx = NULL;
static _Thread_local WindowSurface *tls_draw_surf = NULL;
static _Thread_local WindowSurface *tls_read_surf = NULL;
static _Thread_local GLXDrawable    tls_draw_drawable = None;
static _Thread_local GLXDrawable    tls_read_drawable = None;

static void record_glx_window_locked(Display *dpy, GLXWindow glx_win, Window x11_win) {
    int free_idx = -1;
    for (int i = 0; i < MAX_GLX_WINDOWS; i++) {
        if (g_glx_windows[i].in_use &&
            g_glx_windows[i].dpy == dpy &&
            g_glx_windows[i].glx_win == glx_win) {
            g_glx_windows[i].x11_win = x11_win;
            return;
        }
        if (!g_glx_windows[i].in_use && free_idx < 0) {
            free_idx = i;
        }
    }
    if (free_idx >= 0) {
        g_glx_windows[free_idx].in_use = true;
        g_glx_windows[free_idx].dpy = dpy;
        g_glx_windows[free_idx].glx_win = glx_win;
        g_glx_windows[free_idx].x11_win = x11_win;
    } else {
        log_err("GLXWindow mapping table full (max %d)", MAX_GLX_WINDOWS);
    }
}

static bool remove_glx_window_locked(Display *dpy, GLXWindow glx_win, Window *out_x11_win) {
    for (int i = 0; i < MAX_GLX_WINDOWS; i++) {
        if (g_glx_windows[i].in_use &&
            g_glx_windows[i].dpy == dpy &&
            g_glx_windows[i].glx_win == glx_win) {
            if (out_x11_win) *out_x11_win = g_glx_windows[i].x11_win;
            memset(&g_glx_windows[i], 0, sizeof(g_glx_windows[i]));
            return true;
        }
    }
    return false;
}

static Window resolve_x11_window_locked(Display *dpy, GLXDrawable drawable, bool *out_mapped) {
    if (out_mapped) *out_mapped = false;
    if (drawable == None) return None;
    for (int i = 0; i < MAX_GLX_WINDOWS; i++) {
        if (g_glx_windows[i].in_use &&
            g_glx_windows[i].dpy == dpy &&
            g_glx_windows[i].glx_win == (GLXWindow)drawable) {
            if (out_mapped) *out_mapped = true;
            return g_glx_windows[i].x11_win;
        }
    }
    return (Window)drawable;
}

static bool should_log_passthrough_locked(GLXDrawable draw, GLXDrawable read) {
    for (int i = 0; i < g_logged_pass_count; i++) {
        if (g_logged_pass[i].draw == draw && g_logged_pass[i].read == read) {
            return false;
        }
    }
    if (g_logged_pass_count < MAX_LOGGED_PASS) {
        g_logged_pass[g_logged_pass_count].draw = draw;
        g_logged_pass[g_logged_pass_count].read = read;
        g_logged_pass_count++;
    }
    return true;
}

static WindowSurface *find_surface_locked(Display *dpy, Window win) {
    for (int i = 0; i < MAX_SURFACES; i++) {
        if (g_surfaces[i].in_use && g_surfaces[i].dpy == dpy && g_surfaces[i].win == win) {
            return &g_surfaces[i];
        }
    }
    return NULL;
}

static WindowSurface *alloc_surface_locked(Display *dpy, Window win) {
    int reclaim_idx = -1;
    for (int i = 0; i < MAX_SURFACES; i++) {
        if (!g_surfaces[i].in_use) {
            memset(&g_surfaces[i], 0, sizeof(g_surfaces[i]));
            g_surfaces[i].in_use = true;
            g_surfaces[i].dpy = dpy;
            g_surfaces[i].win = win;
            g_surfaces[i].swap_interval = g_pending_swap_interval;
            return &g_surfaces[i];
        }
        if (reclaim_idx < 0 && g_surfaces[i].shim_disabled && g_surfaces[i].ref_count <= 0) {
            reclaim_idx = i;
        }
    }
    if (reclaim_idx >= 0) {
        memset(&g_surfaces[reclaim_idx], 0, sizeof(g_surfaces[reclaim_idx]));
        g_surfaces[reclaim_idx].in_use = true;
        g_surfaces[reclaim_idx].dpy = dpy;
        g_surfaces[reclaim_idx].win = win;
        g_surfaces[reclaim_idx].swap_interval = g_pending_swap_interval;
        return &g_surfaces[reclaim_idx];
    }
    return NULL;
}

static ContextEntry *find_context_locked(GLXContext ctx) {
    for (int i = 0; i < MAX_CONTEXTS; i++) {
        if (g_contexts[i].in_use && g_contexts[i].ctx == ctx) {
            return &g_contexts[i];
        }
    }
    return NULL;
}

static ContextEntry *alloc_context_locked(Display *dpy, GLXContext ctx) {
    for (int i = 0; i < MAX_CONTEXTS; i++) {
        if (!g_contexts[i].in_use) {
            memset(&g_contexts[i], 0, sizeof(g_contexts[i]));
            g_contexts[i].in_use = true;
            g_contexts[i].dpy = dpy;
            g_contexts[i].ctx = ctx;
            g_contexts[i].logical_draw_fbo = 0;
            g_contexts[i].logical_read_fbo = 0;
            g_contexts[i].logical_draw_buf = GL_BACK;
            g_contexts[i].logical_read_buf = GL_BACK;
            return &g_contexts[i];
        }
    }
    return NULL;
}

/* -------------------------------------------------------------------------- */
/* X11 helpers                                                                */
/* -------------------------------------------------------------------------- */

static int g_x_error_occurred = 0;

static int temp_x_error_handler(Display *dpy, XErrorEvent *ev) {
    (void)dpy;
    (void)ev;
    g_x_error_occurred = 1;
    return 0;
}

static bool query_x11_window(Display *dpy, GLXDrawable draw, XWindowAttributes *out_wa) {
    if (!dpy || draw == None) return false;
    g_x_error_occurred = 0;
    int (*old_handler)(Display *, XErrorEvent *) = XSetErrorHandler(temp_x_error_handler);
    Status st = XGetWindowAttributes(dpy, (Window)draw, out_wa);
    XSync(dpy, False);
    XSetErrorHandler(old_handler);
    return (st != 0 && !g_x_error_occurred);
}

static bool query_window_geometry(Display *dpy, Window win, uint32_t *w, uint32_t *h) {
    Window root = None;
    int x = 0, y = 0;
    unsigned int uw = 0, uh = 0, border = 0, depth = 0;
    if (!XGetGeometry(dpy, win, &root, &x, &y, &uw, &uh, &border, &depth)) {
        return false;
    }
    *w = (uint32_t)uw;
    *h = (uint32_t)uh;
    return true;
}

static GLXPbuffer create_compat_pbuffer(Display *dpy, int screen, GLXContext ctx) {
    int fb_id = 0;
    GLXFBConfig chosen = NULL;
    bool has_chosen = false;

    if (real_glXQueryContext && real_glXChooseFBConfig &&
        real_glXQueryContext(dpy, ctx, GLX_FBCONFIG_ID, &fb_id) == Success && fb_id != 0) {
        int attr[] = { GLX_FBCONFIG_ID, fb_id, None };
        int n = 0;
        GLXFBConfig *cfgs = real_glXChooseFBConfig(dpy, screen, attr, &n);
        if (cfgs && n > 0) {
            int dtype = 0;
            if (!real_glXGetFBConfigAttrib ||
                (real_glXGetFBConfigAttrib(dpy, cfgs[0], GLX_DRAWABLE_TYPE, &dtype) == Success &&
                 (dtype & GLX_PBUFFER_BIT))) {
                chosen = cfgs[0];
                has_chosen = true;
            }
            XFree(cfgs);
        }
    }

    if (!has_chosen && real_glXChooseFBConfig) {
        static const int fallback_attr[] = {
            GLX_DRAWABLE_TYPE, GLX_PBUFFER_BIT,
            GLX_RENDER_TYPE, GLX_RGBA_BIT,
            GLX_RED_SIZE, 8,
            GLX_GREEN_SIZE, 8,
            GLX_BLUE_SIZE, 8,
            None
        };
        int n = 0;
        GLXFBConfig *cfgs = real_glXChooseFBConfig(dpy, screen, fallback_attr, &n);
        if (cfgs && n > 0) {
            chosen = cfgs[0];
            has_chosen = true;
            XFree(cfgs);
        }
    }

    if (!has_chosen || !real_glXCreatePbuffer) {
        log_err("failed to find pbuffer-capable GLXFBConfig");
        return None;
    }

    static const int pbuf_attr[] = {
        GLX_PBUFFER_WIDTH, 1,
        GLX_PBUFFER_HEIGHT, 1,
        GLX_PRESERVED_CONTENTS, False,
        None
    };
    GLXPbuffer pbuf = real_glXCreatePbuffer(dpy, chosen, pbuf_attr);
    if (!pbuf) {
        log_err("glXCreatePbuffer(1x1) failed");
    }
    return pbuf;
}

/* -------------------------------------------------------------------------- */
/* Vulkan present-mode & swapchain helpers                                    */
/* -------------------------------------------------------------------------- */

static uint32_t find_memory_type(VkPhysicalDevice pd, uint32_t type_bits, VkMemoryPropertyFlags props) {
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(pd, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++) {
        if ((type_bits & (1u << i)) && ((mp.memoryTypes[i].propertyFlags & props) == props)) {
            return i;
        }
    }
    return UINT32_MAX;
}

static VkPresentModeKHR resolve_present_mode(const WindowSurface *surf) {
    switch (g_pm_override) {
        case PM_OVERRIDE_FIFO_LATEST_READY:
#ifdef VK_EXT_present_mode_fifo_latest_ready
            if (surf->has_fifo_latest_ready) return VK_PRESENT_MODE_FIFO_LATEST_READY_EXT;
#endif
            log_msg("requested GLX_VK_PRESENT_MODE=fifo_latest_ready unsupported; falling back to FIFO");
            return VK_PRESENT_MODE_FIFO_KHR;

        case PM_OVERRIDE_MAILBOX:
            if (surf->has_mailbox) return VK_PRESENT_MODE_MAILBOX_KHR;
            log_msg("requested GLX_VK_PRESENT_MODE=mailbox unsupported; falling back to FIFO");
            return VK_PRESENT_MODE_FIFO_KHR;

        case PM_OVERRIDE_IMMEDIATE:
            if (surf->has_immediate) return VK_PRESENT_MODE_IMMEDIATE_KHR;
            log_msg("requested GLX_VK_PRESENT_MODE=immediate unsupported; falling back to FIFO");
            return VK_PRESENT_MODE_FIFO_KHR;

        case PM_OVERRIDE_FIFO:
            return VK_PRESENT_MODE_FIFO_KHR;

        case PM_OVERRIDE_AUTO:
        default:
            if (surf->swap_interval == 0) {
                if (surf->has_mailbox) return VK_PRESENT_MODE_MAILBOX_KHR;
                if (surf->has_immediate) return VK_PRESENT_MODE_IMMEDIATE_KHR;
#ifdef VK_EXT_present_mode_fifo_latest_ready
                if (surf->has_fifo_latest_ready) return VK_PRESENT_MODE_FIFO_LATEST_READY_EXT;
#endif
                return VK_PRESENT_MODE_FIFO_KHR;
            } else {
#ifdef VK_EXT_present_mode_fifo_latest_ready
                if (surf->has_fifo_latest_ready) return VK_PRESENT_MODE_FIFO_LATEST_READY_EXT;
#endif
                return VK_PRESENT_MODE_FIFO_KHR;
            }
    }
}

static bool create_swapchain(WindowSurface *surf, uint32_t req_w, uint32_t req_h) {
    VkSurfaceCapabilitiesKHR caps;
    VkResult vr = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(surf->phys_dev, surf->surface, &caps);
    if (vr != VK_SUCCESS) {
        log_err("vkGetPhysicalDeviceSurfaceCapabilitiesKHR failed (%d)", vr);
        surf->vk_errors++;
        return false;
    }

    VkExtent2D ext;
    if (caps.currentExtent.width != UINT32_MAX && caps.currentExtent.width > 0 && caps.currentExtent.height > 0) {
        ext = caps.currentExtent;
    } else {
        ext.width = req_w;
        ext.height = req_h;
        if (ext.width < caps.minImageExtent.width) ext.width = caps.minImageExtent.width;
        if (ext.width > caps.maxImageExtent.width) ext.width = caps.maxImageExtent.width;
        if (ext.height < caps.minImageExtent.height) ext.height = caps.minImageExtent.height;
        if (ext.height > caps.maxImageExtent.height) ext.height = caps.maxImageExtent.height;
    }
    if (ext.width == 0 || ext.height == 0) return false;

    uint32_t img_count = caps.minImageCount + 1;
    if (img_count < g_slot_count) img_count = g_slot_count;
    if (caps.maxImageCount > 0 && img_count > caps.maxImageCount) {
        img_count = caps.maxImageCount;
    }

    VkSwapchainKHR old_sc = surf->swapchain;
    VkSwapchainCreateInfoKHR sc_ci = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = surf->surface,
        .minImageCount = img_count,
        .imageFormat = surf->surface_format.format,
        .imageColorSpace = surf->surface_format.colorSpace,
        .imageExtent = ext,
        .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = caps.currentTransform,
        .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .presentMode = surf->present_mode,
        .clipped = VK_TRUE,
        .oldSwapchain = old_sc
    };

    VkSwapchainKHR new_sc = VK_NULL_HANDLE;
    vr = vkCreateSwapchainKHR(surf->device, &sc_ci, NULL, &new_sc);
#ifdef VK_EXT_present_mode_fifo_latest_ready
    if (vr != VK_SUCCESS && surf->present_mode == VK_PRESENT_MODE_FIFO_LATEST_READY_EXT) {
        log_err("vkCreateSwapchainKHR failed (%d) with FIFO_LATEST_READY_EXT; falling back to FIFO", vr);
        if (old_sc != VK_NULL_HANDLE) {
            vkDestroySwapchainKHR(surf->device, old_sc, NULL);
            old_sc = VK_NULL_HANDLE;
            surf->swapchain = VK_NULL_HANDLE;
            free(surf->sc_images);
            surf->sc_images = NULL;
            surf->sc_image_count = 0;
        }
        surf->has_fifo_latest_ready = false;
        surf->present_mode = VK_PRESENT_MODE_FIFO_KHR;
        sc_ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
        sc_ci.oldSwapchain = VK_NULL_HANDLE;
        vr = vkCreateSwapchainKHR(surf->device, &sc_ci, NULL, &new_sc);
    }
#endif
    if (vr != VK_SUCCESS) {
        log_err("vkCreateSwapchainKHR failed (%d)", vr);
        /* Vulkan retires oldSwapchain even when vkCreateSwapchainKHR fails. */
        if (old_sc != VK_NULL_HANDLE) {
            vkDestroySwapchainKHR(surf->device, old_sc, NULL);
            surf->swapchain = VK_NULL_HANDLE;
            free(surf->sc_images);
            surf->sc_images = NULL;
            surf->sc_image_count = 0;
        }
        surf->vk_errors++;
        return false;
    }

    if (old_sc != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(surf->device, old_sc, NULL);
    }
    free(surf->sc_images);
    surf->sc_images = NULL;
    surf->sc_image_count = 0;

    surf->swapchain = new_sc;
    surf->sc_width = ext.width;
    surf->sc_height = ext.height;

    vkGetSwapchainImagesKHR(surf->device, surf->swapchain, &surf->sc_image_count, NULL);
    surf->sc_images = calloc(surf->sc_image_count, sizeof(VkImage));
    vkGetSwapchainImagesKHR(surf->device, surf->swapchain, &surf->sc_image_count, surf->sc_images);

    log_msg("swapchain created (win=0x%lx): %ux%u images=%u format=%d present_mode=%s (swap_interval=%d)",
            (unsigned long)surf->win, surf->sc_width, surf->sc_height,
            surf->sc_image_count, (int)surf->surface_format.format,
            present_mode_str(surf->present_mode), surf->swap_interval);
    return true;
}

/* -------------------------------------------------------------------------- */
/* Vulkan-side & GL-side interop ring management                              */
/* -------------------------------------------------------------------------- */

static void destroy_vk_interop_ring(WindowSurface *surf) {
    if (surf->device == VK_NULL_HANDLE) return;
    for (uint32_t i = 0; i < g_slot_count; i++) {
        if (surf->vk_sem_gl_done[i]) {
            vkDestroySemaphore(surf->device, surf->vk_sem_gl_done[i], NULL);
            surf->vk_sem_gl_done[i] = VK_NULL_HANDLE;
        }
        if (surf->vk_sem_vk_done[i]) {
            vkDestroySemaphore(surf->device, surf->vk_sem_vk_done[i], NULL);
            surf->vk_sem_vk_done[i] = VK_NULL_HANDLE;
        }
        if (surf->interop_img[i]) {
            vkDestroyImage(surf->device, surf->interop_img[i], NULL);
            surf->interop_img[i] = VK_NULL_HANDLE;
        }
        if (surf->interop_mem[i]) {
            vkFreeMemory(surf->device, surf->interop_mem[i], NULL);
            surf->interop_mem[i] = VK_NULL_HANDLE;
        }
        surf->interop_mem_size[i] = 0;
        surf->interop_dedicated[i] = false;
        surf->slot_in_use[i] = false;
    }
}

static bool create_vk_interop_ring(WindowSurface *surf, uint32_t w, uint32_t h) {
    bool dedicated_any = false;

    for (uint32_t i = 0; i < g_slot_count; i++) {
        VkExternalMemoryImageCreateInfo ext_img_ci = {
            .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,
            .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT
        };
        VkImageCreateInfo img_ci = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .pNext = &ext_img_ci,
            .imageType = VK_IMAGE_TYPE_2D,
            .format = VK_FORMAT_R8G8B8A8_UNORM,
            .extent = { w, h, 1 },
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED
        };

        VkResult vr = vkCreateImage(surf->device, &img_ci, NULL, &surf->interop_img[i]);
        if (vr != VK_SUCCESS) {
            log_err("vkCreateImage(slot %d) failed (%d)", i, vr);
            surf->vk_errors++;
            goto fail;
        }

        VkImageMemoryRequirementsInfo2 req_info = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2,
            .image = surf->interop_img[i]
        };
        VkMemoryDedicatedRequirements ded_req = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS
        };
        VkMemoryRequirements2 mem_req2 = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2,
            .pNext = &ded_req
        };
        vkGetImageMemoryRequirements2(surf->device, &req_info, &mem_req2);

        uint32_t mem_type = find_memory_type(
            surf->phys_dev,
            mem_req2.memoryRequirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
        );
        if (mem_type == UINT32_MAX) {
            log_err("no DEVICE_LOCAL memory type for interop image");
            surf->vk_errors++;
            goto fail;
        }

        bool use_dedicated = (ded_req.requiresDedicatedAllocation || ded_req.prefersDedicatedAllocation);
        if (use_dedicated) dedicated_any = true;
        surf->interop_dedicated[i] = use_dedicated;
        surf->interop_mem_size[i] = mem_req2.memoryRequirements.size;

        VkMemoryDedicatedAllocateInfo ded_ai = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,
            .image = surf->interop_img[i]
        };
        VkExportMemoryAllocateInfo exp_ai = {
            .sType = VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO,
            .pNext = use_dedicated ? &ded_ai : NULL,
            .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT
        };
        VkMemoryAllocateInfo mem_ai = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .pNext = &exp_ai,
            .allocationSize = mem_req2.memoryRequirements.size,
            .memoryTypeIndex = mem_type
        };

        vr = vkAllocateMemory(surf->device, &mem_ai, NULL, &surf->interop_mem[i]);
        if (vr != VK_SUCCESS) {
            log_err("vkAllocateMemory(slot %d) failed (%d)", i, vr);
            surf->vk_errors++;
            goto fail;
        }
        vr = vkBindImageMemory(surf->device, surf->interop_img[i], surf->interop_mem[i], 0);
        if (vr != VK_SUCCESS) {
            log_err("vkBindImageMemory(slot %d) failed (%d)", i, vr);
            surf->vk_errors++;
            goto fail;
        }

        VkExportSemaphoreCreateInfo exp_sem_ci = {
            .sType = VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO,
            .handleTypes = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT
        };
        VkSemaphoreCreateInfo sem_ci = {
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
            .pNext = &exp_sem_ci
        };
        vr = vkCreateSemaphore(surf->device, &sem_ci, NULL, &surf->vk_sem_gl_done[i]);
        if (vr != VK_SUCCESS) {
            log_err("vkCreateSemaphore(gl_done %d) failed (%d)", i, vr);
            surf->vk_errors++;
            goto fail;
        }
        vr = vkCreateSemaphore(surf->device, &sem_ci, NULL, &surf->vk_sem_vk_done[i]);
        if (vr != VK_SUCCESS) {
            log_err("vkCreateSemaphore(vk_done %d) failed (%d)", i, vr);
            surf->vk_errors++;
            goto fail;
        }

        surf->slot_in_use[i] = false;
    }

    surf->width = w;
    surf->height = h;
    surf->cur = 0;
    surf->interop_gen++;

    log_msg("vk interop ring created (gen=%lu): %ux%u slots=%u dedicated=%s",
            (unsigned long)surf->interop_gen, w, h, g_slot_count, dedicated_any ? "yes" : "no");
    return true;

fail:
    destroy_vk_interop_ring(surf);
    return false;
}

static void destroy_context_gl_interop(ContextEntry *ce, bool ctx_is_current) {
    if (!ce->has_gl_interop) return;
    if (ctx_is_current) {
        GLsizei n = (GLsizei)g_slot_count;
        if (real_glDeleteFramebuffers) real_glDeleteFramebuffers(n, ce->gl_fbo);
        if (real_glDeleteRenderbuffers) real_glDeleteRenderbuffers(n, ce->gl_rbo);
        if (real_glDeleteTextures) real_glDeleteTextures(n, ce->gl_tex);
        if (real_glDeleteMemoryObjectsEXT) real_glDeleteMemoryObjectsEXT(n, ce->gl_mem);
        if (real_glDeleteSemaphoresEXT) {
            real_glDeleteSemaphoresEXT(n, ce->gl_sem_gl_done);
            real_glDeleteSemaphoresEXT(n, ce->gl_sem_vk_done);
        }
    }
    memset(ce->gl_fbo, 0, sizeof(ce->gl_fbo));
    memset(ce->gl_rbo, 0, sizeof(ce->gl_rbo));
    memset(ce->gl_tex, 0, sizeof(ce->gl_tex));
    memset(ce->gl_mem, 0, sizeof(ce->gl_mem));
    memset(ce->gl_sem_gl_done, 0, sizeof(ce->gl_sem_gl_done));
    memset(ce->gl_sem_vk_done, 0, sizeof(ce->gl_sem_vk_done));
    ce->has_gl_interop = false;
    ce->surface_gen = 0;
}

static void bind_logical_fbos_for_context(ContextEntry *ce, const WindowSurface *surf) {
    if (!real_glBindFramebuffer) return;
    GLuint draw_target = ce->logical_draw_fbo ? ce->logical_draw_fbo : ce->gl_fbo[surf->cur];
    GLuint read_target = ce->logical_read_fbo ? ce->logical_read_fbo : ce->gl_fbo[surf->cur];
    real_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw_target);
    real_glBindFramebuffer(GL_READ_FRAMEBUFFER, read_target);
}

static bool sync_context_interop(ContextEntry *ce, WindowSurface *surf) {
    if (!real_glCreateMemoryObjectsEXT || !real_glImportMemoryFdEXT ||
        (!real_glTextureStorageMem2DEXT && !real_glTexStorageMem2DEXT) ||
        !real_glGenSemaphoresEXT || !real_glImportSemaphoreFdEXT ||
        !real_glSignalSemaphoreEXT || !real_glWaitSemaphoreEXT ||
        !real_glGenFramebuffers || !real_glBindFramebuffer ||
        !real_glFramebufferTexture2D || !real_glFramebufferRenderbuffer ||
        !real_glCheckFramebufferStatus || !real_glGenRenderbuffers ||
        !real_glBindRenderbuffer || !real_glRenderbufferStorage) {
        log_err("required GL interop/FBO entrypoints missing");
        return false;
    }

    if (ce->has_gl_interop) {
        destroy_context_gl_interop(ce, true);
    }

    GLint prev_tex = 0, prev_rbo = 0;
    real_glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
    real_glGetIntegerv(GL_RENDERBUFFER_BINDING, &prev_rbo);

    GLsizei n_slots = (GLsizei)g_slot_count;
    real_glCreateMemoryObjectsEXT(n_slots, ce->gl_mem);
    real_glGenTextures(n_slots, ce->gl_tex);
    real_glGenRenderbuffers(n_slots, ce->gl_rbo);
    real_glGenFramebuffers(n_slots, ce->gl_fbo);
    real_glGenSemaphoresEXT(n_slots, ce->gl_sem_gl_done);
    real_glGenSemaphoresEXT(n_slots, ce->gl_sem_vk_done);
    ce->has_gl_interop = true;

    for (uint32_t i = 0; i < g_slot_count; i++) {
        VkMemoryGetFdInfoKHR fd_info = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR,
            .memory = surf->interop_mem[i],
            .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT
        };
        int mem_fd = -1;
        VkResult vr = surf->pfn_vkGetMemoryFdKHR(surf->device, &fd_info, &mem_fd);
        if (vr != VK_SUCCESS || mem_fd < 0) {
            log_err("vkGetMemoryFdKHR(slot %d) failed (%d)", i, vr);
            surf->vk_errors++;
            goto fail;
        }

        if (surf->interop_dedicated[i] && real_glMemoryObjectParameterivEXT) {
            GLint dedicated_param = GL_TRUE;
            real_glMemoryObjectParameterivEXT(ce->gl_mem[i], GL_DEDICATED_MEMORY_OBJECT_EXT, &dedicated_param);
        }
        real_glImportMemoryFdEXT(ce->gl_mem[i], surf->interop_mem_size[i],
                                 GL_HANDLE_TYPE_OPAQUE_FD_EXT, mem_fd);
        GLenum ge = real_glGetError();
        if (ge != GL_NO_ERROR) {
            log_err("glImportMemoryFdEXT(slot %d) GL error 0x%x", i, ge);
            surf->gl_errors++;
            goto fail;
        }

        real_glBindTexture(GL_TEXTURE_2D, ce->gl_tex[i]);
        real_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_TILING_EXT, GL_OPTIMAL_TILING_EXT);
        real_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        real_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        if (real_glTextureStorageMem2DEXT) {
            real_glTextureStorageMem2DEXT(ce->gl_tex[i], 1, GL_RGBA8,
                                          (GLsizei)surf->width, (GLsizei)surf->height, ce->gl_mem[i], 0);
        } else {
            real_glTexStorageMem2DEXT(GL_TEXTURE_2D, 1, GL_RGBA8,
                                      (GLsizei)surf->width, (GLsizei)surf->height, ce->gl_mem[i], 0);
        }
        ge = real_glGetError();
        if (ge != GL_NO_ERROR) {
            log_err("glTextureStorageMem2DEXT(slot %d) GL error 0x%x", i, ge);
            surf->gl_errors++;
            goto fail;
        }

        real_glBindRenderbuffer(GL_RENDERBUFFER, ce->gl_rbo[i]);
        real_glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8,
                                   (GLsizei)surf->width, (GLsizei)surf->height);

        real_glBindFramebuffer(GL_FRAMEBUFFER, ce->gl_fbo[i]);
        real_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ce->gl_tex[i], 0);
        real_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, ce->gl_rbo[i]);

        GLenum fb_status = real_glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (fb_status != GL_FRAMEBUFFER_COMPLETE) {
            log_err("interop_fbo[%d] incomplete: 0x%x", i, fb_status);
            surf->gl_errors++;
            goto fail;
        }

        VkSemaphoreGetFdInfoKHR sem_fd_info = {
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR,
            .semaphore = surf->vk_sem_gl_done[i],
            .handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT
        };
        int fd_gl_done = -1, fd_vk_done = -1;
        vr = surf->pfn_vkGetSemaphoreFdKHR(surf->device, &sem_fd_info, &fd_gl_done);
        if (vr != VK_SUCCESS || fd_gl_done < 0) {
            log_err("vkGetSemaphoreFdKHR(gl_done %d) failed (%d)", i, vr);
            surf->vk_errors++;
            goto fail;
        }
        real_glImportSemaphoreFdEXT(ce->gl_sem_gl_done[i], GL_HANDLE_TYPE_OPAQUE_FD_EXT, fd_gl_done);

        sem_fd_info.semaphore = surf->vk_sem_vk_done[i];
        vr = surf->pfn_vkGetSemaphoreFdKHR(surf->device, &sem_fd_info, &fd_vk_done);
        if (vr != VK_SUCCESS || fd_vk_done < 0) {
            log_err("vkGetSemaphoreFdKHR(vk_done %d) failed (%d)", i, vr);
            surf->vk_errors++;
            goto fail;
        }
        real_glImportSemaphoreFdEXT(ce->gl_sem_vk_done[i], GL_HANDLE_TYPE_OPAQUE_FD_EXT, fd_vk_done);

        ge = real_glGetError();
        if (ge != GL_NO_ERROR) {
            log_err("glImportSemaphoreFdEXT(slot %d) GL error 0x%x", i, ge);
            surf->gl_errors++;
            goto fail;
        }
    }

    ce->surface_gen = surf->interop_gen;
    real_glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);
    real_glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)prev_rbo);
    bind_logical_fbos_for_context(ce, surf);
    return true;

fail:
    real_glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);
    real_glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)prev_rbo);
    destroy_context_gl_interop(ce, true);
    return false;
}

/* -------------------------------------------------------------------------- */
/* Vulkan surface initialization & teardown                                   */
/* -------------------------------------------------------------------------- */

static bool init_vulkan_surface(WindowSurface *surf, uint32_t w, uint32_t h) {
    resolve_gl_ext_procs();

    if (real_glGetError) {
        while (real_glGetError() != GL_NO_ERROR) {}
    }

    uint8_t gl_uuid[16] = {0};
    bool has_gl_uuid = false;
    if (real_glGetUnsignedBytei_vEXT && real_glGetIntegerv) {
        GLint num_uuids = 0;
        real_glGetIntegerv(GL_NUM_DEVICE_UUIDS_EXT, &num_uuids);
        if (real_glGetError() == GL_NO_ERROR && num_uuids > 0) {
            real_glGetUnsignedBytei_vEXT(GL_DEVICE_UUID_EXT, 0, gl_uuid);
            if (real_glGetError() == GL_NO_ERROR) {
                has_gl_uuid = true;
            }
        }
    }

    const char *inst_exts[] = {
        VK_KHR_SURFACE_EXTENSION_NAME,
        VK_KHR_XLIB_SURFACE_EXTENSION_NAME
    };
    VkApplicationInfo app_info = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "glx-vk-present",
        .applicationVersion = VK_MAKE_VERSION(0, 2, 0),
        .pEngineName = "glx-vk-present",
        .engineVersion = VK_MAKE_VERSION(0, 2, 0),
        .apiVersion = VK_API_VERSION_1_2
    };
    VkInstanceCreateInfo inst_ci = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app_info,
        .enabledExtensionCount = 2,
        .ppEnabledExtensionNames = inst_exts
    };
    VkResult vr = vkCreateInstance(&inst_ci, NULL, &surf->instance);
    if (vr != VK_SUCCESS) {
        log_err("vkCreateInstance failed (%d)", vr);
        return false;
    }

    VkXlibSurfaceCreateInfoKHR surf_ci = {
        .sType = VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR,
        .dpy = surf->dpy,
        .window = surf->win
    };
    vr = vkCreateXlibSurfaceKHR(surf->instance, &surf_ci, NULL, &surf->surface);
    if (vr != VK_SUCCESS) {
        log_err("vkCreateXlibSurfaceKHR failed (%d)", vr);
        return false;
    }

    uint32_t pd_count = 0;
    vkEnumeratePhysicalDevices(surf->instance, &pd_count, NULL);
    if (pd_count == 0) {
        log_err("no Vulkan physical devices found");
        return false;
    }
    VkPhysicalDevice *pds = calloc(pd_count, sizeof(VkPhysicalDevice));
    vkEnumeratePhysicalDevices(surf->instance, &pd_count, pds);

    VkPhysicalDevice chosen = VK_NULL_HANDLE;
    char chosen_name[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE] = {0};
    bool uuid_matched = false;

    for (uint32_t i = 0; i < pd_count; i++) {
        VkPhysicalDeviceIDProperties id_props = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES
        };
        VkPhysicalDeviceProperties2 props2 = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
            .pNext = &id_props
        };
        vkGetPhysicalDeviceProperties2(pds[i], &props2);

        if (has_gl_uuid && memcmp(id_props.deviceUUID, gl_uuid, 16) == 0) {
            chosen = pds[i];
            snprintf(chosen_name, sizeof(chosen_name), "%s", props2.properties.deviceName);
            uuid_matched = true;
            break;
        }
        if (chosen == VK_NULL_HANDLE && props2.properties.vendorID == 0x10DE) {
            chosen = pds[i];
            snprintf(chosen_name, sizeof(chosen_name), "%s", props2.properties.deviceName);
        }
    }
    if (chosen == VK_NULL_HANDLE) {
        chosen = pds[0];
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(chosen, &props);
        snprintf(chosen_name, sizeof(chosen_name), "%s", props.deviceName);
    }
    free(pds);
    surf->phys_dev = chosen;

    log_msg("GL renderer: %s", real_glGetString ? (const char *)real_glGetString(GL_RENDERER) : "unknown");
    log_msg("Vulkan GPU:  %s (uuid_match=%s)", chosen_name, uuid_matched ? "yes" : "no");

    uint32_t qf_count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(surf->phys_dev, &qf_count, NULL);
    VkQueueFamilyProperties *qfs = calloc(qf_count, sizeof(VkQueueFamilyProperties));
    vkGetPhysicalDeviceQueueFamilyProperties(surf->phys_dev, &qf_count, qfs);

    uint32_t chosen_qf = UINT32_MAX;
    for (uint32_t i = 0; i < qf_count; i++) {
        VkBool32 present_ok = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(surf->phys_dev, i, surf->surface, &present_ok);
        if ((qfs[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present_ok) {
            chosen_qf = i;
            break;
        }
    }
    free(qfs);
    if (chosen_qf == UINT32_MAX) {
        log_err("no graphics+present queue family");
        return false;
    }
    surf->queue_family = chosen_qf;

    /* Check optional VK_EXT_present_mode_fifo_latest_ready (or KHR) */
    const char *flr_ext_name = NULL;
    uint32_t dev_ext_count = 0;
    vkEnumerateDeviceExtensionProperties(surf->phys_dev, NULL, &dev_ext_count, NULL);
    VkExtensionProperties *dev_ext_props = calloc(dev_ext_count, sizeof(VkExtensionProperties));
    vkEnumerateDeviceExtensionProperties(surf->phys_dev, NULL, &dev_ext_count, dev_ext_props);
    for (uint32_t i = 0; i < dev_ext_count; i++) {
#ifdef VK_EXT_present_mode_fifo_latest_ready
        if (strcmp(dev_ext_props[i].extensionName, VK_EXT_PRESENT_MODE_FIFO_LATEST_READY_EXTENSION_NAME) == 0) {
            flr_ext_name = VK_EXT_PRESENT_MODE_FIFO_LATEST_READY_EXTENSION_NAME;
            break;
        }
#endif
#ifdef VK_KHR_present_mode_fifo_latest_ready
        if (!flr_ext_name &&
            strcmp(dev_ext_props[i].extensionName, VK_KHR_PRESENT_MODE_FIFO_LATEST_READY_EXTENSION_NAME) == 0) {
            flr_ext_name = VK_KHR_PRESENT_MODE_FIFO_LATEST_READY_EXTENSION_NAME;
        }
#endif
    }
    free(dev_ext_props);

    bool enable_flr = false;
#ifdef VK_EXT_present_mode_fifo_latest_ready
    VkPhysicalDevicePresentModeFifoLatestReadyFeaturesEXT flr_feat = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_MODE_FIFO_LATEST_READY_FEATURES_EXT,
        .pNext = NULL,
        .presentModeFifoLatestReady = VK_FALSE
    };
    if (flr_ext_name) {
        VkPhysicalDeviceFeatures2 feat2 = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
            .pNext = &flr_feat
        };
        vkGetPhysicalDeviceFeatures2(surf->phys_dev, &feat2);
        if (flr_feat.presentModeFifoLatestReady == VK_TRUE) {
            enable_flr = true;
        } else {
            log_msg("%s advertised but presentModeFifoLatestReady feature is FALSE; skipping", flr_ext_name);
        }
    }
#endif

    float prio = 1.0f;
    VkDeviceQueueCreateInfo q_ci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = surf->queue_family,
        .queueCount = 1,
        .pQueuePriorities = &prio
    };
    const char *dev_exts[4] = {
        VK_KHR_SWAPCHAIN_EXTENSION_NAME,
        VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME,
        VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME,
        NULL
    };
    uint32_t enabled_ext_count = 3;
    if (enable_flr && flr_ext_name) {
        dev_exts[enabled_ext_count++] = flr_ext_name;
    }

    VkDeviceCreateInfo dev_ci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
#ifdef VK_EXT_present_mode_fifo_latest_ready
        .pNext = enable_flr ? &flr_feat : NULL,
#else
        .pNext = NULL,
#endif
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &q_ci,
        .enabledExtensionCount = enabled_ext_count,
        .ppEnabledExtensionNames = dev_exts
    };

    vr = vkCreateDevice(surf->phys_dev, &dev_ci, NULL, &surf->device);
    if (vr != VK_SUCCESS && enable_flr) {
        log_err("vkCreateDevice failed (%d) with %s; retrying without it", vr, flr_ext_name);
        enable_flr = false;
        dev_ci.pNext = NULL;
        dev_ci.enabledExtensionCount = 3;
        vr = vkCreateDevice(surf->phys_dev, &dev_ci, NULL, &surf->device);
    }
    if (vr != VK_SUCCESS) {
        log_err("vkCreateDevice failed (%d)", vr);
        return false;
    }
    surf->fifo_latest_ready_dev_enabled = enable_flr;
    if (enable_flr) {
        log_msg("enabled device extension: %s", flr_ext_name);
    }

    vkGetDeviceQueue(surf->device, surf->queue_family, 0, &surf->queue);

    surf->pfn_vkGetMemoryFdKHR =
        (PFN_vkGetMemoryFdKHR)vkGetDeviceProcAddr(surf->device, "vkGetMemoryFdKHR");
    surf->pfn_vkGetSemaphoreFdKHR =
        (PFN_vkGetSemaphoreFdKHR)vkGetDeviceProcAddr(surf->device, "vkGetSemaphoreFdKHR");
    if (!surf->pfn_vkGetMemoryFdKHR || !surf->pfn_vkGetSemaphoreFdKHR) {
        log_err("failed to resolve vkGetMemoryFdKHR / vkGetSemaphoreFdKHR");
        return false;
    }

    /* Choose surface format: prefer UNORM to avoid accidental sRGB double-gamma */
    uint32_t fmt_count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(surf->phys_dev, surf->surface, &fmt_count, NULL);
    if (fmt_count == 0) {
        log_err("no surface formats available");
        return false;
    }
    VkSurfaceFormatKHR *fmts = calloc(fmt_count, sizeof(VkSurfaceFormatKHR));
    vkGetPhysicalDeviceSurfaceFormatsKHR(surf->phys_dev, surf->surface, &fmt_count, fmts);
    surf->surface_format = fmts[0];
    for (uint32_t i = 0; i < fmt_count; i++) {
        if (fmts[i].format == VK_FORMAT_B8G8R8A8_UNORM || fmts[i].format == VK_FORMAT_R8G8B8A8_UNORM) {
            surf->surface_format = fmts[i];
            break;
        }
    }
    free(fmts);

    /* Query supported present modes */
    uint32_t pm_count = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(surf->phys_dev, surf->surface, &pm_count, NULL);
    VkPresentModeKHR *pms = calloc(pm_count, sizeof(VkPresentModeKHR));
    vkGetPhysicalDeviceSurfacePresentModesKHR(surf->phys_dev, surf->surface, &pm_count, pms);
    surf->has_mailbox = false;
    surf->has_immediate = false;
    surf->has_fifo_latest_ready = false;
    for (uint32_t i = 0; i < pm_count; i++) {
        if (pms[i] == VK_PRESENT_MODE_MAILBOX_KHR) surf->has_mailbox = true;
        if (pms[i] == VK_PRESENT_MODE_IMMEDIATE_KHR) surf->has_immediate = true;
#ifdef VK_EXT_present_mode_fifo_latest_ready
        if (pms[i] == VK_PRESENT_MODE_FIFO_LATEST_READY_EXT && surf->fifo_latest_ready_dev_enabled) {
            surf->has_fifo_latest_ready = true;
        }
#endif
    }
    free(pms);

    surf->present_mode = resolve_present_mode(surf);

    /* Command pool & buffers */
    VkCommandPoolCreateInfo cp_ci = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
        .queueFamilyIndex = surf->queue_family
    };
    vr = vkCreateCommandPool(surf->device, &cp_ci, NULL, &surf->cmd_pool);
    if (vr != VK_SUCCESS) {
        log_err("vkCreateCommandPool failed (%d)", vr);
        return false;
    }
    VkCommandBufferAllocateInfo cb_ai = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = surf->cmd_pool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = g_slot_count
    };
    vr = vkAllocateCommandBuffers(surf->device, &cb_ai, surf->cmd);
    if (vr != VK_SUCCESS) {
        log_err("vkAllocateCommandBuffers failed (%d)", vr);
        return false;
    }

    VkFenceCreateInfo f_ci = {
        .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
        .flags = VK_FENCE_CREATE_SIGNALED_BIT
    };
    VkSemaphoreCreateInfo s_ci = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO
    };
    for (uint32_t i = 0; i < g_slot_count; i++) {
        if (vkCreateFence(surf->device, &f_ci, NULL, &surf->vk_fence[i]) != VK_SUCCESS ||
            vkCreateSemaphore(surf->device, &s_ci, NULL, &surf->vk_sem_image_avail[i]) != VK_SUCCESS ||
            vkCreateSemaphore(surf->device, &s_ci, NULL, &surf->vk_sem_render_finished[i]) != VK_SUCCESS) {
            log_err("failed to create per-slot Vulkan sync objects");
            return false;
        }
    }

    if (!create_swapchain(surf, w, h)) return false;
    if (!create_vk_interop_ring(surf, surf->sc_width, surf->sc_height)) return false;

    surf->initialized = true;
    return true;
}

static bool recreate_wsi_semaphores_locked(WindowSurface *surf) {
    if (surf->device == VK_NULL_HANDLE) return false;
    VkSemaphoreCreateInfo s_ci = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO
    };
    for (uint32_t i = 0; i < g_slot_count; i++) {
        if (surf->vk_sem_image_avail[i]) {
            vkDestroySemaphore(surf->device, surf->vk_sem_image_avail[i], NULL);
            surf->vk_sem_image_avail[i] = VK_NULL_HANDLE;
        }
        if (surf->vk_sem_render_finished[i]) {
            vkDestroySemaphore(surf->device, surf->vk_sem_render_finished[i], NULL);
            surf->vk_sem_render_finished[i] = VK_NULL_HANDLE;
        }
        if (vkCreateSemaphore(surf->device, &s_ci, NULL, &surf->vk_sem_image_avail[i]) != VK_SUCCESS ||
            vkCreateSemaphore(surf->device, &s_ci, NULL, &surf->vk_sem_render_finished[i]) != VK_SUCCESS) {
            log_err("failed to recreate WSI semaphores (slot %u)", i);
            surf->vk_errors++;
            return false;
        }
    }
    return true;
}

static bool recreate_surface_and_sync_ctx(WindowSurface *surf, ContextEntry *ce,
                                          uint32_t w, uint32_t h, bool reset_wsi_sems) {
    if (w == 0 || h == 0) return false;
    vkDeviceWaitIdle(surf->device);
    destroy_vk_interop_ring(surf);
    if (reset_wsi_sems && !recreate_wsi_semaphores_locked(surf)) {
        return false;
    }
    if (FAULT_RECREATE_HIT(FP_RECREATE_CREATE_SC_FAIL)) {
        log_err("[fault-inject] forcing create_swapchain failure in recreate_surface_and_sync_ctx");
        surf->vk_errors++;
        return false;
    }
    if (!create_swapchain(surf, w, h)) {
        return false;
    }
    if (!create_vk_interop_ring(surf, surf->sc_width, surf->sc_height)) {
        return false;
    }
    if (FAULT_RECREATE_HIT(FP_RECREATE_SYNC_INTEROP_FAIL)) {
        log_err("[fault-inject] forcing sync_context_interop failure in recreate_surface_and_sync_ctx");
        surf->gl_errors++;
        return false;
    }
    if (ce && !sync_context_interop(ce, surf)) {
        return false;
    }
    surf->resize_count++;
    log_msg("recreated swapchain & interop ring (win=0x%lx) for %ux%u (resize #%lu)",
            (unsigned long)surf->win, surf->sc_width, surf->sc_height,
            (unsigned long)surf->resize_count);
    return true;
}

static void prof_emit_and_reset(WindowSurface *surf, uint64_t now_ns) {
    uint64_t n = surf->prof.frames;
    if (n == 0) return;
    double elapsed_s = (double)(now_ns - surf->prof.window_start_ns) * 1e-9;
    double fps = (elapsed_s > 0.0) ? ((double)n / elapsed_s) : 0.0;
    double inv_ms = 1.0 / ((double)n * 1e6);

    log_always("[prof] n=%lu fps=%.1f dt=%.2fms swap=%.2fms "
               "(gl_sig=%.2f fence=%.2f acq=%.2f sub=%.2f pres=%.2f gl_wait=%.2f "
               "max_swap=%.2fms max_dt=%.2fms)",
               (unsigned long)n,
               fps,
               (double)surf->prof.dt_sum_ns * inv_ms,
               (double)surf->prof.swap_sum_ns * inv_ms,
               (double)surf->prof.gl_sig_sum_ns * inv_ms,
               (double)surf->prof.fence_sum_ns * inv_ms,
               (double)surf->prof.acq_sum_ns * inv_ms,
               (double)surf->prof.sub_sum_ns * inv_ms,
               (double)surf->prof.pres_sum_ns * inv_ms,
               (double)surf->prof.gl_wait_sum_ns * inv_ms,
               (double)surf->prof.swap_max_ns * 1e-6,
               (double)surf->prof.dt_max_ns * 1e-6);

    surf->prof.window_start_ns = now_ns;
    surf->prof.frames = 0;
    surf->prof.dt_sum_ns = 0;
    surf->prof.dt_max_ns = 0;
    surf->prof.swap_sum_ns = 0;
    surf->prof.swap_max_ns = 0;
    surf->prof.gl_sig_sum_ns = 0;
    surf->prof.fence_sum_ns = 0;
    surf->prof.acq_sum_ns = 0;
    surf->prof.sub_sum_ns = 0;
    surf->prof.pres_sum_ns = 0;
    surf->prof.gl_wait_sum_ns = 0;
}

static void teardown_surface_vk_locked(WindowSurface *surf) {
    if (!surf || !surf->in_use) return;

    if (g_profile && surf->prof.frames > 0) {
        prof_emit_and_reset(surf, mono_now_ns());
    }

    if (!surf->logged_teardown && surf->initialized) {
        log_msg("teardown (win=0x%lx): frames_presented=%lu present_mode=%s resizes=%lu mode_switches=%lu gl_errors=%lu vk_errors=%lu",
                (unsigned long)surf->win,
                (unsigned long)surf->frames_presented,
                present_mode_str(surf->present_mode),
                (unsigned long)surf->resize_count,
                (unsigned long)surf->mode_switches,
                (unsigned long)surf->gl_errors,
                (unsigned long)surf->vk_errors);
        surf->logged_teardown = true;
    }

    if (surf->device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(surf->device);
    }
    destroy_vk_interop_ring(surf);

    if (surf->device != VK_NULL_HANDLE) {
        for (uint32_t i = 0; i < g_slot_count; i++) {
            if (surf->vk_fence[i]) {
                vkDestroyFence(surf->device, surf->vk_fence[i], NULL);
                surf->vk_fence[i] = VK_NULL_HANDLE;
            }
            if (surf->vk_sem_image_avail[i]) {
                vkDestroySemaphore(surf->device, surf->vk_sem_image_avail[i], NULL);
                surf->vk_sem_image_avail[i] = VK_NULL_HANDLE;
            }
            if (surf->vk_sem_render_finished[i]) {
                vkDestroySemaphore(surf->device, surf->vk_sem_render_finished[i], NULL);
                surf->vk_sem_render_finished[i] = VK_NULL_HANDLE;
            }
            surf->cmd[i] = VK_NULL_HANDLE;
        }
        if (surf->cmd_pool) {
            vkDestroyCommandPool(surf->device, surf->cmd_pool, NULL);
            surf->cmd_pool = VK_NULL_HANDLE;
        }
        if (surf->swapchain) {
            vkDestroySwapchainKHR(surf->device, surf->swapchain, NULL);
            surf->swapchain = VK_NULL_HANDLE;
        }
        free(surf->sc_images);
        surf->sc_images = NULL;
        surf->sc_image_count = 0;
        vkDestroyDevice(surf->device, NULL);
        surf->device = VK_NULL_HANDLE;
    }
    if (surf->surface != VK_NULL_HANDLE && surf->instance != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(surf->instance, surf->surface, NULL);
        surf->surface = VK_NULL_HANDLE;
    }
    if (surf->instance != VK_NULL_HANDLE) {
        vkDestroyInstance(surf->instance, NULL);
        surf->instance = VK_NULL_HANDLE;
    }

    surf->phys_dev = VK_NULL_HANDLE;
    surf->queue = VK_NULL_HANDLE;
    surf->pfn_vkGetMemoryFdKHR = NULL;
    surf->pfn_vkGetSemaphoreFdKHR = NULL;
    surf->initialized = false;
    surf->cur = 0;
}

static void teardown_surface_locked(WindowSurface *surf) {
    if (!surf || !surf->in_use) return;
    teardown_surface_vk_locked(surf);
    memset(surf, 0, sizeof(*surf));
}

__attribute__((destructor))
static void shim_destructor(void) {
    for (int i = 0; i < MAX_SURFACES; i++) {
        if (g_surfaces[i].in_use && g_surfaces[i].initialized && !g_surfaces[i].logged_teardown) {
            log_msg("exit summary (win=0x%lx): frames_presented=%lu present_mode=%s resizes=%lu mode_switches=%lu gl_errors=%lu vk_errors=%lu",
                    (unsigned long)g_surfaces[i].win,
                    (unsigned long)g_surfaces[i].frames_presented,
                    present_mode_str(g_surfaces[i].present_mode),
                    (unsigned long)g_surfaces[i].resize_count,
                    (unsigned long)g_surfaces[i].mode_switches,
                    (unsigned long)g_surfaces[i].gl_errors,
                    (unsigned long)g_surfaces[i].vk_errors);
            g_surfaces[i].logged_teardown = true;
        }
    }
    if (g_log_fd >= 0) {
        close(g_log_fd);
        g_log_fd = -1;
    }
}

/* -------------------------------------------------------------------------- */
/* Swap-interval helper                                                       */
/* -------------------------------------------------------------------------- */

static void apply_swap_interval_locked(WindowSurface *surf, int interval) {
    int norm = (interval == 0) ? 0 : (interval < 0 ? 1 : interval);
    g_pending_swap_interval = norm;
    if (!surf || !surf->initialized || surf->shim_disabled) return;

    int old_interval = surf->swap_interval;
    surf->swap_interval = norm;
    VkPresentModeKHR new_mode = resolve_present_mode(surf);
    if (new_mode != surf->present_mode) {
        VkPresentModeKHR old_mode = surf->present_mode;
        surf->present_mode = new_mode;
        vkDeviceWaitIdle(surf->device);
        if (create_swapchain(surf, surf->width, surf->height)) {
            surf->mode_switches++;
            log_msg("swap_interval %d -> %d: present_mode %s -> %s (mode_switch #%lu)",
                    old_interval, norm, present_mode_str(old_mode),
                    present_mode_str(surf->present_mode), (unsigned long)surf->mode_switches);
        } else {
            surf->present_mode = old_mode;
            if (surf->swapchain == VK_NULL_HANDLE) {
                log_err("swapchain lost during swap_interval switch; disabling shim for win=0x%lx",
                        (unsigned long)surf->win);
                surf->shim_disabled = true;
                teardown_surface_vk_locked(surf);
            }
        }
    } else {
        log_msg("swap_interval %d -> %d: present_mode unchanged (%s)",
                old_interval, norm, present_mode_str(surf->present_mode));
    }
}

/* -------------------------------------------------------------------------- */
/* Unified native GLX fallback & TLS state helpers                            */
/* -------------------------------------------------------------------------- */

typedef struct {
    Display       *dpy;
    GLXContext     ctx;
    GLXDrawable    draw;
    GLXDrawable    read;
    ContextEntry  *tls_ctx;
    WindowSurface *tls_draw_surf;
    WindowSurface *tls_read_surf;
    GLXDrawable    tls_draw_drawable;
    GLXDrawable    tls_read_drawable;
} SavedGlxBinding;

static void clear_tls_bindings(void) {
    tls_ctx = NULL;
    tls_draw_surf = NULL;
    tls_read_surf = NULL;
    tls_draw_drawable = None;
    tls_read_drawable = None;
}

static void restore_native_gl_state(const ContextEntry *ce) {
    resolve_gl_ext_procs();
    GLuint draw_fbo = ce ? ce->logical_draw_fbo : 0;
    GLuint read_fbo = ce ? ce->logical_read_fbo : 0;
    if (real_glBindFramebuffer) {
        real_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw_fbo);
        real_glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo);
    }
    if (ce) {
        if (draw_fbo == 0 && real_glDrawBuffer) {
            real_glDrawBuffer(ce->logical_draw_buf);
        }
        if (read_fbo == 0 && real_glReadBuffer) {
            real_glReadBuffer(ce->logical_read_buf);
        }
    }
}

static Bool fallback_surface_to_native_locked(Display *dpy, GLXDrawable draw, GLXDrawable read,
                                              GLXContext ctx, ContextEntry *ce, WindowSurface *surf,
                                              bool use_context_current, bool mark_surface_disabled,
                                              const SavedGlxBinding *prev_binding, const char *reason) {
    log_err("falling back to native GLX (win=0x%lx): %s",
            surf ? (unsigned long)surf->win : (unsigned long)draw,
            reason ? reason : "unspecified");

    if (ce && ce->has_gl_interop) {
        destroy_context_gl_interop(ce, true);
    }
    if (ce && surf && ce->surf == surf) {
        surf->ref_count--;
        ce->surf = NULL;
    }
    if (surf && surf->last_ctx == ctx) {
        surf->last_ctx = NULL;
    }

    if (surf) {
        if (mark_surface_disabled) {
            surf->shim_disabled = true;
            teardown_surface_vk_locked(surf);
        } else if (surf->ref_count <= 0) {
            teardown_surface_locked(surf);
        }
    }

    Bool res = use_context_current
        ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
        : real_glXMakeCurrent(dpy, draw, ctx);
    if (res) {
        clear_tls_bindings();
        restore_native_gl_state(ce);
        return True;
    }

    /* Native rebind also failed: never leave ctx stranded on ce->pbuf. */
    if (prev_binding && prev_binding->ctx != NULL) {
        Display *pdpy = prev_binding->dpy ? prev_binding->dpy : dpy;
        Bool restored = (prev_binding->draw != prev_binding->read && real_glXMakeContextCurrent)
            ? real_glXMakeContextCurrent(pdpy, prev_binding->draw, prev_binding->read, prev_binding->ctx)
            : (real_glXMakeCurrent ? real_glXMakeCurrent(pdpy, prev_binding->draw, prev_binding->ctx) : False);
        if (restored &&
            (prev_binding->tls_draw_surf == NULL ||
             (prev_binding->tls_draw_surf->initialized && !prev_binding->tls_draw_surf->shim_disabled))) {
            tls_ctx = prev_binding->tls_ctx;
            tls_draw_surf = prev_binding->tls_draw_surf;
            tls_read_surf = prev_binding->tls_read_surf;
            tls_draw_drawable = prev_binding->tls_draw_drawable;
            tls_read_drawable = prev_binding->tls_read_drawable;
        } else {
            clear_tls_bindings();
        }
    } else {
        if (real_glXMakeCurrent) real_glXMakeCurrent(dpy, None, NULL);
        clear_tls_bindings();
    }
    return False;
}

/* -------------------------------------------------------------------------- */
/* Internal make-current helper                                               */
/* -------------------------------------------------------------------------- */

static Bool make_current_common(Display *dpy, GLXDrawable draw, GLXDrawable read,
                                GLXContext ctx, bool use_context_current) {
    pthread_once(&g_init_once, init_shim_once);
    if (!real_glXMakeCurrent || !real_glXMakeContextCurrent) {
        resolve_core_syms();
    }

    if (g_disable) {
        return use_context_current
            ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
            : real_glXMakeCurrent(dpy, draw, ctx);
    }

    pthread_mutex_lock(&g_lock);

    /* Unbinding current context on this thread: never tear down WindowSurface! */
    if (ctx == NULL || draw == None) {
        Bool res = use_context_current
            ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
            : real_glXMakeCurrent(dpy, draw, ctx);
        if (res) {
            clear_tls_bindings();
        }
        pthread_mutex_unlock(&g_lock);
        return res;
    }

    /* Resolve GLX 1.3 GLXWindow -> underlying X11 Window */
    bool draw_mapped = false;
    bool read_mapped = false;
    Window x11_draw = resolve_x11_window_locked(dpy, draw, &draw_mapped);
    Window x11_read = resolve_x11_window_locked(dpy, read, &read_mapped);
    bool draw_eq_read = (draw == read) || (x11_draw == x11_read);

    /* Only intercept when draw == read and resolved drawable is a real X11 Window */
    XWindowAttributes wa;
    bool is_x11_win = draw_eq_read && query_x11_window(dpy, (GLXDrawable)x11_draw, &wa);
    if (!is_x11_win) {
        if (should_log_passthrough_locked(draw, read)) {
            log_msg("make_current passthrough: draw=0x%lx (glxwin_mapped=%s -> x11=0x%lx) read=0x%lx (glxwin_mapped=%s -> x11=0x%lx) draw_eq_read=%s",
                    (unsigned long)draw, draw_mapped ? "yes" : "no", (unsigned long)x11_draw,
                    (unsigned long)read, read_mapped ? "yes" : "no", (unsigned long)x11_read,
                    draw_eq_read ? "yes" : "no");
        }
        Bool res = use_context_current
            ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
            : real_glXMakeCurrent(dpy, draw, ctx);
        if (res) {
            clear_tls_bindings();
        }
        pthread_mutex_unlock(&g_lock);
        return res;
    }

    Window win = x11_draw;
    if (draw_mapped) {
        log_msg("make_current resolved GLXWindow 0x%lx -> X11 Window 0x%lx",
                (unsigned long)draw, (unsigned long)win);
    }

    /* If shim was previously disabled for this window, bypass Vulkan directly */
    WindowSurface *existing_surf = find_surface_locked(dpy, win);
    if (existing_surf && existing_surf->shim_disabled) {
        Bool res = use_context_current
            ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
            : real_glXMakeCurrent(dpy, draw, ctx);
        if (res) {
            clear_tls_bindings();
            ContextEntry *existing_ce = find_context_locked(ctx);
            if (existing_ce) {
                if (existing_ce->has_gl_interop) {
                    destroy_context_gl_interop(existing_ce, true);
                }
                if (existing_ce->surf == existing_surf) {
                    existing_surf->ref_count--;
                    existing_ce->surf = NULL;
                }
                if (existing_surf->last_ctx == ctx) {
                    existing_surf->last_ctx = NULL;
                }
                restore_native_gl_state(existing_ce);
            }
        }
        pthread_mutex_unlock(&g_lock);
        return res;
    }

    int screen = wa.screen ? XScreenNumberOfScreen(wa.screen) : DefaultScreen(dpy);
    uint32_t win_w = wa.width > 0 ? (uint32_t)wa.width : 1;
    uint32_t win_h = wa.height > 0 ? (uint32_t)wa.height : 1;

    /* Find or create ContextEntry & its 1x1 compatible pbuffer */
    ContextEntry *ce = find_context_locked(ctx);
    if (!ce) {
        ce = alloc_context_locked(dpy, ctx);
        if (!ce) {
            log_err("context table full; falling back to native GLX");
            Bool res = use_context_current
                ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
                : real_glXMakeCurrent(dpy, draw, ctx);
            if (res) clear_tls_bindings();
            pthread_mutex_unlock(&g_lock);
            return res;
        }
        ce->pbuf = create_compat_pbuffer(dpy, screen, ctx);
        if (ce->pbuf == None) {
            memset(ce, 0, sizeof(*ce));
            Bool res = use_context_current
                ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
                : real_glXMakeCurrent(dpy, draw, ctx);
            if (res) clear_tls_bindings();
            pthread_mutex_unlock(&g_lock);
            return res;
        }
    }

    /* Capture prior GLX binding before switching context onto offscreen pbuffer */
    SavedGlxBinding prev_binding = {
        .dpy = real_glXGetCurrentDisplay ? real_glXGetCurrentDisplay() : NULL,
        .ctx = real_glXGetCurrentContext ? real_glXGetCurrentContext() : NULL,
        .draw = real_glXGetCurrentDrawable ? real_glXGetCurrentDrawable() : None,
        .read = real_glXGetCurrentReadDrawable ? real_glXGetCurrentReadDrawable() : None,
        .tls_ctx = tls_ctx,
        .tls_draw_surf = tls_draw_surf,
        .tls_read_surf = tls_read_surf,
        .tls_draw_drawable = tls_draw_drawable,
        .tls_read_drawable = tls_read_drawable
    };

    /* Bind context to its offscreen 1x1 pbuffer */
    Bool ok = use_context_current
        ? real_glXMakeContextCurrent(dpy, ce->pbuf, ce->pbuf, ctx)
        : real_glXMakeCurrent(dpy, ce->pbuf, ctx);
    if (!ok) {
        log_err("glXMakeCurrent(pbuffer) failed; falling back to native GLX");
        Bool res = use_context_current
            ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
            : real_glXMakeCurrent(dpy, draw, ctx);
        if (res) clear_tls_bindings();
        pthread_mutex_unlock(&g_lock);
        return res;
    }

    resolve_gl_ext_procs();

    /* Find or create WindowSurface */
    WindowSurface *surf = existing_surf ? existing_surf : alloc_surface_locked(dpy, win);
    if (!surf) {
        Bool res = fallback_surface_to_native_locked(
            dpy, draw, read, ctx, ce, NULL, use_context_current, false,
            &prev_binding, "surface table full"
        );
        pthread_mutex_unlock(&g_lock);
        return res;
    }

    if (!surf->initialized) {
        if (!init_vulkan_surface(surf, win_w, win_h)) {
            Bool res = fallback_surface_to_native_locked(
                dpy, draw, read, ctx, ce, surf, use_context_current, true,
                &prev_binding, "Vulkan surface init failed"
            );
            pthread_mutex_unlock(&g_lock);
            return res;
        }
    } else if (surf->last_ctx != NULL && surf->last_ctx != ctx) {
        /* Different GLXContext attaching to an active WindowSurface:
         * keep VkSwapchainKHR intact, refresh interop semaphores/ring cleanly. */
        log_msg("context handoff on win=0x%lx (%p -> %p): preserving swapchain, refreshing interop ring",
                (unsigned long)win, (void *)surf->last_ctx, (void *)ctx);
        vkDeviceWaitIdle(surf->device);
        destroy_vk_interop_ring(surf);
        if (FAULT_HIT(FP_HANDOFF_RING_REFRESH) ||
            !create_vk_interop_ring(surf, surf->sc_width, surf->sc_height)) {
            Bool res = fallback_surface_to_native_locked(
                dpy, draw, read, ctx, ce, surf, use_context_current, true,
                &prev_binding, "interop ring refresh failed on context handoff"
            );
            pthread_mutex_unlock(&g_lock);
            return res;
        }
    }

    /* Sync GL interop objects BEFORE mutating ce->surf refcounts */
    if (!ce->has_gl_interop || ce->surface_gen != surf->interop_gen) {
        if (FAULT_HIT(FP_SYNC_INTEROP_MAKECURRENT) || !sync_context_interop(ce, surf)) {
            Bool res = fallback_surface_to_native_locked(
                dpy, draw, read, ctx, ce, surf, use_context_current, true,
                &prev_binding, "sync_context_interop failed in make_current"
            );
            pthread_mutex_unlock(&g_lock);
            return res;
        }
    } else {
        /* Same context & generation (e.g., cross-thread handoff): zero recreation! */
        bind_logical_fbos_for_context(ce, surf);
        log_msg("rebound existing context %p to win=0x%lx (slot=%u, zero swapchain churn)",
                (void *)ctx, (unsigned long)win, surf->cur);
    }

    /* Update surface reference count only after interop is cleanly synced */
    if (ce->surf != surf) {
        if (ce->surf) {
            ce->surf->ref_count--;
            if (ce->surf->ref_count <= 0 && !ce->surf->shim_disabled) {
                teardown_surface_locked(ce->surf);
            }
        }
        ce->surf = surf;
        surf->ref_count++;
    }

    surf->last_ctx = ctx;
    tls_ctx = ce;
    tls_draw_surf = surf;
    tls_read_surf = surf;
    tls_draw_drawable = draw;
    tls_read_drawable = read;

    if (!ce->viewport_initialized) {
        if (real_glViewport) real_glViewport(0, 0, (GLsizei)surf->sc_width, (GLsizei)surf->sc_height);
        if (real_glScissor) real_glScissor(0, 0, (GLsizei)surf->sc_width, (GLsizei)surf->sc_height);
        ce->viewport_initialized = true;
    }

    if ((g_check_gl_errors || g_debug) && real_glGetError) {
        GLenum ge = real_glGetError();
        if (ge != GL_NO_ERROR) {
            log_err("post-MakeCurrent GL error 0x%x", ge);
            surf->gl_errors++;
        }
    }

    pthread_mutex_unlock(&g_lock);
    return True;
}

/* -------------------------------------------------------------------------- */
/* Exported GLX hooks                                                         */
/* -------------------------------------------------------------------------- */

GLXWindow glXCreateWindow(Display *dpy, GLXFBConfig config, Window win, const int *attrib_list) {
    pthread_once(&g_init_once, init_shim_once);
    if (!real_glXCreateWindow) resolve_core_syms();
    if (!real_glXCreateWindow) return None;

    GLXWindow glx_win = real_glXCreateWindow(dpy, config, win, attrib_list);
    if (!g_disable && glx_win != None) {
        pthread_mutex_lock(&g_lock);
        record_glx_window_locked(dpy, glx_win, win);
        pthread_mutex_unlock(&g_lock);
        log_msg("glXCreateWindow: mapped GLXWindow 0x%lx -> X11 Window 0x%lx",
                (unsigned long)glx_win, (unsigned long)win);
    }
    return glx_win;
}

void glXDestroyWindow(Display *dpy, GLXWindow win) {
    pthread_once(&g_init_once, init_shim_once);
    if (!real_glXDestroyWindow) resolve_core_syms();

    if (!g_disable && win != None) {
        pthread_mutex_lock(&g_lock);
        Window x11_win = None;
        if (remove_glx_window_locked(dpy, win, &x11_win)) {
            log_msg("glXDestroyWindow: unmapped GLXWindow 0x%lx (X11 Window 0x%lx)",
                    (unsigned long)win, (unsigned long)x11_win);
            WindowSurface *surf = find_surface_locked(dpy, x11_win);
            if (surf && surf->ref_count <= 0) {
                teardown_surface_locked(surf);
            }
        }
        pthread_mutex_unlock(&g_lock);
    }

    if (real_glXDestroyWindow) {
        real_glXDestroyWindow(dpy, win);
    }
}

GLXDrawable glXGetCurrentDrawable(void) {
    pthread_once(&g_init_once, init_shim_once);
    if (!g_disable && tls_ctx != NULL && tls_draw_drawable != None) {
        return tls_draw_drawable;
    }
    if (!real_glXGetCurrentDrawable) resolve_core_syms();
    return real_glXGetCurrentDrawable ? real_glXGetCurrentDrawable() : None;
}

GLXDrawable glXGetCurrentReadDrawable(void) {
    pthread_once(&g_init_once, init_shim_once);
    if (!g_disable && tls_ctx != NULL && tls_read_drawable != None) {
        return tls_read_drawable;
    }
    if (!real_glXGetCurrentReadDrawable) resolve_core_syms();
    return real_glXGetCurrentReadDrawable ? real_glXGetCurrentReadDrawable() : None;
}

Bool glXMakeCurrent(Display *dpy, GLXDrawable drawable, GLXContext ctx) {
    return make_current_common(dpy, drawable, drawable, ctx, false);
}

Bool glXMakeContextCurrent(Display *dpy, GLXDrawable draw, GLXDrawable read, GLXContext ctx) {
    return make_current_common(dpy, draw, read, ctx, true);
}

void glXDestroyContext(Display *dpy, GLXContext ctx) {
    pthread_once(&g_init_once, init_shim_once);

    if (!g_disable && ctx != NULL) {
        pthread_mutex_lock(&g_lock);
        ContextEntry *ce = find_context_locked(ctx);
        if (ce) {
            WindowSurface *surf = ce->surf;
            bool is_cur_on_this_thread = (tls_ctx == ce);
            bool temp_bound = false;

            if (surf && surf->device != VK_NULL_HANDLE) {
                vkDeviceWaitIdle(surf->device);
            }

            if (is_cur_on_this_thread) {
                destroy_context_gl_interop(ce, true);
                if (real_glXMakeCurrent) real_glXMakeCurrent(dpy, None, NULL);
                tls_ctx = NULL;
                tls_draw_surf = NULL;
                tls_read_surf = NULL;
                tls_draw_drawable = None;
                tls_read_drawable = None;
            } else if (ce->has_gl_interop && ce->pbuf != None && real_glXMakeCurrent) {
                if (real_glXMakeCurrent(dpy, ce->pbuf, ctx)) {
                    temp_bound = true;
                    destroy_context_gl_interop(ce, true);
                    real_glXMakeCurrent(dpy, None, NULL);
                } else {
                    destroy_context_gl_interop(ce, false);
                }
            } else {
                destroy_context_gl_interop(ce, false);
            }
            (void)temp_bound;

            if (ce->pbuf != None && real_glXDestroyPbuffer) {
                real_glXDestroyPbuffer(dpy, ce->pbuf);
            }

            if (surf) {
                if (surf->last_ctx == ctx) surf->last_ctx = NULL;
                surf->ref_count--;
                if (surf->ref_count <= 0 && !surf->shim_disabled) {
                    teardown_surface_locked(surf);
                }
            }
            memset(ce, 0, sizeof(*ce));
        }
        pthread_mutex_unlock(&g_lock);
    }

    if (real_glXDestroyContext) {
        real_glXDestroyContext(dpy, ctx);
    }
}

void glXSwapIntervalEXT(Display *dpy, GLXDrawable drawable, int interval) {
    pthread_once(&g_init_once, init_shim_once);
    if (g_disable) {
        if (real_glXSwapIntervalEXT) real_glXSwapIntervalEXT(dpy, drawable, interval);
        return;
    }
    pthread_mutex_lock(&g_lock);
    Window x11_win = resolve_x11_window_locked(dpy, drawable, NULL);
    WindowSurface *surf = find_surface_locked(dpy, x11_win);
    if (!surf) surf = tls_draw_surf;
    bool forward_native = (!surf || surf->shim_disabled || !surf->initialized);
    if (forward_native) {
        if (!surf) {
            g_pending_swap_interval = (interval == 0) ? 0 : (interval < 0 ? 1 : interval);
        }
        pthread_mutex_unlock(&g_lock);
        if (real_glXSwapIntervalEXT) real_glXSwapIntervalEXT(dpy, drawable, interval);
        return;
    }
    apply_swap_interval_locked(surf, interval);
    pthread_mutex_unlock(&g_lock);
}

int glXSwapIntervalMESA(unsigned int interval) {
    pthread_once(&g_init_once, init_shim_once);
    if (g_disable) {
        return real_glXSwapIntervalMESA ? real_glXSwapIntervalMESA(interval) : 0;
    }
    pthread_mutex_lock(&g_lock);
    WindowSurface *surf = tls_draw_surf;
    bool forward_native = (!surf || surf->shim_disabled || !surf->initialized);
    if (forward_native) {
        if (!surf) {
            g_pending_swap_interval = (interval == 0) ? 0 : (int)interval;
        }
        pthread_mutex_unlock(&g_lock);
        return real_glXSwapIntervalMESA ? real_glXSwapIntervalMESA(interval) : 0;
    }
    apply_swap_interval_locked(surf, (int)interval);
    pthread_mutex_unlock(&g_lock);
    return 0;
}

int glXSwapIntervalSGI(int interval) {
    pthread_once(&g_init_once, init_shim_once);
    if (g_disable) {
        return real_glXSwapIntervalSGI ? real_glXSwapIntervalSGI(interval) : 0;
    }
    pthread_mutex_lock(&g_lock);
    WindowSurface *surf = tls_draw_surf;
    bool forward_native = (!surf || surf->shim_disabled || !surf->initialized);
    if (forward_native) {
        if (!surf) {
            g_pending_swap_interval = (interval == 0) ? 0 : (interval < 0 ? 1 : interval);
        }
        pthread_mutex_unlock(&g_lock);
        return real_glXSwapIntervalSGI ? real_glXSwapIntervalSGI(interval) : 0;
    }
    apply_swap_interval_locked(surf, interval);
    pthread_mutex_unlock(&g_lock);
    return 0;
}

void glXSwapBuffers(Display *dpy, GLXDrawable drawable) {
    pthread_once(&g_init_once, init_shim_once);

    if (g_disable) {
        real_glXSwapBuffers(dpy, drawable);
        return;
    }

    ContextEntry *ce = tls_ctx;
    WindowSurface *surf = tls_draw_surf;
    if (!ce || !surf || surf->dpy != dpy) {
        real_glXSwapBuffers(dpy, drawable);
        return;
    }

    pthread_mutex_lock(&g_lock);

    Window x11_draw = (drawable == tls_draw_drawable)
        ? surf->win
        : resolve_x11_window_locked(dpy, drawable, NULL);
    if (x11_draw != surf->win) {
        pthread_mutex_unlock(&g_lock);
        real_glXSwapBuffers(dpy, drawable);
        return;
    }

    const char *fallback_reason = NULL;

    if (surf->shim_disabled || !surf->initialized || surf->swapchain == VK_NULL_HANDLE) {
        fallback_reason = "surface shim disabled or uninitialized";
        goto swap_fallback;
    }

    if (FAULT_HIT(FP_SYNC_INTEROP_SWAP)) {
        log_err("[fault-inject] forcing sync_context_interop failure in glXSwapBuffers");
        surf->gl_errors++;
        fallback_reason = "sync_context_interop failed in glXSwapBuffers";
        goto swap_fallback;
    }
    if (ce->surface_gen != surf->interop_gen) {
        if (!sync_context_interop(ce, surf)) {
            fallback_reason = "sync_context_interop failed in glXSwapBuffers";
            goto swap_fallback;
        }
    }

    uint64_t t0 = 0, t1 = 0, t2 = 0, t3 = 0, t4 = 0, t5 = 0, t6 = 0;
    uint64_t frame_dt = 0;
    if (g_profile) {
        t0 = mono_now_ns();
        if (!surf->prof.started) {
            surf->prof.started = true;
            surf->prof.window_start_ns = t0;
            surf->prof.last_entry_ns = t0;
        } else {
            frame_dt = t0 - surf->prof.last_entry_ns;
            surf->prof.last_entry_ns = t0;
        }
    }

    uint32_t cur = surf->cur;

    /* Step A: Wait on slot's previous Vulkan blit fence (do NOT reset until submit!) */
    VkResult wr = vkWaitForFences(surf->device, 1, &surf->vk_fence[cur], VK_TRUE, UINT64_MAX);
    if (wr != VK_SUCCESS) {
        log_err("vkWaitForFences failed (%d)", wr);
        surf->vk_errors++;
        fallback_reason = "vkWaitForFences failed";
        goto swap_fallback;
    }
    if (g_profile) t1 = mono_now_ns();

    /* Step B: Acquire next swapchain image (bounded OUT_OF_DATE handling before touching fence/GL sem) */
    uint32_t img_idx = 0;
    VkResult vr = VK_SUCCESS;
    for (int acq_attempt = 0; acq_attempt < 2; acq_attempt++) {
        bool fi_zero_geom = false;
        bool fi_create_sc_fail = false;

        if (FAULT_HIT(FP_ACQUIRE_OUT_OF_DATE_ZERO_GEOM)) {
            vr = VK_ERROR_OUT_OF_DATE_KHR;
            fi_zero_geom = true;
        } else if (FAULT_HIT(FP_ACQUIRE_DOUBLE_OUT_OF_DATE)) {
            vr = VK_ERROR_OUT_OF_DATE_KHR;
        } else if (FAULT_HIT(FP_ACQUIRE_OUT_OF_DATE_CREATE_SC_FAIL)) {
            vr = VK_ERROR_OUT_OF_DATE_KHR;
            fi_create_sc_fail = true;
        } else if (FAULT_HIT(FP_ACQUIRE_SURFACE_LOST)) {
            vr = VK_ERROR_SURFACE_LOST_KHR;
        } else {
            vr = vkAcquireNextImageKHR(
                surf->device, surf->swapchain, UINT64_MAX,
                surf->vk_sem_image_avail[cur], VK_NULL_HANDLE, &img_idx
            );
        }

        if (vr != VK_ERROR_OUT_OF_DATE_KHR) {
            break;
        }

        uint32_t win_w = 0, win_h = 0;
        if (fi_zero_geom || !query_window_geometry(dpy, surf->win, &win_w, &win_h) ||
            win_w == 0 || win_h == 0) {
            /* Transient skip: vk_fence[cur] is still SIGNALED and gl_sem_gl_done[cur] untouched. */
            pthread_mutex_unlock(&g_lock);
            return;
        }

        if (acq_attempt == 0) {
            vkDeviceWaitIdle(surf->device);
            if (fi_create_sc_fail || !create_swapchain(surf, win_w, win_h)) {
                if (fi_create_sc_fail || surf->swapchain == VK_NULL_HANDLE) {
                    surf->vk_errors++;
                    fallback_reason = "create_swapchain failed on OUT_OF_DATE";
                    goto swap_fallback;
                }
                /* Non-fatal transient skip (e.g., 0x0 extent before vkCreateSwapchainKHR) */
                pthread_mutex_unlock(&g_lock);
                return;
            }
        } else {
            /* Bounded OUT_OF_DATE retry exhausted while swapchain still valid: transient skip. */
            if (surf->swapchain != VK_NULL_HANDLE) {
                pthread_mutex_unlock(&g_lock);
                return;
            }
            surf->vk_errors++;
            fallback_reason = "vkAcquireNextImageKHR repeated OUT_OF_DATE without swapchain";
            goto swap_fallback;
        }
    }

    if (vr != VK_SUCCESS && vr != VK_SUBOPTIMAL_KHR) {
        log_err("vkAcquireNextImageKHR failed (%d)", vr);
        surf->vk_errors++;
        fallback_reason = "vkAcquireNextImageKHR failed";
        goto swap_fallback;
    }
    if (g_profile) t2 = mono_now_ns();

    /* Step C: Record blit command buffer (Y-flip from GL bottom-left to Vulkan top-left) */
    VkCommandBuffer cmd = surf->cmd[cur];
    vr = vkResetCommandBuffer(cmd, 0);
    if (vr != VK_SUCCESS) {
        log_err("vkResetCommandBuffer failed (%d)", vr);
        surf->vk_errors++;
        fallback_reason = "vkResetCommandBuffer failed";
        goto swap_fallback;
    }

    VkCommandBufferBeginInfo bi = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT
    };
    vr = vkBeginCommandBuffer(cmd, &bi);
    if (vr != VK_SUCCESS) {
        log_err("vkBeginCommandBuffer failed (%d)", vr);
        surf->vk_errors++;
        fallback_reason = "vkBeginCommandBuffer failed";
        goto swap_fallback;
    }

    VkImageMemoryBarrier sc_to_dst = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = 0,
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = surf->sc_images[img_idx],
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
    };
    vkCmdPipelineBarrier(
        cmd,
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        0, 0, NULL, 0, NULL, 1, &sc_to_dst
    );

    VkImageBlit blit = {
        .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .srcOffsets = {
            { 0, 0, 0 },
            { (int32_t)surf->width, (int32_t)surf->height, 1 }
        },
        .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .dstOffsets = {
            { 0, (int32_t)surf->sc_height, 0 },
            { (int32_t)surf->sc_width, 0, 1 }
        }
    };
    VkFilter filter = (surf->width == surf->sc_width && surf->height == surf->sc_height)
        ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    vkCmdBlitImage(
        cmd,
        surf->interop_img[cur], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        surf->sc_images[img_idx], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        1, &blit, filter
    );

    VkImageMemoryBarrier post_barriers[2] = {
        {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = 0,
            .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = surf->sc_images[img_idx],
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
        },
        {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
            .dstAccessMask = 0,
            .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = surf->interop_img[cur],
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
        }
    };
    vkCmdPipelineBarrier(
        cmd,
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
        0, 0, NULL, 0, NULL, 2, post_barriers
    );

    vr = vkEndCommandBuffer(cmd);
    if (vr != VK_SUCCESS) {
        log_err("vkEndCommandBuffer failed (%d)", vr);
        surf->vk_errors++;
        fallback_reason = "vkEndCommandBuffer failed";
        goto swap_fallback;
    }

    /* Step D: Signal GL semaphore + flush, reset fence immediately before submit, then submit */
    GLenum dst_layout = GL_LAYOUT_TRANSFER_SRC_EXT;
    real_glSignalSemaphoreEXT(ce->gl_sem_gl_done[cur], 0, NULL, 1, &ce->gl_tex[cur], &dst_layout);
    real_glFlush(); /* NEVER glFinish() */
    if (g_profile) t3 = mono_now_ns();

    VkSemaphore wait_sems[2] = { surf->vk_sem_gl_done[cur], surf->vk_sem_image_avail[cur] };
    VkPipelineStageFlags wait_stages[2] = {
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT
    };
    VkSemaphore sig_sems[2] = { surf->vk_sem_vk_done[cur], surf->vk_sem_render_finished[cur] };

    VkSubmitInfo si = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .waitSemaphoreCount = 2,
        .pWaitSemaphores = wait_sems,
        .pWaitDstStageMask = wait_stages,
        .commandBufferCount = 1,
        .pCommandBuffers = &cmd,
        .signalSemaphoreCount = 2,
        .pSignalSemaphores = sig_sems
    };

    vr = vkResetFences(surf->device, 1, &surf->vk_fence[cur]);
    if (vr != VK_SUCCESS) {
        log_err("vkResetFences failed (%d)", vr);
        surf->vk_errors++;
        fallback_reason = "vkResetFences failed";
        goto swap_fallback;
    }

    if (FAULT_HIT(FP_QUEUE_SUBMIT_FAIL)) {
        vr = VK_ERROR_DEVICE_LOST;
    } else {
        vr = vkQueueSubmit(surf->queue, 1, &si, surf->vk_fence[cur]);
    }
    if (vr != VK_SUCCESS) {
        log_err("vkQueueSubmit failed (%d)", vr);
        surf->vk_errors++;
        fallback_reason = "vkQueueSubmit failed";
        goto swap_fallback;
    }
    surf->slot_in_use[cur] = true;
    if (g_profile) t4 = mono_now_ns();

    /* Step E: Present via Vulkan WSI */
    VkPresentInfoKHR pi = {
        .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &surf->vk_sem_render_finished[cur],
        .swapchainCount = 1,
        .pSwapchains = &surf->swapchain,
        .pImageIndices = &img_idx
    };
    VkResult pr = FAULT_HIT(FP_PRESENT_SURFACE_LOST)
        ? VK_ERROR_SURFACE_LOST_KHR
        : vkQueuePresentKHR(surf->queue, &pi);
    if (pr == VK_SUCCESS || pr == VK_SUBOPTIMAL_KHR) {
        surf->frames_presented++;
    } else if (pr != VK_ERROR_OUT_OF_DATE_KHR) {
        log_err("vkQueuePresentKHR failed (%d)", pr);
        surf->vk_errors++;
        fallback_reason = "vkQueuePresentKHR fatal error";
        goto swap_fallback;
    }
    if (g_profile) t5 = mono_now_ns();

    /* Step F: Advance ring slot; reactive resize on OUT_OF_DATE/SUBOPTIMAL or throttled 250ms fallback */
    uint32_t next = (cur + 1) % g_slot_count;
    surf->cur = next;

    bool need_recreate = (pr == VK_ERROR_OUT_OF_DATE_KHR || pr == VK_SUBOPTIMAL_KHR ||
                          surf->width != surf->sc_width || surf->height != surf->sc_height);
#ifdef GLX_VK_ENABLE_FAULT_INJECT
    if (!need_recreate &&
        (FAULT_IS(FP_RECREATE_CREATE_SC_FAIL) || FAULT_IS(FP_RECREATE_SYNC_INTEROP_FAIL)) &&
        surf->frames_presented == (uint64_t)g_fault_at) {
        need_recreate = true;
        g_recreate_fault_armed = true;
    }
#endif
    uint32_t resize_w = 0, resize_h = 0;

    if (need_recreate) {
        if (!query_window_geometry(dpy, surf->win, &resize_w, &resize_h)) {
            resize_w = surf->sc_width;
            resize_h = surf->sc_height;
        }
    } else if ((surf->frames_presented & 31u) == 0u) {
        uint64_t now_ns = g_profile ? t5 : mono_now_ns();
        if (now_ns - surf->last_geom_check_ns >= 250000000ULL) {
            surf->last_geom_check_ns = now_ns;
            if (query_window_geometry(dpy, surf->win, &resize_w, &resize_h) &&
                resize_w > 0 && resize_h > 0 &&
                (resize_w != surf->width || resize_h != surf->height)) {
                need_recreate = true;
            }
        }
    }

    if (need_recreate && resize_w > 0 && resize_h > 0) {
        if (!recreate_surface_and_sync_ctx(surf, ce, resize_w, resize_h, pr == VK_ERROR_OUT_OF_DATE_KHR)) {
            fallback_reason = "recreate_surface_and_sync_ctx failed";
            goto swap_fallback;
        }
    } else {
        if (surf->slot_in_use[next]) {
            GLenum src_layout = GL_LAYOUT_COLOR_ATTACHMENT_EXT;
            real_glWaitSemaphoreEXT(ce->gl_sem_vk_done[next], 0, NULL, 1, &ce->gl_tex[next], &src_layout);
        }
        bind_logical_fbos_for_context(ce, surf);
    }

    if (g_check_gl_errors && real_glGetError) {
        GLenum ge = real_glGetError();
        if (ge != GL_NO_ERROR) {
            log_err("post-SwapBuffers GL error 0x%x", ge);
            surf->gl_errors++;
        }
    }

    if (g_profile) {
        t6 = mono_now_ns();
        uint64_t swap_ns = t6 - t0;
        surf->prof.frames++;
        surf->prof.dt_sum_ns += frame_dt;
        if (frame_dt > surf->prof.dt_max_ns) surf->prof.dt_max_ns = frame_dt;
        surf->prof.swap_sum_ns += swap_ns;
        if (swap_ns > surf->prof.swap_max_ns) surf->prof.swap_max_ns = swap_ns;
        surf->prof.fence_sum_ns += (t1 - t0);
        surf->prof.acq_sum_ns += (t2 - t1);
        surf->prof.gl_sig_sum_ns += (t3 - t2);
        surf->prof.sub_sum_ns += (t4 - t3);
        surf->prof.pres_sum_ns += (t5 - t4);
        surf->prof.gl_wait_sum_ns += (t6 - t5);

        if (t6 - surf->prof.window_start_ns >= 2000000000ULL) {
            prof_emit_and_reset(surf, t6);
        }
    }

    pthread_mutex_unlock(&g_lock);
    return;

swap_fallback: {
    GLXDrawable draw_d = (tls_draw_drawable != None) ? tls_draw_drawable : drawable;
    GLXDrawable read_d = (tls_read_drawable != None) ? tls_read_drawable : drawable;
    bool use_ctx_cur = (draw_d != read_d);
    Bool rebound = fallback_surface_to_native_locked(
        dpy, draw_d, read_d, ce->ctx, ce, surf,
        use_ctx_cur, true, NULL, fallback_reason ? fallback_reason : "swap failure"
    );
    pthread_mutex_unlock(&g_lock);
    if (rebound && real_glXSwapBuffers) {
        real_glXSwapBuffers(dpy, drawable);
    }
    return;
}
}

/* -------------------------------------------------------------------------- */
/* Exported GL FBO / buffer state hooks (lock-free TLS fast path)             */
/* -------------------------------------------------------------------------- */

static bool is_ctx_interop_fbo(const ContextEntry *ce, GLuint fb) {
    if (!ce || fb == 0) return false;
    for (uint32_t i = 0; i < g_slot_count; i++) {
        if (ce->gl_fbo[i] == fb) return true;
    }
    return false;
}

static GLenum translate_default_buf(GLenum buf) {
    switch (buf) {
        case GL_BACK:
        case GL_BACK_LEFT:
        case GL_FRONT:
        case GL_FRONT_LEFT:
        case GL_FRONT_AND_BACK:
        case GL_LEFT:
            return GL_COLOR_ATTACHMENT0;
        default:
            return buf;
    }
}

static GLenum translate_default_attachment(GLenum att) {
    switch (att) {
        case GL_BACK_LEFT:
        case GL_BACK:
        case GL_FRONT_LEFT:
        case GL_FRONT:
            return GL_COLOR_ATTACHMENT0;
        case GL_DEPTH:
            return GL_DEPTH_ATTACHMENT;
        case GL_STENCIL:
            return GL_STENCIL_ATTACHMENT;
        default:
            return att;
    }
}

static GLuint redirect_bind_fbo(GLenum target, GLuint framebuffer) {
    ContextEntry *ce = tls_ctx;
    WindowSurface *surf = tls_draw_surf;
    if (!g_disable && ce && ce->has_gl_interop && surf && surf->initialized && !surf->shim_disabled) {
        if (target == GL_FRAMEBUFFER) {
            ce->logical_draw_fbo = framebuffer;
            ce->logical_read_fbo = framebuffer;
        } else if (target == GL_DRAW_FRAMEBUFFER) {
            ce->logical_draw_fbo = framebuffer;
        } else if (target == GL_READ_FRAMEBUFFER) {
            ce->logical_read_fbo = framebuffer;
        }
        if (framebuffer == 0) {
            framebuffer = ce->gl_fbo[surf->cur];
        }
    }
    return framebuffer;
}

void APIENTRY glBindFramebuffer(GLenum target, GLuint framebuffer) {
    pthread_once(&g_init_once, init_shim_once);
    resolve_gl_ext_procs();
    framebuffer = redirect_bind_fbo(target, framebuffer);
    if (real_glBindFramebuffer) {
        real_glBindFramebuffer(target, framebuffer);
    }
}

void APIENTRY glBindFramebufferEXT(GLenum target, GLuint framebuffer) {
    pthread_once(&g_init_once, init_shim_once);
    resolve_gl_ext_procs();
    framebuffer = redirect_bind_fbo(target, framebuffer);
    if (real_glBindFramebufferEXT) {
        real_glBindFramebufferEXT(target, framebuffer);
    } else if (real_glBindFramebuffer) {
        real_glBindFramebuffer(target, framebuffer);
    }
}

void APIENTRY glBindFramebufferARB(GLenum target, GLuint framebuffer);
void APIENTRY glBindFramebufferARB(GLenum target, GLuint framebuffer) {
    glBindFramebuffer(target, framebuffer);
}

void APIENTRY glGetIntegerv(GLenum pname, GLint *data) {
    pthread_once(&g_init_once, init_shim_once);
    if (!real_glGetIntegerv) return;
    real_glGetIntegerv(pname, data);

    ContextEntry *ce = tls_ctx;
    WindowSurface *surf = tls_draw_surf;
    if (!g_disable && ce && ce->has_gl_interop && surf && surf->initialized && !surf->shim_disabled && data != NULL) {
        switch (pname) {
            case GL_DRAW_FRAMEBUFFER_BINDING: /* == GL_FRAMEBUFFER_BINDING */
                if (ce->logical_draw_fbo == 0 || is_ctx_interop_fbo(ce, (GLuint)(*data))) {
                    *data = 0;
                }
                break;
            case GL_READ_FRAMEBUFFER_BINDING:
                if (ce->logical_read_fbo == 0 || is_ctx_interop_fbo(ce, (GLuint)(*data))) {
                    *data = 0;
                }
                break;
            case GL_DRAW_BUFFER:
            case GL_DRAW_BUFFER0:
                if (ce->logical_draw_fbo == 0 && (GLenum)(*data) == GL_COLOR_ATTACHMENT0) {
                    *data = (GLint)ce->logical_draw_buf;
                }
                break;
            case GL_READ_BUFFER:
                if (ce->logical_read_fbo == 0 && (GLenum)(*data) == GL_COLOR_ATTACHMENT0) {
                    *data = (GLint)ce->logical_read_buf;
                }
                break;
            default:
                break;
        }
    }
}

void APIENTRY glDrawBuffer(GLenum buf) {
    pthread_once(&g_init_once, init_shim_once);
    if (!real_glDrawBuffer) return;

    ContextEntry *ce = tls_ctx;
    WindowSurface *surf = tls_draw_surf;
    if (!g_disable && ce && ce->has_gl_interop && surf && surf->initialized && !surf->shim_disabled && ce->logical_draw_fbo == 0) {
        ce->logical_draw_buf = buf;
        buf = translate_default_buf(buf);
    }
    real_glDrawBuffer(buf);
}

static void draw_buffers_common(GLsizei n, const GLenum *bufs, PFNGLDRAWBUFFERSPROC fn) {
    if (!fn) return;
    ContextEntry *ce = tls_ctx;
    WindowSurface *surf = tls_draw_surf;
    if (!g_disable && ce && ce->has_gl_interop && surf && surf->initialized && !surf->shim_disabled && ce->logical_draw_fbo == 0 && n > 0 && bufs != NULL) {
        ce->logical_draw_buf = bufs[0];
        GLenum stack_bufs[16];
        GLenum *tmp = (n <= 16) ? stack_bufs : (GLenum *)malloc((size_t)n * sizeof(GLenum));
        if (tmp) {
            for (GLsizei i = 0; i < n; i++) {
                tmp[i] = translate_default_buf(bufs[i]);
            }
            fn(n, tmp);
            if (tmp != stack_bufs) free(tmp);
            return;
        }
    }
    fn(n, bufs);
}

void APIENTRY glDrawBuffers(GLsizei n, const GLenum *bufs) {
    pthread_once(&g_init_once, init_shim_once);
    resolve_gl_ext_procs();
    draw_buffers_common(n, bufs, real_glDrawBuffers);
}

void APIENTRY glDrawBuffersARB(GLsizei n, const GLenum *bufs) {
    pthread_once(&g_init_once, init_shim_once);
    resolve_gl_ext_procs();
    draw_buffers_common(n, bufs, real_glDrawBuffersARB ? real_glDrawBuffersARB : real_glDrawBuffers);
}

void APIENTRY glReadBuffer(GLenum mode) {
    pthread_once(&g_init_once, init_shim_once);
    if (!real_glReadBuffer) return;

    ContextEntry *ce = tls_ctx;
    WindowSurface *surf = tls_read_surf;
    if (!g_disable && ce && ce->has_gl_interop && surf && surf->initialized && !surf->shim_disabled && ce->logical_read_fbo == 0) {
        ce->logical_read_buf = mode;
        mode = translate_default_buf(mode);
    }
    real_glReadBuffer(mode);
}

static GLenum remap_fbo0_attachment_if_needed(GLenum target, GLenum attachment) {
    ContextEntry *ce = tls_ctx;
    WindowSurface *surf = tls_draw_surf;
    if (!g_disable && ce && ce->has_gl_interop && surf && surf->initialized && !surf->shim_disabled) {
        bool is_fbo0 = (target == GL_READ_FRAMEBUFFER)
            ? (ce->logical_read_fbo == 0)
            : (ce->logical_draw_fbo == 0);
        if (is_fbo0) {
            return translate_default_attachment(attachment);
        }
    }
    return attachment;
}

void APIENTRY glGetFramebufferAttachmentParameteriv(GLenum target, GLenum attachment, GLenum pname, GLint *params) {
    pthread_once(&g_init_once, init_shim_once);
    resolve_gl_ext_procs();
    if (!real_glGetFramebufferAttachmentParameteriv) return;
    attachment = remap_fbo0_attachment_if_needed(target, attachment);
    real_glGetFramebufferAttachmentParameteriv(target, attachment, pname, params);
}

void APIENTRY glGetFramebufferAttachmentParameterivEXT(GLenum target, GLenum attachment, GLenum pname, GLint *params) {
    pthread_once(&g_init_once, init_shim_once);
    resolve_gl_ext_procs();
    PFNGLGETFRAMEBUFFERATTACHMENTPARAMETERIVEXTPROC fn =
        real_glGetFramebufferAttachmentParameterivEXT
            ? real_glGetFramebufferAttachmentParameterivEXT
            : real_glGetFramebufferAttachmentParameteriv;
    if (!fn) return;
    attachment = remap_fbo0_attachment_if_needed(target, attachment);
    fn(target, attachment, pname, params);
}

/* -------------------------------------------------------------------------- */
/* glXGetProcAddress / glXGetProcAddressARB hook                              */
/* -------------------------------------------------------------------------- */

static __GLXextFuncPtr lookup_hook(const char *name) {
    if (!name) return NULL;
    if (strcmp(name, "glXCreateWindow") == 0)            return (__GLXextFuncPtr)glXCreateWindow;
    if (strcmp(name, "glXDestroyWindow") == 0)           return (__GLXextFuncPtr)glXDestroyWindow;
    if (strcmp(name, "glXGetCurrentDrawable") == 0)      return (__GLXextFuncPtr)glXGetCurrentDrawable;
    if (strcmp(name, "glXGetCurrentReadDrawable") == 0)  return (__GLXextFuncPtr)glXGetCurrentReadDrawable;
    if (strcmp(name, "glXMakeCurrent") == 0)             return (__GLXextFuncPtr)glXMakeCurrent;
    if (strcmp(name, "glXMakeContextCurrent") == 0)  return (__GLXextFuncPtr)glXMakeContextCurrent;
    if (strcmp(name, "glXSwapBuffers") == 0)         return (__GLXextFuncPtr)glXSwapBuffers;
    if (strcmp(name, "glXDestroyContext") == 0)      return (__GLXextFuncPtr)glXDestroyContext;
    if (strcmp(name, "glXGetProcAddress") == 0)      return (__GLXextFuncPtr)glXGetProcAddress;
    if (strcmp(name, "glXGetProcAddressARB") == 0)   return (__GLXextFuncPtr)glXGetProcAddressARB;
    if (strcmp(name, "glXSwapIntervalEXT") == 0)     return (__GLXextFuncPtr)glXSwapIntervalEXT;
    if (strcmp(name, "glXSwapIntervalMESA") == 0)    return (__GLXextFuncPtr)glXSwapIntervalMESA;
    if (strcmp(name, "glXSwapIntervalSGI") == 0)     return (__GLXextFuncPtr)glXSwapIntervalSGI;
    if (strcmp(name, "glBindFramebuffer") == 0)      return (__GLXextFuncPtr)glBindFramebuffer;
    if (strcmp(name, "glBindFramebufferEXT") == 0)   return (__GLXextFuncPtr)glBindFramebufferEXT;
    if (strcmp(name, "glBindFramebufferARB") == 0)   return (__GLXextFuncPtr)glBindFramebufferARB;
    if (strcmp(name, "glGetIntegerv") == 0)          return (__GLXextFuncPtr)glGetIntegerv;
    if (strcmp(name, "glDrawBuffer") == 0)           return (__GLXextFuncPtr)glDrawBuffer;
    if (strcmp(name, "glDrawBuffers") == 0)          return (__GLXextFuncPtr)glDrawBuffers;
    if (strcmp(name, "glDrawBuffersARB") == 0)       return (__GLXextFuncPtr)glDrawBuffersARB;
    if (strcmp(name, "glReadBuffer") == 0)           return (__GLXextFuncPtr)glReadBuffer;
    if (strcmp(name, "glGetFramebufferAttachmentParameteriv") == 0)
        return (__GLXextFuncPtr)glGetFramebufferAttachmentParameteriv;
    if (strcmp(name, "glGetFramebufferAttachmentParameterivEXT") == 0)
        return (__GLXextFuncPtr)glGetFramebufferAttachmentParameterivEXT;
    return NULL;
}

__GLXextFuncPtr glXGetProcAddress(const GLubyte *procName) {
    pthread_once(&g_init_once, init_shim_once);
    if (!real_glXGetProcAddress && !real_glXGetProcAddressARB) {
        resolve_core_syms();
    }
    if (!g_disable) {
        __GLXextFuncPtr hook = lookup_hook((const char *)procName);
        if (hook) return hook;
    }
    if (real_glXGetProcAddress) return real_glXGetProcAddress(procName);
    if (real_glXGetProcAddressARB) return real_glXGetProcAddressARB(procName);
    return NULL;
}

__GLXextFuncPtr glXGetProcAddressARB(const GLubyte *procName) {
    pthread_once(&g_init_once, init_shim_once);
    if (!real_glXGetProcAddressARB && !real_glXGetProcAddress) {
        resolve_core_syms();
    }
    if (!g_disable) {
        __GLXextFuncPtr hook = lookup_hook((const char *)procName);
        if (hook) return hook;
    }
    if (real_glXGetProcAddressARB) return real_glXGetProcAddressARB(procName);
    if (real_glXGetProcAddress) return real_glXGetProcAddress(procName);
    return NULL;
}

/* -------------------------------------------------------------------------- */
/* Safe dlsym interposition (for LWJGL 2 dlopen("libGL.so.1") + dlsym)        */
/* -------------------------------------------------------------------------- */

static bool caller_is_gl_driver(void *ret_addr) {
    Dl_info dli;
    if (!dladdr(ret_addr, &dli) || !dli.dli_fname) return false;
    return (strstr(dli.dli_fname, "libGLX") != NULL ||
            strstr(dli.dli_fname, "libGLdispatch") != NULL ||
            strstr(dli.dli_fname, "libEGL") != NULL ||
            strstr(dli.dli_fname, "libnvidia-") != NULL);
}

static uint32_t g_dlsym_logged_mask = 0;

static void maybe_log_dlsym_intercept(const char *symbol, void *handle) {
    if (!g_debug) return;
    uint32_t bit = 0;
    if (strcmp(symbol, "glXMakeCurrent") == 0)             bit = (1u << 0);
    else if (strcmp(symbol, "glXMakeContextCurrent") == 0) bit = (1u << 1);
    else if (strcmp(symbol, "glXCreateWindow") == 0)       bit = (1u << 2);
    else if (strcmp(symbol, "glXSwapBuffers") == 0)        bit = (1u << 3);
    else if (strcmp(symbol, "glXGetProcAddressARB") == 0)  bit = (1u << 4);
    else return;

    uint32_t prev = __atomic_fetch_or(&g_dlsym_logged_mask, bit, __ATOMIC_RELAXED);
    if ((prev & bit) == 0) {
        log_msg("dlsym intercepted '%s' (handle=%p)", symbol, handle);
    }
}

void *dlsym(void *handle, const char *symbol) {
    PFN_dlsym r_dlsym = get_real_dlsym();
    if (!r_dlsym) return NULL;

    if (handle == RTLD_NEXT || tls_in_dlsym > 0) {
        return r_dlsym(handle, symbol);
    }

    tls_in_dlsym++;
    init_config_once();

    if (!g_disable) {
        void *hook = (void *)lookup_hook(symbol);
        if (hook != NULL && !caller_is_gl_driver(__builtin_return_address(0))) {
            if (handle != NULL && handle != RTLD_DEFAULT && handle != RTLD_NEXT &&
                strncmp(symbol, "glX", 3) == 0) {
                __atomic_store_n(&g_dlopen_gl_handle, handle, __ATOMIC_RELEASE);
            }
            maybe_log_dlsym_intercept(symbol, handle);
            tls_in_dlsym--;
            return hook;
        }
    }

    void *res = r_dlsym(handle, symbol);
    tls_in_dlsym--;
    return res;
}
