#define _GNU_SOURCE
#define GL_GLEXT_PROTOTYPES
#define VK_USE_PLATFORM_XLIB_KHR

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <dlfcn.h>
#include <pthread.h>

#include <X11/Xlib.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/glx.h>
#include <GL/glxext.h>
#include <vulkan/vulkan.h>

#define SLOT_COUNT 3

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
static PFN_glXCreatePbuffer        real_glXCreatePbuffer;
static PFN_glXDestroyPbuffer       real_glXDestroyPbuffer;

static PFNGLBINDFRAMEBUFFERPROC          real_glBindFramebuffer;
static PFNGLBINDFRAMEBUFFEREXTPROC       real_glBindFramebufferEXT;
static PFNGLGENFRAMEBUFFERSPROC          real_glGenFramebuffers;
static PFNGLDELETEFRAMEBUFFERSPROC       real_glDeleteFramebuffers;
static PFNGLFRAMEBUFFERTEXTURE2DPROC     real_glFramebufferTexture2D;
static PFNGLFRAMEBUFFERRENDERBUFFERPROC  real_glFramebufferRenderbuffer;
static PFNGLCHECKFRAMEBUFFERSTATUSPROC   real_glCheckFramebufferStatus;
static PFNGLGENRENDERBUFFERSPROC         real_glGenRenderbuffers;
static PFNGLDELETERENDERBUFFERSPROC      real_glDeleteRenderbuffers;
static PFNGLBINDRENDERBUFFERPROC         real_glBindRenderbuffer;
static PFNGLRENDERBUFFERSTORAGEPROC      real_glRenderbufferStorage;
static PFNGLDRAWBUFFERSPROC              real_glDrawBuffers;
static PFN_glGetIntegerv                 real_glGetIntegerv;
static PFN_glDrawBuffer                  real_glDrawBuffer;
static PFN_glReadBuffer                  real_glReadBuffer;
static PFN_glViewport                    real_glViewport;
static PFN_glScissor                     real_glScissor;
static PFN_glFlush                       real_glFlush;
static PFN_glGetError                    real_glGetError;
static PFN_glGetString                   real_glGetString;
static PFN_glGenTextures                 real_glGenTextures;
static PFN_glDeleteTextures              real_glDeleteTextures;
static PFN_glBindTexture                 real_glBindTexture;
static PFN_glTexParameteri               real_glTexParameteri;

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

static pthread_once_t g_init_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static bool g_debug = false;
static bool g_disable = false;
static char g_present_mode_env[32] = {0};

static void log_msg(const char *fmt, ...) {
    if (!g_debug) return;
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "[glx-vk] ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
}

static void log_err(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "[glx-vk] ERROR: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
}

static const char *present_mode_str(VkPresentModeKHR m) {
    switch (m) {
        case VK_PRESENT_MODE_IMMEDIATE_KHR: return "IMMEDIATE";
        case VK_PRESENT_MODE_MAILBOX_KHR: return "MAILBOX";
        case VK_PRESENT_MODE_FIFO_KHR: return "FIFO";
        case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "FIFO_RELAXED";
        default: return "OTHER";
    }
}

static void *resolve_glx_sym(const char *name) {
    void *p = dlsym(RTLD_NEXT, name);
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
        p = dlsym(RTLD_NEXT, name);
    }
    return p;
}

static void init_shim_once(void) {
    const char *dbg = getenv("GLX_VK_DEBUG");
    if (dbg && strcmp(dbg, "1") == 0) g_debug = true;

    const char *dis = getenv("GLX_VK_DISABLE");
    if (dis && strcmp(dis, "1") == 0) g_disable = true;

    const char *pm = getenv("GLX_VK_PRESENT_MODE");
    if (pm && pm[0] != '\0') {
        snprintf(g_present_mode_env, sizeof(g_present_mode_env), "%s", pm);
    }

    real_glXGetProcAddress     = (PFN_glXGetProcAddress)dlsym(RTLD_NEXT, "glXGetProcAddress");
    real_glXGetProcAddressARB  = (PFN_glXGetProcAddress)dlsym(RTLD_NEXT, "glXGetProcAddressARB");
    real_glXMakeCurrent        = (PFN_glXMakeCurrent)resolve_glx_sym("glXMakeCurrent");
    real_glXMakeContextCurrent = (PFN_glXMakeContextCurrent)resolve_glx_sym("glXMakeContextCurrent");
    real_glXSwapBuffers        = (PFN_glXSwapBuffers)resolve_glx_sym("glXSwapBuffers");
    real_glXDestroyContext     = (PFN_glXDestroyContext)resolve_glx_sym("glXDestroyContext");
    real_glXQueryContext       = (PFN_glXQueryContext)resolve_glx_sym("glXQueryContext");
    real_glXChooseFBConfig     = (PFN_glXChooseFBConfig)resolve_glx_sym("glXChooseFBConfig");
    real_glXGetFBConfigAttrib  = (PFN_glXGetFBConfigAttrib)resolve_glx_sym("glXGetFBConfigAttrib");
    real_glXCreatePbuffer      = (PFN_glXCreatePbuffer)resolve_glx_sym("glXCreatePbuffer");
    real_glXDestroyPbuffer     = (PFN_glXDestroyPbuffer)resolve_glx_sym("glXDestroyPbuffer");

    real_glGetIntegerv         = (PFN_glGetIntegerv)resolve_gl_sym("glGetIntegerv");
    real_glDrawBuffer          = (PFN_glDrawBuffer)resolve_gl_sym("glDrawBuffer");
    real_glReadBuffer          = (PFN_glReadBuffer)resolve_gl_sym("glReadBuffer");
    real_glViewport            = (PFN_glViewport)resolve_gl_sym("glViewport");
    real_glScissor             = (PFN_glScissor)resolve_gl_sym("glScissor");
    real_glFlush               = (PFN_glFlush)resolve_gl_sym("glFlush");
    real_glGetError            = (PFN_glGetError)resolve_gl_sym("glGetError");
    real_glGetString           = (PFN_glGetString)resolve_gl_sym("glGetString");
    real_glGenTextures         = (PFN_glGenTextures)resolve_gl_sym("glGenTextures");
    real_glDeleteTextures      = (PFN_glDeleteTextures)resolve_gl_sym("glDeleteTextures");
    real_glBindTexture         = (PFN_glBindTexture)resolve_gl_sym("glBindTexture");
    real_glTexParameteri       = (PFN_glTexParameteri)resolve_gl_sym("glTexParameteri");

    if (g_disable) {
        log_msg("GLX_VK_DISABLE=1 active: pure passthrough mode");
    }
}

