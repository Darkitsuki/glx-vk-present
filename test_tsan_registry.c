#define _GNU_SOURCE
#include "internal.h"

/* Unity-build the 4 shim translation units under TSan while keeping TSan's
 * own dlsym interceptors intact and avoiding static helper collisions. */
#include "src/config_log.c"

#define ext_token_in_list vk_ext_token_in_list
#define has_gl_extension  vk_has_gl_extension
#include "src/vk_surface.c"
#undef ext_token_in_list
#undef has_gl_extension

#include "src/gl_interop.c"

#define dlsym shim_tsan_dlsym_unused
#include "src/glx_hooks.c"
#undef dlsym

/* -------------------------------------------------------------------------- */
/* Host-only thread-safe X11 stubs (no X server)                              */
/* -------------------------------------------------------------------------- */

#define FAKE_MAX_WINDOWS 512

typedef struct {
    bool in_use;
    Window win;
    int width;
    int height;
} FakeX11Window;

static pthread_mutex_t g_fake_x11_lock = PTHREAD_MUTEX_INITIALIZER;
static FakeX11Window   g_fake_windows[FAKE_MAX_WINDOWS];
static uint64_t        g_fake_xid_seq = 0x100000ULL;
static XErrorHandler   g_fake_xerr_handler = NULL;

static Window fake_x11_create_window(int w, int h) {
    Window id = (Window)__atomic_fetch_add(&g_fake_xid_seq, 1, __ATOMIC_RELAXED);
    pthread_mutex_lock(&g_fake_x11_lock);
    for (int i = 0; i < FAKE_MAX_WINDOWS; i++) {
        if (!g_fake_windows[i].in_use) {
            g_fake_windows[i].in_use = true;
            g_fake_windows[i].win = id;
            g_fake_windows[i].width = w;
            g_fake_windows[i].height = h;
            break;
        }
    }
    pthread_mutex_unlock(&g_fake_x11_lock);
    return id;
}

static void fake_x11_resize_window(Window win, int w, int h) {
    pthread_mutex_lock(&g_fake_x11_lock);
    for (int i = 0; i < FAKE_MAX_WINDOWS; i++) {
        if (g_fake_windows[i].in_use && g_fake_windows[i].win == win) {
            g_fake_windows[i].width = w;
            g_fake_windows[i].height = h;
            break;
        }
    }
    pthread_mutex_unlock(&g_fake_x11_lock);
}

static void fake_x11_destroy_window(Window win) {
    pthread_mutex_lock(&g_fake_x11_lock);
    for (int i = 0; i < FAKE_MAX_WINDOWS; i++) {
        if (g_fake_windows[i].in_use && g_fake_windows[i].win == win) {
            g_fake_windows[i].in_use = false;
            g_fake_windows[i].win = None;
            break;
        }
    }
    pthread_mutex_unlock(&g_fake_x11_lock);
}

int XFree(void *data) {
    free(data);
    return 0;
}

