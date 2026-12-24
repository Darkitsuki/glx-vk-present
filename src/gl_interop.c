#include "internal.h"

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
static PFNGLGETSTRINGIPROC                             real_glGetStringi;

static PFNGLCREATEMEMORYOBJECTSEXTPROC      real_glCreateMemoryObjectsEXT;
static PFNGLDELETEMEMORYOBJECTSEXTPROC      real_glDeleteMemoryObjectsEXT;
static PFNGLMEMORYOBJECTPARAMETERIVEXTPROC  real_glMemoryObjectParameterivEXT;
static PFNGLIMPORTMEMORYFDEXTPROC           real_glImportMemoryFdEXT;
static PFNGLTEXTURESTORAGEMEM2DEXTPROC      real_glTextureStorageMem2DEXT;
static PFNGLTEXSTORAGEMEM2DEXTPROC          real_glTexStorageMem2DEXT;
static PFNGLGENSEMAPHORESEXTPROC            real_glGenSemaphoresEXT;
static PFNGLDELETESEMAPHORESEXTPROC         real_glDeleteSemaphoresEXT;
static PFNGLIMPORTSEMAPHOREFDEXTPROC        real_glImportSemaphoreFdEXT;
SHIM_INTERNAL PFNGLSIGNALSEMAPHOREEXTPROC          real_glSignalSemaphoreEXT;
SHIM_INTERNAL PFNGLWAITSEMAPHOREEXTPROC            real_glWaitSemaphoreEXT;
SHIM_INTERNAL PFNGLGETUNSIGNEDBYTEI_VEXTPROC       real_glGetUnsignedBytei_vEXT;

static int g_gl_ext_resolved = 0;
static pthread_mutex_t g_ext_proc_lock = PTHREAD_MUTEX_INITIALIZER;