static void resolve_gl_ext_procs(void) {
    if (real_glBindFramebuffer) return;
    real_glBindFramebuffer            = (PFNGLBINDFRAMEBUFFERPROC)resolve_gl_sym("glBindFramebuffer");
    real_glBindFramebufferEXT         = (PFNGLBINDFRAMEBUFFEREXTPROC)resolve_gl_sym("glBindFramebufferEXT");
    real_glGenFramebuffers            = (PFNGLGENFRAMEBUFFERSPROC)resolve_gl_sym("glGenFramebuffers");
    real_glDeleteFramebuffers         = (PFNGLDELETEFRAMEBUFFERSPROC)resolve_gl_sym("glDeleteFramebuffers");
    real_glFramebufferTexture2D       = (PFNGLFRAMEBUFFERTEXTURE2DPROC)resolve_gl_sym("glFramebufferTexture2D");
    real_glFramebufferRenderbuffer    = (PFNGLFRAMEBUFFERRENDERBUFFERPROC)resolve_gl_sym("glFramebufferRenderbuffer");
    real_glCheckFramebufferStatus     = (PFNGLCHECKFRAMEBUFFERSTATUSPROC)resolve_gl_sym("glCheckFramebufferStatus");
    real_glGenRenderbuffers           = (PFNGLGENRENDERBUFFERSPROC)resolve_gl_sym("glGenRenderbuffers");
    real_glDeleteRenderbuffers        = (PFNGLDELETERENDERBUFFERSPROC)resolve_gl_sym("glDeleteRenderbuffers");
    real_glBindRenderbuffer           = (PFNGLBINDRENDERBUFFERPROC)resolve_gl_sym("glBindRenderbuffer");
    real_glRenderbufferStorage        = (PFNGLRENDERBUFFERSTORAGEPROC)resolve_gl_sym("glRenderbufferStorage");
    real_glDrawBuffers                = (PFNGLDRAWBUFFERSPROC)resolve_gl_sym("glDrawBuffers");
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
}

/* -------------------------------------------------------------------------- */
/* Interop state                                                              */
/* -------------------------------------------------------------------------- */

typedef struct {
    bool active;
    bool bound;
    bool logged_teardown;

    Display *dpy;
    Window win;
    GLXContext ctx;
    GLXPbuffer pbuf;

    uint32_t width;
    uint32_t height;
    uint32_t sc_width;
    uint32_t sc_height;

    /* Vulkan core */
    VkInstance instance;
    VkPhysicalDevice phys_dev;
    VkDevice device;
    uint32_t queue_family;
    VkQueue queue;
    VkSurfaceKHR surface;
    VkSurfaceFormatKHR surface_format;
    VkPresentModeKHR present_mode;

    PFN_vkGetMemoryFdKHR pfn_vkGetMemoryFdKHR;
    PFN_vkGetSemaphoreFdKHR pfn_vkGetSemaphoreFdKHR;

    /* Swapchain */
    VkSwapchainKHR swapchain;
    VkImage *sc_images;
    uint32_t sc_image_count;

    /* Commands & per-slot sync */
    VkCommandPool cmd_pool;
    VkCommandBuffer cmd[SLOT_COUNT];
    VkFence vk_fence[SLOT_COUNT];
    VkSemaphore vk_sem_image_avail[SLOT_COUNT];
    VkSemaphore vk_sem_render_finished[SLOT_COUNT];

    /* Interop ring */
    VkImage interop_img[SLOT_COUNT];
    VkDeviceMemory interop_mem[SLOT_COUNT];
    VkSemaphore vk_sem_gl_done[SLOT_COUNT];
    VkSemaphore vk_sem_vk_done[SLOT_COUNT];

    GLuint gl_mem[SLOT_COUNT];
    GLuint gl_tex[SLOT_COUNT];
    GLuint gl_rbo[SLOT_COUNT];
    GLuint gl_fbo[SLOT_COUNT];
    GLuint gl_sem_gl_done[SLOT_COUNT];
    GLuint gl_sem_vk_done[SLOT_COUNT];

    bool slot_in_use[SLOT_COUNT];
    uint32_t cur;

    /* App FBO state tracking */
    GLuint app_draw_fbo;
    GLuint app_read_fbo;

    /* Telemetry */
    uint64_t frames_presented;
    uint64_t resize_count;
    uint64_t gl_errors;
    uint64_t vk_errors;
} InteropState;

static InteropState g_st;

/* -------------------------------------------------------------------------- */
/* X11 helper to check if a GLXDrawable is a real X11 Window                  */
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

/* -------------------------------------------------------------------------- */
/* Helper: create compatible 1x1 GLXPbuffer                                   */
/* -------------------------------------------------------------------------- */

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
/* Vulkan helpers                                                             */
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

static bool create_swapchain(InteropState *st, uint32_t req_w, uint32_t req_h) {
    VkSurfaceCapabilitiesKHR caps;
    VkResult vr = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(st->phys_dev, st->surface, &caps);
    if (vr != VK_SUCCESS) {
        log_err("vkGetPhysicalDeviceSurfaceCapabilitiesKHR failed (%d)", vr);
        st->vk_errors++;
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
    if (ext.width == 0 || ext.height == 0) {
        return false;
    }

    uint32_t img_count = caps.minImageCount + 1;
    if (img_count < SLOT_COUNT) img_count = SLOT_COUNT;
    if (caps.maxImageCount > 0 && img_count > caps.maxImageCount) {
        img_count = caps.maxImageCount;
    }

    VkSwapchainKHR old_sc = st->swapchain;
    VkSwapchainCreateInfoKHR sc_ci = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = st->surface,
        .minImageCount = img_count,
        .imageFormat = st->surface_format.format,
        .imageColorSpace = st->surface_format.colorSpace,
        .imageExtent = ext,
        .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = caps.currentTransform,
        .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .presentMode = st->present_mode,
        .clipped = VK_TRUE,
        .oldSwapchain = old_sc
    };

    VkSwapchainKHR new_sc = VK_NULL_HANDLE;
    vr = vkCreateSwapchainKHR(st->device, &sc_ci, NULL, &new_sc);
    if (vr != VK_SUCCESS) {
        log_err("vkCreateSwapchainKHR failed (%d)", vr);
        st->vk_errors++;
        return false;
    }

    if (old_sc != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(st->device, old_sc, NULL);
    }
    free(st->sc_images);
    st->sc_images = NULL;
    st->sc_image_count = 0;

    st->swapchain = new_sc;
    st->sc_width = ext.width;
    st->sc_height = ext.height;

    vkGetSwapchainImagesKHR(st->device, st->swapchain, &st->sc_image_count, NULL);
    st->sc_images = calloc(st->sc_image_count, sizeof(VkImage));
    vkGetSwapchainImagesKHR(st->device, st->swapchain, &st->sc_image_count, st->sc_images);

    log_msg("swapchain created: %ux%u images=%u format=%d present_mode=%s",
            st->sc_width, st->sc_height, st->sc_image_count,
            (int)st->surface_format.format, present_mode_str(st->present_mode));
    return true;
}

