#include "internal.h"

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

SHIM_INTERNAL PFN_glGetIntegerv           real_glGetIntegerv;
SHIM_INTERNAL PFN_glDrawBuffer            real_glDrawBuffer;
SHIM_INTERNAL PFN_glReadBuffer            real_glReadBuffer;
static PFN_glViewport              real_glViewport;
static PFN_glScissor               real_glScissor;
static PFN_glFlush                 real_glFlush;
SHIM_INTERNAL PFN_glGetError              real_glGetError;
SHIM_INTERNAL PFN_glGetString             real_glGetString;
SHIM_INTERNAL PFN_glGenTextures           real_glGenTextures;
SHIM_INTERNAL PFN_glDeleteTextures        real_glDeleteTextures;
SHIM_INTERNAL PFN_glBindTexture           real_glBindTexture;
SHIM_INTERNAL PFN_glTexParameteri         real_glTexParameteri;

static PFN_dlsym g_real_dlsym = NULL;
static void *g_dlopen_gl_handle = NULL;
SHIM_INTERNAL _Thread_local int tls_in_dlsym = 0;

static ContextEntry           g_contexts[MAX_CONTEXTS];
static LoggedPassthroughEntry g_logged_pass[MAX_LOGGED_PASS];
static int                    g_logged_pass_count = 0;

SHIM_INTERNAL _Thread_local ContextEntry  *tls_ctx = NULL;
static _Thread_local ContextEntry         *tls_active_ce = NULL;
SHIM_INTERNAL _Thread_local WindowSurface *tls_draw_surf = NULL;
SHIM_INTERNAL _Thread_local WindowSurface *tls_read_surf = NULL;
static _Thread_local GLXDrawable           tls_draw_drawable = None;
static _Thread_local GLXDrawable           tls_read_drawable = None;