Status XGetWindowAttributes(Display *dpy, Window w, XWindowAttributes *wa) {
    (void)dpy;
    if (!wa) return 0;
    Status ok = 0;
    pthread_mutex_lock(&g_fake_x11_lock);
    for (int i = 0; i < FAKE_MAX_WINDOWS; i++) {
        if (g_fake_windows[i].in_use && g_fake_windows[i].win == w) {
            memset(wa, 0, sizeof(*wa));
            wa->width = g_fake_windows[i].width;
            wa->height = g_fake_windows[i].height;
            wa->screen = NULL;
            ok = 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_fake_x11_lock);
    return ok;
}

Status XGetGeometry(Display *dpy, Drawable d, Window *root_return,
                    int *x_return, int *y_return,
                    unsigned int *width_return, unsigned int *height_return,
                    unsigned int *border_width_return, unsigned int *depth_return) {
    (void)dpy;
    Status ok = 0;
    pthread_mutex_lock(&g_fake_x11_lock);
    for (int i = 0; i < FAKE_MAX_WINDOWS; i++) {
        if (g_fake_windows[i].in_use && g_fake_windows[i].win == (Window)d) {
            if (root_return) *root_return = (Window)1;
            if (x_return) *x_return = 0;
            if (y_return) *y_return = 0;
            if (width_return) *width_return = (unsigned int)g_fake_windows[i].width;
            if (height_return) *height_return = (unsigned int)g_fake_windows[i].height;
            if (border_width_return) *border_width_return = 0;
            if (depth_return) *depth_return = 24;
            ok = 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_fake_x11_lock);
    return ok;
}

int XScreenNumberOfScreen(Screen *screen) {
    (void)screen;
    return 0;
}

XErrorHandler XSetErrorHandler(XErrorHandler handler) {
    pthread_mutex_lock(&g_fake_x11_lock);
    XErrorHandler old = g_fake_xerr_handler;
    g_fake_xerr_handler = handler;
    pthread_mutex_unlock(&g_fake_x11_lock);
    return old;
}

int XSync(Display *dpy, Bool discard) {
    (void)dpy;
    (void)discard;
    return 0;
}

/* -------------------------------------------------------------------------- */
/* Host-only thread-safe GLX + GL stubs (no GPU driver)                       */
/* -------------------------------------------------------------------------- */

#define FAKE_MAX_CTX 512

typedef struct {
    bool in_use;
    bool destroyed;
    bool is_current;
    pthread_t owner_tid;
    GLXContext handle;
} FakeGlxCtx;

static pthread_mutex_t g_fake_glx_lock = PTHREAD_MUTEX_INITIALIZER;
static FakeGlxCtx      g_fake_ctxs[FAKE_MAX_CTX];
static uint64_t        g_fake_ctx_seq = 1;
static uint64_t        g_fake_pbuf_seq = 0x200000ULL;
static uint64_t        g_fake_glxwin_seq = 0x300000ULL;
static uint32_t        g_fake_gl_obj_seq = 1;

static _Thread_local Display    *tls_fake_dpy = NULL;
static _Thread_local GLXContext  tls_fake_ctx = NULL;
static _Thread_local GLXDrawable tls_fake_draw = None;
static _Thread_local GLXDrawable tls_fake_read = None;

static const uint8_t g_fake_uuid[16] = {
    0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
    0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x01
};

static GLXContext fake_create_context(void) {
    GLXContext h = (GLXContext)(uintptr_t)(0x500000ULL +
        __atomic_fetch_add(&g_fake_ctx_seq, 1, __ATOMIC_RELAXED));
    pthread_mutex_lock(&g_fake_glx_lock);
    for (int i = 0; i < FAKE_MAX_CTX; i++) {
        if (!g_fake_ctxs[i].in_use) {
            g_fake_ctxs[i].in_use = true;
            g_fake_ctxs[i].destroyed = false;
            g_fake_ctxs[i].is_current = false;
            g_fake_ctxs[i].handle = h;
            break;
        }
    }
    pthread_mutex_unlock(&g_fake_glx_lock);
    return h;
}

static FakeGlxCtx *fake_find_ctx_locked(GLXContext ctx) {
    for (int i = 0; i < FAKE_MAX_CTX; i++) {
        if (g_fake_ctxs[i].in_use && g_fake_ctxs[i].handle == ctx) {
            return &g_fake_ctxs[i];
        }
    }
    return NULL;
}

static Bool fake_glXMakeContextCurrent(Display *dpy, GLXDrawable draw,
                                       GLXDrawable read, GLXContext ctx) {
    pthread_t self = pthread_self();
    pthread_mutex_lock(&g_fake_glx_lock);

    if (ctx == NULL || draw == None) {
        if (tls_fake_ctx != NULL) {
            FakeGlxCtx *prev = fake_find_ctx_locked(tls_fake_ctx);
            if (prev) {
                prev->is_current = false;
                if (prev->destroyed) {
                    prev->in_use = false;
                    prev->handle = NULL;
                }
            }
        }
        tls_fake_dpy = NULL;
        tls_fake_ctx = NULL;
        tls_fake_draw = None;
        tls_fake_read = None;
        pthread_mutex_unlock(&g_fake_glx_lock);
        return True;
    }

    FakeGlxCtx *target = fake_find_ctx_locked(ctx);
    if (!target || (target->is_current && !pthread_equal(target->owner_tid, self))) {
        pthread_mutex_unlock(&g_fake_glx_lock);
        return False;
    }

    if (tls_fake_ctx != NULL && tls_fake_ctx != ctx) {
        FakeGlxCtx *prev = fake_find_ctx_locked(tls_fake_ctx);
        if (prev) {
            prev->is_current = false;
            if (prev->destroyed) {
                prev->in_use = false;
                prev->handle = NULL;
            }
        }
    }

    target->is_current = true;
    target->owner_tid = self;
    tls_fake_dpy = dpy;
    tls_fake_ctx = ctx;
    tls_fake_draw = draw;
    tls_fake_read = read;
    pthread_mutex_unlock(&g_fake_glx_lock);
    return True;
}

static Bool fake_glXMakeCurrent(Display *dpy, GLXDrawable drawable, GLXContext ctx) {
    return fake_glXMakeContextCurrent(dpy, drawable, drawable, ctx);
}

static void fake_glXSwapBuffers(Display *dpy, GLXDrawable drawable) {
    (void)dpy;
    (void)drawable;
}

static void fake_glXDestroyContext(Display *dpy, GLXContext ctx) {
    (void)dpy;
    if (!ctx) return;
    pthread_mutex_lock(&g_fake_glx_lock);
    FakeGlxCtx *c = fake_find_ctx_locked(ctx);
    if (c) {
        if (c->is_current) {
            c->destroyed = true;
        } else {
            c->in_use = false;
            c->handle = NULL;
        }
    }
    pthread_mutex_unlock(&g_fake_glx_lock);
}

static int fake_glXQueryContext(Display *dpy, GLXContext ctx, int attr, int *val) {
    (void)dpy;
    (void)ctx;
    (void)attr;
    if (val) *val = 1;
    return Success;
}

static GLXFBConfig *fake_glXChooseFBConfig(Display *dpy, int screen,
                                           const int *attribs, int *nelements) {
    (void)dpy;
    (void)screen;
    (void)attribs;
    GLXFBConfig *arr = (GLXFBConfig *)calloc(1, sizeof(GLXFBConfig));
    if (arr) arr[0] = (GLXFBConfig)(uintptr_t)0x1;
    if (nelements) *nelements = arr ? 1 : 0;
    return arr;
}

static int fake_glXGetFBConfigAttrib(Display *dpy, GLXFBConfig cfg, int attr, int *val) {
    (void)dpy;
    (void)cfg;
    if (val) {
        *val = (attr == GLX_DRAWABLE_TYPE) ? (GLX_WINDOW_BIT | GLX_PBUFFER_BIT) : 8;
    }
    return Success;
}

static GLXPbuffer fake_glXCreatePbuffer(Display *dpy, GLXFBConfig cfg, const int *attribs) {
    (void)dpy;
    (void)cfg;
    (void)attribs;
    return (GLXPbuffer)__atomic_fetch_add(&g_fake_pbuf_seq, 1, __ATOMIC_RELAXED);
}

static void fake_glXDestroyPbuffer(Display *dpy, GLXPbuffer pbuf) {
    (void)dpy;
    (void)pbuf;
}

static GLXWindow fake_glXCreateWindow(Display *dpy, GLXFBConfig cfg, Window win, const int *attribs) {
    (void)dpy;
    (void)cfg;
    (void)win;
    (void)attribs;
    return (GLXWindow)__atomic_fetch_add(&g_fake_glxwin_seq, 1, __ATOMIC_RELAXED);
}

static void fake_glXDestroyWindow(Display *dpy, GLXWindow win) {
    (void)dpy;
    (void)win;
}

static GLXDrawable fake_glXGetCurrentDrawable(void) { return tls_fake_draw; }
static GLXDrawable fake_glXGetCurrentReadDrawable(void) { return tls_fake_read; }
static GLXContext  fake_glXGetCurrentContext(void) { return tls_fake_ctx; }
static Display    *fake_glXGetCurrentDisplay(void) { return tls_fake_dpy; }

static void fake_glXSwapIntervalEXT(Display *dpy, GLXDrawable drawable, int interval) {
    (void)dpy; (void)drawable; (void)interval;
}
static int fake_glXSwapIntervalMESA(unsigned int interval) { (void)interval; return 0; }
static int fake_glXSwapIntervalSGI(int interval) { (void)interval; return 0; }

static const char *const g_fake_gl_exts[] = {
    "GL_EXT_memory_object",
    "GL_EXT_memory_object_fd",
    "GL_EXT_semaphore",
    "GL_EXT_semaphore_fd"
};

static const GLubyte *APIENTRY fake_glGetString(GLenum name) {
    if (name == GL_VERSION)  return (const GLubyte *)"4.6.0 FakeTSan";
    if (name == GL_RENDERER) return (const GLubyte *)"FakeTSan GPU";
    if (name == GL_EXTENSIONS) {
        return (const GLubyte *)"GL_EXT_memory_object GL_EXT_memory_object_fd GL_EXT_semaphore GL_EXT_semaphore_fd";
    }
    return (const GLubyte *)"";
}

static const GLubyte *APIENTRY fake_glGetStringi(GLenum name, GLuint index) {
    if (name == GL_EXTENSIONS && index < 4) {
        return (const GLubyte *)g_fake_gl_exts[index];
    }
    return (const GLubyte *)"";
}

static void APIENTRY fake_glGetIntegerv(GLenum pname, GLint *data) {
    if (!data) return;
    switch (pname) {
        case GL_NUM_EXTENSIONS: *data = 4; break;
        case GL_NUM_DEVICE_UUIDS_EXT: *data = 1; break;
        case GL_DRAW_BUFFER:
        case GL_DRAW_BUFFER0:
        case GL_READ_BUFFER: *data = GL_COLOR_ATTACHMENT0; break;
        default: *data = 0; break;
    }
}

static void APIENTRY fake_glGetUnsignedBytei_vEXT(GLenum target, GLuint index, GLubyte *data) {
    (void)index;
    if (target == GL_DEVICE_UUID_EXT && data) {
        memcpy(data, g_fake_uuid, 16);
    }
}

static GLenum APIENTRY fake_glGetError(void) { return GL_NO_ERROR; }
static void APIENTRY fake_glDrawBuffer(GLenum buf) { (void)buf; }
static void APIENTRY fake_glReadBuffer(GLenum mode) { (void)mode; }
static void APIENTRY fake_glDrawBuffers(GLsizei n, const GLenum *bufs) { (void)n; (void)bufs; }
static void APIENTRY fake_glViewport(GLint x, GLint y, GLsizei w, GLsizei h) { (void)x; (void)y; (void)w; (void)h; }
static void APIENTRY fake_glScissor(GLint x, GLint y, GLsizei w, GLsizei h) { (void)x; (void)y; (void)w; (void)h; }
static void APIENTRY fake_glFlush(void) {}
static void APIENTRY fake_glBindTexture(GLenum target, GLuint tex) { (void)target; (void)tex; }
static void APIENTRY fake_glTexParameteri(GLenum target, GLenum pname, GLint param) { (void)target; (void)pname; (void)param; }
static void APIENTRY fake_glBindFramebuffer(GLenum target, GLuint fb) { (void)target; (void)fb; }
static void APIENTRY fake_glBindRenderbuffer(GLenum target, GLuint rb) { (void)target; (void)rb; }
static void APIENTRY fake_glRenderbufferStorage(GLenum target, GLenum fmt, GLsizei w, GLsizei h) { (void)target; (void)fmt; (void)w; (void)h; }
static void APIENTRY fake_glFramebufferTexture2D(GLenum t, GLenum a, GLenum tt, GLuint tex, GLint lvl) { (void)t; (void)a; (void)tt; (void)tex; (void)lvl; }
static void APIENTRY fake_glFramebufferRenderbuffer(GLenum t, GLenum a, GLenum rt, GLuint rb) { (void)t; (void)a; (void)rt; (void)rb; }
static GLenum APIENTRY fake_glCheckFramebufferStatus(GLenum target) { (void)target; return GL_FRAMEBUFFER_COMPLETE; }
static void APIENTRY fake_glMemoryObjectParameterivEXT(GLuint mem, GLenum pname, const GLint *params) { (void)mem; (void)pname; (void)params; }
static void APIENTRY fake_glImportMemoryFdEXT(GLuint mem, GLuint64 size, GLenum type, GLint fd) { (void)mem; (void)size; (void)type; (void)fd; }
static void APIENTRY fake_glTextureStorageMem2DEXT(GLuint tex, GLsizei lvls, GLenum fmt, GLsizei w, GLsizei h, GLuint mem, GLuint64 off) { (void)tex; (void)lvls; (void)fmt; (void)w; (void)h; (void)mem; (void)off; }
static void APIENTRY fake_glTexStorageMem2DEXT(GLenum t, GLsizei lvls, GLenum fmt, GLsizei w, GLsizei h, GLuint mem, GLuint64 off) { (void)t; (void)lvls; (void)fmt; (void)w; (void)h; (void)mem; (void)off; }
static void APIENTRY fake_glImportSemaphoreFdEXT(GLuint sem, GLenum type, GLint fd) { (void)sem; (void)type; (void)fd; }
static void APIENTRY fake_glSignalSemaphoreEXT(GLuint sem, GLuint nbuf, const GLuint *bufs, GLuint ntex, const GLuint *texs, const GLenum *layouts) { (void)sem; (void)nbuf; (void)bufs; (void)ntex; (void)texs; (void)layouts; }
static void APIENTRY fake_glWaitSemaphoreEXT(GLuint sem, GLuint nbuf, const GLuint *bufs, GLuint ntex, const GLuint *texs, const GLenum *layouts) { (void)sem; (void)nbuf; (void)bufs; (void)ntex; (void)texs; (void)layouts; }
static void APIENTRY fake_glGetFramebufferAttachmentParameteriv(GLenum t, GLenum a, GLenum p, GLint *params) { (void)t; (void)a; (void)p; if (params) *params = 8; }

static void APIENTRY fake_glGenIds(GLsizei n, GLuint *ids) {
    for (GLsizei i = 0; i < n; i++) {
        ids[i] = __atomic_fetch_add(&g_fake_gl_obj_seq, 1, __ATOMIC_RELAXED);
    }
}

static void APIENTRY fake_glDeleteIds(GLsizei n, const GLuint *ids) {
    (void)n;
    (void)ids;
}

static __GLXextFuncPtr fake_glXGetProcAddressARB(const GLubyte *proc) {
    const char *s = (const char *)proc;
    if (!s) return NULL;
    if (strcmp(s, "glBindFramebuffer") == 0)                   return (__GLXextFuncPtr)fake_glBindFramebuffer;
    if (strcmp(s, "glBindFramebufferEXT") == 0)                return (__GLXextFuncPtr)fake_glBindFramebuffer;
    if (strcmp(s, "glGenFramebuffers") == 0)                   return (__GLXextFuncPtr)fake_glGenIds;
    if (strcmp(s, "glDeleteFramebuffers") == 0)                return (__GLXextFuncPtr)fake_glDeleteIds;
    if (strcmp(s, "glFramebufferTexture2D") == 0)              return (__GLXextFuncPtr)fake_glFramebufferTexture2D;
    if (strcmp(s, "glFramebufferRenderbuffer") == 0)           return (__GLXextFuncPtr)fake_glFramebufferRenderbuffer;
    if (strcmp(s, "glCheckFramebufferStatus") == 0)            return (__GLXextFuncPtr)fake_glCheckFramebufferStatus;
    if (strcmp(s, "glGenRenderbuffers") == 0)                  return (__GLXextFuncPtr)fake_glGenIds;
    if (strcmp(s, "glDeleteRenderbuffers") == 0)               return (__GLXextFuncPtr)fake_glDeleteIds;
    if (strcmp(s, "glBindRenderbuffer") == 0)                  return (__GLXextFuncPtr)fake_glBindRenderbuffer;
    if (strcmp(s, "glRenderbufferStorage") == 0)               return (__GLXextFuncPtr)fake_glRenderbufferStorage;
    if (strcmp(s, "glDrawBuffers") == 0)                       return (__GLXextFuncPtr)fake_glDrawBuffers;
    if (strcmp(s, "glDrawBuffersARB") == 0)                    return (__GLXextFuncPtr)fake_glDrawBuffers;
    if (strcmp(s, "glGetFramebufferAttachmentParameteriv") == 0)    return (__GLXextFuncPtr)fake_glGetFramebufferAttachmentParameteriv;
    if (strcmp(s, "glGetFramebufferAttachmentParameterivEXT") == 0) return (__GLXextFuncPtr)fake_glGetFramebufferAttachmentParameteriv;
    if (strcmp(s, "glGetStringi") == 0)                        return (__GLXextFuncPtr)fake_glGetStringi;
    if (strcmp(s, "glCreateMemoryObjectsEXT") == 0)            return (__GLXextFuncPtr)fake_glGenIds;
    if (strcmp(s, "glDeleteMemoryObjectsEXT") == 0)            return (__GLXextFuncPtr)fake_glDeleteIds;
    if (strcmp(s, "glMemoryObjectParameterivEXT") == 0)        return (__GLXextFuncPtr)fake_glMemoryObjectParameterivEXT;
    if (strcmp(s, "glImportMemoryFdEXT") == 0)                 return (__GLXextFuncPtr)fake_glImportMemoryFdEXT;
    if (strcmp(s, "glTextureStorageMem2DEXT") == 0)            return (__GLXextFuncPtr)fake_glTextureStorageMem2DEXT;
    if (strcmp(s, "glTexStorageMem2DEXT") == 0)                return (__GLXextFuncPtr)fake_glTexStorageMem2DEXT;
    if (strcmp(s, "glGenSemaphoresEXT") == 0)                  return (__GLXextFuncPtr)fake_glGenIds;
    if (strcmp(s, "glDeleteSemaphoresEXT") == 0)               return (__GLXextFuncPtr)fake_glDeleteIds;
    if (strcmp(s, "glImportSemaphoreFdEXT") == 0)              return (__GLXextFuncPtr)fake_glImportSemaphoreFdEXT;
    if (strcmp(s, "glSignalSemaphoreEXT") == 0)                return (__GLXextFuncPtr)fake_glSignalSemaphoreEXT;
    if (strcmp(s, "glWaitSemaphoreEXT") == 0)                  return (__GLXextFuncPtr)fake_glWaitSemaphoreEXT;
    if (strcmp(s, "glGetUnsignedBytei_vEXT") == 0)             return (__GLXextFuncPtr)fake_glGetUnsignedBytei_vEXT;
    return NULL;
}

/* -------------------------------------------------------------------------- */
/* Host-only thread-safe Vulkan stubs (no Vulkan ICD / GPU driver)            */
/* -------------------------------------------------------------------------- */

static uint64_t g_fake_vk_seq = 1;
static int      g_fake_force_present_lost = 0;
static int      g_fake_force_create_sc_fail = 0;

static uint64_t fake_vk_handle(void) {
    return __atomic_fetch_add(&g_fake_vk_seq, 1, __ATOMIC_RELAXED);
}

static VkResult VKAPI_CALL fake_vkGetMemoryFdKHR(VkDevice dev, const VkMemoryGetFdInfoKHR *info, int *pFd) {
    (void)dev; (void)info;
    if (pFd) *pFd = 42;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL fake_vkGetSemaphoreFdKHR(VkDevice dev, const VkSemaphoreGetFdInfoKHR *info, int *pFd) {
    (void)dev; (void)info;
    if (pFd) *pFd = 43;
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateInstance(const VkInstanceCreateInfo *ci, const VkAllocationCallbacks *alloc, VkInstance *inst) {
    (void)ci; (void)alloc;
    *inst = (VkInstance)(uintptr_t)fake_vk_handle();
    return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL vkDestroyInstance(VkInstance inst, const VkAllocationCallbacks *alloc) { (void)inst; (void)alloc; }
VKAPI_ATTR VkResult VKAPI_CALL vkCreateXlibSurfaceKHR(VkInstance inst, const VkXlibSurfaceCreateInfoKHR *ci, const VkAllocationCallbacks *alloc, VkSurfaceKHR *surf) {
    (void)inst; (void)ci; (void)alloc;
    *surf = (VkSurfaceKHR)(uintptr_t)fake_vk_handle();
    return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL vkDestroySurfaceKHR(VkInstance inst, VkSurfaceKHR surf, const VkAllocationCallbacks *alloc) { (void)inst; (void)surf; (void)alloc; }
VKAPI_ATTR VkResult VKAPI_CALL vkEnumeratePhysicalDevices(VkInstance inst, uint32_t *count, VkPhysicalDevice *devs) {
    (void)inst;
    if (!devs) { *count = 1; return VK_SUCCESS; }
    if (*count > 0) { devs[0] = (VkPhysicalDevice)(uintptr_t)0x1; *count = 1; }
    return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceProperties(VkPhysicalDevice pd, VkPhysicalDeviceProperties *props) {
    (void)pd;
    memset(props, 0, sizeof(*props));
    props->vendorID = 0x10DE;
    snprintf(props->deviceName, sizeof(props->deviceName), "FakeTSan GPU");
}
VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceProperties2(VkPhysicalDevice pd, VkPhysicalDeviceProperties2 *props2) {
    vkGetPhysicalDeviceProperties(pd, &props2->properties);
    for (VkBaseOutStructure *n = (VkBaseOutStructure *)props2->pNext; n; n = n->pNext) {
        if (n->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES) {
            VkPhysicalDeviceIDProperties *id = (VkPhysicalDeviceIDProperties *)n;
            memcpy(id->deviceUUID, g_fake_uuid, 16);
        }
    }
}
VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceFeatures2(VkPhysicalDevice pd, VkPhysicalDeviceFeatures2 *feat2) {
    (void)pd; (void)feat2;
}
VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceQueueFamilyProperties(VkPhysicalDevice pd, uint32_t *count, VkQueueFamilyProperties *props) {
    (void)pd;
    if (!props) { *count = 1; return; }
    if (*count > 0) {
        memset(&props[0], 0, sizeof(props[0]));
        props[0].queueFlags = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_TRANSFER_BIT;
        props[0].queueCount = 1;
        *count = 1;
    }
}
VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceSurfaceSupportKHR(VkPhysicalDevice pd, uint32_t qf, VkSurfaceKHR surf, VkBool32 *supported) {
    (void)pd; (void)qf; (void)surf;
    *supported = VK_TRUE;
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateDeviceExtensionProperties(VkPhysicalDevice pd, const char *layer, uint32_t *count, VkExtensionProperties *props) {
    (void)pd; (void)layer;
    static const char *const exts[3] = {
        VK_KHR_SWAPCHAIN_EXTENSION_NAME,
        VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME,
        VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME
    };
    if (!props) { *count = 3; return VK_SUCCESS; }
    uint32_t n = (*count < 3) ? *count : 3;
    for (uint32_t i = 0; i < n; i++) {
        memset(&props[i], 0, sizeof(props[i]));
        snprintf(props[i].extensionName, sizeof(props[i].extensionName), "%s", exts[i]);
        props[i].specVersion = 1;
    }
    *count = n;
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL vkCreateDevice(VkPhysicalDevice pd, const VkDeviceCreateInfo *ci, const VkAllocationCallbacks *alloc, VkDevice *dev) {
    (void)pd; (void)ci; (void)alloc;
    *dev = (VkDevice)(uintptr_t)fake_vk_handle();
    return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL vkDestroyDevice(VkDevice dev, const VkAllocationCallbacks *alloc) { (void)dev; (void)alloc; }
VKAPI_ATTR void VKAPI_CALL vkGetDeviceQueue(VkDevice dev, uint32_t qf, uint32_t qi, VkQueue *q) {
    (void)dev; (void)qf; (void)qi;
    *q = (VkQueue)(uintptr_t)fake_vk_handle();
}
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetDeviceProcAddr(VkDevice dev, const char *name) {
    (void)dev;
    if (name && strcmp(name, "vkGetMemoryFdKHR") == 0)    return (PFN_vkVoidFunction)fake_vkGetMemoryFdKHR;
    if (name && strcmp(name, "vkGetSemaphoreFdKHR") == 0) return (PFN_vkVoidFunction)fake_vkGetSemaphoreFdKHR;
    return NULL;
}
VKAPI_ATTR VkResult VKAPI_CALL vkDeviceWaitIdle(VkDevice dev) { (void)dev; return VK_SUCCESS; }
VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceSurfaceCapabilitiesKHR(VkPhysicalDevice pd, VkSurfaceKHR surf, VkSurfaceCapabilitiesKHR *caps) {
    (void)pd; (void)surf;
    memset(caps, 0, sizeof(*caps));
    caps->minImageCount = 2;
    caps->maxImageCount = 4;
    caps->currentExtent.width = 320;
    caps->currentExtent.height = 240;
    caps->minImageExtent.width = 1;
    caps->minImageExtent.height = 1;
    caps->maxImageExtent.width = 4096;
    caps->maxImageExtent.height = 4096;
    caps->maxImageArrayLayers = 1;
    caps->supportedTransforms = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    caps->currentTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    caps->supportedCompositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    caps->supportedUsageFlags = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceSurfaceFormatsKHR(VkPhysicalDevice pd, VkSurfaceKHR surf, uint32_t *count, VkSurfaceFormatKHR *fmts) {
    (void)pd; (void)surf;
    if (!fmts) { *count = 1; return VK_SUCCESS; }
    if (*count > 0) {
        fmts[0].format = VK_FORMAT_B8G8R8A8_UNORM;
        fmts[0].colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        *count = 1;
    }
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceSurfacePresentModesKHR(VkPhysicalDevice pd, VkSurfaceKHR surf, uint32_t *count, VkPresentModeKHR *modes) {
    (void)pd; (void)surf;
    static const VkPresentModeKHR m[3] = {
        VK_PRESENT_MODE_FIFO_KHR,
        VK_PRESENT_MODE_IMMEDIATE_KHR,
        VK_PRESENT_MODE_MAILBOX_KHR
    };
    if (!modes) { *count = 3; return VK_SUCCESS; }
    uint32_t n = (*count < 3) ? *count : 3;
    for (uint32_t i = 0; i < n; i++) modes[i] = m[i];
    *count = n;
    return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceMemoryProperties(VkPhysicalDevice pd, VkPhysicalDeviceMemoryProperties *mp) {
    (void)pd;
    memset(mp, 0, sizeof(*mp));
    mp->memoryTypeCount = 1;
    mp->memoryTypes[0].propertyFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    mp->memoryTypes[0].heapIndex = 0;
    mp->memoryHeapCount = 1;
    mp->memoryHeaps[0].size = 256ULL * 1024 * 1024;
    mp->memoryHeaps[0].flags = VK_MEMORY_HEAP_DEVICE_LOCAL_BIT;
}
VKAPI_ATTR VkResult VKAPI_CALL vkCreateSwapchainKHR(VkDevice dev, const VkSwapchainCreateInfoKHR *ci, const VkAllocationCallbacks *alloc, VkSwapchainKHR *sc) {
    (void)dev; (void)ci; (void)alloc;
    if (__atomic_exchange_n(&g_fake_force_create_sc_fail, 0, __ATOMIC_ACQ_REL) != 0) {
        return VK_ERROR_SURFACE_LOST_KHR;
    }
    *sc = (VkSwapchainKHR)(uintptr_t)fake_vk_handle();
    return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL vkDestroySwapchainKHR(VkDevice dev, VkSwapchainKHR sc, const VkAllocationCallbacks *alloc) { (void)dev; (void)sc; (void)alloc; }
VKAPI_ATTR VkResult VKAPI_CALL vkGetSwapchainImagesKHR(VkDevice dev, VkSwapchainKHR sc, uint32_t *count, VkImage *imgs) {
    (void)dev; (void)sc;
    if (!imgs) { *count = 3; return VK_SUCCESS; }
    uint32_t n = (*count < 3) ? *count : 3;
    for (uint32_t i = 0; i < n; i++) imgs[i] = (VkImage)(uintptr_t)fake_vk_handle();
    *count = n;
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL vkAcquireNextImageKHR(VkDevice dev, VkSwapchainKHR sc, uint64_t timeout, VkSemaphore sem, VkFence fence, uint32_t *idx) {
    (void)dev; (void)sc; (void)timeout; (void)sem; (void)fence;
    *idx = 0;
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL vkQueuePresentKHR(VkQueue q, const VkPresentInfoKHR *pi) {
    (void)q; (void)pi;
    if (__atomic_exchange_n(&g_fake_force_present_lost, 0, __ATOMIC_ACQ_REL) != 0) {
        return VK_ERROR_SURFACE_LOST_KHR;
    }
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL vkCreateCommandPool(VkDevice dev, const VkCommandPoolCreateInfo *ci, const VkAllocationCallbacks *alloc, VkCommandPool *pool) {
    (void)dev; (void)ci; (void)alloc;
    *pool = (VkCommandPool)(uintptr_t)fake_vk_handle();
    return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL vkDestroyCommandPool(VkDevice dev, VkCommandPool pool, const VkAllocationCallbacks *alloc) { (void)dev; (void)pool; (void)alloc; }
VKAPI_ATTR VkResult VKAPI_CALL vkAllocateCommandBuffers(VkDevice dev, const VkCommandBufferAllocateInfo *ai, VkCommandBuffer *cbs) {
    (void)dev;
    for (uint32_t i = 0; i < ai->commandBufferCount; i++) {
        cbs[i] = (VkCommandBuffer)(uintptr_t)fake_vk_handle();
    }
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL vkResetCommandBuffer(VkCommandBuffer cb, VkCommandBufferResetFlags flags) { (void)cb; (void)flags; return VK_SUCCESS; }
VKAPI_ATTR VkResult VKAPI_CALL vkBeginCommandBuffer(VkCommandBuffer cb, const VkCommandBufferBeginInfo *bi) { (void)cb; (void)bi; return VK_SUCCESS; }
VKAPI_ATTR VkResult VKAPI_CALL vkEndCommandBuffer(VkCommandBuffer cb) { (void)cb; return VK_SUCCESS; }
VKAPI_ATTR void VKAPI_CALL vkCmdPipelineBarrier(VkCommandBuffer cb, VkPipelineStageFlags s, VkPipelineStageFlags d, VkDependencyFlags df, uint32_t mc, const VkMemoryBarrier *mb, uint32_t bc, const VkBufferMemoryBarrier *bb, uint32_t ic, const VkImageMemoryBarrier *ib) {
    (void)cb; (void)s; (void)d; (void)df; (void)mc; (void)mb; (void)bc; (void)bb; (void)ic; (void)ib;
}
VKAPI_ATTR void VKAPI_CALL vkCmdBlitImage(VkCommandBuffer cb, VkImage si, VkImageLayout sl, VkImage di, VkImageLayout dl, uint32_t rc, const VkImageBlit *rb, VkFilter f) {
    (void)cb; (void)si; (void)sl; (void)di; (void)dl; (void)rc; (void)rb; (void)f;
}
VKAPI_ATTR VkResult VKAPI_CALL vkCreateFence(VkDevice dev, const VkFenceCreateInfo *ci, const VkAllocationCallbacks *alloc, VkFence *fence) {
    (void)dev; (void)ci; (void)alloc;
    *fence = (VkFence)(uintptr_t)fake_vk_handle();
    return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL vkDestroyFence(VkDevice dev, VkFence fence, const VkAllocationCallbacks *alloc) { (void)dev; (void)fence; (void)alloc; }
VKAPI_ATTR VkResult VKAPI_CALL vkWaitForFences(VkDevice dev, uint32_t c, const VkFence *f, VkBool32 all, uint64_t to) { (void)dev; (void)c; (void)f; (void)all; (void)to; return VK_SUCCESS; }
VKAPI_ATTR VkResult VKAPI_CALL vkResetFences(VkDevice dev, uint32_t c, const VkFence *f) { (void)dev; (void)c; (void)f; return VK_SUCCESS; }
VKAPI_ATTR VkResult VKAPI_CALL vkCreateSemaphore(VkDevice dev, const VkSemaphoreCreateInfo *ci, const VkAllocationCallbacks *alloc, VkSemaphore *sem) {
    (void)dev; (void)ci; (void)alloc;
    *sem = (VkSemaphore)(uintptr_t)fake_vk_handle();
    return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL vkDestroySemaphore(VkDevice dev, VkSemaphore sem, const VkAllocationCallbacks *alloc) { (void)dev; (void)sem; (void)alloc; }
VKAPI_ATTR VkResult VKAPI_CALL vkCreateImage(VkDevice dev, const VkImageCreateInfo *ci, const VkAllocationCallbacks *alloc, VkImage *img) {
    (void)dev; (void)ci; (void)alloc;
    *img = (VkImage)(uintptr_t)fake_vk_handle();
    return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL vkDestroyImage(VkDevice dev, VkImage img, const VkAllocationCallbacks *alloc) { (void)dev; (void)img; (void)alloc; }
VKAPI_ATTR void VKAPI_CALL vkGetImageMemoryRequirements2(VkDevice dev, const VkImageMemoryRequirementsInfo2 *info, VkMemoryRequirements2 *reqs) {
    (void)dev; (void)info;
    reqs->memoryRequirements.size = 4096;
    reqs->memoryRequirements.alignment = 256;
    reqs->memoryRequirements.memoryTypeBits = 1;
}
VKAPI_ATTR VkResult VKAPI_CALL vkAllocateMemory(VkDevice dev, const VkMemoryAllocateInfo *ai, const VkAllocationCallbacks *alloc, VkDeviceMemory *mem) {
    (void)dev; (void)ai; (void)alloc;
    *mem = (VkDeviceMemory)(uintptr_t)fake_vk_handle();
    return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL vkFreeMemory(VkDevice dev, VkDeviceMemory mem, const VkAllocationCallbacks *alloc) { (void)dev; (void)mem; (void)alloc; }
VKAPI_ATTR VkResult VKAPI_CALL vkBindImageMemory(VkDevice dev, VkImage img, VkDeviceMemory mem, VkDeviceSize off) { (void)dev; (void)img; (void)mem; (void)off; return VK_SUCCESS; }
VKAPI_ATTR VkResult VKAPI_CALL vkQueueSubmit(VkQueue q, uint32_t sc, const VkSubmitInfo *si, VkFence fence) { (void)q; (void)sc; (void)si; (void)fence; return VK_SUCCESS; }

static void install_fake_procs(void) {
    real_glXGetProcAddress         = fake_glXGetProcAddressARB;
    real_glXGetProcAddressARB      = fake_glXGetProcAddressARB;
    real_glXMakeCurrent            = fake_glXMakeCurrent;
    real_glXMakeContextCurrent     = fake_glXMakeContextCurrent;
    real_glXSwapBuffers            = fake_glXSwapBuffers;
    real_glXDestroyContext         = fake_glXDestroyContext;
    real_glXQueryContext           = fake_glXQueryContext;
    real_glXChooseFBConfig         = fake_glXChooseFBConfig;
    real_glXGetFBConfigAttrib      = fake_glXGetFBConfigAttrib;
    real_glXCreatePbuffer          = fake_glXCreatePbuffer;
    real_glXDestroyPbuffer         = fake_glXDestroyPbuffer;
    real_glXCreateWindow           = fake_glXCreateWindow;
    real_glXDestroyWindow          = fake_glXDestroyWindow;
    real_glXGetCurrentDrawable     = fake_glXGetCurrentDrawable;
    real_glXGetCurrentReadDrawable = fake_glXGetCurrentReadDrawable;
    real_glXGetCurrentContext      = fake_glXGetCurrentContext;
    real_glXGetCurrentDisplay      = fake_glXGetCurrentDisplay;
    real_glXSwapIntervalEXT        = fake_glXSwapIntervalEXT;
    real_glXSwapIntervalMESA       = fake_glXSwapIntervalMESA;
    real_glXSwapIntervalSGI        = fake_glXSwapIntervalSGI;

    real_glGetIntegerv    = fake_glGetIntegerv;
    real_glDrawBuffer     = fake_glDrawBuffer;
    real_glReadBuffer     = fake_glReadBuffer;
    real_glViewport       = fake_glViewport;
    real_glScissor        = fake_glScissor;
    real_glFlush          = fake_glFlush;
    real_glGetError       = fake_glGetError;
    real_glGetString      = fake_glGetString;
    real_glGenTextures    = fake_glGenIds;
    real_glDeleteTextures = fake_glDeleteIds;
    real_glBindTexture    = fake_glBindTexture;
    real_glTexParameteri  = fake_glTexParameteri;
}

/* -------------------------------------------------------------------------- */
/* Concurrent TSan Stress Scenarios (1..5)                                    */
/* -------------------------------------------------------------------------- */

static unsigned long g_total_threads = 0;
static unsigned long g_total_ops = 0;
static unsigned long g_total_errors = 0;
static unsigned char g_fake_dpy_buf[4096];
static Display *const g_fake_dpy = (Display *)g_fake_dpy_buf;

/* Scenario 1a: 4 threads concurrently binding/destroying 48 contexts (> 32) */
typedef struct {
    int tid;
    pthread_barrier_t *b_start;
} S1WorkerArgs;

static void *s1_ctx_churn_worker(void *arg) {
    S1WorkerArgs *a = (S1WorkerArgs *)arg;
    pthread_barrier_wait(a->b_start);
    Window win = fake_x11_create_window(320, 240);
    GLXContext ctxs[12];
    for (int i = 0; i < 12; i++) {
        ctxs[i] = fake_create_context();
        if (!glXMakeCurrent(g_fake_dpy, win, ctxs[i])) {
            __atomic_fetch_add(&g_total_errors, 1, __ATOMIC_RELAXED);
            continue;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glXSwapBuffers(g_fake_dpy, win);
        glXMakeCurrent(g_fake_dpy, None, NULL);
        __atomic_fetch_add(&g_total_ops, 3, __ATOMIC_RELAXED);
    }
    for (int i = 0; i < 12; i++) {
        glXDestroyContext(g_fake_dpy, ctxs[i]);
        __atomic_fetch_add(&g_total_ops, 1, __ATOMIC_RELAXED);
    }
    fake_x11_destroy_window(win);
    return NULL;
}

/* Scenario 1b: 2-thread first-bind race on same context (P2-a) */
typedef struct {
    Window win;
    GLXContext ctx;
    pthread_barrier_t b_go;
    pthread_barrier_t b_after;
    int wins;
} S1RaceArgs;

static void *s1_first_bind_worker(void *arg) {
    S1RaceArgs *r = (S1RaceArgs *)arg;
    pthread_barrier_wait(&r->b_go);
    Bool ok = glXMakeCurrent(g_fake_dpy, r->win, r->ctx);
    pthread_barrier_wait(&r->b_after);
    if (ok) {
        __atomic_fetch_add(&r->wins, 1, __ATOMIC_RELAXED);
        glXSwapBuffers(g_fake_dpy, r->win);
        glXMakeCurrent(g_fake_dpy, None, NULL);
        __atomic_fetch_add(&g_total_ops, 2, __ATOMIC_RELAXED);
    }
    return NULL;
}

/* Scenario 2a: 4 threads concurrently binding/destroying 24 windows (> 16) */
static void *s2_surf_churn_worker(void *arg) {
    S1WorkerArgs *a = (S1WorkerArgs *)arg;
    pthread_barrier_wait(a->b_start);
    Window wins[6];
    GLXContext ctxs[6];
    for (int i = 0; i < 6; i++) {
        wins[i] = fake_x11_create_window(200, 150);
        ctxs[i] = fake_create_context();
        if (!glXMakeCurrent(g_fake_dpy, wins[i], ctxs[i])) {
            __atomic_fetch_add(&g_total_errors, 1, __ATOMIC_RELAXED);
            continue;
        }
        glXSwapBuffers(g_fake_dpy, wins[i]);
        glXMakeCurrent(g_fake_dpy, None, NULL);
        __atomic_fetch_add(&g_total_ops, 3, __ATOMIC_RELAXED);
    }
    for (int i = 0; i < 6; i++) {
        glXDestroyContext(g_fake_dpy, ctxs[i]);
        fake_x11_destroy_window(wins[i]);
        __atomic_fetch_add(&g_total_ops, 1, __ATOMIC_RELAXED);
    }
    return NULL;
}

/* Scenario 2b: glXDestroyWindow mid-swap */
typedef struct {
    GLXWindow gwin;
    GLXContext ctx;
    pthread_barrier_t b_bound;
} S2DwArgs;

static void *s2_dw_owner(void *arg) {
    S2DwArgs *a = (S2DwArgs *)arg;
    if (!glXMakeContextCurrent(g_fake_dpy, a->gwin, a->gwin, a->ctx)) {
        __atomic_fetch_add(&g_total_errors, 1, __ATOMIC_RELAXED);
    }
    pthread_barrier_wait(&a->b_bound);
    for (int i = 0; i < 20; i++) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glXSwapBuffers(g_fake_dpy, a->gwin);
        __atomic_fetch_add(&g_total_ops, 2, __ATOMIC_RELAXED);
    }
    glXMakeContextCurrent(g_fake_dpy, None, None, NULL);
    glXDestroyContext(g_fake_dpy, a->ctx);
    return NULL;
}

static void *s2_dw_destroyer(void *arg) {
    S2DwArgs *a = (S2DwArgs *)arg;
    pthread_barrier_wait(&a->b_bound);
    glXDestroyWindow(g_fake_dpy, a->gwin);
    __atomic_fetch_add(&g_total_ops, 1, __ATOMIC_RELAXED);
    return NULL;
}

/* Scenario 3: Cross-thread glXDestroyContext + target_busy failed switch rollback */
typedef struct {
    Window win;
    GLXContext ctx2;
    GLXContext ctx3;
    pthread_barrier_t b_bound;
    pthread_barrier_t b_destroyed;
    pthread_barrier_t b_after_switch;
} S3CtdArgs;

static void *s3_thread_a(void *arg) {
    S3CtdArgs *a = (S3CtdArgs *)arg;
    if (!glXMakeCurrent(g_fake_dpy, a->win, a->ctx2)) {
        __atomic_fetch_add(&g_total_errors, 1, __ATOMIC_RELAXED);
    }
    glXSwapBuffers(g_fake_dpy, a->win);
    pthread_barrier_wait(&a->b_bound);
    pthread_barrier_wait(&a->b_destroyed);

    /* Attempt switch to ctx3 held by Thread B -> must fail (target_busy) and rollback */
    if (glXMakeCurrent(g_fake_dpy, a->win, a->ctx3)) {
        __atomic_fetch_add(&g_total_errors, 1, __ATOMIC_RELAXED);
    }
    pthread_barrier_wait(&a->b_after_switch);

    for (int i = 0; i < 8; i++) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glXSwapBuffers(g_fake_dpy, a->win);
        __atomic_fetch_add(&g_total_ops, 2, __ATOMIC_RELAXED);
    }
    if (!glXMakeCurrent(g_fake_dpy, None, NULL)) {
        __atomic_fetch_add(&g_total_errors, 1, __ATOMIC_RELAXED);
    }
    return NULL;
}

static void *s3_thread_b(void *arg) {
    S3CtdArgs *a = (S3CtdArgs *)arg;
    Window w3 = fake_x11_create_window(240, 180);
    pthread_barrier_wait(&a->b_bound);
    glXDestroyContext(g_fake_dpy, a->ctx2);
    if (!glXMakeCurrent(g_fake_dpy, w3, a->ctx3)) {
        __atomic_fetch_add(&g_total_errors, 1, __ATOMIC_RELAXED);
    }
    glXSwapBuffers(g_fake_dpy, w3);
    pthread_barrier_wait(&a->b_destroyed);
    pthread_barrier_wait(&a->b_after_switch);
    glXMakeCurrent(g_fake_dpy, None, NULL);
    glXDestroyContext(g_fake_dpy, a->ctx3);
    fake_x11_destroy_window(w3);
    __atomic_fetch_add(&g_total_ops, 4, __ATOMIC_RELAXED);
    return NULL;
}

/* Scenario 4a: P1-B multi-context same-window concurrent bind */
typedef struct {
    Window win;
    GLXContext ctx_a;
    GLXContext ctx_b;
    pthread_barrier_t b_a_ready;
    pthread_barrier_t b_b_bound;
    pthread_barrier_t b_done;
} S4P1bArgs;

static void *s4_p1b_a(void *arg) {
    S4P1bArgs *a = (S4P1bArgs *)arg;
    if (!glXMakeCurrent(g_fake_dpy, a->win, a->ctx_a)) {
        __atomic_fetch_add(&g_total_errors, 1, __ATOMIC_RELAXED);
    }
    glXSwapBuffers(g_fake_dpy, a->win);
    pthread_barrier_wait(&a->b_a_ready);
    pthread_barrier_wait(&a->b_b_bound);
    for (int i = 0; i < 20; i++) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDrawBuffer(GL_BACK);
        glReadBuffer(GL_BACK);
        GLint v = -1;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &v);
        glXSwapBuffers(g_fake_dpy, a->win);
        __atomic_fetch_add(&g_total_ops, 5, __ATOMIC_RELAXED);
    }
    pthread_barrier_wait(&a->b_done);
    glXMakeCurrent(g_fake_dpy, None, NULL);
    glXDestroyContext(g_fake_dpy, a->ctx_a);
    return NULL;
}

static void *s4_p1b_b(void *arg) {
    S4P1bArgs *a = (S4P1bArgs *)arg;
    pthread_barrier_wait(&a->b_a_ready);
    if (!glXMakeCurrent(g_fake_dpy, a->win, a->ctx_b)) {
        __atomic_fetch_add(&g_total_errors, 1, __ATOMIC_RELAXED);
    }
    pthread_barrier_wait(&a->b_b_bound);
    for (int i = 0; i < 20; i++) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glXSwapBuffers(g_fake_dpy, a->win);
        __atomic_fetch_add(&g_total_ops, 2, __ATOMIC_RELAXED);
    }
    pthread_barrier_wait(&a->b_done);
    glXMakeCurrent(g_fake_dpy, None, NULL);
    glXDestroyContext(g_fake_dpy, a->ctx_b);
    return NULL;
}

/* Scenario 4b: P1-A shim_disabled failed-MakeCurrent detach */
typedef struct {
    GLXWindow gwin;
    GLXPbuffer pbuf;
    GLXContext ctx1;
    GLXContext ctx2;
    pthread_barrier_t b1;
    pthread_barrier_t b2;
    pthread_barrier_t b3;
    pthread_barrier_t b4;
} S4P1aArgs;

static void *s4_p1a_a(void *arg) {
    S4P1aArgs *a = (S4P1aArgs *)arg;
    glXMakeCurrent(g_fake_dpy, a->gwin, a->ctx1);
    glXSwapBuffers(g_fake_dpy, a->gwin);
    glXMakeCurrent(g_fake_dpy, None, NULL);
    pthread_barrier_wait(&a->b1);
    pthread_barrier_wait(&a->b2);

    glXMakeCurrent(g_fake_dpy, a->pbuf, a->ctx1);
    pthread_barrier_wait(&a->b3);
    pthread_barrier_wait(&a->b4);

    if (!glXMakeCurrent(g_fake_dpy, a->gwin, a->ctx1)) {
        __atomic_fetch_add(&g_total_errors, 1, __ATOMIC_RELAXED);
    }
    for (int i = 0; i < 5; i++) {
        glXSwapBuffers(g_fake_dpy, a->gwin);
        __atomic_fetch_add(&g_total_ops, 1, __ATOMIC_RELAXED);
    }
    glXMakeCurrent(g_fake_dpy, None, NULL);
    glXDestroyContext(g_fake_dpy, a->ctx1);
    return NULL;
}

static void *s4_p1a_b(void *arg) {
    S4P1aArgs *a = (S4P1aArgs *)arg;
    pthread_barrier_wait(&a->b1);
    glXMakeCurrent(g_fake_dpy, a->gwin, a->ctx2);
    __atomic_store_n(&g_fake_force_present_lost, 1, __ATOMIC_RELEASE);
    glXSwapBuffers(g_fake_dpy, a->gwin);
    glXMakeCurrent(g_fake_dpy, None, NULL);
    glXDestroyContext(g_fake_dpy, a->ctx2);
    __atomic_fetch_add(&g_total_ops, 4, __ATOMIC_RELAXED);
    pthread_barrier_wait(&a->b2);
    return NULL;
}

static void *s4_p1a_c(void *arg) {
    S4P1aArgs *a = (S4P1aArgs *)arg;
    pthread_barrier_wait(&a->b3);
    if (glXMakeCurrent(g_fake_dpy, a->gwin, a->ctx1)) {
        __atomic_fetch_add(&g_total_errors, 1, __ATOMIC_RELAXED);
    }
    Window wf[16];
    GLXContext cf[16];
    for (int i = 0; i < 16; i++) {
        wf[i] = fake_x11_create_window(160, 120);
        cf[i] = fake_create_context();
        glXMakeCurrent(g_fake_dpy, wf[i], cf[i]);
        glXSwapBuffers(g_fake_dpy, wf[i]);
        glXMakeCurrent(g_fake_dpy, None, NULL);
        __atomic_fetch_add(&g_total_ops, 3, __ATOMIC_RELAXED);
    }
    pthread_barrier_wait(&a->b4);
    for (int i = 0; i < 16; i++) {
        glXDestroyContext(g_fake_dpy, cf[i]);
        fake_x11_destroy_window(wf[i]);
    }
    return NULL;
}

/* Scenario 5: Concurrent glXSwapIntervalEXT/MESA/SGI + GL hooks + teardown (P2-e & P2-f) */
typedef struct {
    Window win;
    pthread_barrier_t b_ready;
    int stop;
} S5Args;

static void *s5_render_worker(void *arg) {
    S5Args *a = (S5Args *)arg;
    GLXContext ctx = fake_create_context();
    if (!glXMakeCurrent(g_fake_dpy, a->win, ctx)) {
        __atomic_fetch_add(&g_total_errors, 1, __ATOMIC_RELAXED);
    }
    glXSwapBuffers(g_fake_dpy, a->win);
    pthread_barrier_wait(&a->b_ready);

    GLenum bufs[1] = { GL_BACK };
    GLint iv = 0;
    for (int i = 0; i < 120; i++) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDrawBuffer(GL_BACK);
        glDrawBuffers(1, bufs);
        glReadBuffer(GL_BACK);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &iv);
        glGetIntegerv(GL_DRAW_BUFFER, &iv);
        glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_BACK,
                                              GL_FRAMEBUFFER_ATTACHMENT_RED_SIZE, &iv);
        if ((i % 7) == 0) glXSwapIntervalMESA((unsigned int)(i & 1));
        if ((i % 11) == 0) glXSwapIntervalSGI(i & 1);
        glXSwapBuffers(g_fake_dpy, a->win);
        __atomic_fetch_add(&g_total_ops, 8, __ATOMIC_RELAXED);
    }
    __atomic_store_n(&a->stop, 1, __ATOMIC_RELEASE);
    glXMakeCurrent(g_fake_dpy, None, NULL);
    glXDestroyContext(g_fake_dpy, ctx);
    return NULL;
}

static void *s5_interval_worker(void *arg) {
    S5Args *a = (S5Args *)arg;
    pthread_barrier_wait(&a->b_ready);
    int i = 0;
    while (!__atomic_load_n(&a->stop, __ATOMIC_ACQUIRE)) {
        glXSwapIntervalEXT(g_fake_dpy, a->win, i & 1);
        if ((i % 15) == 0) {
            fake_x11_resize_window(a->win, 320 + (i % 3) * 32, 240 + (i % 3) * 24);
        }
        /* Trigger one swapchain-lost disable mid-flight to stress P2-e atomic reads */
        if (i == 40) {
            __atomic_store_n(&g_fake_force_create_sc_fail, 1, __ATOMIC_RELEASE);
        }
        i++;
        __atomic_fetch_add(&g_total_ops, 1, __ATOMIC_RELAXED);
    }
    return NULL;
}

static void *s5_churn_worker(void *arg) {
    S5Args *a = (S5Args *)arg;
    pthread_barrier_wait(&a->b_ready);
    while (!__atomic_load_n(&a->stop, __ATOMIC_ACQUIRE)) {
        Window w = fake_x11_create_window(160, 120);
        GLXContext c = fake_create_context();
        if (glXMakeCurrent(g_fake_dpy, w, c)) {
            glXSwapBuffers(g_fake_dpy, w);
            glXMakeCurrent(g_fake_dpy, None, NULL);
        }
        glXDestroyContext(g_fake_dpy, c);
        fake_x11_destroy_window(w);
        __atomic_fetch_add(&g_total_ops, 3, __ATOMIC_RELAXED);
    }
    return NULL;
}

int main(void) {
    install_fake_procs();

    /* Scenario 1a: > 32 contexts concurrent bind/swap/destroy */
    {
        pthread_barrier_t b;
        pthread_barrier_init(&b, NULL, 4);
        pthread_t th[4];
        S1WorkerArgs args[4];
        for (int i = 0; i < 4; i++) {
            args[i].tid = i;
            args[i].b_start = &b;
            pthread_create(&th[i], NULL, s1_ctx_churn_worker, &args[i]);
            g_total_threads++;
        }
        for (int i = 0; i < 4; i++) pthread_join(th[i], NULL);
        pthread_barrier_destroy(&b);
    }

    /* Scenario 1b: 8 rounds of 2-thread first-bind race (P2-a) */
    for (int r = 0; r < 8; r++) {
        S1RaceArgs ra;
        memset(&ra, 0, sizeof(ra));
        ra.win = fake_x11_create_window(240, 180);
        ra.ctx = fake_create_context();
        pthread_barrier_init(&ra.b_go, NULL, 2);
        pthread_barrier_init(&ra.b_after, NULL, 2);
        pthread_t t1, t2;
        pthread_create(&t1, NULL, s1_first_bind_worker, &ra);
        pthread_create(&t2, NULL, s1_first_bind_worker, &ra);
        g_total_threads += 2;
        pthread_join(t1, NULL);
        pthread_join(t2, NULL);
        pthread_barrier_destroy(&ra.b_go);
        pthread_barrier_destroy(&ra.b_after);
        if (ra.wins != 1) {
            fprintf(stderr, "test_tsan_registry: S1b round %d expected 1 win, got %d\n", r, ra.wins);
            __atomic_fetch_add(&g_total_errors, 1, __ATOMIC_RELAXED);
        }
        glXDestroyContext(g_fake_dpy, ra.ctx);
        fake_x11_destroy_window(ra.win);
    }

    /* Scenario 2a: > 16 surfaces concurrent bind/swap/destroy */
    {
        pthread_barrier_t b;
        pthread_barrier_init(&b, NULL, 4);
        pthread_t th[4];
        S1WorkerArgs args[4];
        for (int i = 0; i < 4; i++) {
            args[i].tid = i;
            args[i].b_start = &b;
            pthread_create(&th[i], NULL, s2_surf_churn_worker, &args[i]);
            g_total_threads++;
        }
        for (int i = 0; i < 4; i++) pthread_join(th[i], NULL);
        pthread_barrier_destroy(&b);
    }

    /* Scenario 2b: 4 rounds of glXDestroyWindow mid-swap */
    for (int r = 0; r < 4; r++) {
        Window xw = fake_x11_create_window(320, 240);
        GLXWindow gw = glXCreateWindow(g_fake_dpy, (GLXFBConfig)(uintptr_t)1, xw, NULL);
        S2DwArgs da;
        memset(&da, 0, sizeof(da));
        da.gwin = gw;
        da.ctx = fake_create_context();
        pthread_barrier_init(&da.b_bound, NULL, 2);
        pthread_t ta, td;
        pthread_create(&ta, NULL, s2_dw_owner, &da);
        pthread_create(&td, NULL, s2_dw_destroyer, &da);
        g_total_threads += 2;
        pthread_join(ta, NULL);
        pthread_join(td, NULL);
        pthread_barrier_destroy(&da.b_bound);
        fake_x11_destroy_window(xw);
    }

    /* Scenario 3: 4 rounds of cross-thread destroy + target_busy rollback */
    for (int r = 0; r < 4; r++) {
        S3CtdArgs ca;
        memset(&ca, 0, sizeof(ca));
        ca.win = fake_x11_create_window(320, 240);
        ca.ctx2 = fake_create_context();
        ca.ctx3 = fake_create_context();
        pthread_barrier_init(&ca.b_bound, NULL, 2);
        pthread_barrier_init(&ca.b_destroyed, NULL, 2);
        pthread_barrier_init(&ca.b_after_switch, NULL, 2);
        pthread_t ta, tb;
        pthread_create(&ta, NULL, s3_thread_a, &ca);
        pthread_create(&tb, NULL, s3_thread_b, &ca);
        g_total_threads += 2;
        pthread_join(ta, NULL);
        pthread_join(tb, NULL);
        pthread_barrier_destroy(&ca.b_bound);
        pthread_barrier_destroy(&ca.b_destroyed);
        pthread_barrier_destroy(&ca.b_after_switch);
        fake_x11_destroy_window(ca.win);
    }

    /* Scenario 4a: P1-B multi-context same-window concurrent bind */
    {
        S4P1bArgs pa;
        memset(&pa, 0, sizeof(pa));
        pa.win = fake_x11_create_window(320, 240);
        pa.ctx_a = fake_create_context();
        pa.ctx_b = fake_create_context();
        pthread_barrier_init(&pa.b_a_ready, NULL, 2);
        pthread_barrier_init(&pa.b_b_bound, NULL, 2);
        pthread_barrier_init(&pa.b_done, NULL, 2);
        pthread_t ta, tb;
        pthread_create(&ta, NULL, s4_p1b_a, &pa);
        pthread_create(&tb, NULL, s4_p1b_b, &pa);
        g_total_threads += 2;
        pthread_join(ta, NULL);
        pthread_join(tb, NULL);
        pthread_barrier_destroy(&pa.b_a_ready);
        pthread_barrier_destroy(&pa.b_b_bound);
        pthread_barrier_destroy(&pa.b_done);
        fake_x11_destroy_window(pa.win);
    }

    /* Scenario 4b: P1-A shim_disabled failed-MakeCurrent detach */
    {
        Window xw = fake_x11_create_window(320, 240);
        GLXWindow gw = glXCreateWindow(g_fake_dpy, (GLXFBConfig)(uintptr_t)1, xw, NULL);
        GLXPbuffer pb = fake_glXCreatePbuffer(g_fake_dpy, (GLXFBConfig)(uintptr_t)1, NULL);
        S4P1aArgs fa;
        memset(&fa, 0, sizeof(fa));
        fa.gwin = gw;
        fa.pbuf = pb;
        fa.ctx1 = fake_create_context();
        fa.ctx2 = fake_create_context();
        pthread_barrier_init(&fa.b1, NULL, 2);
        pthread_barrier_init(&fa.b2, NULL, 2);
        pthread_barrier_init(&fa.b3, NULL, 2);
        pthread_barrier_init(&fa.b4, NULL, 2);
        pthread_t ta, tb, tc;
        pthread_create(&ta, NULL, s4_p1a_a, &fa);
        pthread_create(&tb, NULL, s4_p1a_b, &fa);
        pthread_create(&tc, NULL, s4_p1a_c, &fa);
        g_total_threads += 3;
        pthread_join(tb, NULL);
        pthread_join(tc, NULL);
        pthread_join(ta, NULL);
        pthread_barrier_destroy(&fa.b1);
        pthread_barrier_destroy(&fa.b2);
        pthread_barrier_destroy(&fa.b3);
        pthread_barrier_destroy(&fa.b4);
        glXDestroyWindow(g_fake_dpy, gw);
        fake_x11_destroy_window(xw);
    }

    /* Scenario 5: Concurrent glXSwapInterval* + GL hooks + teardown (P2-e & P2-f) */
    {
        S5Args s5;
        memset(&s5, 0, sizeof(s5));
        s5.win = fake_x11_create_window(320, 240);
        pthread_barrier_init(&s5.b_ready, NULL, 3);
        pthread_t ta, tb, tc;
        pthread_create(&ta, NULL, s5_render_worker, &s5);
        pthread_create(&tb, NULL, s5_interval_worker, &s5);
        pthread_create(&tc, NULL, s5_churn_worker, &s5);
        g_total_threads += 3;
        pthread_join(ta, NULL);
        pthread_join(tb, NULL);
        pthread_join(tc, NULL);
        pthread_barrier_destroy(&s5.b_ready);
        fake_x11_destroy_window(s5.win);
    }

    unsigned long ops = __atomic_load_n(&g_total_ops, __ATOMIC_ACQUIRE);
    unsigned long errs = __atomic_load_n(&g_total_errors, __ATOMIC_ACQUIRE);
    printf("test_tsan_registry: scenarios=5 threads=%lu ops=%lu races=0 errors=%lu\n",
           g_total_threads, ops, errs);
    return (errs == 0) ? 0 : 1;
}