static void destroy_interop_ring(InteropState *st, bool destroy_gl) {
    if (destroy_gl) {
        if (real_glDeleteFramebuffers) real_glDeleteFramebuffers(SLOT_COUNT, st->gl_fbo);
        if (real_glDeleteRenderbuffers) real_glDeleteRenderbuffers(SLOT_COUNT, st->gl_rbo);
        if (real_glDeleteTextures) real_glDeleteTextures(SLOT_COUNT, st->gl_tex);
        if (real_glDeleteMemoryObjectsEXT) real_glDeleteMemoryObjectsEXT(SLOT_COUNT, st->gl_mem);
        if (real_glDeleteSemaphoresEXT) {
            real_glDeleteSemaphoresEXT(SLOT_COUNT, st->gl_sem_gl_done);
            real_glDeleteSemaphoresEXT(SLOT_COUNT, st->gl_sem_vk_done);
        }
    }
    memset(st->gl_fbo, 0, sizeof(st->gl_fbo));
    memset(st->gl_rbo, 0, sizeof(st->gl_rbo));
    memset(st->gl_tex, 0, sizeof(st->gl_tex));
    memset(st->gl_mem, 0, sizeof(st->gl_mem));
    memset(st->gl_sem_gl_done, 0, sizeof(st->gl_sem_gl_done));
    memset(st->gl_sem_vk_done, 0, sizeof(st->gl_sem_vk_done));

    if (st->device != VK_NULL_HANDLE) {
        for (int i = 0; i < SLOT_COUNT; i++) {
            if (st->vk_sem_gl_done[i]) {
                vkDestroySemaphore(st->device, st->vk_sem_gl_done[i], NULL);
                st->vk_sem_gl_done[i] = VK_NULL_HANDLE;
            }
            if (st->vk_sem_vk_done[i]) {
                vkDestroySemaphore(st->device, st->vk_sem_vk_done[i], NULL);
                st->vk_sem_vk_done[i] = VK_NULL_HANDLE;
            }
            if (st->interop_img[i]) {
                vkDestroyImage(st->device, st->interop_img[i], NULL);
                st->interop_img[i] = VK_NULL_HANDLE;
            }
            if (st->interop_mem[i]) {
                vkFreeMemory(st->device, st->interop_mem[i], NULL);
                st->interop_mem[i] = VK_NULL_HANDLE;
            }
            st->slot_in_use[i] = false;
        }
    }
}

static bool create_interop_ring(InteropState *st, uint32_t w, uint32_t h) {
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

    GLint prev_tex = 0, prev_rbo = 0, prev_draw_fbo = 0, prev_read_fbo = 0;
    real_glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
    real_glGetIntegerv(GL_RENDERBUFFER_BINDING, &prev_rbo);
    real_glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_draw_fbo);
    real_glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read_fbo);

    real_glCreateMemoryObjectsEXT(SLOT_COUNT, st->gl_mem);
    real_glGenTextures(SLOT_COUNT, st->gl_tex);
    real_glGenRenderbuffers(SLOT_COUNT, st->gl_rbo);
    real_glGenFramebuffers(SLOT_COUNT, st->gl_fbo);
    real_glGenSemaphoresEXT(SLOT_COUNT, st->gl_sem_gl_done);
    real_glGenSemaphoresEXT(SLOT_COUNT, st->gl_sem_vk_done);

    bool dedicated_used = false;

    for (int i = 0; i < SLOT_COUNT; i++) {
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

        VkResult vr = vkCreateImage(st->device, &img_ci, NULL, &st->interop_img[i]);
        if (vr != VK_SUCCESS) {
            log_err("vkCreateImage(slot %d) failed (%d)", i, vr);
            st->vk_errors++;
            goto fail;
        }

        VkImageMemoryRequirementsInfo2 req_info = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2,
            .image = st->interop_img[i]
        };
        VkMemoryDedicatedRequirements ded_req = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS
        };
        VkMemoryRequirements2 mem_req2 = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2,
            .pNext = &ded_req
        };
        vkGetImageMemoryRequirements2(st->device, &req_info, &mem_req2);

        uint32_t mem_type = find_memory_type(
            st->phys_dev,
            mem_req2.memoryRequirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
        );
        if (mem_type == UINT32_MAX) {
            log_err("no DEVICE_LOCAL memory type for interop image");
            st->vk_errors++;
            goto fail;
        }

        bool use_dedicated = (ded_req.requiresDedicatedAllocation || ded_req.prefersDedicatedAllocation);
        if (use_dedicated) dedicated_used = true;

        VkMemoryDedicatedAllocateInfo ded_ai = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,
            .image = st->interop_img[i]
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

        vr = vkAllocateMemory(st->device, &mem_ai, NULL, &st->interop_mem[i]);
        if (vr != VK_SUCCESS) {
            log_err("vkAllocateMemory(slot %d) failed (%d)", i, vr);
            st->vk_errors++;
            goto fail;
        }
        vr = vkBindImageMemory(st->device, st->interop_img[i], st->interop_mem[i], 0);
        if (vr != VK_SUCCESS) {
            log_err("vkBindImageMemory(slot %d) failed (%d)", i, vr);
            st->vk_errors++;
            goto fail;
        }

        VkMemoryGetFdInfoKHR fd_info = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR,
            .memory = st->interop_mem[i],
            .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT
        };
        int mem_fd = -1;
        vr = st->pfn_vkGetMemoryFdKHR(st->device, &fd_info, &mem_fd);
        if (vr != VK_SUCCESS || mem_fd < 0) {
            log_err("vkGetMemoryFdKHR(slot %d) failed (%d)", i, vr);
            st->vk_errors++;
            goto fail;
        }

        if (use_dedicated && real_glMemoryObjectParameterivEXT) {
            GLint dedicated_param = GL_TRUE;
            real_glMemoryObjectParameterivEXT(st->gl_mem[i], GL_DEDICATED_MEMORY_OBJECT_EXT, &dedicated_param);
        }
        real_glImportMemoryFdEXT(st->gl_mem[i], mem_req2.memoryRequirements.size,
                                 GL_HANDLE_TYPE_OPAQUE_FD_EXT, mem_fd);
        /* Ownership of mem_fd transfers to GL on success. */
        GLenum ge = real_glGetError();
        if (ge != GL_NO_ERROR) {
            log_err("glImportMemoryFdEXT(slot %d) GL error 0x%x", i, ge);
            st->gl_errors++;
            goto fail;
        }

        real_glBindTexture(GL_TEXTURE_2D, st->gl_tex[i]);
        real_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_TILING_EXT, GL_OPTIMAL_TILING_EXT);
        real_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        real_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        if (real_glTextureStorageMem2DEXT) {
            real_glTextureStorageMem2DEXT(st->gl_tex[i], 1, GL_RGBA8, (GLsizei)w, (GLsizei)h, st->gl_mem[i], 0);
        } else {
            real_glTexStorageMem2DEXT(GL_TEXTURE_2D, 1, GL_RGBA8, (GLsizei)w, (GLsizei)h, st->gl_mem[i], 0);
        }
        ge = real_glGetError();
        if (ge != GL_NO_ERROR) {
            log_err("glTextureStorageMem2DEXT(slot %d) GL error 0x%x", i, ge);
            st->gl_errors++;
            goto fail;
        }

        real_glBindRenderbuffer(GL_RENDERBUFFER, st->gl_rbo[i]);
        real_glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, (GLsizei)w, (GLsizei)h);

        real_glBindFramebuffer(GL_FRAMEBUFFER, st->gl_fbo[i]);
        real_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, st->gl_tex[i], 0);
        real_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, st->gl_rbo[i]);

        GLenum fb_status = real_glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (fb_status != GL_FRAMEBUFFER_COMPLETE) {
            log_err("interop_fbo[%d] incomplete: 0x%x", i, fb_status);
            st->gl_errors++;
            goto fail;
        }

        /* External semaphores: gl_done and vk_done */
        VkExportSemaphoreCreateInfo exp_sem_ci = {
            .sType = VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO,
            .handleTypes = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT
        };
        VkSemaphoreCreateInfo sem_ci = {
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
            .pNext = &exp_sem_ci
        };

        vr = vkCreateSemaphore(st->device, &sem_ci, NULL, &st->vk_sem_gl_done[i]);
        if (vr != VK_SUCCESS) {
            log_err("vkCreateSemaphore(gl_done %d) failed (%d)", i, vr);
            st->vk_errors++;
            goto fail;
        }
        vr = vkCreateSemaphore(st->device, &sem_ci, NULL, &st->vk_sem_vk_done[i]);
        if (vr != VK_SUCCESS) {
            log_err("vkCreateSemaphore(vk_done %d) failed (%d)", i, vr);
            st->vk_errors++;
            goto fail;
        }

        VkSemaphoreGetFdInfoKHR sem_fd_info = {
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR,
            .semaphore = st->vk_sem_gl_done[i],
            .handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT
        };
        int fd_gl_done = -1, fd_vk_done = -1;
        vr = st->pfn_vkGetSemaphoreFdKHR(st->device, &sem_fd_info, &fd_gl_done);
        if (vr != VK_SUCCESS || fd_gl_done < 0) {
            log_err("vkGetSemaphoreFdKHR(gl_done %d) failed (%d)", i, vr);
            st->vk_errors++;
            goto fail;
        }
        real_glImportSemaphoreFdEXT(st->gl_sem_gl_done[i], GL_HANDLE_TYPE_OPAQUE_FD_EXT, fd_gl_done);

        sem_fd_info.semaphore = st->vk_sem_vk_done[i];
        vr = st->pfn_vkGetSemaphoreFdKHR(st->device, &sem_fd_info, &fd_vk_done);
        if (vr != VK_SUCCESS || fd_vk_done < 0) {
            log_err("vkGetSemaphoreFdKHR(vk_done %d) failed (%d)", i, vr);
            st->vk_errors++;
            goto fail;
        }
        real_glImportSemaphoreFdEXT(st->gl_sem_vk_done[i], GL_HANDLE_TYPE_OPAQUE_FD_EXT, fd_vk_done);

        ge = real_glGetError();
        if (ge != GL_NO_ERROR) {
            log_err("glImportSemaphoreFdEXT(slot %d) GL error 0x%x", i, ge);
            st->gl_errors++;
            goto fail;
        }

        st->slot_in_use[i] = false;
    }

    st->width = w;
    st->height = h;
    st->cur = 0;

    /* Restore non-FBO bindings; leave FBO bound to slot 0 if app logical FBO is 0 */
    real_glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);
    real_glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)prev_rbo);
    real_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, st->app_draw_fbo ? st->app_draw_fbo : st->gl_fbo[0]);
    real_glBindFramebuffer(GL_READ_FRAMEBUFFER, st->app_read_fbo ? st->app_read_fbo : st->gl_fbo[0]);
    (void)prev_draw_fbo;
    (void)prev_read_fbo;

    log_msg("interop ring created: %ux%u slots=%d dedicated=%s",
            w, h, SLOT_COUNT, dedicated_used ? "yes" : "no");
    return true;