static PFN_dlsym get_real_dlsym(void) {
    PFN_dlsym fn = __atomic_load_n(&g_real_dlsym, __ATOMIC_ACQUIRE);
    if (fn) return fn;
    fn = (PFN_dlsym)dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.34");
    if (!fn) fn = (PFN_dlsym)dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.2.5");
    if (!fn) fn = (PFN_dlsym)dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.0");
    __atomic_store_n(&g_real_dlsym, fn, __ATOMIC_RELEASE);
    return fn;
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

SHIM_INTERNAL void *resolve_gl_sym(const char *name) {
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

SHIM_INTERNAL void init_shim_once(void) {
    init_config_once();
    resolve_core_syms();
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

static bool surface_has_other_current_ctx_locked(const WindowSurface *surf,
                                                 const ContextEntry *ce) {
    if (!surf) return false;
    pthread_t self = pthread_self();
    for (int i = 0; i < MAX_CONTEXTS; i++) {
        const ContextEntry *other = &g_contexts[i];
        if (other != ce && other->in_use && other->is_current &&
            other->surf == surf && !pthread_equal(other->owner_tid, self)) {
            return true;
        }
    }
    return false;
}

/* -------------------------------------------------------------------------- */
/* X11 helpers                                                                */
/* -------------------------------------------------------------------------- */

static pthread_mutex_t g_xerr_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_x_error_occurred = 0;

static int temp_x_error_handler(Display *dpy, XErrorEvent *ev) {
    (void)dpy;
    (void)ev;
    g_x_error_occurred = 1;
    return 0;
}

static bool query_x11_window(Display *dpy, GLXDrawable draw, XWindowAttributes *out_wa) {
    if (!dpy || draw == None) return false;
    pthread_mutex_lock(&g_xerr_lock);
    g_x_error_occurred = 0;
    int (*old_handler)(Display *, XErrorEvent *) = XSetErrorHandler(temp_x_error_handler);
    Status st = XGetWindowAttributes(dpy, (Window)draw, out_wa);
    XSync(dpy, False);
    XSetErrorHandler(old_handler);
    bool ok = (st != 0 && !g_x_error_occurred);
    pthread_mutex_unlock(&g_xerr_lock);
    return ok;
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


__attribute__((destructor))
static void shim_destructor(void) {
    pthread_mutex_lock(&g_registry_lock);
    for (int i = 0; i < MAX_SURFACES; i++) {
        WindowSurface *s = &g_surfaces[i];
        surf_lock(s);
        if (s->in_use && surf_is_initialized(s) && !s->logged_teardown) {
            log_msg("exit summary (win=0x%lx): frames_presented=%lu present_mode=%s resizes=%lu mode_switches=%lu gl_errors=%lu vk_errors=%lu",
                    (unsigned long)s->win,
                    (unsigned long)s->frames_presented,
                    present_mode_str(s->present_mode),
                    (unsigned long)s->resize_count,
                    (unsigned long)s->mode_switches,
                    (unsigned long)surf_load_gl_errors(s),
                    (unsigned long)s->vk_errors);
            s->logged_teardown = true;
        }
        surf_unlock(s);
    }
    pthread_mutex_unlock(&g_registry_lock);
    log_close();
}


static void clear_tls_bindings(void) {
    tls_ctx = NULL;
    tls_draw_surf = NULL;
    tls_read_surf = NULL;
    tls_draw_drawable = None;
    tls_read_drawable = None;
}

/* Complete teardown of a surface already marked tearing_down=true under g_registry_lock.
 * Must be called with NO locks held. */
static void finish_teardown_surface(WindowSurface *surf) {
    if (!surf) return;
    surf_lock(surf);
    teardown_surface_vk_locked(surf);
    surf_unlock(surf);

    pthread_mutex_lock(&g_registry_lock);
    memset(surf, 0, sizeof(*surf));
    pthread_mutex_unlock(&g_registry_lock);
}

/* Release one ref_count pin on surf and tear down if unreferenced.
 * Must be called with NO locks held. */
static void release_surface_pin(WindowSurface *surf, bool force_free_disabled) {
    if (!surf) return;
    WindowSurface *to_destroy = NULL;
    pthread_mutex_lock(&g_registry_lock);
    if (surf->ref_count > 0) {
        surf->ref_count--;
    }
    if (surf->ref_count <= 0 && !surf->tearing_down &&
        (!surf_is_shim_disabled(surf) || force_free_disabled)) {
        surf->tearing_down = true;
        to_destroy = surf;
    }
    pthread_mutex_unlock(&g_registry_lock);
    if (to_destroy) {
        finish_teardown_surface(to_destroy);
    }
}

/* Finalize a deferred-destroy ContextEntry already snapshotted & cleared from g_contexts[].
 * Must be called with NO locks held (strict lock order g_registry_lock -> surf_lock). */
static void finalize_deferred_context_unlocked(Display *dpy, ContextEntry *local_ce) {
    if (!local_ce || !local_ce->in_use) return;
    WindowSurface *surf = local_ce->surf;
    if (surf) {
        surf_lock(surf);
        if (surf->device != VK_NULL_HANDLE) {
            vkDeviceWaitIdle(surf->device);
        }
        if (surf->last_ctx == local_ce->ctx) {
            surf->last_ctx = NULL;
        }
        surf_unlock(surf);
    }
    if (local_ce->has_gl_interop) {
        /* Only reached in the mid-unbind race where the driver already destroyed ctx. */
        destroy_context_gl_interop(local_ce, false);
    }
    if (local_ce->pbuf != None && real_glXDestroyPbuffer) {
        Display *pdpy = local_ce->dpy ? local_ce->dpy : dpy;
        real_glXDestroyPbuffer(pdpy, local_ce->pbuf);
    }
    if (surf) {
        release_surface_pin(surf, false);
    }
    if (!local_ce->driver_destroyed && local_ce->ctx != NULL && real_glXDestroyContext) {
        real_glXDestroyContext(local_ce->dpy ? local_ce->dpy : dpy, local_ce->ctx);
    }
}

/* If this thread is about to leave a context marked destroy_pending, delete its GL interop
 * objects while the context is still bound & alive on this thread. Called with NO locks held.
 * Returns true iff GL interop was actually torn down (and must be rolled back if MakeCurrent fails). */
static bool prepare_leave_current_context_unlocked(ContextEntry *prev_ce, GLXContext new_ctx) {
    if (!prev_ce) return false;
    bool leaving_pending = false;
    pthread_mutex_lock(&g_registry_lock);
    if (prev_ce->in_use && prev_ce->ctx != new_ctx && prev_ce->destroy_pending) {
        leaving_pending = true;
    }
    pthread_mutex_unlock(&g_registry_lock);
    if (leaving_pending && prev_ce->has_gl_interop) {
        destroy_context_gl_interop(prev_ce, true);
        return true;
    }
    return false;
}

static void rollback_failed_leave_context_unlocked(Display *dpy, ContextEntry *prev_ce);

/* Commit per-thread current ownership after real_glXMakeCurrent succeeds, and finalize
 * any previously-bound context whose destruction was deferred. Called with NO locks held. */
static void commit_context_switch_unlocked(Display *dpy, ContextEntry *prev_ce,
                                           ContextEntry *new_ce, GLXContext new_ctx) {
    ContextEntry deferred_ce;
    bool has_deferred = false;
    ContextEntry *active_ce = NULL;

    pthread_mutex_lock(&g_registry_lock);
    if (prev_ce && prev_ce->in_use && prev_ce->ctx != new_ctx) {
        prev_ce->is_current = false;
        if (prev_ce->destroy_pending) {
            deferred_ce = *prev_ce;
            memset(prev_ce, 0, sizeof(*prev_ce));
            has_deferred = true;
        }
    }

    if (new_ctx != NULL) {
        ContextEntry *target_ce = new_ce ? new_ce : find_context_locked(new_ctx);
        if (target_ce && target_ce->in_use) {
            target_ce->is_current = true;
            target_ce->owner_tid = pthread_self();
            active_ce = target_ce;
        }
    }
    pthread_mutex_unlock(&g_registry_lock);

    tls_active_ce = active_ce;

    if (has_deferred) {
        finalize_deferred_context_unlocked(dpy, &deferred_ce);
    }
}

/* Rebind context directly to the real X11 drawable with NO locks held. */
static Bool fallback_rebind_native_unlocked(Display *dpy, GLXDrawable draw, GLXDrawable read,
                                            GLXContext ctx, const ContextEntry *ce,
                                            bool use_context_current,
                                            const SavedGlxBinding *prev_binding) {
    ContextEntry *prev_active = prev_binding ? prev_binding->tls_active_ce : tls_active_ce;
    Bool res = use_context_current
        ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
        : real_glXMakeCurrent(dpy, draw, ctx);
    if (res) {
        clear_tls_bindings();
        restore_native_gl_state(ce);
        commit_context_switch_unlocked(dpy, prev_active, (ContextEntry *)ce, ctx);
        return True;
    }

    /* Native rebind also failed: never leave ctx stranded on ce->pbuf. */
    if (prev_binding && prev_binding->ctx != NULL) {
        Display *pdpy = prev_binding->dpy ? prev_binding->dpy : dpy;
        Bool restored = (prev_binding->draw != prev_binding->read && real_glXMakeContextCurrent)
            ? real_glXMakeContextCurrent(pdpy, prev_binding->draw, prev_binding->read, prev_binding->ctx)
            : (real_glXMakeCurrent ? real_glXMakeCurrent(pdpy, prev_binding->draw, prev_binding->ctx) : False);
        if (restored) {
            if (prev_binding->tls_draw_surf == NULL ||
                (surf_is_initialized(prev_binding->tls_draw_surf) && !surf_is_shim_disabled(prev_binding->tls_draw_surf))) {
                tls_ctx = prev_binding->tls_ctx;
                tls_draw_surf = prev_binding->tls_draw_surf;
                tls_read_surf = prev_binding->tls_read_surf;
                tls_draw_drawable = prev_binding->tls_draw_drawable;
                tls_read_drawable = prev_binding->tls_read_drawable;
            } else {
                clear_tls_bindings();
            }
            tls_active_ce = prev_binding->tls_active_ce;
            if (prev_binding->tls_ctx != NULL && !prev_binding->tls_ctx->has_gl_interop &&
                prev_binding->tls_draw_surf != NULL &&
                surf_is_initialized(prev_binding->tls_draw_surf) && !surf_is_shim_disabled(prev_binding->tls_draw_surf)) {
                rollback_failed_leave_context_unlocked(pdpy, prev_binding->tls_active_ce);
            }
        } else {
            if (real_glXMakeCurrent) real_glXMakeCurrent(dpy, None, NULL);
            clear_tls_bindings();
            commit_context_switch_unlocked(dpy, prev_active, NULL, NULL);
        }
    } else {
        if (real_glXMakeCurrent) real_glXMakeCurrent(dpy, None, NULL);
        clear_tls_bindings();
        commit_context_switch_unlocked(dpy, prev_active, NULL, NULL);
    }
    return False;
}

/* Transactional rollback: if prepare_leave_current_context_unlocked() tore down prev_ce's
 * GL interop before real_glXMakeCurrent() and that driver call returned False, prev_ce is
 * still current on this thread. Recreate a fresh interop ring and re-sync GL interop so
 * prev_ce remains fully functional until a subsequent unbind/switch succeeds.
 * Must be called with NO locks held (preserves strict g_registry_lock -> surf_lock order). */
static void rollback_failed_leave_context_unlocked(Display *dpy, ContextEntry *prev_ce) {
    if (!prev_ce || prev_ce != tls_active_ce) return;

    WindowSurface *surf = NULL;
    pthread_mutex_lock(&g_registry_lock);
    if (prev_ce->in_use && prev_ce->is_current && prev_ce->surf != NULL) {
        surf = prev_ce->surf;
    }
    pthread_mutex_unlock(&g_registry_lock);
    if (!surf) return;

    bool need_native_fallback = false;
    Window fallback_win = None;
    surf_lock(surf);
    fallback_win = surf->win;
    if (surf_is_initialized(surf) && !surf_is_shim_disabled(surf)) {
        if (surf->device != VK_NULL_HANDLE) {
            vkDeviceWaitIdle(surf->device);
        }
        destroy_vk_interop_ring(surf);
        if (!create_vk_interop_ring(surf, surf->sc_width, surf->sc_height) ||
            !sync_context_interop(prev_ce, surf)) {
            log_err("rollback_failed_leave_context: interop restore failed (win=0x%lx); falling back to native GLX",
                    (unsigned long)surf->win);
            if (prev_ce->has_gl_interop) {
                destroy_context_gl_interop(prev_ce, true);
            }
            if (surf->last_ctx == prev_ce->ctx) {
                surf->last_ctx = NULL;
            }
            surf_set_shim_disabled(surf, true);
            teardown_surface_vk_locked(surf);
            need_native_fallback = true;
        } else {
            tls_ctx = prev_ce;
            tls_draw_surf = surf;
            tls_read_surf = surf;
            log_msg("rolled back failed leave for destroy_pending ctx %p on win=0x%lx (gen=%lu)",
                    (void *)prev_ce->ctx, (unsigned long)surf->win, (unsigned long)surf->interop_gen);
        }
    }
    surf_unlock(surf);

    if (need_native_fallback) {
        pthread_mutex_lock(&g_registry_lock);
        if (prev_ce->surf == surf) {
            if (surf->ref_count > 0) surf->ref_count--;
            prev_ce->surf = NULL;
        }
        pthread_mutex_unlock(&g_registry_lock);

        GLXDrawable draw_d = (tls_draw_drawable != None) ? tls_draw_drawable : (GLXDrawable)fallback_win;
        GLXDrawable read_d = (tls_read_drawable != None) ? tls_read_drawable : draw_d;
        fallback_rebind_native_unlocked(
            dpy, draw_d, read_d, prev_ce->ctx, prev_ce, draw_d != read_d, NULL
        );
    }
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

    ContextEntry *prev_ce = tls_active_ce;

    /* Unbinding current context on this thread: never tear down WindowSurface! */
    if (ctx == NULL || draw == None) {
        bool prepared_leave = prepare_leave_current_context_unlocked(prev_ce, NULL);
        Bool res;
        if (prepared_leave && FAULT_HIT(FP_UNBIND_MAKECURRENT_FAIL)) {
            log_err("[fault-inject] forcing glXMakeCurrent(None) failure for destroy_pending context");
            res = False;
        } else {
            res = use_context_current
                ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
                : real_glXMakeCurrent(dpy, draw, ctx);
        }
        if (res) {
            clear_tls_bindings();
            commit_context_switch_unlocked(dpy, prev_ce, NULL, NULL);
        } else if (prepared_leave) {
            rollback_failed_leave_context_unlocked(dpy, prev_ce);
        }
        return res;
    }

    /* Resolve GLX 1.3 GLXWindow -> underlying X11 Window under brief registry lock */
    bool draw_mapped = false;
    bool read_mapped = false;
    pthread_mutex_lock(&g_registry_lock);
    Window x11_draw = resolve_x11_window_locked(dpy, draw, &draw_mapped);
    Window x11_read = resolve_x11_window_locked(dpy, read, &read_mapped);
    pthread_mutex_unlock(&g_registry_lock);
    bool draw_eq_read = (draw == read) || (x11_draw == x11_read);

    /* Only intercept when draw == read and resolved drawable is a real X11 Window */
    XWindowAttributes wa;
    bool is_x11_win = draw_eq_read && query_x11_window(dpy, (GLXDrawable)x11_draw, &wa);
    if (!is_x11_win) {
        pthread_mutex_lock(&g_registry_lock);
        bool do_log = should_log_passthrough_locked(draw, read);
        pthread_mutex_unlock(&g_registry_lock);
        if (do_log) {
            log_msg("make_current passthrough: draw=0x%lx (glxwin_mapped=%s -> x11=0x%lx) read=0x%lx (glxwin_mapped=%s -> x11=0x%lx) draw_eq_read=%s",
                    (unsigned long)draw, draw_mapped ? "yes" : "no", (unsigned long)x11_draw,
                    (unsigned long)read, read_mapped ? "yes" : "no", (unsigned long)x11_read,
                    draw_eq_read ? "yes" : "no");
        }
        bool prepared_leave = prepare_leave_current_context_unlocked(prev_ce, ctx);
        Bool res = use_context_current
            ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
            : real_glXMakeCurrent(dpy, draw, ctx);
        if (res) {
            clear_tls_bindings();
            commit_context_switch_unlocked(dpy, prev_ce, NULL, ctx);
        } else if (prepared_leave) {
            rollback_failed_leave_context_unlocked(dpy, prev_ce);
        }
        return res;
    }

    Window win = x11_draw;
    if (draw_mapped) {
        log_msg("make_current resolved GLXWindow 0x%lx -> X11 Window 0x%lx",
                (unsigned long)draw, (unsigned long)win);
    }

    /* Check shim_disabled and find/allocate ContextEntry under brief registry lock */
    pthread_mutex_lock(&g_registry_lock);
    WindowSurface *existing_surf = find_surface_locked(dpy, win);
    if (existing_surf && surf_is_shim_disabled(existing_surf)) {
        surf_lock(existing_surf);
        if (existing_surf->last_ctx == ctx) {
            existing_surf->last_ctx = NULL;
        }
        surf_unlock(existing_surf);
        pthread_mutex_unlock(&g_registry_lock);

        bool prepared_leave = prepare_leave_current_context_unlocked(prev_ce, ctx);
        Bool res = use_context_current
            ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
            : real_glXMakeCurrent(dpy, draw, ctx);
        if (res) {
            clear_tls_bindings();
            pthread_mutex_lock(&g_registry_lock);
            ContextEntry *existing_ce = find_context_locked(ctx);
            if (existing_ce && existing_ce->in_use && existing_ce->surf == existing_surf) {
                if (existing_surf->ref_count > 0) {
                    existing_surf->ref_count--;
                }
                existing_ce->surf = NULL;
            }
            pthread_mutex_unlock(&g_registry_lock);
            if (existing_ce) {
                if (existing_ce->has_gl_interop) {
                    destroy_context_gl_interop(existing_ce, true);
                }
                restore_native_gl_state(existing_ce);
            }
            commit_context_switch_unlocked(dpy, prev_ce, existing_ce, ctx);
        } else if (prepared_leave) {
            rollback_failed_leave_context_unlocked(dpy, prev_ce);
        }
        return res;
    }

    bool created_ce = false;
    ContextEntry *ce = find_context_locked(ctx);
    if (!ce) {
        ce = alloc_context_locked(dpy, ctx);
        if (!ce) {
            pthread_mutex_unlock(&g_registry_lock);
            log_err("context table full; falling back to native GLX");
            bool prepared_leave = prepare_leave_current_context_unlocked(prev_ce, ctx);
            Bool res = use_context_current
                ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
                : real_glXMakeCurrent(dpy, draw, ctx);
            if (res) {
                clear_tls_bindings();
                commit_context_switch_unlocked(dpy, prev_ce, NULL, ctx);
            } else if (prepared_leave) {
                rollback_failed_leave_context_unlocked(dpy, prev_ce);
            }
            return res;
        }
        created_ce = true;
    }
    GLXPbuffer pbuf = ce->pbuf;
    pthread_mutex_unlock(&g_registry_lock);

    int screen = wa.screen ? XScreenNumberOfScreen(wa.screen) : DefaultScreen(dpy);
    uint32_t win_w = wa.width > 0 ? (uint32_t)wa.width : 1;
    uint32_t win_h = wa.height > 0 ? (uint32_t)wa.height : 1;

    /* Create compatible 1x1 pbuffer outside g_registry_lock */
    if (pbuf == None) {
        GLXPbuffer new_pbuf = create_compat_pbuffer(dpy, screen, ctx);
        GLXPbuffer dup_pbuf = None;
        bool slot_lost = false;
        pthread_mutex_lock(&g_registry_lock);
        if (new_pbuf == None) {
            if (created_ce && ce->in_use && ce->ctx == ctx && ce->pbuf == None) {
                memset(ce, 0, sizeof(*ce));
            }
            pthread_mutex_unlock(&g_registry_lock);
            bool prepared_leave = prepare_leave_current_context_unlocked(prev_ce, ctx);
            Bool res = use_context_current
                ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
                : real_glXMakeCurrent(dpy, draw, ctx);
            if (res) {
                clear_tls_bindings();
                commit_context_switch_unlocked(dpy, prev_ce, NULL, ctx);
            } else if (prepared_leave) {
                rollback_failed_leave_context_unlocked(dpy, prev_ce);
            }
            return res;
        }
        if (ce->in_use && ce->ctx == ctx) {
            if (ce->pbuf == None) {
                ce->pbuf = new_pbuf;
                pbuf = new_pbuf;
            } else {
                dup_pbuf = new_pbuf;
                pbuf = ce->pbuf;
            }
        } else {
            dup_pbuf = new_pbuf;
            slot_lost = true;
        }
        pthread_mutex_unlock(&g_registry_lock);

        if (dup_pbuf != None && real_glXDestroyPbuffer) {
            real_glXDestroyPbuffer(dpy, dup_pbuf);
        }
        if (slot_lost) {
            bool prepared_leave = prepare_leave_current_context_unlocked(prev_ce, ctx);
            Bool res = use_context_current
                ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
                : real_glXMakeCurrent(dpy, draw, ctx);
            if (res) {
                clear_tls_bindings();
                commit_context_switch_unlocked(dpy, prev_ce, NULL, ctx);
            } else if (prepared_leave) {
                rollback_failed_leave_context_unlocked(dpy, prev_ce);
            }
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
        .tls_active_ce = prev_ce,
        .tls_draw_surf = tls_draw_surf,
        .tls_read_surf = tls_read_surf,
        .tls_draw_drawable = tls_draw_drawable,
        .tls_read_drawable = tls_read_drawable
    };

    bool prepared_leave = prepare_leave_current_context_unlocked(prev_ce, ctx);

    bool target_busy = false;
    bool target_lost = false;
    pthread_mutex_lock(&g_registry_lock);
    if (!ce->in_use || ce->ctx != ctx) {
        target_lost = true;
    } else if (ce->is_current && !pthread_equal(ce->owner_tid, pthread_self())) {
        target_busy = true;
    }
    pthread_mutex_unlock(&g_registry_lock);
    if (target_busy) {
        log_err("glXMakeCurrent: target context %p is already current on another thread", (void *)ctx);
        if (prepared_leave) {
            rollback_failed_leave_context_unlocked(dpy, prev_ce);
        }
        return False;
    }
    if (target_lost) {
        Bool res = use_context_current
            ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
            : real_glXMakeCurrent(dpy, draw, ctx);
        if (res) {
            clear_tls_bindings();
            commit_context_switch_unlocked(dpy, prev_ce, NULL, ctx);
        } else if (prepared_leave) {
            rollback_failed_leave_context_unlocked(dpy, prev_ce);
        }
        return res;
    }

    /* Bind context to its offscreen 1x1 pbuffer with NO locks held */
    Bool ok = use_context_current
        ? real_glXMakeContextCurrent(dpy, pbuf, pbuf, ctx)
        : real_glXMakeCurrent(dpy, pbuf, ctx);
    if (!ok) {
        log_err("glXMakeCurrent(pbuffer) failed; falling back to native GLX");
        Bool res = use_context_current
            ? real_glXMakeContextCurrent(dpy, draw, read, ctx)
            : real_glXMakeCurrent(dpy, draw, ctx);
        if (res) {
            clear_tls_bindings();
            commit_context_switch_unlocked(dpy, prev_ce, ce, ctx);
        } else if (prepared_leave) {
            rollback_failed_leave_context_unlocked(dpy, prev_ce);
        }
        return res;
    }

    resolve_gl_ext_procs();

    /* Find or allocate WindowSurface and pin it (ref_count++) under g_registry_lock */
    pthread_mutex_lock(&g_registry_lock);
    WindowSurface *surf = find_surface_locked(dpy, win);
    if (surf && surf_is_shim_disabled(surf)) {
        if (ce->surf == surf) {
            surf->ref_count--;
            ce->surf = NULL;
        }
        pthread_mutex_unlock(&g_registry_lock);
        if (ce->has_gl_interop) {
            destroy_context_gl_interop(ce, true);
        }
        return fallback_rebind_native_unlocked(dpy, draw, read, ctx, ce,
                                               use_context_current, &prev_binding);
    }
    if (surf && surface_has_other_current_ctx_locked(surf, ce)) {
        if (ce->surf == surf) {
            if (surf->ref_count > 0) surf->ref_count--;
            ce->surf = NULL;
        }
        pthread_mutex_unlock(&g_registry_lock);
        log_msg("multi-context concurrent bind on win=0x%lx: keeping active thread on Vulkan, falling back incoming ctx %p to native GLX",
                (unsigned long)win, (void *)ctx);
        if (ce->has_gl_interop) {
            destroy_context_gl_interop(ce, true);
        }
        return fallback_rebind_native_unlocked(dpy, draw, read, ctx, ce,
                                               use_context_current, &prev_binding);
    }
    if (!surf) {
        surf = alloc_surface_locked(dpy, win);
    }
    if (!surf) {
        pthread_mutex_unlock(&g_registry_lock);
        log_err("falling back to native GLX (win=0x%lx): surface table full", (unsigned long)win);
        if (ce->has_gl_interop) {
            destroy_context_gl_interop(ce, true);
        }
        return fallback_rebind_native_unlocked(dpy, draw, read, ctx, ce,
                                               use_context_current, &prev_binding);
    }
    surf->ref_count++; /* Temporary pin for this make_current_common call */
    pthread_mutex_unlock(&g_registry_lock);

    /* Perform Vulkan init / handoff / GL interop sync under per-surface lock ONLY */
    const char *mc_fail_reason = NULL;
    uint32_t sc_w = 0, sc_h = 0;
    surf_lock(surf);
    if (surf_is_shim_disabled(surf)) {
        surf_unlock(surf);
        if (ce->has_gl_interop) {
            destroy_context_gl_interop(ce, true);
        }
        pthread_mutex_lock(&g_registry_lock);
        if (surf->ref_count > 0) surf->ref_count--; /* release temp pin */
        if (ce->surf == surf) {
            if (surf->ref_count > 0) surf->ref_count--;
            ce->surf = NULL;
        }
        pthread_mutex_unlock(&g_registry_lock);
        return fallback_rebind_native_unlocked(dpy, draw, read, ctx, ce,
                                               use_context_current, &prev_binding);
    }

    if (!surf_is_initialized(surf)) {
        if (!init_vulkan_surface(surf, win_w, win_h)) {
            mc_fail_reason = "Vulkan surface init failed";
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
            mc_fail_reason = "interop ring refresh failed on context handoff";
        }
    }

    if (!mc_fail_reason) {
        /* Sync GL interop objects BEFORE mutating ce->surf refcounts */
        if (!ce->has_gl_interop || ce->surface_gen != surf->interop_gen) {
            if (FAULT_HIT(FP_SYNC_INTEROP_MAKECURRENT) || !sync_context_interop(ce, surf)) {
                mc_fail_reason = "sync_context_interop failed in make_current";
            }
        } else {
            /* Same context & generation (e.g., cross-thread handoff): zero recreation! */
            bind_logical_fbos_for_context(ce, surf);
            log_msg("rebound existing context %p to win=0x%lx (slot=%u, zero swapchain churn)",
                    (void *)ctx, (unsigned long)win, surf_load_cur(surf));
        }
    }

    if (mc_fail_reason) {
        log_err("falling back to native GLX (win=0x%lx): %s",
                (unsigned long)surf->win, mc_fail_reason);
        if (ce->has_gl_interop) {
            destroy_context_gl_interop(ce, true);
        }
        if (surf->last_ctx == ctx) {
            surf->last_ctx = NULL;
        }
        surf_set_shim_disabled(surf, true);
        teardown_surface_vk_locked(surf);
        surf_unlock(surf);

        /* Release temp pin and detach ce->surf under g_registry_lock (strict lock order) */
        pthread_mutex_lock(&g_registry_lock);
        if (surf->ref_count > 0) surf->ref_count--; /* release temp pin */
        if (ce->surf == surf) {
            if (surf->ref_count > 0) surf->ref_count--;
            ce->surf = NULL;
        }
        pthread_mutex_unlock(&g_registry_lock);

        return fallback_rebind_native_unlocked(dpy, draw, read, ctx, ce,
                                               use_context_current, &prev_binding);
    }

    surf->last_ctx = ctx;
    sc_w = surf->sc_width;
    sc_h = surf->sc_height;
    surf_unlock(surf);

    /* Commit ce->surf ownership & reconcile temp pin under g_registry_lock */
    WindowSurface *old_surf_to_destroy = NULL;
    pthread_mutex_lock(&g_registry_lock);
    if (ce->surf != surf) {
        WindowSurface *old_surf = ce->surf;
        ce->surf = surf; /* Temp pin transfers into ce->surf's permanent reference */
        if (old_surf) {
            if (old_surf->ref_count > 0) old_surf->ref_count--;
            if (old_surf->ref_count <= 0 && !surf_is_shim_disabled(old_surf) && !old_surf->tearing_down) {
                old_surf->tearing_down = true;
                old_surf_to_destroy = old_surf;
            }
        }
    } else {
        /* ce->surf already owned a reference; release the extra temp pin */
        if (surf->ref_count > 0) surf->ref_count--;
    }
    pthread_mutex_unlock(&g_registry_lock);

    if (old_surf_to_destroy) {
        finish_teardown_surface(old_surf_to_destroy);
    }

    tls_ctx = ce;
    tls_draw_surf = surf;
    tls_read_surf = surf;
    tls_draw_drawable = draw;
    tls_read_drawable = read;

    commit_context_switch_unlocked(dpy, prev_ce, ce, ctx);

    if (!ce->viewport_initialized) {
        if (real_glViewport) real_glViewport(0, 0, (GLsizei)sc_w, (GLsizei)sc_h);
        if (real_glScissor) real_glScissor(0, 0, (GLsizei)sc_w, (GLsizei)sc_h);
        ce->viewport_initialized = true;
    }

    if (g_check_gl_errors && real_glGetError) {
        GLenum ge = real_glGetError();
        if (ge != GL_NO_ERROR) {
            log_err("post-MakeCurrent GL error 0x%x", ge);
            __atomic_fetch_add(&surf->gl_errors, 1, __ATOMIC_RELAXED);
        }
    }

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
        pthread_mutex_lock(&g_registry_lock);
        record_glx_window_locked(dpy, glx_win, win);
        pthread_mutex_unlock(&g_registry_lock);
        log_msg("glXCreateWindow: mapped GLXWindow 0x%lx -> X11 Window 0x%lx",
                (unsigned long)glx_win, (unsigned long)win);
    }
    return glx_win;
}

void glXDestroyWindow(Display *dpy, GLXWindow win) {
    pthread_once(&g_init_once, init_shim_once);
    if (!real_glXDestroyWindow) resolve_core_syms();

    if (!g_disable && win != None) {
        Window x11_win = None;
        WindowSurface *to_destroy = NULL;
        pthread_mutex_lock(&g_registry_lock);
        if (remove_glx_window_locked(dpy, win, &x11_win)) {
            log_msg("glXDestroyWindow: unmapped GLXWindow 0x%lx (X11 Window 0x%lx)",
                    (unsigned long)win, (unsigned long)x11_win);
            WindowSurface *surf = find_surface_locked(dpy, x11_win);
            if (surf && surf->ref_count <= 0 && !surf->tearing_down) {
                surf->tearing_down = true;
                to_destroy = surf;
            }
        }
        pthread_mutex_unlock(&g_registry_lock);
        if (to_destroy) {
            finish_teardown_surface(to_destroy);
        }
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

    bool call_driver_destroy = true;

    if (!g_disable && ctx != NULL) {
        ContextEntry local_ce;
        bool found = false;
        bool is_cur_on_this_thread = false;
        bool deferred = false;

        pthread_mutex_lock(&g_registry_lock);
        ContextEntry *ce = find_context_locked(ctx);
        if (ce) {
            if (ce->destroy_pending && ce->driver_destroyed) {
                /* Idempotent duplicate destroy while deferred */
                pthread_mutex_unlock(&g_registry_lock);
                return;
            }
            if (ce->is_current && !pthread_equal(ce->owner_tid, pthread_self())) {
                /* Cross-thread active context: defer shim teardown to owner thread */
                ce->destroy_pending = true;
                call_driver_destroy = !ce->driver_destroyed;
                ce->driver_destroyed = true;
                deferred = true;
            } else {
                found = true;
                is_cur_on_this_thread = (tls_active_ce == ce) ||
                    (ce->is_current && pthread_equal(ce->owner_tid, pthread_self()));
                local_ce = *ce;
                call_driver_destroy = !local_ce.driver_destroyed;
                memset(ce, 0, sizeof(*ce));
            }
        }
        pthread_mutex_unlock(&g_registry_lock);

        if (deferred) {
            if (call_driver_destroy && real_glXDestroyContext) {
                real_glXDestroyContext(dpy, ctx);
            }
            return;
        }

        if (found) {
            WindowSurface *surf = local_ce.surf;

            if (surf) {
                surf_lock(surf);
                if (surf->device != VK_NULL_HANDLE) {
                    vkDeviceWaitIdle(surf->device);
                }
                if (surf->last_ctx == ctx) {
                    surf->last_ctx = NULL;
                }
                surf_unlock(surf);
            }

            if (is_cur_on_this_thread) {
                destroy_context_gl_interop(&local_ce, true);
                if (real_glXMakeCurrent) real_glXMakeCurrent(dpy, None, NULL);
                clear_tls_bindings();
                tls_active_ce = NULL;
            } else if (local_ce.has_gl_interop && local_ce.pbuf != None && real_glXMakeCurrent) {
                SavedGlxBinding prev_binding = {
                    .dpy = real_glXGetCurrentDisplay ? real_glXGetCurrentDisplay() : NULL,
                    .ctx = real_glXGetCurrentContext ? real_glXGetCurrentContext() : NULL,
                    .draw = real_glXGetCurrentDrawable ? real_glXGetCurrentDrawable() : None,
                    .read = real_glXGetCurrentReadDrawable ? real_glXGetCurrentReadDrawable() : None
                };
                if (prev_binding.read == None) prev_binding.read = prev_binding.draw;

                if (real_glXMakeCurrent(dpy, local_ce.pbuf, ctx)) {
                    destroy_context_gl_interop(&local_ce, true);
                    if (prev_binding.ctx != NULL && prev_binding.ctx != ctx) {
                        Display *rdpy = prev_binding.dpy ? prev_binding.dpy : dpy;
                        Bool restored = (prev_binding.draw != prev_binding.read && real_glXMakeContextCurrent)
                            ? real_glXMakeContextCurrent(rdpy, prev_binding.draw, prev_binding.read, prev_binding.ctx)
                            : real_glXMakeCurrent(rdpy, prev_binding.draw, prev_binding.ctx);
                        if (restored) {
                            if (tls_ctx != NULL && tls_draw_surf != NULL && tls_ctx->has_gl_interop) {
                                WindowSurface *cur_surf = tls_draw_surf;
                                surf_lock(cur_surf);
                                if (surf_is_initialized(cur_surf) && !surf_is_shim_disabled(cur_surf)) {
                                    bind_logical_fbos_for_context(tls_ctx, cur_surf);
                                }
                                surf_unlock(cur_surf);
                            }
                        } else {
                            real_glXMakeCurrent(dpy, None, NULL);
                            clear_tls_bindings();
                            commit_context_switch_unlocked(dpy, tls_active_ce, NULL, NULL);
                        }
                    } else {
                        real_glXMakeCurrent(dpy, None, NULL);
                        if (prev_binding.ctx == ctx) {
                            clear_tls_bindings();
                            tls_active_ce = NULL;
                        }
                    }
                } else {
                    destroy_context_gl_interop(&local_ce, false);
                }
            } else {
                destroy_context_gl_interop(&local_ce, false);
            }

            if (local_ce.pbuf != None && real_glXDestroyPbuffer) {
                Display *pdpy = local_ce.dpy ? local_ce.dpy : dpy;
                real_glXDestroyPbuffer(pdpy, local_ce.pbuf);
            }

            if (surf) {
                release_surface_pin(surf, false);
            }
        }
    }

    if (call_driver_destroy && real_glXDestroyContext) {
        real_glXDestroyContext(dpy, ctx);
    }
}

void glXSwapIntervalEXT(Display *dpy, GLXDrawable drawable, int interval) {
    pthread_once(&g_init_once, init_shim_once);
    if (g_disable) {
        if (real_glXSwapIntervalEXT) real_glXSwapIntervalEXT(dpy, drawable, interval);
        return;
    }

    pthread_mutex_lock(&g_registry_lock);
    Window x11_win = resolve_x11_window_locked(dpy, drawable, NULL);
    WindowSurface *surf = find_surface_locked(dpy, x11_win);
    if (!surf) surf = tls_draw_surf;
    if (!surf || !surf->in_use || surf->tearing_down) {
        int norm = (interval == 0) ? 0 : (interval < 0 ? 1 : interval);
        __atomic_store_n(&g_pending_swap_interval, norm, __ATOMIC_RELAXED);
        pthread_mutex_unlock(&g_registry_lock);
        if (real_glXSwapIntervalEXT) real_glXSwapIntervalEXT(dpy, drawable, interval);
        return;
    }
    surf->ref_count++; /* pin while applying swap interval */
    pthread_mutex_unlock(&g_registry_lock);

    surf_lock(surf);
    bool forward_native = (surf_is_shim_disabled(surf) || !surf_is_initialized(surf));
    if (!forward_native) {
        apply_swap_interval_locked(surf, interval);
    }
    surf_unlock(surf);

    release_surface_pin(surf, false);
    if (forward_native && real_glXSwapIntervalEXT) {
        real_glXSwapIntervalEXT(dpy, drawable, interval);
    }
}

int glXSwapIntervalMESA(unsigned int interval) {
    pthread_once(&g_init_once, init_shim_once);
    if (g_disable) {
        return real_glXSwapIntervalMESA ? real_glXSwapIntervalMESA(interval) : 0;
    }

    pthread_mutex_lock(&g_registry_lock);
    WindowSurface *surf = tls_draw_surf;
    if (!surf || !surf->in_use || surf->tearing_down) {
        int norm = (interval == 0) ? 0 : (int)interval;
        __atomic_store_n(&g_pending_swap_interval, norm, __ATOMIC_RELAXED);
        pthread_mutex_unlock(&g_registry_lock);
        return real_glXSwapIntervalMESA ? real_glXSwapIntervalMESA(interval) : 0;
    }
    surf->ref_count++;
    pthread_mutex_unlock(&g_registry_lock);

    surf_lock(surf);
    bool forward_native = (surf_is_shim_disabled(surf) || !surf_is_initialized(surf));
    if (!forward_native) {
        apply_swap_interval_locked(surf, (int)interval);
    }
    surf_unlock(surf);

    release_surface_pin(surf, false);
    if (forward_native) {
        return real_glXSwapIntervalMESA ? real_glXSwapIntervalMESA(interval) : 0;
    }
    return 0;
}

int glXSwapIntervalSGI(int interval) {
    pthread_once(&g_init_once, init_shim_once);
    if (g_disable) {
        return real_glXSwapIntervalSGI ? real_glXSwapIntervalSGI(interval) : 0;
    }

    pthread_mutex_lock(&g_registry_lock);
    WindowSurface *surf = tls_draw_surf;
    if (!surf || !surf->in_use || surf->tearing_down) {
        int norm = (interval == 0) ? 0 : (interval < 0 ? 1 : interval);
        __atomic_store_n(&g_pending_swap_interval, norm, __ATOMIC_RELAXED);
        pthread_mutex_unlock(&g_registry_lock);
        return real_glXSwapIntervalSGI ? real_glXSwapIntervalSGI(interval) : 0;
    }
    surf->ref_count++;
    pthread_mutex_unlock(&g_registry_lock);

    surf_lock(surf);
    bool forward_native = (surf_is_shim_disabled(surf) || !surf_is_initialized(surf));
    if (!forward_native) {
        apply_swap_interval_locked(surf, interval);
    }
    surf_unlock(surf);

    release_surface_pin(surf, false);
    if (forward_native) {
        return real_glXSwapIntervalSGI ? real_glXSwapIntervalSGI(interval) : 0;
    }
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

    Window x11_draw = surf->win;
    if (drawable != tls_draw_drawable) {
        pthread_mutex_lock(&g_registry_lock);
        x11_draw = resolve_x11_window_locked(dpy, drawable, NULL);
        pthread_mutex_unlock(&g_registry_lock);
    }
    if (x11_draw != surf->win) {
        real_glXSwapBuffers(dpy, drawable);
        return;
    }

    /* Hot path: acquire ONLY per-surface lock (never g_registry_lock!) */
    surf_lock(surf);

    const char *fallback_reason = NULL;

    if (surf_is_shim_disabled(surf) || !surf_is_initialized(surf) || surf->swapchain == VK_NULL_HANDLE) {
        fallback_reason = "surface shim disabled or uninitialized";
        goto swap_fallback;
    }

    if (FAULT_HIT(FP_SYNC_INTEROP_SWAP)) {
        log_err("[fault-inject] forcing sync_context_interop failure in glXSwapBuffers");
        surf_inc_gl_errors(surf);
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

    uint32_t cur = surf_load_cur(surf);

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
            surf_unlock(surf);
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
                surf_unlock(surf);
                return;
            }
        } else {
            /* Bounded OUT_OF_DATE retry exhausted while swapchain still valid: transient skip. */
            if (surf->swapchain != VK_NULL_HANDLE) {
                surf_unlock(surf);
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
    surf_store_cur(surf, next);

    bool need_recreate = (pr == VK_ERROR_OUT_OF_DATE_KHR || pr == VK_SUBOPTIMAL_KHR ||
                          surf->width != surf->sc_width || surf->height != surf->sc_height);
#ifdef GLX_VK_ENABLE_FAULT_INJECT
    if (!need_recreate &&
        (FAULT_IS(FP_RECREATE_CREATE_SC_FAIL) || FAULT_IS(FP_RECREATE_SYNC_INTEROP_FAIL)) &&
        surf->frames_presented == (uint64_t)g_fault_at) {
        need_recreate = true;
        fault_arm_recreate();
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
            surf_inc_gl_errors(surf);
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

    surf_unlock(surf);
    return;

swap_fallback: {
    log_err("falling back to native GLX (win=0x%lx): %s",
            (unsigned long)surf->win, fallback_reason ? fallback_reason : "swap failure");
    if (ce->has_gl_interop) {
        destroy_context_gl_interop(ce, true);
    }
    if (surf->last_ctx == ce->ctx) {
        surf->last_ctx = NULL;
    }
    surf_set_shim_disabled(surf, true);
    teardown_surface_vk_locked(surf);
    surf_unlock(surf);

    /* Release surf_lock BEFORE acquiring g_registry_lock (strict lock order!) */
    pthread_mutex_lock(&g_registry_lock);
    if (ce->surf == surf) {
        if (surf->ref_count > 0) surf->ref_count--;
        ce->surf = NULL;
    }
    pthread_mutex_unlock(&g_registry_lock);

    GLXDrawable draw_d = (tls_draw_drawable != None) ? tls_draw_drawable : drawable;
    GLXDrawable read_d = (tls_read_drawable != None) ? tls_read_drawable : drawable;
    bool use_ctx_cur = (draw_d != read_d);
    Bool rebound = fallback_rebind_native_unlocked(
        dpy, draw_d, read_d, ce->ctx, ce, use_ctx_cur, NULL
    );
    if (rebound && real_glXSwapBuffers) {
        real_glXSwapBuffers(dpy, drawable);
    }
    return;
}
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