SHIM_INTERNAL void resolve_gl_ext_procs(void) {
    if (__atomic_load_n(&g_gl_ext_resolved, __ATOMIC_ACQUIRE)) return;
    pthread_mutex_lock(&g_ext_proc_lock);
    if (!__atomic_load_n(&g_gl_ext_resolved, __ATOMIC_RELAXED)) {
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
        real_glGetStringi                             = (PFNGLGETSTRINGIPROC)resolve_gl_sym("glGetStringi");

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
        __atomic_store_n(&g_gl_ext_resolved, 1, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&g_ext_proc_lock);
}


SHIM_INTERNAL void destroy_context_gl_interop(ContextEntry *ce, bool ctx_is_current) {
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

SHIM_INTERNAL void bind_logical_fbos_for_context(ContextEntry *ce, const WindowSurface *surf) {
    if (!real_glBindFramebuffer) return;
    uint32_t cur = surf_load_cur(surf);
    GLuint draw_target = ce->logical_draw_fbo ? ce->logical_draw_fbo : ce->gl_fbo[cur];
    GLuint read_target = ce->logical_read_fbo ? ce->logical_read_fbo : ce->gl_fbo[cur];
    real_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw_target);
    real_glBindFramebuffer(GL_READ_FRAMEBUFFER, read_target);
}

static bool ext_token_in_list(const char *exts, const char *name) {
    if (!exts || !name || name[0] == '\0') return false;
    size_t len = strlen(name);
    const char *p = exts;
    while ((p = strstr(p, name)) != NULL) {
        bool start_ok = (p == exts || p[-1] == ' ');
        bool end_ok = (p[len] == '\0' || p[len] == ' ');
        if (start_ok && end_ok) return true;
        p += len;
    }
    return false;
}

static bool has_gl_extension(const char *name) {
    if (!name || !real_glGetString) return false;
    const char *ver = (const char *)real_glGetString(GL_VERSION);
    int major = ver ? atoi(ver) : 0;
    if (major >= 3 && real_glGetIntegerv && real_glGetStringi) {
        GLint num_exts = 0;
        real_glGetIntegerv(GL_NUM_EXTENSIONS, &num_exts);
        for (GLint i = 0; i < num_exts; i++) {
            const char *ext = (const char *)real_glGetStringi(GL_EXTENSIONS, (GLuint)i);
            if (ext && strcmp(ext, name) == 0) return true;
        }
        return false;
    }
    const char *exts = (const char *)real_glGetString(GL_EXTENSIONS);
    return ext_token_in_list(exts, name);
}

SHIM_INTERNAL bool sync_context_interop(ContextEntry *ce, WindowSurface *surf) {
    if (!real_glGetIntegerv || !real_glGenTextures ||
        !real_glBindTexture || !real_glTexParameteri ||
        !real_glCreateMemoryObjectsEXT || !real_glImportMemoryFdEXT ||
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

    static const char *const req_exts[] = {
        "GL_EXT_memory_object",
        "GL_EXT_memory_object_fd",
        "GL_EXT_semaphore",
        "GL_EXT_semaphore_fd"
    };
    for (size_t i = 0; i < sizeof(req_exts) / sizeof(req_exts[0]); i++) {
        if (!has_gl_extension(req_exts[i])) {
            log_err("required GL interop extension missing: %s", req_exts[i]);
            return false;
        }
    }

    if (ce->has_gl_interop) {
        destroy_context_gl_interop(ce, true);
    }

    GLint prev_tex = 0, prev_rbo = 0;
    real_glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
    real_glGetIntegerv(GL_RENDERBUFFER_BINDING, &prev_rbo);

    memset(ce->gl_mem, 0, sizeof(ce->gl_mem));
    memset(ce->gl_tex, 0, sizeof(ce->gl_tex));
    memset(ce->gl_rbo, 0, sizeof(ce->gl_rbo));
    memset(ce->gl_fbo, 0, sizeof(ce->gl_fbo));
    memset(ce->gl_sem_gl_done, 0, sizeof(ce->gl_sem_gl_done));
    memset(ce->gl_sem_vk_done, 0, sizeof(ce->gl_sem_vk_done));

    GLsizei n_slots = (GLsizei)g_slot_count;
    real_glCreateMemoryObjectsEXT(n_slots, ce->gl_mem);
    real_glGenTextures(n_slots, ce->gl_tex);
    real_glGenRenderbuffers(n_slots, ce->gl_rbo);
    real_glGenFramebuffers(n_slots, ce->gl_fbo);
    real_glGenSemaphoresEXT(n_slots, ce->gl_sem_gl_done);
    real_glGenSemaphoresEXT(n_slots, ce->gl_sem_vk_done);
    ce->has_gl_interop = true;

    for (uint32_t i = 0; i < g_slot_count; i++) {
        if (ce->gl_mem[i] == 0 || ce->gl_tex[i] == 0 || ce->gl_rbo[i] == 0 ||
            ce->gl_fbo[i] == 0 || ce->gl_sem_gl_done[i] == 0 || ce->gl_sem_vk_done[i] == 0) {
            log_err("failed to allocate GL interop object handles (slot %u: mem=%u tex=%u rbo=%u fbo=%u sem_gl=%u sem_vk=%u)",
                    i, ce->gl_mem[i], ce->gl_tex[i], ce->gl_rbo[i], ce->gl_fbo[i],
                    ce->gl_sem_gl_done[i], ce->gl_sem_vk_done[i]);
            surf_inc_gl_errors(surf);
            goto fail;
        }
    }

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
        if (g_check_gl_errors && real_glGetError) {
            GLenum ge = real_glGetError();
            if (ge != GL_NO_ERROR) {
                log_err("glImportMemoryFdEXT(slot %d) GL error 0x%x", i, ge);
                surf_inc_gl_errors(surf);
                goto fail;
            }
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
        if (g_check_gl_errors && real_glGetError) {
            GLenum ge = real_glGetError();
            if (ge != GL_NO_ERROR) {
                log_err("glTextureStorageMem2DEXT(slot %d) GL error 0x%x", i, ge);
                surf_inc_gl_errors(surf);
                goto fail;
            }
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
            surf_inc_gl_errors(surf);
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

        if (g_check_gl_errors && real_glGetError) {
            GLenum ge = real_glGetError();
            if (ge != GL_NO_ERROR) {
                log_err("glImportSemaphoreFdEXT(slot %d) GL error 0x%x", i, ge);
                surf_inc_gl_errors(surf);
                goto fail;
            }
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


SHIM_INTERNAL void restore_native_gl_state(const ContextEntry *ce) {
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
    if (!g_disable && ce && ce->has_gl_interop && surf && surf_is_initialized(surf) && !surf_is_shim_disabled(surf)) {
        if (target == GL_FRAMEBUFFER) {
            ce->logical_draw_fbo = framebuffer;
            ce->logical_read_fbo = framebuffer;
        } else if (target == GL_DRAW_FRAMEBUFFER) {
            ce->logical_draw_fbo = framebuffer;
        } else if (target == GL_READ_FRAMEBUFFER) {
            ce->logical_read_fbo = framebuffer;
        }
        if (framebuffer == 0) {
            framebuffer = ce->gl_fbo[surf_load_cur(surf)];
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
    if (!g_disable && ce && ce->has_gl_interop && surf && surf_is_initialized(surf) && !surf_is_shim_disabled(surf) && data != NULL) {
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
    if (!g_disable && ce && ce->has_gl_interop && surf && surf_is_initialized(surf) && !surf_is_shim_disabled(surf) && ce->logical_draw_fbo == 0) {
        ce->logical_draw_buf = buf;
        buf = translate_default_buf(buf);
    }
    real_glDrawBuffer(buf);
}

static void draw_buffers_common(GLsizei n, const GLenum *bufs, PFNGLDRAWBUFFERSPROC fn) {
    if (!fn) return;
    ContextEntry *ce = tls_ctx;
    WindowSurface *surf = tls_draw_surf;
    if (!g_disable && ce && ce->has_gl_interop && surf && surf_is_initialized(surf) && !surf_is_shim_disabled(surf) && ce->logical_draw_fbo == 0 && n > 0 && bufs != NULL) {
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
    if (!g_disable && ce && ce->has_gl_interop && surf && surf_is_initialized(surf) && !surf_is_shim_disabled(surf) && ce->logical_read_fbo == 0) {
        ce->logical_read_buf = mode;
        mode = translate_default_buf(mode);
    }
    real_glReadBuffer(mode);
}

static GLenum remap_fbo0_attachment_if_needed(GLenum target, GLenum attachment) {
    ContextEntry *ce = tls_ctx;
    WindowSurface *surf = tls_draw_surf;
    if (!g_disable && ce && ce->has_gl_interop && surf && surf_is_initialized(surf) && !surf_is_shim_disabled(surf)) {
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