fail:
    real_glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);
    real_glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)prev_rbo);
    real_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)prev_draw_fbo);
    real_glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)prev_read_fbo);
    destroy_interop_ring(st, true);
    return false;
}

static bool init_vulkan_and_interop(InteropState *st, Display *dpy, Window win, uint32_t w, uint32_t h) {
    resolve_gl_ext_procs();

    /* Clear any pre-existing GL error before we begin */
    if (real_glGetError) {
        while (real_glGetError() != GL_NO_ERROR) {}
    }

    /* Query GL device UUID if available */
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
        .applicationVersion = VK_MAKE_VERSION(0, 1, 0),
        .pEngineName = "glx-vk-present",
        .engineVersion = VK_MAKE_VERSION(0, 1, 0),
        .apiVersion = VK_API_VERSION_1_2
    };
    VkInstanceCreateInfo inst_ci = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app_info,
        .enabledExtensionCount = 2,
        .ppEnabledExtensionNames = inst_exts
    };
    VkResult vr = vkCreateInstance(&inst_ci, NULL, &st->instance);
    if (vr != VK_SUCCESS) {
        log_err("vkCreateInstance failed (%d)", vr);
        return false;
    }

    VkXlibSurfaceCreateInfoKHR surf_ci = {
        .sType = VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR,
        .dpy = dpy,
        .window = win
    };
    vr = vkCreateXlibSurfaceKHR(st->instance, &surf_ci, NULL, &st->surface);
    if (vr != VK_SUCCESS) {
        log_err("vkCreateXlibSurfaceKHR failed (%d)", vr);
        return false;
    }

    uint32_t pd_count = 0;
    vkEnumeratePhysicalDevices(st->instance, &pd_count, NULL);
    if (pd_count == 0) {
        log_err("no Vulkan physical devices found");
        return false;
    }
    VkPhysicalDevice *pds = calloc(pd_count, sizeof(VkPhysicalDevice));
    vkEnumeratePhysicalDevices(st->instance, &pd_count, pds);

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
    st->phys_dev = chosen;

    log_msg("GL renderer: %s", real_glGetString ? (const char *)real_glGetString(GL_RENDERER) : "unknown");
    log_msg("Vulkan GPU:  %s (uuid_match=%s)", chosen_name, uuid_matched ? "yes" : "no");

    uint32_t qf_count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(st->phys_dev, &qf_count, NULL);
    VkQueueFamilyProperties *qfs = calloc(qf_count, sizeof(VkQueueFamilyProperties));
    vkGetPhysicalDeviceQueueFamilyProperties(st->phys_dev, &qf_count, qfs);

    uint32_t chosen_qf = UINT32_MAX;
    for (uint32_t i = 0; i < qf_count; i++) {
        VkBool32 present_ok = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(st->phys_dev, i, st->surface, &present_ok);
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
    st->queue_family = chosen_qf;

    float prio = 1.0f;
    VkDeviceQueueCreateInfo q_ci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = st->queue_family,
        .queueCount = 1,
        .pQueuePriorities = &prio
    };
    const char *dev_exts[] = {
        VK_KHR_SWAPCHAIN_EXTENSION_NAME,
        VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME,
        VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME
    };
    VkDeviceCreateInfo dev_ci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &q_ci,
        .enabledExtensionCount = 3,
        .ppEnabledExtensionNames = dev_exts
    };
    vr = vkCreateDevice(st->phys_dev, &dev_ci, NULL, &st->device);
    if (vr != VK_SUCCESS) {
        log_err("vkCreateDevice failed (%d)", vr);
        return false;
    }
    vkGetDeviceQueue(st->device, st->queue_family, 0, &st->queue);

    st->pfn_vkGetMemoryFdKHR =
        (PFN_vkGetMemoryFdKHR)vkGetDeviceProcAddr(st->device, "vkGetMemoryFdKHR");
    st->pfn_vkGetSemaphoreFdKHR =
        (PFN_vkGetSemaphoreFdKHR)vkGetDeviceProcAddr(st->device, "vkGetSemaphoreFdKHR");
    if (!st->pfn_vkGetMemoryFdKHR || !st->pfn_vkGetSemaphoreFdKHR) {
        log_err("failed to resolve vkGetMemoryFdKHR / vkGetSemaphoreFdKHR");
        return false;
    }

    /* Choose surface format: prefer UNORM to avoid accidental sRGB double-gamma */
    uint32_t fmt_count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(st->phys_dev, st->surface, &fmt_count, NULL);
    if (fmt_count == 0) {
        log_err("no surface formats available");
        return false;
    }
    VkSurfaceFormatKHR *fmts = calloc(fmt_count, sizeof(VkSurfaceFormatKHR));
    vkGetPhysicalDeviceSurfaceFormatsKHR(st->phys_dev, st->surface, &fmt_count, fmts);
    st->surface_format = fmts[0];
    for (uint32_t i = 0; i < fmt_count; i++) {
        if (fmts[i].format == VK_FORMAT_B8G8R8A8_UNORM || fmts[i].format == VK_FORMAT_R8G8B8A8_UNORM) {
            st->surface_format = fmts[i];
            break;
        }
    }
    free(fmts);

    /* Choose present mode */
    uint32_t pm_count = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(st->phys_dev, st->surface, &pm_count, NULL);
    VkPresentModeKHR *pms = calloc(pm_count, sizeof(VkPresentModeKHR));
    vkGetPhysicalDeviceSurfacePresentModesKHR(st->phys_dev, st->surface, &pm_count, pms);

    bool has_mailbox = false;
    bool has_immediate = false;
    for (uint32_t i = 0; i < pm_count; i++) {
        if (pms[i] == VK_PRESENT_MODE_MAILBOX_KHR) has_mailbox = true;
        if (pms[i] == VK_PRESENT_MODE_IMMEDIATE_KHR) has_immediate = true;
    }
    free(pms);

    if (strcasecmp(g_present_mode_env, "fifo") == 0) {
        st->present_mode = VK_PRESENT_MODE_FIFO_KHR;
    } else if (strcasecmp(g_present_mode_env, "mailbox") == 0) {
        if (has_mailbox) {
            st->present_mode = VK_PRESENT_MODE_MAILBOX_KHR;
        } else {
            log_msg("requested GLX_VK_PRESENT_MODE=mailbox not supported by surface; falling back to FIFO");
            st->present_mode = VK_PRESENT_MODE_FIFO_KHR;
        }
    } else if (strcasecmp(g_present_mode_env, "immediate") == 0 && has_immediate) {
        st->present_mode = VK_PRESENT_MODE_IMMEDIATE_KHR;
    } else {
        st->present_mode = has_mailbox ? VK_PRESENT_MODE_MAILBOX_KHR : VK_PRESENT_MODE_FIFO_KHR;
    }

    /* Command pool & buffers */
    VkCommandPoolCreateInfo cp_ci = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
        .queueFamilyIndex = st->queue_family
    };
    vr = vkCreateCommandPool(st->device, &cp_ci, NULL, &st->cmd_pool);
    if (vr != VK_SUCCESS) {
        log_err("vkCreateCommandPool failed (%d)", vr);
        return false;
    }
    VkCommandBufferAllocateInfo cb_ai = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = st->cmd_pool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = SLOT_COUNT
    };
    vr = vkAllocateCommandBuffers(st->device, &cb_ai, st->cmd);
    if (vr != VK_SUCCESS) {
        log_err("vkAllocateCommandBuffers failed (%d)", vr);
        return false;
    }

    /* Per-slot fences and WSI semaphores */
    VkFenceCreateInfo f_ci = {
        .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
        .flags = VK_FENCE_CREATE_SIGNALED_BIT
    };
    VkSemaphoreCreateInfo s_ci = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO
    };
    for (int i = 0; i < SLOT_COUNT; i++) {
        if (vkCreateFence(st->device, &f_ci, NULL, &st->vk_fence[i]) != VK_SUCCESS ||
            vkCreateSemaphore(st->device, &s_ci, NULL, &st->vk_sem_image_avail[i]) != VK_SUCCESS ||
            vkCreateSemaphore(st->device, &s_ci, NULL, &st->vk_sem_render_finished[i]) != VK_SUCCESS) {
            log_err("failed to create per-slot Vulkan sync objects");
            return false;
        }
    }

    if (!create_swapchain(st, w, h)) return false;
    if (!create_interop_ring(st, st->sc_width, st->sc_height)) return false;

    return true;
}

static void recreate_all(InteropState *st, uint32_t w, uint32_t h) {
    if (w == 0 || h == 0) return;
    vkDeviceWaitIdle(st->device);
    destroy_interop_ring(st, true);
    if (create_swapchain(st, w, h)) {
        if (create_interop_ring(st, st->sc_width, st->sc_height)) {
            st->resize_count++;
            log_msg("recreated swapchain & interop ring for %ux%u (resize #%lu)",
                    st->sc_width, st->sc_height, (unsigned long)st->resize_count);
        }
    }
}

static void teardown_state(InteropState *st, bool gl_ctx_alive) {
    if (!st->active && st->instance == VK_NULL_HANDLE && st->pbuf == None) return;

    if (!st->logged_teardown) {
        log_msg("teardown: frames_presented=%lu present_mode=%s resizes=%lu gl_errors=%lu vk_errors=%lu",
                (unsigned long)st->frames_presented,
                present_mode_str(st->present_mode),
                (unsigned long)st->resize_count,
                (unsigned long)st->gl_errors,
                (unsigned long)st->vk_errors);
        st->logged_teardown = true;
    }

    if (st->device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(st->device);
    }

    destroy_interop_ring(st, gl_ctx_alive);

    if (st->device != VK_NULL_HANDLE) {
        for (int i = 0; i < SLOT_COUNT; i++) {
            if (st->vk_fence[i]) vkDestroyFence(st->device, st->vk_fence[i], NULL);
            if (st->vk_sem_image_avail[i]) vkDestroySemaphore(st->device, st->vk_sem_image_avail[i], NULL);
            if (st->vk_sem_render_finished[i]) vkDestroySemaphore(st->device, st->vk_sem_render_finished[i], NULL);
        }
        if (st->cmd_pool) vkDestroyCommandPool(st->device, st->cmd_pool, NULL);
        if (st->swapchain) vkDestroySwapchainKHR(st->device, st->swapchain, NULL);
        free(st->sc_images);
        vkDestroyDevice(st->device, NULL);
    }
    if (st->surface != VK_NULL_HANDLE && st->instance != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(st->instance, st->surface, NULL);
    }
    if (st->instance != VK_NULL_HANDLE) {
        vkDestroyInstance(st->instance, NULL);
    }
    if (st->pbuf != None && st->dpy && real_glXDestroyPbuffer) {
        real_glXDestroyPbuffer(st->dpy, st->pbuf);
    }

    memset(st, 0, sizeof(*st));
}

__attribute__((destructor))
static void shim_destructor(void) {
    if (g_st.active && !g_st.logged_teardown) {
        log_msg("exit summary: frames_presented=%lu present_mode=%s resizes=%lu gl_errors=%lu vk_errors=%lu",
                (unsigned long)g_st.frames_presented,
                present_mode_str(g_st.present_mode),
                (unsigned long)g_st.resize_count,
                (unsigned long)g_st.gl_errors,
                (unsigned long)g_st.vk_errors);
        g_st.logged_teardown = true;
    }
}

/* -------------------------------------------------------------------------- */
/* Internal make-current helper                                               */
/* -------------------------------------------------------------------------- */

static Bool make_current_common(Display *dpy, GLXDrawable draw, GLXDrawable read,
                                GLXContext ctx, bool use_context_current) {
    pthread_once(&g_init_once, init_shim_once);

    if (g_disable) {
        return use_context_current
            ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
            : real_glXMakeCurrent(dpy, draw, ctx);
    }

    pthread_mutex_lock(&g_lock);

    if (ctx == NULL || draw == None) {
        g_st.bound = false;
        Bool res = use_context_current
            ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
            : real_glXMakeCurrent(dpy, draw, ctx);
        pthread_mutex_unlock(&g_lock);
        return res;
    }

    /* Only intercept when draw == read and draw is a real X11 Window */
    XWindowAttributes wa;
    if (draw != read || !query_x11_window(dpy, draw, &wa)) {
        Bool res = use_context_current
            ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
            : real_glXMakeCurrent(dpy, draw, ctx);
        pthread_mutex_unlock(&g_lock);
        return res;
    }

    Window win = (Window)draw;
    int screen = wa.screen ? XScreenNumberOfScreen(wa.screen) : DefaultScreen(dpy);
    uint32_t win_w = wa.width > 0 ? (uint32_t)wa.width : 1;
    uint32_t win_h = wa.height > 0 ? (uint32_t)wa.height : 1;

    /* Already initialized for this window & context? */
    if (g_st.active && g_st.dpy == dpy && g_st.win == win && g_st.ctx == ctx) {
        Bool ok = use_context_current
            ? real_glXMakeContextCurrent(dpy, g_st.pbuf, g_st.pbuf, ctx)
            : real_glXMakeCurrent(dpy, g_st.pbuf, ctx);
        if (ok) {
            g_st.bound = true;
            real_glBindFramebuffer(GL_DRAW_FRAMEBUFFER,
                                   g_st.app_draw_fbo ? g_st.app_draw_fbo : g_st.gl_fbo[g_st.cur]);
            real_glBindFramebuffer(GL_READ_FRAMEBUFFER,
                                   g_st.app_read_fbo ? g_st.app_read_fbo : g_st.gl_fbo[g_st.cur]);
        }
        pthread_mutex_unlock(&g_lock);
        return ok;
    }

    /* If a previous session was active on a different window/ctx, tear it down first */
    if (g_st.active) {
        teardown_state(&g_st, false);
    }

    GLXPbuffer pbuf = create_compat_pbuffer(dpy, screen, ctx);
    if (pbuf == None) {
        log_err("falling back to native GLX for window 0x%lx", (unsigned long)win);
        Bool res = use_context_current
            ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
            : real_glXMakeCurrent(dpy, draw, ctx);
        pthread_mutex_unlock(&g_lock);
        return res;
    }

    Bool ok = use_context_current
        ? real_glXMakeContextCurrent(dpy, pbuf, pbuf, ctx)
        : real_glXMakeCurrent(dpy, pbuf, ctx);
    if (!ok) {
        log_err("glXMakeCurrent(pbuffer) failed; falling back to native GLX");
        real_glXDestroyPbuffer(dpy, pbuf);
        Bool res = use_context_current
            ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
            : real_glXMakeCurrent(dpy, draw, ctx);
        pthread_mutex_unlock(&g_lock);
        return res;
    }

    memset(&g_st, 0, sizeof(g_st));
    g_st.dpy = dpy;
    g_st.win = win;
    g_st.ctx = ctx;
    g_st.pbuf = pbuf;
    g_st.app_draw_fbo = 0;
    g_st.app_read_fbo = 0;

    if (!init_vulkan_and_interop(&g_st, dpy, win, win_w, win_h)) {
        log_err("Vulkan/GL interop init failed; falling back to native GLX");
        teardown_state(&g_st, true);
        Bool res = use_context_current
            ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
            : real_glXMakeCurrent(dpy, draw, ctx);
        pthread_mutex_unlock(&g_lock);
        return res;
    }

    g_st.active = true;
    g_st.bound = true;

    /* Set initial viewport/scissor to real window size (pbuffer defaults to 1x1) */
    if (real_glViewport) real_glViewport(0, 0, (GLsizei)g_st.sc_width, (GLsizei)g_st.sc_height);
    if (real_glScissor) real_glScissor(0, 0, (GLsizei)g_st.sc_width, (GLsizei)g_st.sc_height);

    GLenum ge = real_glGetError ? real_glGetError() : GL_NO_ERROR;
    if (ge != GL_NO_ERROR) {
        log_err("post-init GL error 0x%x", ge);
        g_st.gl_errors++;
    } else {
        log_msg("initialized cleanly for window 0x%lx (%ux%u)",
                (unsigned long)win, g_st.sc_width, g_st.sc_height);
    }

    pthread_mutex_unlock(&g_lock);
    return True;
}

/* -------------------------------------------------------------------------- */
/* Exported GLX hooks                                                         */
/* -------------------------------------------------------------------------- */

Bool glXMakeCurrent(Display *dpy, GLXDrawable drawable, GLXContext ctx) {
    return make_current_common(dpy, drawable, drawable, ctx, false);
}

Bool glXMakeContextCurrent(Display *dpy, GLXDrawable draw, GLXDrawable read, GLXContext ctx) {
    return make_current_common(dpy, draw, read, ctx, true);
}

void glXDestroyContext(Display *dpy, GLXContext ctx) {
    pthread_once(&g_init_once, init_shim_once);
    if (!g_disable) {
        pthread_mutex_lock(&g_lock);
        if (g_st.active && g_st.ctx == ctx) {
            bool alive = g_st.bound;
            if (!alive && g_st.pbuf != None && real_glXMakeCurrent) {
                alive = real_glXMakeCurrent(dpy, g_st.pbuf, ctx) != False;
            }
            teardown_state(&g_st, alive);
            if (alive && real_glXMakeCurrent) {
                real_glXMakeCurrent(dpy, None, NULL);
            }
        }
        pthread_mutex_unlock(&g_lock);
    }
    if (real_glXDestroyContext) {
        real_glXDestroyContext(dpy, ctx);
    }
}

void glXSwapBuffers(Display *dpy, GLXDrawable drawable) {
    pthread_once(&g_init_once, init_shim_once);

    if (g_disable) {
        real_glXSwapBuffers(dpy, drawable);
        return;
    }

    pthread_mutex_lock(&g_lock);
    if (!g_st.active || !g_st.bound || g_st.dpy != dpy || g_st.win != (Window)drawable) {
        pthread_mutex_unlock(&g_lock);
        real_glXSwapBuffers(dpy, drawable);
        return;
    }

    uint32_t win_w = 0, win_h = 0;
    if (!query_window_geometry(dpy, g_st.win, &win_w, &win_h) || win_w == 0 || win_h == 0) {
        pthread_mutex_unlock(&g_lock);
        return;
    }

    uint32_t cur = g_st.cur;

    /* Ensure slot's previous Vulkan submission has finished before reusing cmd/sync */
    vkWaitForFences(g_st.device, 1, &g_st.vk_fence[cur], VK_TRUE, UINT64_MAX);
    vkResetFences(g_st.device, 1, &g_st.vk_fence[cur]);

    /* 1. GL signals sem_gl_done[cur] transitioning interop_tex[cur] -> TRANSFER_SRC */
    GLenum dst_layout = GL_LAYOUT_TRANSFER_SRC_EXT;
    real_glSignalSemaphoreEXT(g_st.gl_sem_gl_done[cur], 0, NULL, 1, &g_st.gl_tex[cur], &dst_layout);
    real_glFlush(); /* NEVER glFinish() */
    g_st.slot_in_use[cur] = true;

    /* 2. Acquire next swapchain image */
    uint32_t img_idx = 0;
    VkResult vr = vkAcquireNextImageKHR(
        g_st.device, g_st.swapchain, UINT64_MAX,
        g_st.vk_sem_image_avail[cur], VK_NULL_HANDLE, &img_idx
    );
    if (vr == VK_ERROR_OUT_OF_DATE_KHR) {
        vkDeviceWaitIdle(g_st.device);
        if (!create_swapchain(&g_st, win_w, win_h)) {
            pthread_mutex_unlock(&g_lock);
            return;
        }
        vr = vkAcquireNextImageKHR(
            g_st.device, g_st.swapchain, UINT64_MAX,
            g_st.vk_sem_image_avail[cur], VK_NULL_HANDLE, &img_idx
        );
    }
    if (vr != VK_SUCCESS && vr != VK_SUBOPTIMAL_KHR) {
        log_err("vkAcquireNextImageKHR failed (%d)", vr);
        g_st.vk_errors++;
        pthread_mutex_unlock(&g_lock);
        return;
    }

    /* 3. Record blit command buffer (Y-flip from GL bottom-left to Vulkan top-left) */
    VkCommandBuffer cmd = g_st.cmd[cur];
    vkResetCommandBuffer(cmd, 0);

    VkCommandBufferBeginInfo bi = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT
    };
    vkBeginCommandBuffer(cmd, &bi);

    VkImageMemoryBarrier sc_to_dst = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = 0,
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = g_st.sc_images[img_idx],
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
            { (int32_t)g_st.width, (int32_t)g_st.height, 1 }
        },
        .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .dstOffsets = {
            { 0, (int32_t)g_st.sc_height, 0 },
            { (int32_t)g_st.sc_width, 0, 1 }
        }
    };
    VkFilter filter = (g_st.width == g_st.sc_width && g_st.height == g_st.sc_height)
        ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    vkCmdBlitImage(
        cmd,
        g_st.interop_img[cur], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        g_st.sc_images[img_idx], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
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
            .image = g_st.sc_images[img_idx],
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
            .image = g_st.interop_img[cur],
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
        }
    };
    vkCmdPipelineBarrier(
        cmd,
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
        0, 0, NULL, 0, NULL, 2, post_barriers
    );

    vkEndCommandBuffer(cmd);

    /* 4. Submit blit waiting on GL + acquire, signaling vk_done + render_finished */
    VkSemaphore wait_sems[2] = { g_st.vk_sem_gl_done[cur], g_st.vk_sem_image_avail[cur] };
    VkPipelineStageFlags wait_stages[2] = {
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT
    };
    VkSemaphore sig_sems[2] = { g_st.vk_sem_vk_done[cur], g_st.vk_sem_render_finished[cur] };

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
    vr = vkQueueSubmit(g_st.queue, 1, &si, g_st.vk_fence[cur]);
    if (vr != VK_SUCCESS) {
        log_err("vkQueueSubmit failed (%d)", vr);
        g_st.vk_errors++;
        pthread_mutex_unlock(&g_lock);
        return;
    }

    /* 5. Present via Vulkan WSI */
    VkPresentInfoKHR pi = {
        .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &g_st.vk_sem_render_finished[cur],
        .swapchainCount = 1,
        .pSwapchains = &g_st.swapchain,
        .pImageIndices = &img_idx
    };
    VkResult pr = vkQueuePresentKHR(g_st.queue, &pi);
    if (pr == VK_SUCCESS || pr == VK_SUBOPTIMAL_KHR) {
        g_st.frames_presented++;
    } else if (pr != VK_ERROR_OUT_OF_DATE_KHR) {
        log_err("vkQueuePresentKHR failed (%d)", pr);
        g_st.vk_errors++;
    }

    /* 6. Advance ring slot, wait sem_vk_done if slot was previously used, rebind FBO */
    uint32_t next = (cur + 1) % SLOT_COUNT;
    g_st.cur = next;

    if (pr == VK_ERROR_OUT_OF_DATE_KHR || pr == VK_SUBOPTIMAL_KHR ||
        win_w != g_st.width || win_h != g_st.height) {
        recreate_all(&g_st, win_w, win_h);
    } else {
        if (g_st.slot_in_use[next]) {
            GLenum src_layout = GL_LAYOUT_COLOR_ATTACHMENT_EXT;
            real_glWaitSemaphoreEXT(g_st.gl_sem_vk_done[next], 0, NULL, 1, &g_st.gl_tex[next], &src_layout);
        }
        if (g_st.app_draw_fbo == 0) {
            real_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_st.gl_fbo[next]);
        }
        if (g_st.app_read_fbo == 0) {
            real_glBindFramebuffer(GL_READ_FRAMEBUFFER, g_st.gl_fbo[next]);
        }
    }

    pthread_mutex_unlock(&g_lock);
}

/* -------------------------------------------------------------------------- */
/* Exported GL FBO / buffer state hooks                                       */
/* -------------------------------------------------------------------------- */

static bool is_interop_fbo(GLuint fb) {
    if (fb == 0) return false;
    for (int i = 0; i < SLOT_COUNT; i++) {
        if (g_st.gl_fbo[i] == fb) return true;
    }
    return false;
}

static GLenum translate_default_buf(GLenum buf) {
    switch (buf) {
        case GL_BACK:
        case GL_FRONT:
        case GL_FRONT_AND_BACK:
        case GL_BACK_LEFT:
        case GL_FRONT_LEFT:
        case GL_LEFT:
            return GL_COLOR_ATTACHMENT0;
        default:
            return buf;
    }
}

void APIENTRY glBindFramebuffer(GLenum target, GLuint framebuffer) {
    pthread_once(&g_init_once, init_shim_once);
    resolve_gl_ext_procs();

    if (!g_disable && g_st.active && g_st.bound) {
        if (target == GL_FRAMEBUFFER) {
            g_st.app_draw_fbo = framebuffer;
            g_st.app_read_fbo = framebuffer;
        } else if (target == GL_DRAW_FRAMEBUFFER) {
            g_st.app_draw_fbo = framebuffer;
        } else if (target == GL_READ_FRAMEBUFFER) {
            g_st.app_read_fbo = framebuffer;
        }
        if (framebuffer == 0) {
            framebuffer = g_st.gl_fbo[g_st.cur];
        }
    }
    if (real_glBindFramebuffer) {
        real_glBindFramebuffer(target, framebuffer);
    }
}

void APIENTRY glBindFramebufferEXT(GLenum target, GLuint framebuffer) {
    pthread_once(&g_init_once, init_shim_once);
    resolve_gl_ext_procs();

    if (!g_disable && g_st.active && g_st.bound) {
        if (target == GL_FRAMEBUFFER) {
            g_st.app_draw_fbo = framebuffer;
            g_st.app_read_fbo = framebuffer;
        } else if (target == GL_DRAW_FRAMEBUFFER) {
            g_st.app_draw_fbo = framebuffer;
        } else if (target == GL_READ_FRAMEBUFFER) {
            g_st.app_read_fbo = framebuffer;
        }
        if (framebuffer == 0) {
            framebuffer = g_st.gl_fbo[g_st.cur];
        }
    }
    if (real_glBindFramebufferEXT) {
        real_glBindFramebufferEXT(target, framebuffer);
    } else if (real_glBindFramebuffer) {
        real_glBindFramebuffer(target, framebuffer);
    }
}

void APIENTRY glGetIntegerv(GLenum pname, GLint *data) {
    pthread_once(&g_init_once, init_shim_once);
    if (!real_glGetIntegerv) return;
    real_glGetIntegerv(pname, data);

    if (!g_disable && g_st.active && g_st.bound && data != NULL) {
        if (pname == GL_DRAW_FRAMEBUFFER_BINDING || pname == GL_READ_FRAMEBUFFER_BINDING) {
            if (is_interop_fbo((GLuint)(*data))) {
                *data = 0;
            }
        }
    }
}

void APIENTRY glDrawBuffer(GLenum buf) {
    pthread_once(&g_init_once, init_shim_once);
    if (!real_glDrawBuffer) return;
    if (!g_disable && g_st.active && g_st.bound && g_st.app_draw_fbo == 0) {
        buf = translate_default_buf(buf);
    }
    real_glDrawBuffer(buf);
}

void APIENTRY glDrawBuffers(GLsizei n, const GLenum *bufs) {
    pthread_once(&g_init_once, init_shim_once);
    resolve_gl_ext_procs();
    if (!real_glDrawBuffers) return;

    if (!g_disable && g_st.active && g_st.bound && g_st.app_draw_fbo == 0 && n > 0 && bufs != NULL) {
        GLenum stack_bufs[16];
        GLenum *tmp = (n <= 16) ? stack_bufs : (GLenum *)malloc((size_t)n * sizeof(GLenum));
        if (tmp) {
            for (GLsizei i = 0; i < n; i++) {
                tmp[i] = translate_default_buf(bufs[i]);
            }
            real_glDrawBuffers(n, tmp);
            if (tmp != stack_bufs) free(tmp);
            return;
        }
    }
    real_glDrawBuffers(n, bufs);
}

void APIENTRY glReadBuffer(GLenum mode) {
    pthread_once(&g_init_once, init_shim_once);
    if (!real_glReadBuffer) return;
    if (!g_disable && g_st.active && g_st.bound && g_st.app_read_fbo == 0) {
        mode = translate_default_buf(mode);
    }
    real_glReadBuffer(mode);
}

/* -------------------------------------------------------------------------- */
/* glXGetProcAddress / glXGetProcAddressARB hook                              */
/* -------------------------------------------------------------------------- */

static __GLXextFuncPtr lookup_hook(const char *name) {
    if (!name) return NULL;
    if (strcmp(name, "glXMakeCurrent") == 0)         return (__GLXextFuncPtr)glXMakeCurrent;
    if (strcmp(name, "glXMakeContextCurrent") == 0)  return (__GLXextFuncPtr)glXMakeContextCurrent;
    if (strcmp(name, "glXSwapBuffers") == 0)         return (__GLXextFuncPtr)glXSwapBuffers;
    if (strcmp(name, "glXDestroyContext") == 0)      return (__GLXextFuncPtr)glXDestroyContext;
    if (strcmp(name, "glXGetProcAddress") == 0)      return (__GLXextFuncPtr)glXGetProcAddress;
    if (strcmp(name, "glXGetProcAddressARB") == 0)   return (__GLXextFuncPtr)glXGetProcAddressARB;
    if (strcmp(name, "glBindFramebuffer") == 0)      return (__GLXextFuncPtr)glBindFramebuffer;
    if (strcmp(name, "glBindFramebufferEXT") == 0)   return (__GLXextFuncPtr)glBindFramebufferEXT;
    if (strcmp(name, "glGetIntegerv") == 0)          return (__GLXextFuncPtr)glGetIntegerv;
    if (strcmp(name, "glDrawBuffer") == 0)           return (__GLXextFuncPtr)glDrawBuffer;
    if (strcmp(name, "glDrawBuffers") == 0)          return (__GLXextFuncPtr)glDrawBuffers;
    if (strcmp(name, "glReadBuffer") == 0)           return (__GLXextFuncPtr)glReadBuffer;
    return NULL;
}

__GLXextFuncPtr glXGetProcAddress(const GLubyte *procName) {
    pthread_once(&g_init_once, init_shim_once);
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
    if (!g_disable) {
        __GLXextFuncPtr hook = lookup_hook((const char *)procName);
        if (hook) return hook;
    }
    if (real_glXGetProcAddressARB) return real_glXGetProcAddressARB(procName);
    if (real_glXGetProcAddress) return real_glXGetProcAddress(procName);
    return NULL;
}
