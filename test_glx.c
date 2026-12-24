#define _POSIX_C_SOURCE 200809L
#define GL_GLEXT_PROTOTYPES

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <math.h>
#include <time.h>
#include <pthread.h>
#include <dlfcn.h>
#include <dirent.h>

#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/glx.h>
#include <GL/glxext.h>

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void draw_triangle(float angle, int width, int height) {
    glViewport(0, 0, width, height);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);

    glClearColor(0.11f, 0.11f, 0.18f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    float aspect = (height > 0) ? ((float)width / (float)height) : 1.0f;
    glOrtho(-aspect, aspect, -1.0, 1.0, -1.0, 1.0);

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glRotatef(angle, 0.0f, 0.0f, 1.0f);

    glBegin(GL_TRIANGLES);
        glColor3f(0.95f, 0.55f, 0.66f);
        glVertex3f(0.0f, 0.7f, 0.0f);
        glColor3f(0.54f, 0.71f, 0.98f);
        glVertex3f(-0.65f, -0.55f, 0.0f);
        glColor3f(0.65f, 0.89f, 0.63f);
        glVertex3f(0.65f, -0.55f, 0.0f);
    glEnd();
}

typedef struct {
    Display *dpy;
    Window win;
    GLXContext ctx;
    int width;
    int height;
    double duration_sec;
    unsigned long frames;
    unsigned long errors;
    bool split_blit_ok;
    bool swap_interval_ok;
} WorkerArgs;

static void *stage2_worker_thread(void *arg) {
    WorkerArgs *wa = (WorkerArgs *)arg;

    if (!glXMakeCurrent(wa->dpy, wa->win, wa->ctx)) {
        fprintf(stderr, "test_glx[worker]: ERROR glXMakeCurrent failed\n");
        wa->errors++;
        return NULL;
    }

    PFNGLGENFRAMEBUFFERSPROC p_glGenFramebuffers =
        (PFNGLGENFRAMEBUFFERSPROC)glXGetProcAddressARB((const GLubyte *)"glGenFramebuffers");
    PFNGLDELETEFRAMEBUFFERSPROC p_glDeleteFramebuffers =
        (PFNGLDELETEFRAMEBUFFERSPROC)glXGetProcAddressARB((const GLubyte *)"glDeleteFramebuffers");
    PFNGLBINDFRAMEBUFFERPROC p_glBindFramebuffer =
        (PFNGLBINDFRAMEBUFFERPROC)glXGetProcAddressARB((const GLubyte *)"glBindFramebuffer");
    PFNGLFRAMEBUFFERTEXTURE2DPROC p_glFramebufferTexture2D =
        (PFNGLFRAMEBUFFERTEXTURE2DPROC)glXGetProcAddressARB((const GLubyte *)"glFramebufferTexture2D");
    PFNGLFRAMEBUFFERRENDERBUFFERPROC p_glFramebufferRenderbuffer =
        (PFNGLFRAMEBUFFERRENDERBUFFERPROC)glXGetProcAddressARB((const GLubyte *)"glFramebufferRenderbuffer");
    PFNGLCHECKFRAMEBUFFERSTATUSPROC p_glCheckFramebufferStatus =
        (PFNGLCHECKFRAMEBUFFERSTATUSPROC)glXGetProcAddressARB((const GLubyte *)"glCheckFramebufferStatus");
    PFNGLGENRENDERBUFFERSPROC p_glGenRenderbuffers =
        (PFNGLGENRENDERBUFFERSPROC)glXGetProcAddressARB((const GLubyte *)"glGenRenderbuffers");
    PFNGLDELETERENDERBUFFERSPROC p_glDeleteRenderbuffers =
        (PFNGLDELETERENDERBUFFERSPROC)glXGetProcAddressARB((const GLubyte *)"glDeleteRenderbuffers");
    PFNGLBINDRENDERBUFFERPROC p_glBindRenderbuffer =
        (PFNGLBINDRENDERBUFFERPROC)glXGetProcAddressARB((const GLubyte *)"glBindRenderbuffer");
    PFNGLRENDERBUFFERSTORAGEPROC p_glRenderbufferStorage =
        (PFNGLRENDERBUFFERSTORAGEPROC)glXGetProcAddressARB((const GLubyte *)"glRenderbufferStorage");
    PFNGLBLITFRAMEBUFFERPROC p_glBlitFramebuffer =
        (PFNGLBLITFRAMEBUFFERPROC)glXGetProcAddressARB((const GLubyte *)"glBlitFramebuffer");
    PFNGLXSWAPINTERVALEXTPROC p_glXSwapIntervalEXT =
        (PFNGLXSWAPINTERVALEXTPROC)glXGetProcAddressARB((const GLubyte *)"glXSwapIntervalEXT");

    /* Create app-owned offscreen FBO (simulating Minecraft Framebuffer.java) */
    GLuint app_fbo = 0, app_tex = 0, app_rbo = 0;
    p_glGenFramebuffers(1, &app_fbo);
    glGenTextures(1, &app_tex);
    glBindTexture(GL_TEXTURE_2D, app_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, wa->width, wa->height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    p_glGenRenderbuffers(1, &app_rbo);
    p_glBindRenderbuffer(GL_RENDERBUFFER, app_rbo);
    p_glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, wa->width, wa->height);

    p_glBindFramebuffer(GL_FRAMEBUFFER, app_fbo);
    p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, app_tex, 0);
    p_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, app_rbo);
    if (p_glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        fprintf(stderr, "test_glx[worker]: ERROR app_fbo incomplete\n");
        wa->errors++;
    }

    /* Switch swap interval to 0 (uncapped) for worker phase */
    if (p_glXSwapIntervalEXT) {
        p_glXSwapIntervalEXT(wa->dpy, wa->win, 0);
        wa->swap_interval_ok = true;
    } else {
        fprintf(stderr, "test_glx[worker]: ERROR glXSwapIntervalEXT not resolved\n");
        wa->errors++;
    }

    bool checked_split = false;
    double t0 = now_sec();
    while (now_sec() - t0 < wa->duration_sec) {
        float angle = (float)((now_sec() - t0) * 180.0);

        /* Render into app-owned offscreen FBO */
        p_glBindFramebuffer(GL_FRAMEBUFFER, app_fbo);
        draw_triangle(angle, wa->width, wa->height);

        /* Split READ=app_fbo / DRAW=0 and blit into FBO 0 */
        p_glBindFramebuffer(GL_READ_FRAMEBUFFER, app_fbo);
        p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);

        if (!checked_split) {
            GLint rfb = -1, dfb = -1;
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
            if ((GLuint)rfb != app_fbo || dfb != 0) {
                fprintf(stderr, "test_glx[worker]: ERROR split FBO mismatch read=%d (expected %u) draw=%d (expected 0)\n",
                        rfb, app_fbo, dfb);
                wa->errors++;
            } else {
                wa->split_blit_ok = true;
            }
            checked_split = true;
        }

        p_glBlitFramebuffer(0, 0, wa->width, wa->height,
                            0, 0, wa->width, wa->height,
                            GL_COLOR_BUFFER_BIT, GL_NEAREST);
        p_glBindFramebuffer(GL_FRAMEBUFFER, 0);

        GLenum ge = glGetError();
        if (ge != GL_NO_ERROR) {
            fprintf(stderr, "test_glx[worker]: frame %lu GL error 0x%x\n", wa->frames, ge);
            wa->errors++;
        }

        glXSwapBuffers(wa->dpy, wa->win);
        wa->frames++;
    }

    /* Switch swap interval back to 1 before handing off */
    if (p_glXSwapIntervalEXT) {
        p_glXSwapIntervalEXT(wa->dpy, wa->win, 1);
    }

    p_glDeleteFramebuffers(1, &app_fbo);
    p_glDeleteRenderbuffers(1, &app_rbo);
    glDeleteTextures(1, &app_tex);

    if (!glXMakeCurrent(wa->dpy, None, NULL)) {
        fprintf(stderr, "test_glx[worker]: ERROR glXMakeCurrent(None) failed\n");
        wa->errors++;
    }
    return NULL;
}

static int cmp_double(const void *a, const void *b) {
    double da = *(const double *)a;
    double db = *(const double *)b;
    return (da > db) - (da < db);
}

static double percentile_sorted(const double *sorted, size_t n, double p) {
    if (n == 0) return 0.0;
    size_t idx = (size_t)ceil(p * (double)n);
    if (idx > 0) idx--;
    if (idx >= n) idx = n - 1;
    return sorted[idx];
}

typedef struct {
    pthread_barrier_t start_barrier;
    bool ok[2];
} MultiWinShared;

typedef struct {
    int idx;
    const char *label;
    int swap_interval;
    int load_iters;
    int width;
    int height;
    double duration_sec;
    MultiWinShared *shared;

    bool init_ok;
    unsigned long frames;
    size_t measured_frames;
    double measured_elapsed;
    double avg_fps;
    double p50_ms;
    double p95_ms;
    double p99_ms;
    double max_ms;
    double low1_fps;
    unsigned long gl_errors;
} MultiWinArgs;

static void *multi_window_worker(void *arg) {
    MultiWinArgs *mw = (MultiWinArgs *)arg;
    Display *dpy = XOpenDisplay(NULL);
    Colormap cmap = 0;
    Window win = None;
    GLXContext ctx = NULL;
    bool has_cmap = false;

    if (!dpy) {
        fprintf(stderr, "test_glx[multi-window] %s: XOpenDisplay failed\n", mw->label);
        goto barrier_sync;
    }

    int screen = DefaultScreen(dpy);
    static const int fb_attribs[] = {
        GLX_X_RENDERABLE, True,
        GLX_DRAWABLE_TYPE, GLX_WINDOW_BIT | GLX_PBUFFER_BIT,
        GLX_RENDER_TYPE, GLX_RGBA_BIT,
        GLX_X_VISUAL_TYPE, GLX_TRUE_COLOR,
        GLX_RED_SIZE, 8,
        GLX_GREEN_SIZE, 8,
        GLX_BLUE_SIZE, 8,
        GLX_ALPHA_SIZE, 8,
        GLX_DEPTH_SIZE, 24,
        GLX_STENCIL_SIZE, 8,
        GLX_DOUBLEBUFFER, True,
        None
    };

    int fb_count = 0;
    GLXFBConfig *fbcs = glXChooseFBConfig(dpy, screen, fb_attribs, &fb_count);
    if (!fbcs || fb_count == 0) {
        fprintf(stderr, "test_glx[multi-window] %s: glXChooseFBConfig failed\n", mw->label);
        goto barrier_sync;
    }
    GLXFBConfig fbc = fbcs[0];
    XFree(fbcs);

    XVisualInfo *vi = glXGetVisualFromFBConfig(dpy, fbc);
    if (!vi) {
        fprintf(stderr, "test_glx[multi-window] %s: glXGetVisualFromFBConfig failed\n", mw->label);
        goto barrier_sync;
    }

    cmap = XCreateColormap(dpy, RootWindow(dpy, screen), vi->visual, AllocNone);
    has_cmap = true;
    XSetWindowAttributes swa;
    memset(&swa, 0, sizeof(swa));
    swa.colormap = cmap;
    swa.event_mask = StructureNotifyMask;

    win = XCreateWindow(
        dpy, RootWindow(dpy, screen),
        0, 0, (unsigned int)mw->width, (unsigned int)mw->height, 0,
        vi->depth, InputOutput, vi->visual,
        CWColormap | CWEventMask, &swa
    );
    XFree(vi);

    char title[64];
    snprintf(title, sizeof(title), "test_glx (%s si=%d)", mw->label, mw->swap_interval);
    XStoreName(dpy, win, title);
    XMapWindow(dpy, win);
    XSync(dpy, False);

    ctx = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
    if (!ctx) {
        fprintf(stderr, "test_glx[multi-window] %s: glXCreateNewContext failed\n", mw->label);
        goto barrier_sync;
    }

    if (!glXMakeCurrent(dpy, win, ctx)) {
        fprintf(stderr, "test_glx[multi-window] %s: glXMakeCurrent failed\n", mw->label);
        goto barrier_sync;
    }

    typedef void (*PFN_SwapIntervalEXT)(Display *, GLXDrawable, int);
    typedef int (*PFN_SwapIntervalMESA)(unsigned int);
    typedef int (*PFN_SwapIntervalSGI)(int);
    PFN_SwapIntervalEXT p_si_ext =
        (PFN_SwapIntervalEXT)glXGetProcAddressARB((const GLubyte *)"glXSwapIntervalEXT");
    PFN_SwapIntervalMESA p_si_mesa =
        (PFN_SwapIntervalMESA)glXGetProcAddressARB((const GLubyte *)"glXSwapIntervalMESA");
    PFN_SwapIntervalSGI p_si_sgi =
        (PFN_SwapIntervalSGI)glXGetProcAddressARB((const GLubyte *)"glXSwapIntervalSGI");

    if (p_si_ext) {
        p_si_ext(dpy, win, mw->swap_interval);
    } else if (p_si_mesa) {
        p_si_mesa((unsigned int)(mw->swap_interval > 0 ? mw->swap_interval : 0));
    } else if (p_si_sgi && mw->swap_interval > 0) {
        p_si_sgi(mw->swap_interval);
    }

    GLenum ge;
    while ((ge = glGetError()) != GL_NO_ERROR) {
        fprintf(stderr, "test_glx[multi-window] %s: init GL error 0x%x\n", mw->label, ge);
        mw->gl_errors++;
    }

    mw->init_ok = true;

barrier_sync:
    mw->shared->ok[mw->idx] = mw->init_ok;
    pthread_barrier_wait(&mw->shared->start_barrier);

    if (mw->shared->ok[0] && mw->shared->ok[1]) {
        size_t cap = 4096;
        size_t count = 0;
        double *samples = (double *)malloc(cap * sizeof(double));
        if (!samples) {
            fprintf(stderr, "test_glx[multi-window] %s: OOM allocating samples\n", mw->label);
            mw->init_ok = false;
        } else {
            int cur_w = mw->width;
            int cur_h = mw->height;
            double t_loop_start = now_sec();
            double t_warmup_end = t_loop_start;
            double t_loop_end = t_loop_start;

            while (now_sec() - t_loop_start < mw->duration_sec) {
                while (XPending(dpy) > 0) {
                    XEvent ev;
                    XNextEvent(dpy, &ev);
                    if (ev.type == ConfigureNotify &&
                        ev.xconfigure.width > 0 && ev.xconfigure.height > 0) {
                        cur_w = ev.xconfigure.width;
                        cur_h = ev.xconfigure.height;
                    }
                }

                double f0 = now_sec();
                float angle = (float)((f0 - t_loop_start) * 90.0);
                for (int k = 0; k < mw->load_iters; k++) {
                    draw_triangle(angle + (float)k * 0.5f, cur_w, cur_h);
                }
                glXSwapBuffers(dpy, win);
                double f1 = now_sec();

                if (count == cap) {
                    size_t new_cap = cap * 2;
                    double *tmp = (double *)realloc(samples, new_cap * sizeof(double));
                    if (!tmp) {
                        fprintf(stderr, "test_glx[multi-window] %s: OOM growing samples\n", mw->label);
                        break;
                    }
                    samples = tmp;
                    cap = new_cap;
                }
                samples[count++] = (f1 - f0) * 1000.0;
                mw->frames++;
                if (count == 10) {
                    t_warmup_end = f1;
                }
                t_loop_end = f1;
            }

            while ((ge = glGetError()) != GL_NO_ERROR) {
                fprintf(stderr, "test_glx[multi-window] %s: post-loop GL error 0x%x\n", mw->label, ge);
                mw->gl_errors++;
            }

            size_t start = (count > 20) ? 10 : 0;
            size_t m = count - start;
            double elapsed = (start > 0) ? (t_loop_end - t_warmup_end) : (t_loop_end - t_loop_start);
            mw->measured_frames = m;
            mw->measured_elapsed = elapsed;

            if (m > 0) {
                double *sorted = (double *)malloc(m * sizeof(double));
                if (sorted) {
                    memcpy(sorted, samples + start, m * sizeof(double));
                    qsort(sorted, m, sizeof(double), cmp_double);

                    mw->avg_fps = (elapsed > 0.0) ? ((double)m / elapsed) : 0.0;
                    mw->p50_ms = percentile_sorted(sorted, m, 0.50);
                    mw->p95_ms = percentile_sorted(sorted, m, 0.95);
                    mw->p99_ms = percentile_sorted(sorted, m, 0.99);
                    mw->max_ms = sorted[m - 1];

                    size_t slow_n = m / 100;
                    if (slow_n < 1) slow_n = 1;
                    double slow_sum = 0.0;
                    for (size_t i = m - slow_n; i < m; i++) {
                        slow_sum += sorted[i];
                    }
                    double slow_mean = slow_sum / (double)slow_n;
                    mw->low1_fps = (slow_mean > 0.0) ? (1000.0 / slow_mean) : 0.0;
                    free(sorted);
                }
            }
            free(samples);
        }
    }

    if (dpy) {
        if (ctx) {
            glXMakeCurrent(dpy, None, NULL);
            glXDestroyContext(dpy, ctx);
        }
        if (win != None) XDestroyWindow(dpy, win);
        if (has_cmap) XFreeColormap(dpy, cmap);
        XCloseDisplay(dpy);
    }
    return NULL;
}

static int count_open_fds(void) {
    DIR *dir = opendir("/proc/self/fd");
    if (!dir) return -1;
    int count = 0;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        count++;
    }
    closedir(dir);
    return count;
}

static Window create_test_window(Display *dpy, int screen, XVisualInfo *vi, Colormap cmap,
                                 int w, int h, bool override_redirect, const char *title) {
    XSetWindowAttributes swa;
    memset(&swa, 0, sizeof(swa));
    swa.colormap = cmap;
    swa.event_mask = StructureNotifyMask | KeyPressMask;
    unsigned long mask = CWColormap | CWEventMask;
    if (override_redirect) {
        swa.override_redirect = True;
        mask |= CWOverrideRedirect;
    }
    Window win = XCreateWindow(
        dpy, RootWindow(dpy, screen),
        0, 0, (unsigned int)w, (unsigned int)h, 0,
        vi->depth, InputOutput, vi->visual,
        mask, &swa
    );
    if (win != None) {
        if (title) XStoreName(dpy, win, title);
        XMapWindow(dpy, win);
        XSync(dpy, False);
    }
    return win;
}

typedef struct {
    Display *dpy;
    int screen;
    GLXFBConfig fbc;
    XVisualInfo *vi;
    Colormap cmap;
    Window win;
    GLXContext ctx2;
    GLXContext ctx_next; /* non-NULL in Cycle 3 (Case 1b switch) */
    int cycle;
    bool rebind_midway;  /* true in Cycle 2 (Case 2: same-binding repeat while destroy_pending) */
    pthread_barrier_t b_bound;
    pthread_barrier_t b_destroyed;
    bool thread_a_ok;
    unsigned long frames_a;
    unsigned long frames_b;
    unsigned long errors_a;
    unsigned long errors_b;
} CtdCycleArgs;

static void *ctd_thread_a(void *arg) {
    CtdCycleArgs *ca = (CtdCycleArgs *)arg;
    bool bound_ok = false;

    if (!glXMakeCurrent(ca->dpy, ca->win, ca->ctx2)) {
        fprintf(stderr, "test_glx[ctd] cycle %d ThreadA: ERROR initial glXMakeCurrent(ctx2) failed\n", ca->cycle);
        ca->errors_a++;
    } else {
        bound_ok = true;
        for (int f = 0; f < 5; f++) {
            draw_triangle((float)(f * 15.0), 640, 480);
            glXSwapBuffers(ca->dpy, ca->win);
            ca->frames_a++;
            GLenum ge = glGetError();
            if (ge != GL_NO_ERROR) {
                fprintf(stderr, "test_glx[ctd] cycle %d ThreadA: ERROR warmup frame %d GL error 0x%x\n", ca->cycle, f, ge);
                ca->errors_a++;
            }
        }
    }

    ca->thread_a_ok = bound_ok;
    pthread_barrier_wait(&ca->b_bound);
    pthread_barrier_wait(&ca->b_destroyed);

    if (bound_ok) {
        for (int f = 0; f < 15; f++) {
            if (ca->rebind_midway && f == 7) {
                if (!glXMakeCurrent(ca->dpy, ca->win, ca->ctx2)) {
                    fprintf(stderr, "test_glx[ctd] cycle %d ThreadA: ERROR midway same-binding repeat failed\n", ca->cycle);
                    ca->errors_a++;
                    break;
                }
            }
            draw_triangle((float)((f + 5) * 15.0), 640, 480);
            glXSwapBuffers(ca->dpy, ca->win);
            ca->frames_a++;

            GLenum ge = glGetError();
            GLXContext cur_c = glXGetCurrentContext();
            GLXDrawable cur_d = glXGetCurrentDrawable();
            GLint dfb = -1, rfb = -1;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
            if (ge != GL_NO_ERROR || cur_c != ca->ctx2 || cur_d != ca->win || dfb != 0 || rfb != 0) {
                fprintf(stderr, "test_glx[ctd] cycle %d ThreadA: ERROR frame %d ge=0x%x ctx=%p (exp %p) draw=0x%lx dfb=%d rfb=%d\n",
                        ca->cycle, f, ge, (void *)cur_c, (void *)ca->ctx2, (unsigned long)cur_d, dfb, rfb);
                ca->errors_a++;
            }
        }

        if (ca->ctx_next != NULL) {
            /* Case 1b: switch directly from pending-destroy ctx2 to ctx_next on win */
            if (!glXMakeCurrent(ca->dpy, ca->win, ca->ctx_next)) {
                fprintf(stderr, "test_glx[ctd] cycle %d ThreadA: ERROR switch to ctx_next failed\n", ca->cycle);
                ca->errors_a++;
            } else {
                for (int f = 0; f < 5; f++) {
                    draw_triangle((float)(f * 25.0), 640, 480);
                    glXSwapBuffers(ca->dpy, ca->win);
                    ca->frames_a++;
                    GLenum ge = glGetError();
                    GLint dfb = -1, rfb = -1;
                    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
                    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
                    if (ge != GL_NO_ERROR || dfb != 0 || rfb != 0) {
                        fprintf(stderr, "test_glx[ctd] cycle %d ThreadA: ERROR ctx_next frame %d ge=0x%x dfb=%d rfb=%d\n",
                                ca->cycle, f, ge, dfb, rfb);
                        ca->errors_a++;
                    }
                }
            }
            if (!glXMakeCurrent(ca->dpy, None, NULL)) {
                fprintf(stderr, "test_glx[ctd] cycle %d ThreadA: ERROR unbind ctx_next failed\n", ca->cycle);
                ca->errors_a++;
            }
            glXDestroyContext(ca->dpy, ca->ctx_next);
        } else {
            /* Case 1a / Case 2: unbind ctx2 -> triggers deferred teardown */
            if (!glXMakeCurrent(ca->dpy, None, NULL)) {
                fprintf(stderr, "test_glx[ctd] cycle %d ThreadA: ERROR unbind ctx2 failed\n", ca->cycle);
                ca->errors_a++;
            }
        }
    }
    return NULL;
}

static void *ctd_thread_b(void *arg) {
    CtdCycleArgs *ca = (CtdCycleArgs *)arg;
    pthread_barrier_wait(&ca->b_bound);

    /* Destroy ctx2 from Thread B while Thread A still has ctx2 current */
    glXDestroyContext(ca->dpy, ca->ctx2);

    /* Create and bind ctx3 on win3 while ctx2 is destroy_pending (proves no slot reuse) */
    Window win3 = create_test_window(ca->dpy, ca->screen, ca->vi, ca->cmap, 320, 240, true, "test_glx (ctd win3)");
    GLXContext ctx3 = glXCreateNewContext(ca->dpy, ca->fbc, GLX_RGBA_TYPE, NULL, True);
    bool ctx3_bound = false;
    if (win3 == None || !ctx3 || !glXMakeCurrent(ca->dpy, win3, ctx3)) {
        fprintf(stderr, "test_glx[ctd] cycle %d ThreadB: ERROR ctx3 create/bind failed\n", ca->cycle);
        ca->errors_b++;
    } else {
        ctx3_bound = true;
    }

    pthread_barrier_wait(&ca->b_destroyed);

    if (ctx3_bound) {
        for (int f = 0; f < 10; f++) {
            draw_triangle((float)(f * 20.0), 320, 240);
            glXSwapBuffers(ca->dpy, win3);
            ca->frames_b++;
            GLenum ge = glGetError();
            GLint dfb = -1, rfb = -1;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
            if (ge != GL_NO_ERROR || dfb != 0 || rfb != 0) {
                fprintf(stderr, "test_glx[ctd] cycle %d ThreadB: ERROR ctx3 frame %d ge=0x%x dfb=%d rfb=%d\n",
                        ca->cycle, f, ge, dfb, rfb);
                ca->errors_b++;
            }
        }
        if (!glXMakeCurrent(ca->dpy, None, NULL)) {
            fprintf(stderr, "test_glx[ctd] cycle %d ThreadB: ERROR unbind ctx3 failed\n", ca->cycle);
            ca->errors_b++;
        }
    }
    if (ctx3) glXDestroyContext(ca->dpy, ctx3);
    if (win3 != None) {
        XDestroyWindow(ca->dpy, win3);
        XSync(ca->dpy, False);
    }
    return NULL;
}

static volatile int g_ctd_x_errors = 0;

static int ctd_ignore_x_error(Display *dpy, XErrorEvent *ev) {
    (void)dpy;
    (void)ev;
    __atomic_fetch_add(&g_ctd_x_errors, 1, __ATOMIC_RELAXED);
    return 0;
}

typedef struct {
    Display *dpy;
    int screen;
    GLXFBConfig fbc;
    XVisualInfo *vi;
    Colormap cmap;
    Window win;
    GLXContext ctx2;
    GLXContext ctx3;
    bool expect_failed_unbind;
    pthread_barrier_t b_bound;
    pthread_barrier_t b_destroyed;
    pthread_barrier_t b_after_switch;
    bool failed_switch_ok;
    bool failed_unbind_ok;
    unsigned long frames_a;
    unsigned long frames_b;
    unsigned long errors_a;
    unsigned long errors_b;
} CtdFailedUnbindArgs;

static void *ctd_fu_thread_a(void *arg) {
    CtdFailedUnbindArgs *ca = (CtdFailedUnbindArgs *)arg;
    bool bound_ok = false;

    if (!glXMakeCurrent(ca->dpy, ca->win, ca->ctx2)) {
        fprintf(stderr, "test_glx[ctd-fu] ThreadA: ERROR initial glXMakeCurrent(ctx2) failed\n");
        ca->errors_a++;
    } else {
        bound_ok = true;
        for (int f = 0; f < 5; f++) {
            draw_triangle((float)(f * 15.0), 640, 480);
            glXSwapBuffers(ca->dpy, ca->win);
            ca->frames_a++;
            GLenum ge = glGetError();
            if (ge != GL_NO_ERROR) {
                fprintf(stderr, "test_glx[ctd-fu] ThreadA: ERROR warmup frame %d GL error 0x%x\n", f, ge);
                ca->errors_a++;
            }
        }
    }

    pthread_barrier_wait(&ca->b_bound);
    pthread_barrier_wait(&ca->b_destroyed);

    if (bound_ok && ca->ctx3 != NULL) {
        /* Subtest A: attempt switch to ctx3 (held by Thread B -> BadAccess -> False) */
        int (*old_handler)(Display *, XErrorEvent *) = XSetErrorHandler(ctd_ignore_x_error);
        Bool sw_ok = glXMakeCurrent(ca->dpy, ca->win, ca->ctx3);
        XSync(ca->dpy, False);
        XSetErrorHandler(old_handler);

        if (sw_ok) {
            fprintf(stderr, "test_glx[ctd-fu] ThreadA: ERROR expected failed switch to busy ctx3, got True\n");
            ca->errors_a++;
        } else {
            ca->failed_switch_ok = true;
        }
    }

    pthread_barrier_wait(&ca->b_after_switch);

    if (bound_ok) {
        /* Verify rollback restored ctx2 interop & render 12 frames cleanly */
        for (int f = 0; f < 12; f++) {
            draw_triangle((float)((f + 5) * 15.0), 640, 480);
            glXSwapBuffers(ca->dpy, ca->win);
            ca->frames_a++;

            GLenum ge = glGetError();
            GLXContext cur_c = glXGetCurrentContext();
            GLXDrawable cur_d = glXGetCurrentDrawable();
            GLint dfb = -1, rfb = -1;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
            if (ge != GL_NO_ERROR || cur_c != ca->ctx2 || cur_d != ca->win || dfb != 0 || rfb != 0) {
                fprintf(stderr, "test_glx[ctd-fu] ThreadA: ERROR post-switch-rollback frame %d ge=0x%x ctx=%p draw=0x%lx dfb=%d rfb=%d\n",
                        f, ge, (void *)cur_c, (unsigned long)cur_d, dfb, rfb);
                ca->errors_a++;
            }
        }

        if (ca->expect_failed_unbind) {
            /* Subtest B: fault-injected failed unbind -> rollback -> 12 clean frames */
            Bool ub1 = glXMakeCurrent(ca->dpy, None, NULL);
            if (ub1) {
                fprintf(stderr, "test_glx[ctd-fu] ThreadA: ERROR expected failed unbind under fault-inject, got True\n");
                ca->errors_a++;
            } else {
                ca->failed_unbind_ok = true;
                for (int f = 0; f < 12; f++) {
                    draw_triangle((float)((f + 17) * 15.0), 640, 480);
                    glXSwapBuffers(ca->dpy, ca->win);
                    ca->frames_a++;

                    GLenum ge = glGetError();
                    GLXContext cur_c = glXGetCurrentContext();
                    GLXDrawable cur_d = glXGetCurrentDrawable();
                    GLint dfb = -1, rfb = -1;
                    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
                    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
                    if (ge != GL_NO_ERROR || cur_c != ca->ctx2 || cur_d != ca->win || dfb != 0 || rfb != 0) {
                        fprintf(stderr, "test_glx[ctd-fu] ThreadA: ERROR post-unbind-rollback frame %d ge=0x%x ctx=%p draw=0x%lx dfb=%d rfb=%d\n",
                                f, ge, (void *)cur_c, (unsigned long)cur_d, dfb, rfb);
                        ca->errors_a++;
                    }
                }
            }
        }

        /* Final clean unbind -> completes deferred teardown of ctx2 */
        if (!glXMakeCurrent(ca->dpy, None, NULL)) {
            fprintf(stderr, "test_glx[ctd-fu] ThreadA: ERROR final unbind ctx2 failed\n");
            ca->errors_a++;
        }
    }
    return NULL;
}

static void *ctd_fu_thread_b(void *arg) {
    CtdFailedUnbindArgs *ca = (CtdFailedUnbindArgs *)arg;
    pthread_barrier_wait(&ca->b_bound);

    /* Destroy ctx2 from Thread B while Thread A still holds ctx2 */
    glXDestroyContext(ca->dpy, ca->ctx2);

    /* Create and hold ctx3 on win3 so Thread A's switch attempt fails with BadAccess */
    Window win3 = create_test_window(ca->dpy, ca->screen, ca->vi, ca->cmap, 320, 240, true, "test_glx (ctd-fu win3)");
    GLXContext ctx3 = glXCreateNewContext(ca->dpy, ca->fbc, GLX_RGBA_TYPE, NULL, True);
    bool ctx3_bound = false;
    if (win3 == None || !ctx3 || !glXMakeCurrent(ca->dpy, win3, ctx3)) {
        fprintf(stderr, "test_glx[ctd-fu] ThreadB: ERROR ctx3 create/bind failed\n");
        ca->errors_b++;
    } else {
        ctx3_bound = true;
        ca->ctx3 = ctx3;
        for (int f = 0; f < 2; f++) {
            draw_triangle((float)(f * 20.0), 320, 240);
            glXSwapBuffers(ca->dpy, win3);
            ca->frames_b++;
        }
    }

    pthread_barrier_wait(&ca->b_destroyed);
    pthread_barrier_wait(&ca->b_after_switch);

    if (ctx3_bound) {
        for (int f = 0; f < 5; f++) {
            draw_triangle((float)((f + 2) * 20.0), 320, 240);
            glXSwapBuffers(ca->dpy, win3);
            ca->frames_b++;
            GLenum ge = glGetError();
            if (ge != GL_NO_ERROR) {
                fprintf(stderr, "test_glx[ctd-fu] ThreadB: ERROR ctx3 frame %d GL error 0x%x\n", f, ge);
                ca->errors_b++;
            }
        }
        if (!glXMakeCurrent(ca->dpy, None, NULL)) {
            fprintf(stderr, "test_glx[ctd-fu] ThreadB: ERROR unbind ctx3 failed\n");
            ca->errors_b++;
        }
    }
    if (ctx3) glXDestroyContext(ca->dpy, ctx3);
    if (win3 != None) {
        XDestroyWindow(ca->dpy, win3);
        XSync(ca->dpy, False);
    }
    return NULL;
}

/* -------------------------------------------------------------------------- */
/* P1 Concurrent Lifecycle Stress Suite (--test-concurrent-stress / -fi)      */
/* -------------------------------------------------------------------------- */

static uint64_t mono_now_ns_test(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

typedef struct {
    Display *dpy;
    int screen;
    GLXFBConfig fbc;
    XVisualInfo *vi;
    Colormap cmap;
    bool ok;
} CsWarmupArgs;

static void *cs_warmup_worker(void *arg) {
    CsWarmupArgs *wa = (CsWarmupArgs *)arg;
    Window xwin = create_test_window(wa->dpy, wa->screen, wa->vi, wa->cmap, 160, 120, true, "test_glx (cs warmup)");
    GLXWindow gwin = (xwin != None) ? glXCreateWindow(wa->dpy, wa->fbc, xwin, NULL) : None;
    GLXContext ctx = glXCreateNewContext(wa->dpy, wa->fbc, GLX_RGBA_TYPE, NULL, True);
    bool vk_ok = false;
    if (xwin != None && gwin != None && ctx != NULL &&
        glXMakeContextCurrent(wa->dpy, gwin, gwin, ctx)) {
        draw_triangle(10.0f, 160, 120);
        glXSwapBuffers(wa->dpy, gwin);
        glXMakeContextCurrent(wa->dpy, None, None, NULL);
        vk_ok = true;
    }
    if (ctx) glXDestroyContext(wa->dpy, ctx);
    if (gwin != None) glXDestroyWindow(wa->dpy, gwin);
    if (xwin != None) XDestroyWindow(wa->dpy, xwin);

    /* Also settle one-time native GLX WSI FDs via draw != read passthrough (never hits Vulkan FI) */
    Window w_nat = create_test_window(wa->dpy, wa->screen, wa->vi, wa->cmap, 160, 120, true, "test_glx (cs warmup nat)");
    static const int pbuf_attr[] = {
        GLX_PBUFFER_WIDTH, 1,
        GLX_PBUFFER_HEIGHT, 1,
        GLX_PRESERVED_CONTENTS, False,
        None
    };
    GLXPbuffer pbuf = glXCreatePbuffer(wa->dpy, wa->fbc, pbuf_attr);
    GLXContext ctx_nat = glXCreateNewContext(wa->dpy, wa->fbc, GLX_RGBA_TYPE, NULL, True);
    if (w_nat != None && pbuf != None && ctx_nat != NULL &&
        glXMakeContextCurrent(wa->dpy, w_nat, pbuf, ctx_nat)) {
        draw_triangle(20.0f, 160, 120);
        glXSwapBuffers(wa->dpy, w_nat);
        glXMakeContextCurrent(wa->dpy, None, None, NULL);
    }
    if (ctx_nat) glXDestroyContext(wa->dpy, ctx_nat);
    if (pbuf != None) glXDestroyPbuffer(wa->dpy, pbuf);
    if (w_nat != None) XDestroyWindow(wa->dpy, w_nat);

    XSync(wa->dpy, False);
    wa->ok = vk_ok;
    return NULL;
}

typedef struct {
    Display *dpy;
    Window win;
    GLXContext ctx;
    pthread_barrier_t b_go;
    pthread_barrier_t b_after_bind;
    int wins;
    unsigned long frames;
    unsigned long errors;
} CsFirstBindRaceArgs;

static void *cs_first_bind_race_worker(void *arg) {
    CsFirstBindRaceArgs *ra = (CsFirstBindRaceArgs *)arg;
    pthread_barrier_wait(&ra->b_go);
    Bool ok = glXMakeCurrent(ra->dpy, ra->win, ra->ctx);
    pthread_barrier_wait(&ra->b_after_bind);
    if (ok) {
        __atomic_fetch_add(&ra->wins, 1, __ATOMIC_RELAXED);
        for (int f = 0; f < 2; f++) {
            draw_triangle((float)(f * 20.0), 240, 180);
            glXSwapBuffers(ra->dpy, ra->win);
            __atomic_fetch_add(&ra->frames, 1, __ATOMIC_RELAXED);
            GLenum ge = glGetError();
            if (ge != GL_NO_ERROR) {
                fprintf(stderr, "test_glx[cs-s1-race]: ERROR winner frame %d GL error 0x%x\n", f, ge);
                __atomic_fetch_add(&ra->errors, 1, __ATOMIC_RELAXED);
            }
        }
        if (!glXMakeCurrent(ra->dpy, None, NULL)) {
            fprintf(stderr, "test_glx[cs-s1-race]: ERROR winner unbind failed\n");
            __atomic_fetch_add(&ra->errors, 1, __ATOMIC_RELAXED);
        }
    }
    return NULL;
}

typedef struct {
    Display *dpy;
    Window win;
    GLXContext ctx;
    pthread_barrier_t b_bound;
    unsigned long frames;
    unsigned long errors;
} CsCtdSwapArgs;

static void *cs_ctd_swap_owner(void *arg) {
    CsCtdSwapArgs *a = (CsCtdSwapArgs *)arg;
    bool bound = false;
    if (!glXMakeCurrent(a->dpy, a->win, a->ctx)) {
        fprintf(stderr, "test_glx[cs-s1-ctd]: ERROR owner initial bind failed\n");
        __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
    } else {
        bound = true;
        for (int f = 0; f < 2; f++) {
            draw_triangle((float)(f * 15.0), 240, 180);
            glXSwapBuffers(a->dpy, a->win);
            __atomic_fetch_add(&a->frames, 1, __ATOMIC_RELAXED);
        }
    }
    pthread_barrier_wait(&a->b_bound);
    if (bound) {
        for (int f = 0; f < 10; f++) {
            draw_triangle((float)((f + 2) * 15.0), 240, 180);
            glXSwapBuffers(a->dpy, a->win);
            __atomic_fetch_add(&a->frames, 1, __ATOMIC_RELAXED);
            GLenum ge = glGetError();
            GLXContext cc = glXGetCurrentContext();
            GLXDrawable cd = glXGetCurrentDrawable();
            GLint dfb = -1, rfb = -1;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
            if (ge != GL_NO_ERROR || cc != a->ctx || cd != a->win || dfb != 0 || rfb != 0) {
                fprintf(stderr, "test_glx[cs-s1-ctd]: ERROR frame %d ge=0x%x ctx=%p draw=0x%lx dfb=%d rfb=%d\n",
                        f, ge, (void *)cc, (unsigned long)cd, dfb, rfb);
                __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
            }
        }
        if (!glXMakeCurrent(a->dpy, None, NULL)) {
            fprintf(stderr, "test_glx[cs-s1-ctd]: ERROR owner unbind failed\n");
            __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
        }
    }
    return NULL;
}

static void *cs_ctd_swap_destroyer(void *arg) {
    CsCtdSwapArgs *a = (CsCtdSwapArgs *)arg;
    pthread_barrier_wait(&a->b_bound);
    glXDestroyContext(a->dpy, a->ctx);
    return NULL;
}

typedef struct {
    Display *dpy;
    GLXWindow gwin;
    GLXContext ctx;
    pthread_barrier_t b_bound;
    unsigned long frames;
    unsigned long errors;
} CsDestroyWinSwapArgs;

static void *cs_dw_swap_owner(void *arg) {
    CsDestroyWinSwapArgs *a = (CsDestroyWinSwapArgs *)arg;
    bool bound = false;
    if (!glXMakeContextCurrent(a->dpy, a->gwin, a->gwin, a->ctx)) {
        fprintf(stderr, "test_glx[cs-s2-dw]: ERROR owner bind gwin failed\n");
        __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
    } else {
        bound = true;
        for (int f = 0; f < 3; f++) {
            draw_triangle((float)(f * 15.0), 320, 240);
            glXSwapBuffers(a->dpy, a->gwin);
            __atomic_fetch_add(&a->frames, 1, __ATOMIC_RELAXED);
        }
    }
    pthread_barrier_wait(&a->b_bound);
    if (bound) {
        for (int f = 0; f < 15; f++) {
            draw_triangle((float)((f + 3) * 15.0), 320, 240);
            glXSwapBuffers(a->dpy, a->gwin);
            __atomic_fetch_add(&a->frames, 1, __ATOMIC_RELAXED);
            GLenum ge = glGetError();
            GLint dfb = -1, rfb = -1;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
            if (ge != GL_NO_ERROR || dfb != 0 || rfb != 0) {
                fprintf(stderr, "test_glx[cs-s2-dw]: ERROR frame %d ge=0x%x dfb=%d rfb=%d\n",
                        f, ge, dfb, rfb);
                __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
            }
        }
        if (!glXMakeContextCurrent(a->dpy, None, None, NULL)) {
            fprintf(stderr, "test_glx[cs-s2-dw]: ERROR owner unbind failed\n");
            __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
        }
    }
    glXDestroyContext(a->dpy, a->ctx);
    return NULL;
}

static void *cs_dw_destroyer(void *arg) {
    CsDestroyWinSwapArgs *a = (CsDestroyWinSwapArgs *)arg;
    pthread_barrier_wait(&a->b_bound);
    glXDestroyWindow(a->dpy, a->gwin);
    return NULL;
}

typedef struct {
    Display *dpy;
    Window win;
    GLXContext ctx_a;
    GLXContext ctx_b;
    pthread_barrier_t b_a_ready;
    pthread_barrier_t b_b_bound;
    pthread_barrier_t b_render_done;
    pthread_barrier_t b_b_done;
    unsigned long frames;
    unsigned long errors;
} CsP1bArgs;

static void *cs_p1b_thread_a(void *arg) {
    CsP1bArgs *a = (CsP1bArgs *)arg;
    bool bound = false;
    if (!glXMakeCurrent(a->dpy, a->win, a->ctx_a)) {
        fprintf(stderr, "test_glx[cs-s2-p1b]: ERROR ThreadA bind failed\n");
        __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
    } else {
        bound = true;
        for (int f = 0; f < 4; f++) {
            draw_triangle((float)(f * 15.0), 320, 240);
            glXSwapBuffers(a->dpy, a->win);
            __atomic_fetch_add(&a->frames, 1, __ATOMIC_RELAXED);
        }
    }
    pthread_barrier_wait(&a->b_a_ready);
    pthread_barrier_wait(&a->b_b_bound);
    if (bound) {
        for (int f = 0; f < 15; f++) {
            draw_triangle((float)((f + 4) * 15.0), 320, 240);
            glXSwapBuffers(a->dpy, a->win);
            __atomic_fetch_add(&a->frames, 1, __ATOMIC_RELAXED);
            GLenum ge = glGetError();
            GLint dfb = -1, rfb = -1;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
            if (ge != GL_NO_ERROR || dfb != 0 || rfb != 0) {
                fprintf(stderr, "test_glx[cs-s2-p1b]: ERROR ThreadA concurrent frame %d ge=0x%x dfb=%d rfb=%d\n",
                        f, ge, dfb, rfb);
                __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
            }
        }
    }
    pthread_barrier_wait(&a->b_render_done);
    pthread_barrier_wait(&a->b_b_done);
    if (bound) {
        for (int f = 0; f < 5; f++) {
            draw_triangle((float)((f + 19) * 15.0), 320, 240);
            glXSwapBuffers(a->dpy, a->win);
            __atomic_fetch_add(&a->frames, 1, __ATOMIC_RELAXED);
            GLenum ge = glGetError();
            GLXDrawable cd = glXGetCurrentDrawable();
            GLint dfb = -1, rfb = -1;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
            if (ge != GL_NO_ERROR || cd != a->win || dfb != 0 || rfb != 0) {
                fprintf(stderr, "test_glx[cs-s2-p1b]: ERROR ThreadA post frame %d ge=0x%x draw=0x%lx dfb=%d rfb=%d\n",
                        f, ge, (unsigned long)cd, dfb, rfb);
                __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
            }
        }
        if (!glXMakeCurrent(a->dpy, None, NULL)) {
            fprintf(stderr, "test_glx[cs-s2-p1b]: ERROR ThreadA unbind failed\n");
            __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
        }
    }
    glXDestroyContext(a->dpy, a->ctx_a);
    return NULL;
}

static void *cs_p1b_thread_b(void *arg) {
    CsP1bArgs *a = (CsP1bArgs *)arg;
    pthread_barrier_wait(&a->b_a_ready);
    bool bound = false;
    if (!glXMakeCurrent(a->dpy, a->win, a->ctx_b)) {
        fprintf(stderr, "test_glx[cs-s2-p1b]: ERROR ThreadB bind failed\n");
        __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
    } else {
        bound = true;
    }
    pthread_barrier_wait(&a->b_b_bound);
    if (bound) {
        for (int f = 0; f < 15; f++) {
            draw_triangle((float)((f + 10) * 18.0), 320, 240);
            glXSwapBuffers(a->dpy, a->win);
            __atomic_fetch_add(&a->frames, 1, __ATOMIC_RELAXED);
            GLenum ge = glGetError();
            GLint dfb = -1, rfb = -1;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
            if (ge != GL_NO_ERROR || dfb != 0 || rfb != 0) {
                fprintf(stderr, "test_glx[cs-s2-p1b]: ERROR ThreadB concurrent frame %d ge=0x%x dfb=%d rfb=%d\n",
                        f, ge, dfb, rfb);
                __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
            }
        }
    }
    pthread_barrier_wait(&a->b_render_done);
    if (bound) {
        if (!glXMakeCurrent(a->dpy, None, NULL)) {
            fprintf(stderr, "test_glx[cs-s2-p1b]: ERROR ThreadB unbind failed\n");
            __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
        }
    }
    glXDestroyContext(a->dpy, a->ctx_b);
    pthread_barrier_wait(&a->b_b_done);
    return NULL;
}

enum {
    CS_CTX1_NONE = 0,
    CS_CTX1_ACTIVE = 1,
    CS_CTX1_DESTROYED_BY_B = 2
};

typedef struct {
    Display *dpy;
    int screen;
    GLXFBConfig fbc;
    XVisualInfo *vi;
    Colormap cmap;
    Window w1;
    int w1_w;
    int w1_h;
    bool native_mode;

    pthread_barrier_t b_start;
    pthread_mutex_t ctx1_mu;
    GLXContext active_ctx1;
    int ctx1_state;
    int abort_stage3;

    uint64_t stage_start_ns;
    unsigned int watchdog_timeout_sec;
    bool watchdog_from_env;
    uint64_t heartbeat_ns[4];
    uint64_t progress_count[4];
    const char *thread_phase[4];
    int thread_done[4];
    int workers_bcd_done;
    int stop_watchdog;

    unsigned long ctx_created;
    unsigned long ctx_destroyed;
    unsigned long ctx_reuses;
    unsigned long surf_created;
    unsigned long surf_destroyed;
    unsigned long interleavings;
    unsigned long frames;
    unsigned long errors;
} CsStage3State;

static unsigned int cs_get_watchdog_timeout_sec(bool *from_env_out) {
    if (from_env_out) *from_env_out = false;
    const char *env = getenv("GLX_TEST_WATCHDOG_SECONDS");
    if (!env || env[0] == '\0') return 10U;
    errno = 0;
    char *end = NULL;
    long v = strtol(env, &end, 10);
    if (end == env || errno != 0) return 10U;
    while (*end == ' ' || *end == '\t') end++;
    if (*end != '\0' || v <= 0) return 10U;
    if (v > 300) v = 300;
    if (from_env_out) *from_env_out = true;
    return (unsigned int)v;
}

static inline void cs_stage3_heartbeat(CsStage3State *st, int tid, const char *phase) {
    __atomic_store_n(&st->thread_phase[tid], phase, __ATOMIC_RELEASE);
    __atomic_fetch_add(&st->progress_count[tid], 1, __ATOMIC_RELAXED);
    __atomic_store_n(&st->heartbeat_ns[tid], mono_now_ns_test(), __ATOMIC_RELEASE);
}

static void *cs_stage3_watchdog(void *arg) {
    static const char *const k_names[4] = {
        "A(w1_render)", "B(wb_ctd)", "C(wave_churn)", "D(resize_churn)"
    };
    CsStage3State *st = (CsStage3State *)arg;
    uint64_t timeout_ns = (uint64_t)st->watchdog_timeout_sec * 1000000000ULL;
    struct timespec sleep_ts = { .tv_sec = 0, .tv_nsec = 100000000L }; /* 100ms */
    while (!__atomic_load_n(&st->stop_watchdog, __ATOMIC_ACQUIRE)) {
        nanosleep(&sleep_ts, NULL);
        uint64_t now = mono_now_ns_test();
        for (int t = 0; t < 4; t++) {
            if (__atomic_load_n(&st->thread_done[t], __ATOMIC_ACQUIRE)) continue;
            uint64_t hb = __atomic_load_n(&st->heartbeat_ns[t], __ATOMIC_ACQUIRE);
            if (hb > 0 && now > hb && (now - hb) > timeout_ns) {
                double stall_s = (double)(now - hb) * 1e-9;
                double elapsed_s = (now > st->stage_start_ns)
                                       ? ((double)(now - st->stage_start_ns) * 1e-9)
                                       : 0.0;
                uint64_t prog = __atomic_load_n(&st->progress_count[t], __ATOMIC_ACQUIRE);
                const char *phase = __atomic_load_n(&st->thread_phase[t], __ATOMIC_ACQUIRE);
                fprintf(stderr,
                        "test_glx[concurrent-stress]: FATAL Stage 3 deadlock watchdog triggered "
                        "(stage=Stage3/4-thread-interleaving, thread=%d/%s, subphase=%s, "
                        "last_hb_progress=%llu, hb_age=%.3fs/%.0fms, stage_elapsed=%.3fs, "
                        "timeout=%us [%s])\n",
                        t, k_names[t], phase ? phase : "unknown",
                        (unsigned long long)prog, stall_s, stall_s * 1000.0,
                        elapsed_s, st->watchdog_timeout_sec,
                        st->watchdog_from_env ? "GLX_TEST_WATCHDOG_SECONDS" : "default");
                fprintf(stderr, "test_glx[concurrent-stress]: Stage 3 worker progress summary:\n");
                for (int j = 0; j < 4; j++) {
                    int done_j = __atomic_load_n(&st->thread_done[j], __ATOMIC_ACQUIRE);
                    uint64_t hb_j = __atomic_load_n(&st->heartbeat_ns[j], __ATOMIC_ACQUIRE);
                    uint64_t prog_j = __atomic_load_n(&st->progress_count[j], __ATOMIC_ACQUIRE);
                    const char *phase_j = __atomic_load_n(&st->thread_phase[j], __ATOMIC_ACQUIRE);
                    double age_j = (hb_j > 0 && now > hb_j) ? ((double)(now - hb_j) * 1e-9) : 0.0;
                    bool stalled_j = (!done_j && hb_j > 0 && now > hb_j && (now - hb_j) > timeout_ns);
                    fprintf(stderr,
                            "  worker[%d] %-14s: state=%s subphase=%-18s progress=%llu hb_age=%.3fs\n",
                            j, k_names[j],
                            done_j ? "DONE" : (stalled_j ? "STALLED" : "ACTIVE"),
                            phase_j ? phase_j : "unknown",
                            (unsigned long long)prog_j, age_j);
                }
                fflush(stderr);
                abort();
            }
        }
    }
    return NULL;
}

static void *cs_stage3_thread_a(void *arg) {
    CsStage3State *st = (CsStage3State *)arg;
    cs_stage3_heartbeat(st, 0, "init_ctx1");

    /* Initialize W1 surface & publish active_ctx1 BEFORE releasing B/C/D on b_start */
    GLXContext cur_ctx = glXCreateNewContext(st->dpy, st->fbc, GLX_RGBA_TYPE, NULL, True);
    if (!cur_ctx) {
        fprintf(stderr, "test_glx[cs-s3-A]: ERROR initial ctx1 create failed\n");
        __atomic_fetch_add(&st->errors, 1, __ATOMIC_RELAXED);
        __atomic_store_n(&st->abort_stage3, 1, __ATOMIC_RELEASE);
        pthread_barrier_wait(&st->b_start);
        cs_stage3_heartbeat(st, 0, "done");
        __atomic_store_n(&st->thread_done[0], 1, __ATOMIC_RELEASE);
        return NULL;
    }
    __atomic_fetch_add(&st->ctx_created, 1, __ATOMIC_RELAXED);

    if (!glXMakeCurrent(st->dpy, st->w1, cur_ctx)) {
        fprintf(stderr, "test_glx[cs-s3-A]: ERROR initial ctx1 bind failed\n");
        __atomic_fetch_add(&st->errors, 1, __ATOMIC_RELAXED);
        glXDestroyContext(st->dpy, cur_ctx);
        __atomic_fetch_add(&st->ctx_destroyed, 1, __ATOMIC_RELAXED);
        __atomic_store_n(&st->abort_stage3, 1, __ATOMIC_RELEASE);
        pthread_barrier_wait(&st->b_start);
        cs_stage3_heartbeat(st, 0, "done");
        __atomic_store_n(&st->thread_done[0], 1, __ATOMIC_RELEASE);
        return NULL;
    }

    cs_stage3_heartbeat(st, 0, "w1_warmup");
    for (int f = 0; f < 4; f++) {
        int cw = __atomic_load_n(&st->w1_w, __ATOMIC_RELAXED);
        int ch = __atomic_load_n(&st->w1_h, __ATOMIC_RELAXED);
        draw_triangle((float)(f * 15.0), cw, ch);
        glXSwapBuffers(st->dpy, st->w1);
        __atomic_fetch_add(&st->frames, 1, __ATOMIC_RELAXED);
    }

    pthread_mutex_lock(&st->ctx1_mu);
    st->active_ctx1 = cur_ctx;
    st->ctx1_state = CS_CTX1_ACTIVE;
    pthread_mutex_unlock(&st->ctx1_mu);

    cs_stage3_heartbeat(st, 0, "barrier_wait");
    pthread_barrier_wait(&st->b_start);
    cs_stage3_heartbeat(st, 0, "render_loop");

    unsigned long iter = 0;
    int pending_frames = 0;
    bool cur_destroyed_by_b = false;
    while (__atomic_load_n(&st->workers_bcd_done, __ATOMIC_ACQUIRE) < 3 || cur_destroyed_by_b) {
        cs_stage3_heartbeat(st, 0, "render_loop");
        int cw = __atomic_load_n(&st->w1_w, __ATOMIC_RELAXED);
        int ch = __atomic_load_n(&st->w1_h, __ATOMIC_RELAXED);
        draw_triangle((float)((iter % 360) * 5.0), cw, ch);
        glXSwapBuffers(st->dpy, st->w1);
        __atomic_fetch_add(&st->frames, 1, __ATOMIC_RELAXED);
        iter++;

        GLenum ge = glGetError();
        GLint dfb = -1, rfb = -1;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
        if (ge != GL_NO_ERROR || dfb != 0 || rfb != 0) {
            fprintf(stderr, "test_glx[cs-s3-A]: ERROR iter %lu ge=0x%x dfb=%d rfb=%d\n",
                    iter, ge, dfb, rfb);
            __atomic_fetch_add(&st->errors, 1, __ATOMIC_RELAXED);
        }

        if (!cur_destroyed_by_b) {
            pthread_mutex_lock(&st->ctx1_mu);
            if (st->ctx1_state == CS_CTX1_DESTROYED_BY_B) {
                cur_destroyed_by_b = true;
                pending_frames = 0;
            }
            pthread_mutex_unlock(&st->ctx1_mu);
        } else {
            pending_frames++;
            if (pending_frames >= 5) {
                cs_stage3_heartbeat(st, 0, "ctx1_switch");
                /* Transition cleanly to a fresh context (finalizes deferred destroy of cur_ctx) */
                GLXContext next_ctx = glXCreateNewContext(st->dpy, st->fbc, GLX_RGBA_TYPE, NULL, True);
                if (!next_ctx) {
                    fprintf(stderr, "test_glx[cs-s3-A]: ERROR fresh ctx1 create failed\n");
                    __atomic_fetch_add(&st->errors, 1, __ATOMIC_RELAXED);
                    break;
                }
                __atomic_fetch_add(&st->ctx_created, 1, __ATOMIC_RELAXED);
                __atomic_fetch_add(&st->ctx_reuses, 1, __ATOMIC_RELAXED);
                if (!glXMakeCurrent(st->dpy, st->w1, next_ctx)) {
                    fprintf(stderr, "test_glx[cs-s3-A]: ERROR switch to fresh ctx1 failed\n");
                    __atomic_fetch_add(&st->errors, 1, __ATOMIC_RELAXED);
                    glXDestroyContext(st->dpy, next_ctx);
                    __atomic_fetch_add(&st->ctx_destroyed, 1, __ATOMIC_RELAXED);
                    break;
                }
                cur_ctx = next_ctx;
                cur_destroyed_by_b = false;
                pending_frames = 0;
                pthread_mutex_lock(&st->ctx1_mu);
                st->active_ctx1 = cur_ctx;
                st->ctx1_state = CS_CTX1_ACTIVE;
                pthread_mutex_unlock(&st->ctx1_mu);
            }
        }
    }

    cs_stage3_heartbeat(st, 0, "final_unbind");
    if (!glXMakeCurrent(st->dpy, None, NULL)) {
        fprintf(stderr, "test_glx[cs-s3-A]: ERROR final unbind failed\n");
        __atomic_fetch_add(&st->errors, 1, __ATOMIC_RELAXED);
    }

    bool need_destroy = false;
    pthread_mutex_lock(&st->ctx1_mu);
    if (st->ctx1_state == CS_CTX1_ACTIVE && st->active_ctx1 == cur_ctx) {
        need_destroy = true;
        st->ctx1_state = CS_CTX1_NONE;
        st->active_ctx1 = NULL;
    }
    pthread_mutex_unlock(&st->ctx1_mu);
    if (need_destroy) {
        glXDestroyContext(st->dpy, cur_ctx);
        __atomic_fetch_add(&st->ctx_destroyed, 1, __ATOMIC_RELAXED);
    }

    cs_stage3_heartbeat(st, 0, "done");
    __atomic_store_n(&st->thread_done[0], 1, __ATOMIC_RELEASE);
    return NULL;
}

static void *cs_stage3_thread_b(void *arg) {
    CsStage3State *st = (CsStage3State *)arg;
    cs_stage3_heartbeat(st, 1, "barrier_wait");
    pthread_barrier_wait(&st->b_start);
    struct timespec poll_ts = { .tv_sec = 0, .tv_nsec = 5000000L }; /* 5ms */

    for (int i = 0; i < 6; i++) {
        cs_stage3_heartbeat(st, 1, "wb_churn");
        if (i == 0) {
            const char *sim_stall = getenv("GLX_TEST_WATCHDOG_SIMULATE_STALL");
            if (sim_stall && strcmp(sim_stall, "1") == 0) {
                struct timespec stall_ts = { .tv_sec = (time_t)(st->watchdog_timeout_sec + 2U), .tv_nsec = 0 };
                nanosleep(&stall_ts, NULL);
            }
        }
        Window wb = create_test_window(st->dpy, st->screen, st->vi, st->cmap, 200, 150, true, "test_glx (cs s3 B)");
        GLXContext cb = glXCreateNewContext(st->dpy, st->fbc, GLX_RGBA_TYPE, NULL, True);
        if (wb != None) __atomic_fetch_add(&st->surf_created, 1, __ATOMIC_RELAXED);
        if (cb != NULL) __atomic_fetch_add(&st->ctx_created, 1, __ATOMIC_RELAXED);
        if (wb == None || !cb || !glXMakeCurrent(st->dpy, wb, cb)) {
            fprintf(stderr, "test_glx[cs-s3-B]: ERROR iter %d create/bind failed\n", i);
            __atomic_fetch_add(&st->errors, 1, __ATOMIC_RELAXED);
        } else {
            for (int f = 0; f < 2; f++) {
                draw_triangle((float)((i * 2 + f) * 20.0), 200, 150);
                glXSwapBuffers(st->dpy, wb);
                __atomic_fetch_add(&st->frames, 1, __ATOMIC_RELAXED);
                GLenum ge = glGetError();
                if (ge != GL_NO_ERROR) {
                    fprintf(stderr, "test_glx[cs-s3-B]: ERROR iter %d frame %d ge=0x%x\n", i, f, ge);
                    __atomic_fetch_add(&st->errors, 1, __ATOMIC_RELAXED);
                }
            }
            if (!glXMakeCurrent(st->dpy, None, NULL)) {
                fprintf(stderr, "test_glx[cs-s3-B]: ERROR iter %d unbind failed\n", i);
                __atomic_fetch_add(&st->errors, 1, __ATOMIC_RELAXED);
            }
        }
        if (cb) {
            glXDestroyContext(st->dpy, cb);
            __atomic_fetch_add(&st->ctx_destroyed, 1, __ATOMIC_RELAXED);
        }
        if (wb != None) {
            XDestroyWindow(st->dpy, wb);
            XSync(st->dpy, False);
            __atomic_fetch_add(&st->surf_destroyed, 1, __ATOMIC_RELAXED);
        }

        /* Timed cross-thread glXDestroyContext(ctx1) on iterations 1, 3, 5 */
        if ((i & 1) == 1) {
            GLXContext victim = NULL;
            while (!__atomic_load_n(&st->abort_stage3, __ATOMIC_ACQUIRE)) {
                cs_stage3_heartbeat(st, 1, "ctx1_destroy_wait");
                pthread_mutex_lock(&st->ctx1_mu);
                if (st->ctx1_state == CS_CTX1_ACTIVE && st->active_ctx1 != NULL) {
                    victim = st->active_ctx1;
                    st->ctx1_state = CS_CTX1_DESTROYED_BY_B;
                    pthread_mutex_unlock(&st->ctx1_mu);
                    break;
                }
                pthread_mutex_unlock(&st->ctx1_mu);
                nanosleep(&poll_ts, NULL);
            }
            if (victim != NULL) {
                glXDestroyContext(st->dpy, victim);
                __atomic_fetch_add(&st->ctx_destroyed, 1, __ATOMIC_RELAXED);
                __atomic_fetch_add(&st->interleavings, 1, __ATOMIC_RELAXED);
            }
        }
    }

    cs_stage3_heartbeat(st, 1, "done");
    __atomic_fetch_add(&st->workers_bcd_done, 1, __ATOMIC_RELEASE);
    __atomic_store_n(&st->thread_done[1], 1, __ATOMIC_RELEASE);
    return NULL;
}

static void *cs_stage3_thread_c(void *arg) {
    CsStage3State *st = (CsStage3State *)arg;
    cs_stage3_heartbeat(st, 2, "barrier_wait");
    pthread_barrier_wait(&st->b_start);

    for (int wave = 0; wave < 2; wave++) {
        Window wins[4] = { None, None, None, None };
        GLXContext ctxs[6] = { NULL, NULL, NULL, NULL, NULL, NULL };

        for (int w = 0; w < 4; w++) {
            cs_stage3_heartbeat(st, 2, "wave_win_create");
            wins[w] = create_test_window(st->dpy, st->screen, st->vi, st->cmap, 180, 140, true, "test_glx (cs s3 C)");
            if (wins[w] != None) {
                __atomic_fetch_add(&st->surf_created, 1, __ATOMIC_RELAXED);
            } else {
                __atomic_fetch_add(&st->errors, 1, __ATOMIC_RELAXED);
            }
        }
        for (int c = 0; c < 6; c++) {
            cs_stage3_heartbeat(st, 2, "wave_ctx_swap");
            ctxs[c] = glXCreateNewContext(st->dpy, st->fbc, GLX_RGBA_TYPE, NULL, True);
            if (!ctxs[c]) {
                __atomic_fetch_add(&st->errors, 1, __ATOMIC_RELAXED);
                continue;
            }
            __atomic_fetch_add(&st->ctx_created, 1, __ATOMIC_RELAXED);
            if (wave > 0) __atomic_fetch_add(&st->ctx_reuses, 1, __ATOMIC_RELAXED);
            Window target = wins[c % 4];
            if (target != None && glXMakeCurrent(st->dpy, target, ctxs[c])) {
                draw_triangle((float)((wave * 6 + c) * 25.0), 180, 140);
                glXSwapBuffers(st->dpy, target);
                __atomic_fetch_add(&st->frames, 1, __ATOMIC_RELAXED);
                GLenum ge = glGetError();
                if (ge != GL_NO_ERROR) {
                    fprintf(stderr, "test_glx[cs-s3-C]: ERROR wave %d ctx %d ge=0x%x\n", wave, c, ge);
                    __atomic_fetch_add(&st->errors, 1, __ATOMIC_RELAXED);
                }
                if (!glXMakeCurrent(st->dpy, None, NULL)) {
                    fprintf(stderr, "test_glx[cs-s3-C]: ERROR wave %d ctx %d unbind failed\n", wave, c);
                    __atomic_fetch_add(&st->errors, 1, __ATOMIC_RELAXED);
                }
            } else {
                fprintf(stderr, "test_glx[cs-s3-C]: ERROR wave %d ctx %d bind failed\n", wave, c);
                __atomic_fetch_add(&st->errors, 1, __ATOMIC_RELAXED);
            }
        }
        cs_stage3_heartbeat(st, 2, "wave_cleanup");
        for (int c = 0; c < 6; c++) {
            if (ctxs[c]) {
                glXDestroyContext(st->dpy, ctxs[c]);
                __atomic_fetch_add(&st->ctx_destroyed, 1, __ATOMIC_RELAXED);
            }
        }
        for (int w = 0; w < 4; w++) {
            if (wins[w] != None) {
                XDestroyWindow(st->dpy, wins[w]);
                __atomic_fetch_add(&st->surf_destroyed, 1, __ATOMIC_RELAXED);
            }
        }
        XSync(st->dpy, False);
        __atomic_fetch_add(&st->interleavings, 1, __ATOMIC_RELAXED);
    }

    cs_stage3_heartbeat(st, 2, "done");
    __atomic_fetch_add(&st->workers_bcd_done, 1, __ATOMIC_RELEASE);
    __atomic_store_n(&st->thread_done[2], 1, __ATOMIC_RELEASE);
    return NULL;
}

static void *cs_stage3_thread_d(void *arg) {
    CsStage3State *st = (CsStage3State *)arg;
    cs_stage3_heartbeat(st, 3, "barrier_wait");
    pthread_barrier_wait(&st->b_start);

    PFNGLXSWAPINTERVALEXTPROC p_si_ext =
        (PFNGLXSWAPINTERVALEXTPROC)glXGetProcAddressARB((const GLubyte *)"glXSwapIntervalEXT");

    for (int i = 0; i < 6; i++) {
        cs_stage3_heartbeat(st, 3, "w1_resize_si");

        /* Resize W1 + toggle swap interval on W1 cross-thread */
        int nw = 320 + (i % 3) * 80;
        int nh = 240 + (i % 3) * 60;
        __atomic_store_n(&st->w1_w, nw, __ATOMIC_RELAXED);
        __atomic_store_n(&st->w1_h, nh, __ATOMIC_RELAXED);
        XResizeWindow(st->dpy, st->w1, (unsigned int)nw, (unsigned int)nh);
        XFlush(st->dpy);
        if (!st->native_mode && p_si_ext) {
            p_si_ext(st->dpy, st->w1, (i & 1) ? 0 : 1);
        }

        cs_stage3_heartbeat(st, 3, "w2_w3_churn");
        /* Create/destroy churn on W2 and W3 */
        Window w2 = create_test_window(st->dpy, st->screen, st->vi, st->cmap, 200, 150, true, "test_glx (cs s3 W2)");
        Window w3 = create_test_window(st->dpy, st->screen, st->vi, st->cmap, 200, 150, true, "test_glx (cs s3 W3)");
        GLXContext c2 = glXCreateNewContext(st->dpy, st->fbc, GLX_RGBA_TYPE, NULL, True);
        GLXContext c3 = glXCreateNewContext(st->dpy, st->fbc, GLX_RGBA_TYPE, NULL, True);
        if (w2 != None) __atomic_fetch_add(&st->surf_created, 1, __ATOMIC_RELAXED);
        if (w3 != None) __atomic_fetch_add(&st->surf_created, 1, __ATOMIC_RELAXED);
        if (c2) __atomic_fetch_add(&st->ctx_created, 1, __ATOMIC_RELAXED);
        if (c3) __atomic_fetch_add(&st->ctx_created, 1, __ATOMIC_RELAXED);

        if (w2 != None && c2 && glXMakeCurrent(st->dpy, w2, c2)) {
            draw_triangle((float)(i * 30.0), 200, 150);
            glXSwapBuffers(st->dpy, w2);
            __atomic_fetch_add(&st->frames, 1, __ATOMIC_RELAXED);
            if (glGetError() != GL_NO_ERROR) __atomic_fetch_add(&st->errors, 1, __ATOMIC_RELAXED);
            glXMakeCurrent(st->dpy, None, NULL);
        } else {
            fprintf(stderr, "test_glx[cs-s3-D]: ERROR iter %d W2 failed\n", i);
            __atomic_fetch_add(&st->errors, 1, __ATOMIC_RELAXED);
        }

        if (w3 != None && c3 && glXMakeCurrent(st->dpy, w3, c3)) {
            draw_triangle((float)(i * 35.0), 200, 150);
            glXSwapBuffers(st->dpy, w3);
            __atomic_fetch_add(&st->frames, 1, __ATOMIC_RELAXED);
            if (glGetError() != GL_NO_ERROR) __atomic_fetch_add(&st->errors, 1, __ATOMIC_RELAXED);
            glXMakeCurrent(st->dpy, None, NULL);
        } else {
            fprintf(stderr, "test_glx[cs-s3-D]: ERROR iter %d W3 failed\n", i);
            __atomic_fetch_add(&st->errors, 1, __ATOMIC_RELAXED);
        }

        if (c2) { glXDestroyContext(st->dpy, c2); __atomic_fetch_add(&st->ctx_destroyed, 1, __ATOMIC_RELAXED); }
        if (c3) { glXDestroyContext(st->dpy, c3); __atomic_fetch_add(&st->ctx_destroyed, 1, __ATOMIC_RELAXED); }
        if (w2 != None) { XDestroyWindow(st->dpy, w2); __atomic_fetch_add(&st->surf_destroyed, 1, __ATOMIC_RELAXED); }
        if (w3 != None) { XDestroyWindow(st->dpy, w3); __atomic_fetch_add(&st->surf_destroyed, 1, __ATOMIC_RELAXED); }
        XSync(st->dpy, False);
        __atomic_fetch_add(&st->interleavings, 1, __ATOMIC_RELAXED);
    }

    cs_stage3_heartbeat(st, 3, "done");
    __atomic_fetch_add(&st->workers_bcd_done, 1, __ATOMIC_RELEASE);
    __atomic_store_n(&st->thread_done[3], 1, __ATOMIC_RELEASE);
    return NULL;
}

typedef struct {
    Display *dpy;
    int screen;
    GLXFBConfig fbc;
    XVisualInfo *vi;
    Colormap cmap;
    GLXWindow gwin;
    GLXPbuffer pbuf;
    GLXContext ctx1;
    GLXContext ctx2;
    pthread_barrier_t b_step1_done;
    pthread_barrier_t b_step2_done;
    pthread_barrier_t b_pbuf_bound;
    pthread_barrier_t b_fill_done;
    bool p1a_failed_mc_ok;
    unsigned long frames;
    unsigned long errors;
} CsP1aFiArgs;

static void *cs_p1a_fi_thread_a(void *arg) {
    CsP1aFiArgs *a = (CsP1aFiArgs *)arg;
    /* Step 1: bind ctx1 to gwin, swap #2 (Vulkan shim active), unbind (keeps ce1->surf == S, ref_count=1) */
    if (!glXMakeCurrent(a->dpy, a->gwin, a->ctx1)) {
        fprintf(stderr, "test_glx[cs-fi] ThreadA: ERROR step1 bind ctx1 failed\n");
        __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
    } else {
        draw_triangle(10.0f, 320, 240);
        glXSwapBuffers(a->dpy, a->gwin);
        __atomic_fetch_add(&a->frames, 1, __ATOMIC_RELAXED);
        if (glGetError() != GL_NO_ERROR) {
            fprintf(stderr, "test_glx[cs-fi] ThreadA: ERROR step1 GL error\n");
            __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
        }
        if (!glXMakeCurrent(a->dpy, None, NULL)) {
            fprintf(stderr, "test_glx[cs-fi] ThreadA: ERROR step1 unbind failed\n");
            __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
        }
    }

    pthread_barrier_wait(&a->b_step1_done);
    pthread_barrier_wait(&a->b_step2_done);

    /* Step 3: bind ctx1 to 1x1 pbuf (passthrough: is_current=true on Thread A while ce1->surf==S, ref_count==1) */
    if (!glXMakeCurrent(a->dpy, a->pbuf, a->ctx1)) {
        fprintf(stderr, "test_glx[cs-fi] ThreadA: ERROR step3 bind pbuf failed\n");
        __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
    }
    pthread_barrier_wait(&a->b_pbuf_bound);
    pthread_barrier_wait(&a->b_fill_done);

    /* Step 6: rebind ctx1 to gwin (now transactionally detaches ce1->surf, runs natively cleanly) */
    if (!glXMakeCurrent(a->dpy, a->gwin, a->ctx1)) {
        fprintf(stderr, "test_glx[cs-fi] ThreadA: ERROR step6 rebind gwin failed\n");
        __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
    } else {
        for (int f = 0; f < 5; f++) {
            draw_triangle((float)(f * 20.0), 320, 240);
            glXSwapBuffers(a->dpy, a->gwin);
            __atomic_fetch_add(&a->frames, 1, __ATOMIC_RELAXED);
            GLenum ge = glGetError();
            GLXDrawable cd = glXGetCurrentDrawable();
            GLint dfb = -1, rfb = -1;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
            if (ge != GL_NO_ERROR || cd != a->gwin || dfb != 0 || rfb != 0) {
                fprintf(stderr, "test_glx[cs-fi] ThreadA: ERROR step6 frame %d ge=0x%x draw=0x%lx dfb=%d rfb=%d\n",
                        f, ge, (unsigned long)cd, dfb, rfb);
                __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
            }
        }
        glXMakeCurrent(a->dpy, None, NULL);
    }
    glXDestroyContext(a->dpy, a->ctx1);
    return NULL;
}

static void *cs_p1a_fi_thread_b(void *arg) {
    CsP1aFiArgs *a = (CsP1aFiArgs *)arg;
    pthread_barrier_wait(&a->b_step1_done);

    /* Step 2: bind ctx2 to gwin (ref_count=2), swap #3 -> hits FP_SYNC_INTEROP_SWAP (shim_disabled=true, ref_count 2->1) */
    if (!glXMakeCurrent(a->dpy, a->gwin, a->ctx2)) {
        fprintf(stderr, "test_glx[cs-fi] ThreadB: ERROR step2 bind ctx2 failed\n");
        __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
    } else {
        draw_triangle(30.0f, 320, 240);
        glXSwapBuffers(a->dpy, a->gwin);
        __atomic_fetch_add(&a->frames, 1, __ATOMIC_RELAXED);
        if (glGetError() != GL_NO_ERROR) {
            fprintf(stderr, "test_glx[cs-fi] ThreadB: ERROR step2 GL error\n");
            __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
        }
        glXMakeCurrent(a->dpy, None, NULL);
    }
    glXDestroyContext(a->dpy, a->ctx2);
    pthread_barrier_wait(&a->b_step2_done);
    return NULL;
}

static void *cs_p1a_fi_thread_c(void *arg) {
    CsP1aFiArgs *a = (CsP1aFiArgs *)arg;
    pthread_barrier_wait(&a->b_pbuf_bound);

    /* Step 4: attempt MakeCurrent(gwin, ctx1) while ctx1 is current on Thread A -> must fail (BadAccess) */
    int (*old_handler)(Display *, XErrorEvent *) = XSetErrorHandler(ctd_ignore_x_error);
    Bool bad_res = glXMakeCurrent(a->dpy, a->gwin, a->ctx1);
    XSync(a->dpy, False);
    XSetErrorHandler(old_handler);
    if (bad_res) {
        fprintf(stderr, "test_glx[cs-fi] ThreadC: ERROR expected failed MakeCurrent(gwin, ctx1), got True\n");
        __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
    } else {
        a->p1a_failed_mc_ok = true;
    }

    /* Step 5: fill 16 windows/contexts to trigger reclaim check on S (must NOT reclaim while ref_count==1) */
    Window w_fill[16];
    GLXContext c_fill[16];
    for (int i = 0; i < 16; i++) {
        w_fill[i] = create_test_window(a->dpy, a->screen, a->vi, a->cmap, 160, 120, true, "test_glx (cs fi fill)");
        c_fill[i] = glXCreateNewContext(a->dpy, a->fbc, GLX_RGBA_TYPE, NULL, True);
        if (w_fill[i] == None || !c_fill[i] || !glXMakeCurrent(a->dpy, w_fill[i], c_fill[i])) {
            fprintf(stderr, "test_glx[cs-fi] ThreadC: ERROR fill %d failed\n", i);
            __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
        } else {
            draw_triangle((float)(i * 15.0), 160, 120);
            glXSwapBuffers(a->dpy, w_fill[i]);
            __atomic_fetch_add(&a->frames, 1, __ATOMIC_RELAXED);
            if (glGetError() != GL_NO_ERROR) {
                fprintf(stderr, "test_glx[cs-fi] ThreadC: ERROR fill %d GL error\n", i);
                __atomic_fetch_add(&a->errors, 1, __ATOMIC_RELAXED);
            }
            glXMakeCurrent(a->dpy, None, NULL);
        }
    }

    pthread_barrier_wait(&a->b_fill_done);

    for (int i = 0; i < 16; i++) {
        if (c_fill[i]) glXDestroyContext(a->dpy, c_fill[i]);
    }
    for (int i = 0; i < 16; i++) {
        if (w_fill[i] != None) XDestroyWindow(a->dpy, w_fill[i]);
    }
    XSync(a->dpy, False);
    return NULL;
}

int main(int argc, char **argv) {
    XInitThreads();

    double max_seconds = 3.0;
    int width = 800;
    int height = 600;
    int fault_frames = 25;
    int win_a_load = 1;
    bool test_stage2 = false;
    bool test_dlsym = false;
    bool test_fault = false;
    bool test_fault_handoff = false;
    bool test_multi_window = false;
    bool test_gl_error_preserve = false;
    bool test_stress = false;
    bool test_cross_thread_destroy = false;
    bool test_cross_thread_destroy_failed_unbind = false;
    bool expect_failed_unbind = false;
    bool test_concurrent_stress = false;
    bool test_concurrent_stress_fi = false;
    int stress_resizes = 60;
    int stress_contexts = 40;
    int stress_windows = 24;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--seconds") == 0 && i + 1 < argc) {
            max_seconds = atof(argv[++i]);
        } else if (strcmp(argv[i], "--width") == 0 && i + 1 < argc) {
            width = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--height") == 0 && i + 1 < argc) {
            height = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            fault_frames = atoi(argv[++i]);
            if (fault_frames < 1) fault_frames = 1;
        } else if (strcmp(argv[i], "--win-a-load") == 0 && i + 1 < argc) {
            win_a_load = atoi(argv[++i]);
            if (win_a_load < 1) win_a_load = 1;
        } else if (strcmp(argv[i], "--test-stage2") == 0) {
            test_stage2 = true;
        } else if (strcmp(argv[i], "--test-dlsym") == 0) {
            test_dlsym = true;
        } else if (strcmp(argv[i], "--test-fault") == 0) {
            test_fault = true;
        } else if (strcmp(argv[i], "--test-fault-handoff") == 0) {
            test_fault_handoff = true;
        } else if (strcmp(argv[i], "--test-multi-window") == 0) {
            test_multi_window = true;
        } else if (strcmp(argv[i], "--test-gl-error-preserve") == 0) {
            test_gl_error_preserve = true;
        } else if (strcmp(argv[i], "--test-stress") == 0) {
            test_stress = true;
        } else if (strcmp(argv[i], "--test-cross-thread-destroy") == 0) {
            test_cross_thread_destroy = true;
        } else if (strcmp(argv[i], "--test-cross-thread-destroy-failed-unbind") == 0) {
            test_cross_thread_destroy_failed_unbind = true;
        } else if (strcmp(argv[i], "--expect-failed-unbind") == 0) {
            expect_failed_unbind = true;
        } else if (strcmp(argv[i], "--test-concurrent-stress") == 0) {
            test_concurrent_stress = true;
        } else if (strcmp(argv[i], "--test-concurrent-stress-fi") == 0) {
            test_concurrent_stress_fi = true;
        } else if (strcmp(argv[i], "--stress-resizes") == 0 && i + 1 < argc) {
            stress_resizes = atoi(argv[++i]);
            if (stress_resizes < 1) stress_resizes = 1;
        } else if (strcmp(argv[i], "--stress-contexts") == 0 && i + 1 < argc) {
            stress_contexts = atoi(argv[++i]);
            if (stress_contexts < 2) stress_contexts = 2;
        } else if (strcmp(argv[i], "--stress-windows") == 0 && i + 1 < argc) {
            stress_windows = atoi(argv[++i]);
            if (stress_windows < 1) stress_windows = 1;
        }
    }

    if (test_multi_window) {
        double dur = (max_seconds > 0.0) ? max_seconds : 3.0;
        MultiWinShared shared;
        memset(&shared, 0, sizeof(shared));
        if (pthread_barrier_init(&shared.start_barrier, NULL, 2) != 0) {
            fprintf(stderr, "test_glx[multi-window]: pthread_barrier_init failed\n");
            return 1;
        }

        MultiWinArgs wa;
        MultiWinArgs wb;
        memset(&wa, 0, sizeof(wa));
        memset(&wb, 0, sizeof(wb));

        wa.idx = 0;
        wa.label = "WinA";
        wa.swap_interval = 1;
        wa.load_iters = win_a_load;
        wa.width = width;
        wa.height = height;
        wa.duration_sec = dur;
        wa.shared = &shared;

        wb.idx = 1;
        wb.label = "WinB";
        wb.swap_interval = 0;
        wb.load_iters = 1;
        wb.width = width;
        wb.height = height;
        wb.duration_sec = dur;
        wb.shared = &shared;

        pthread_t th_a, th_b;
        if (pthread_create(&th_a, NULL, multi_window_worker, &wa) != 0) {
            fprintf(stderr, "test_glx[multi-window]: pthread_create(WinA) failed\n");
            pthread_barrier_destroy(&shared.start_barrier);
            return 1;
        }
        if (pthread_create(&th_b, NULL, multi_window_worker, &wb) != 0) {
            fprintf(stderr, "test_glx[multi-window]: pthread_create(WinB) failed\n");
            shared.ok[1] = false;
            pthread_barrier_wait(&shared.start_barrier);
            pthread_join(th_a, NULL);
            pthread_barrier_destroy(&shared.start_barrier);
            return 1;
        }

        pthread_join(th_a, NULL);
        pthread_join(th_b, NULL);
        pthread_barrier_destroy(&shared.start_barrier);

        printf("test_glx[multi-window] WinA(si=%d,load=%d): frames=%lu measured=%zu elapsed=%.3fs avg_fps=%.1f p50=%.3fms p95=%.3fms p99=%.3fms max=%.3fms low1_fps=%.1f gl_errors=%lu\n",
               wa.swap_interval, wa.load_iters, wa.frames, wa.measured_frames,
               wa.measured_elapsed, wa.avg_fps, wa.p50_ms, wa.p95_ms, wa.p99_ms,
               wa.max_ms, wa.low1_fps, wa.gl_errors);
        printf("test_glx[multi-window] WinB(si=%d,load=%d): frames=%lu measured=%zu elapsed=%.3fs avg_fps=%.1f p50=%.3fms p95=%.3fms p99=%.3fms max=%.3fms low1_fps=%.1f gl_errors=%lu\n",
               wb.swap_interval, wb.load_iters, wb.frames, wb.measured_frames,
               wb.measured_elapsed, wb.avg_fps, wb.p50_ms, wb.p95_ms, wb.p99_ms,
               wb.max_ms, wb.low1_fps, wb.gl_errors);

        bool pass = wa.init_ok && wb.init_ok &&
                    wa.gl_errors == 0 && wb.gl_errors == 0 &&
                    wa.frames > 0 && wb.frames > 0;
        return pass ? 0 : 1;
    }

    Display *dpy = XOpenDisplay(NULL);
    if (!dpy) {
        fprintf(stderr, "test_glx: XOpenDisplay failed\n");
        return 1;
    }
    int screen = DefaultScreen(dpy);

    static const int fb_attribs[] = {
        GLX_X_RENDERABLE, True,
        GLX_DRAWABLE_TYPE, GLX_WINDOW_BIT | GLX_PBUFFER_BIT,
        GLX_RENDER_TYPE, GLX_RGBA_BIT,
        GLX_X_VISUAL_TYPE, GLX_TRUE_COLOR,
        GLX_RED_SIZE, 8,
        GLX_GREEN_SIZE, 8,
        GLX_BLUE_SIZE, 8,
        GLX_ALPHA_SIZE, 8,
        GLX_DEPTH_SIZE, 24,
        GLX_STENCIL_SIZE, 8,
        GLX_DOUBLEBUFFER, True,
        None
    };

    int fb_count = 0;
    GLXFBConfig *fbcs = glXChooseFBConfig(dpy, screen, fb_attribs, &fb_count);
    if (!fbcs || fb_count == 0) {
        fprintf(stderr, "test_glx: glXChooseFBConfig failed\n");
        XCloseDisplay(dpy);
        return 1;
    }
    GLXFBConfig fbc = fbcs[0];
    XFree(fbcs);

    XVisualInfo *vi = glXGetVisualFromFBConfig(dpy, fbc);
    if (!vi) {
        fprintf(stderr, "test_glx: glXGetVisualFromFBConfig failed\n");
        XCloseDisplay(dpy);
        return 1;
    }

    Colormap cmap = XCreateColormap(dpy, RootWindow(dpy, screen), vi->visual, AllocNone);

    if (test_stress) {
        unsigned long stress_errors = 0;
        unsigned long stress_frames = 0;

        Window win1 = create_test_window(dpy, screen, vi, cmap, 800, 600, true, "test_glx (stress)");
        if (win1 == None) {
            fprintf(stderr, "test_glx[stress]: ERROR create_test_window(win1) failed\n");
            XFree(vi);
            XFreeColormap(dpy, cmap);
            XCloseDisplay(dpy);
            return 1;
        }

        GLXContext ctx1 = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
        if (!ctx1 || !glXMakeCurrent(dpy, win1, ctx1)) {
            fprintf(stderr, "test_glx[stress]: ERROR ctx1 create/make_current failed\n");
            if (ctx1) glXDestroyContext(dpy, ctx1);
            XDestroyWindow(dpy, win1);
            XFree(vi);
            XFreeColormap(dpy, cmap);
            XCloseDisplay(dpy);
            return 1;
        }

        /* Warmup frames before capturing FD baseline */
        for (int f = 0; f < 3; f++) {
            draw_triangle((float)(f * 15.0), 800, 600);
            glXSwapBuffers(dpy, win1);
            stress_frames++;
            GLenum ge = glGetError();
            if (ge != GL_NO_ERROR) {
                fprintf(stderr, "test_glx[stress]: ERROR warmup frame %d GL error 0x%x\n", f, ge);
                stress_errors++;
            }
        }
        int fd_baseline = count_open_fds();

        /* Phase 1: Continuous resize */
        static const int resize_dims[4][2] = {
            { 640, 480 },
            { 960, 540 },
            { 800, 600 },
            { 512, 384 }
        };
        int cur_w = 800, cur_h = 600;
        for (int r = 0; r < stress_resizes; r++) {
            int tw = resize_dims[r % 4][0];
            int th = resize_dims[r % 4][1];
            XResizeWindow(dpy, win1, (unsigned int)tw, (unsigned int)th);
            XSync(dpy, False);

            Window root = None;
            int gx = 0, gy = 0;
            unsigned int gw = 0, gh = 0, gborder = 0, gdepth = 0;
            if (!XGetGeometry(dpy, win1, &root, &gx, &gy, &gw, &gh, &gborder, &gdepth) ||
                (int)gw != tw || (int)gh != th) {
                fprintf(stderr, "test_glx[stress]: ERROR phase1 resize %d geometry mismatch (got %ux%u, expected %dx%d)\n",
                        r, gw, gh, tw, th);
                stress_errors++;
            } else {
                cur_w = tw;
                cur_h = th;
            }

            for (int f = 0; f < 2; f++) {
                draw_triangle((float)((r * 2 + f) * 7.0), cur_w, cur_h);
                glXSwapBuffers(dpy, win1);
                stress_frames++;
                GLenum ge = glGetError();
                GLint dfb = -1, rfb = -1;
                glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
                glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
                GLXDrawable cur_d = glXGetCurrentDrawable();
                if (ge != GL_NO_ERROR || dfb != 0 || rfb != 0 || cur_d != win1) {
                    fprintf(stderr, "test_glx[stress]: ERROR phase1 resize %d frame %d ge=0x%x dfb=%d rfb=%d draw=0x%lx\n",
                            r, f, ge, dfb, rfb, (unsigned long)cur_d);
                    stress_errors++;
                }
            }
        }

        /* Phase 2: Repeated non-current context create/destroy while ctx1 stays current */
        PFNGLGENFRAMEBUFFERSPROC p_glGenFramebuffers =
            (PFNGLGENFRAMEBUFFERSPROC)glXGetProcAddressARB((const GLubyte *)"glGenFramebuffers");
        PFNGLDELETEFRAMEBUFFERSPROC p_glDeleteFramebuffers =
            (PFNGLDELETEFRAMEBUFFERSPROC)glXGetProcAddressARB((const GLubyte *)"glDeleteFramebuffers");
        PFNGLBINDFRAMEBUFFERPROC p_glBindFramebuffer =
            (PFNGLBINDFRAMEBUFFERPROC)glXGetProcAddressARB((const GLubyte *)"glBindFramebuffer");
        PFNGLFRAMEBUFFERTEXTURE2DPROC p_glFramebufferTexture2D =
            (PFNGLFRAMEBUFFERTEXTURE2DPROC)glXGetProcAddressARB((const GLubyte *)"glFramebufferTexture2D");
        PFNGLFRAMEBUFFERRENDERBUFFERPROC p_glFramebufferRenderbuffer =
            (PFNGLFRAMEBUFFERRENDERBUFFERPROC)glXGetProcAddressARB((const GLubyte *)"glFramebufferRenderbuffer");
        PFNGLCHECKFRAMEBUFFERSTATUSPROC p_glCheckFramebufferStatus =
            (PFNGLCHECKFRAMEBUFFERSTATUSPROC)glXGetProcAddressARB((const GLubyte *)"glCheckFramebufferStatus");
        PFNGLGENRENDERBUFFERSPROC p_glGenRenderbuffers =
            (PFNGLGENRENDERBUFFERSPROC)glXGetProcAddressARB((const GLubyte *)"glGenRenderbuffers");
        PFNGLDELETERENDERBUFFERSPROC p_glDeleteRenderbuffers =
            (PFNGLDELETERENDERBUFFERSPROC)glXGetProcAddressARB((const GLubyte *)"glDeleteRenderbuffers");
        PFNGLBINDRENDERBUFFERPROC p_glBindRenderbuffer =
            (PFNGLBINDRENDERBUFFERPROC)glXGetProcAddressARB((const GLubyte *)"glBindRenderbuffer");
        PFNGLRENDERBUFFERSTORAGEPROC p_glRenderbufferStorage =
            (PFNGLRENDERBUFFERSTORAGEPROC)glXGetProcAddressARB((const GLubyte *)"glRenderbufferStorage");

        int half = stress_contexts / 2;
        for (int c = 0; c < half; c++) {
            GLXContext ctx2 = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
            if (!ctx2 || !glXMakeCurrent(dpy, win1, ctx2)) {
                fprintf(stderr, "test_glx[stress]: ERROR phase2a iter %d ctx2 bind failed\n", c);
                if (ctx2) glXDestroyContext(dpy, ctx2);
                stress_errors++;
                continue;
            }
            for (int f = 0; f < 2; f++) {
                draw_triangle((float)((c * 2 + f) * 11.0), cur_w, cur_h);
                glXSwapBuffers(dpy, win1);
                stress_frames++;
            }
            if (!glXMakeCurrent(dpy, win1, ctx1)) {
                fprintf(stderr, "test_glx[stress]: ERROR phase2a iter %d ctx1 rebind failed\n", c);
                stress_errors++;
            }
            /* Destroy non-current ctx2 while ctx1 remains current */
            glXDestroyContext(dpy, ctx2);

            GLXContext cur_c = glXGetCurrentContext();
            GLXDrawable cur_d = glXGetCurrentDrawable();
            GLint dfb = -1, rfb = -1;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
            if (cur_c != ctx1 || cur_d != win1 || dfb != 0 || rfb != 0) {
                fprintf(stderr, "test_glx[stress]: ERROR phase2a iter %d post-destroy state mismatch ctx=%p draw=0x%lx dfb=%d rfb=%d\n",
                        c, (void *)cur_c, (unsigned long)cur_d, dfb, rfb);
                stress_errors++;
            }
            for (int f = 0; f < 2; f++) {
                draw_triangle((float)((c * 2 + f) * 13.0), cur_w, cur_h);
                glXSwapBuffers(dpy, win1);
                stress_frames++;
                GLenum ge = glGetError();
                if (ge != GL_NO_ERROR) {
                    fprintf(stderr, "test_glx[stress]: ERROR phase2a iter %d frame %d GL error 0x%x\n", c, f, ge);
                    stress_errors++;
                }
            }
        }

        if (!p_glGenFramebuffers || !p_glDeleteFramebuffers || !p_glBindFramebuffer ||
            !p_glFramebufferTexture2D || !p_glFramebufferRenderbuffer || !p_glCheckFramebufferStatus ||
            !p_glGenRenderbuffers || !p_glDeleteRenderbuffers || !p_glBindRenderbuffer || !p_glRenderbufferStorage) {
            fprintf(stderr, "test_glx[stress]: ERROR FBO entrypoints missing for phase2b\n");
            stress_errors++;
        } else {
            GLuint app_fbo = 0, app_tex = 0, app_rbo = 0;
            p_glGenFramebuffers(1, &app_fbo);
            glGenTextures(1, &app_tex);
            glBindTexture(GL_TEXTURE_2D, app_tex);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 640, 480, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            p_glGenRenderbuffers(1, &app_rbo);
            p_glBindRenderbuffer(GL_RENDERBUFFER, app_rbo);
            p_glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 640, 480);
            p_glBindFramebuffer(GL_FRAMEBUFFER, app_fbo);
            p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, app_tex, 0);
            p_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, app_rbo);
            if (p_glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                fprintf(stderr, "test_glx[stress]: ERROR phase2b app_fbo incomplete\n");
                stress_errors++;
            }
            p_glBindFramebuffer(GL_FRAMEBUFFER, 0);

            for (int c = half; c < stress_contexts; c++) {
                p_glBindFramebuffer(GL_FRAMEBUFFER, app_fbo);
                draw_triangle((float)(c * 9.0), 640, 480);

                Window win_tmp = create_test_window(dpy, screen, vi, cmap, 320, 240, true, "test_glx (stress tmp)");
                GLXContext ctx2 = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
                if (win_tmp == None || !ctx2 || !glXMakeCurrent(dpy, win_tmp, ctx2)) {
                    fprintf(stderr, "test_glx[stress]: ERROR phase2b iter %d win_tmp/ctx2 failed\n", c);
                    if (ctx2) glXDestroyContext(dpy, ctx2);
                    if (win_tmp != None) XDestroyWindow(dpy, win_tmp);
                    stress_errors++;
                    glXMakeCurrent(dpy, win1, ctx1);
                    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
                    continue;
                }
                draw_triangle((float)(c * 17.0), 320, 240);
                glXSwapBuffers(dpy, win_tmp);
                stress_frames++;

                if (!glXMakeCurrent(dpy, win1, ctx1)) {
                    fprintf(stderr, "test_glx[stress]: ERROR phase2b iter %d ctx1 rebind failed\n", c);
                    stress_errors++;
                }
                /* Destroy non-current ctx2 BEFORE win_tmp while ctx1 has app_fbo bound */
                glXDestroyContext(dpy, ctx2);
                XDestroyWindow(dpy, win_tmp);
                XSync(dpy, False);

                GLXContext cur_c = glXGetCurrentContext();
                GLXDrawable cur_d = glXGetCurrentDrawable();
                GLint dfb = -1, rfb = -1;
                glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
                glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
                if (cur_c != ctx1 || cur_d != win1 || (GLuint)dfb != app_fbo || (GLuint)rfb != app_fbo) {
                    fprintf(stderr, "test_glx[stress]: ERROR phase2b iter %d post-destroy state mismatch ctx=%p draw=0x%lx dfb=%d rfb=%d (expected %u)\n",
                            c, (void *)cur_c, (unsigned long)cur_d, dfb, rfb, app_fbo);
                    stress_errors++;
                }
                draw_triangle((float)(c * 19.0), 640, 480);
                p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
                draw_triangle((float)(c * 23.0), cur_w, cur_h);
                glXSwapBuffers(dpy, win1);
                stress_frames++;
                GLenum ge = glGetError();
                if (ge != GL_NO_ERROR) {
                    fprintf(stderr, "test_glx[stress]: ERROR phase2b iter %d GL error 0x%x\n", c, ge);
                    stress_errors++;
                }
            }

            p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
            p_glDeleteFramebuffers(1, &app_fbo);
            p_glDeleteRenderbuffers(1, &app_rbo);
            glDeleteTextures(1, &app_tex);
        }

        /* Phase 3: Repeated window create/destroy (> MAX_SURFACES) */
        if (!glXMakeCurrent(dpy, None, NULL)) {
            fprintf(stderr, "test_glx[stress]: ERROR phase3 unbind ctx1 failed\n");
            stress_errors++;
        }
        for (int w = 0; w < stress_windows; w++) {
            Window win_k = create_test_window(dpy, screen, vi, cmap, 400, 300, true, "test_glx (stress win)");
            GLXContext ctx_k = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
            if (win_k == None || !ctx_k || !glXMakeCurrent(dpy, win_k, ctx_k)) {
                fprintf(stderr, "test_glx[stress]: ERROR phase3 iter %d create/bind failed\n", w);
                if (ctx_k) glXDestroyContext(dpy, ctx_k);
                if (win_k != None) XDestroyWindow(dpy, win_k);
                stress_errors++;
                continue;
            }
            for (int f = 0; f < 2; f++) {
                draw_triangle((float)((w * 2 + f) * 21.0), 400, 300);
                glXSwapBuffers(dpy, win_k);
                stress_frames++;
                GLenum ge = glGetError();
                if (ge != GL_NO_ERROR) {
                    fprintf(stderr, "test_glx[stress]: ERROR phase3 iter %d frame %d GL error 0x%x\n", w, f, ge);
                    stress_errors++;
                }
            }
            /* Destroy ctx_k BEFORE XDestroyWindow(win_k) for clean WSI teardown order */
            glXDestroyContext(dpy, ctx_k);
            XDestroyWindow(dpy, win_k);
            XSync(dpy, False);
        }

        if (!glXMakeCurrent(dpy, win1, ctx1)) {
            fprintf(stderr, "test_glx[stress]: ERROR phase3 final ctx1 rebind failed\n");
            stress_errors++;
        } else {
            for (int f = 0; f < 5; f++) {
                draw_triangle((float)(f * 30.0), cur_w, cur_h);
                glXSwapBuffers(dpy, win1);
                stress_frames++;
                GLenum ge = glGetError();
                if (ge != GL_NO_ERROR) {
                    fprintf(stderr, "test_glx[stress]: ERROR phase3 final frame %d GL error 0x%x\n", f, ge);
                    stress_errors++;
                }
            }
        }

        /* Phase 4: FD leak check & clean teardown */
        int fd_after = count_open_fds();
        int fd_delta = (fd_baseline >= 0 && fd_after >= 0) ? (fd_after - fd_baseline) : 999;
        if (fd_baseline < 0 || fd_after < 0 || fd_delta > 2) {
            fprintf(stderr, "test_glx[stress]: ERROR FD leak detected (baseline=%d after=%d delta=%d)\n",
                    fd_baseline, fd_after, fd_delta);
            stress_errors++;
        }

        printf("test_glx[stress]: resizes=%d contexts=%d windows=%d frames=%lu fd_baseline=%d fd_after=%d fd_delta=%d errors=%lu\n",
               stress_resizes, stress_contexts, stress_windows, stress_frames,
               fd_baseline, fd_after, fd_delta, stress_errors);

        glXMakeCurrent(dpy, None, NULL);
        glXDestroyContext(dpy, ctx1);
        XDestroyWindow(dpy, win1);
        XFree(vi);
        XFreeColormap(dpy, cmap);
        XCloseDisplay(dpy);
        return (stress_errors == 0 && stress_frames > 0) ? 0 : 1;
    }

    if (test_cross_thread_destroy) {
        unsigned long ctd_errors = 0;
        unsigned long ctd_frames = 0;

        /* Warmup cycle so one-time driver/X11/Vulkan FDs settle before fd_baseline */
        Window win_w = create_test_window(dpy, screen, vi, cmap, 320, 240, true, "test_glx (ctd warmup)");
        GLXContext ctx_w = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
        if (win_w == None || !ctx_w || !glXMakeCurrent(dpy, win_w, ctx_w)) {
            fprintf(stderr, "test_glx[ctd]: ERROR warmup setup failed\n");
            ctd_errors++;
        } else {
            for (int f = 0; f < 2; f++) {
                draw_triangle((float)(f * 15.0), 320, 240);
                glXSwapBuffers(dpy, win_w);
            }
            glXMakeCurrent(dpy, None, NULL);
        }
        if (ctx_w) glXDestroyContext(dpy, ctx_w);
        if (win_w != None) XDestroyWindow(dpy, win_w);
        XSync(dpy, False);

        int fd_baseline = count_open_fds();

        for (int cyc = 0; cyc < 4; cyc++) {
            Window win_c = create_test_window(dpy, screen, vi, cmap, 640, 480, true, "test_glx (ctd win)");
            GLXContext ctx2 = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
            GLXContext ctx_next = (cyc == 3) ? glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True) : NULL;
            if (win_c == None || !ctx2 || (cyc == 3 && !ctx_next)) {
                fprintf(stderr, "test_glx[ctd] cycle %d: ERROR window/context creation failed\n", cyc);
                if (ctx_next) glXDestroyContext(dpy, ctx_next);
                if (ctx2) glXDestroyContext(dpy, ctx2);
                if (win_c != None) XDestroyWindow(dpy, win_c);
                ctd_errors++;
                continue;
            }

            CtdCycleArgs ca;
            memset(&ca, 0, sizeof(ca));
            ca.dpy = dpy;
            ca.screen = screen;
            ca.fbc = fbc;
            ca.vi = vi;
            ca.cmap = cmap;
            ca.win = win_c;
            ca.ctx2 = ctx2;
            ca.ctx_next = ctx_next;
            ca.cycle = cyc;
            ca.rebind_midway = (cyc == 2);

            if (pthread_barrier_init(&ca.b_bound, NULL, 2) != 0 ||
                pthread_barrier_init(&ca.b_destroyed, NULL, 2) != 0) {
                fprintf(stderr, "test_glx[ctd] cycle %d: ERROR barrier init failed\n", cyc);
                if (ctx_next) glXDestroyContext(dpy, ctx_next);
                glXDestroyContext(dpy, ctx2);
                XDestroyWindow(dpy, win_c);
                ctd_errors++;
                continue;
            }

            pthread_t th_a, th_b;
            if (pthread_create(&th_a, NULL, ctd_thread_a, &ca) != 0) {
                fprintf(stderr, "test_glx[ctd] cycle %d: ERROR pthread_create(A) failed\n", cyc);
                ctd_errors++;
            } else if (pthread_create(&th_b, NULL, ctd_thread_b, &ca) != 0) {
                fprintf(stderr, "test_glx[ctd] cycle %d: ERROR pthread_create(B) failed\n", cyc);
                pthread_barrier_wait(&ca.b_bound);
                pthread_barrier_wait(&ca.b_destroyed);
                pthread_join(th_a, NULL);
                ctd_errors++;
            } else {
                pthread_join(th_a, NULL);
                pthread_join(th_b, NULL);
            }

            pthread_barrier_destroy(&ca.b_bound);
            pthread_barrier_destroy(&ca.b_destroyed);

            /* Destroy win_c strictly after Thread A's deferred teardown completed */
            XDestroyWindow(dpy, win_c);
            XSync(dpy, False);

            ctd_frames += ca.frames_a + ca.frames_b;
            ctd_errors += ca.errors_a + ca.errors_b;
        }

        int fd_after = count_open_fds();
        int fd_delta = (fd_baseline >= 0 && fd_after >= 0) ? (fd_after - fd_baseline) : 999;
        if (fd_baseline < 0 || fd_after < 0 || fd_delta > 2) {
            fprintf(stderr, "test_glx[ctd]: ERROR FD leak detected (baseline=%d after=%d delta=%d)\n",
                    fd_baseline, fd_after, fd_delta);
            ctd_errors++;
        }

        printf("test_glx[cross-thread-destroy]: cycles=4 frames=%lu fd_baseline=%d fd_after=%d fd_delta=%d errors=%lu\n",
               ctd_frames, fd_baseline, fd_after, fd_delta, ctd_errors);

        XFree(vi);
        XFreeColormap(dpy, cmap);
        XCloseDisplay(dpy);
        return (ctd_errors == 0 && ctd_frames > 0) ? 0 : 1;
    }

    if (test_cross_thread_destroy_failed_unbind) {
        unsigned long fu_errors = 0;
        unsigned long fu_frames = 0;

        /* Warmup cycle so one-time driver/X11/Vulkan FDs settle before fd_baseline */
        Window win_w = create_test_window(dpy, screen, vi, cmap, 320, 240, true, "test_glx (ctd-fu warmup)");
        GLXContext ctx_w = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
        if (win_w == None || !ctx_w || !glXMakeCurrent(dpy, win_w, ctx_w)) {
            fprintf(stderr, "test_glx[ctd-fu]: ERROR warmup setup failed\n");
            fu_errors++;
        } else {
            for (int f = 0; f < 2; f++) {
                draw_triangle((float)(f * 15.0), 320, 240);
                glXSwapBuffers(dpy, win_w);
            }
            glXMakeCurrent(dpy, None, NULL);
        }
        if (ctx_w) glXDestroyContext(dpy, ctx_w);
        if (win_w != None) XDestroyWindow(dpy, win_w);
        XSync(dpy, False);

        int fd_baseline = count_open_fds();

        Window win_c = create_test_window(dpy, screen, vi, cmap, 640, 480, true, "test_glx (ctd-fu win)");
        GLXContext ctx2 = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
        CtdFailedUnbindArgs ca;
        memset(&ca, 0, sizeof(ca));
        if (win_c == None || !ctx2) {
            fprintf(stderr, "test_glx[ctd-fu]: ERROR window/context creation failed\n");
            if (ctx2) glXDestroyContext(dpy, ctx2);
            if (win_c != None) XDestroyWindow(dpy, win_c);
            fu_errors++;
        } else {
            ca.dpy = dpy;
            ca.screen = screen;
            ca.fbc = fbc;
            ca.vi = vi;
            ca.cmap = cmap;
            ca.win = win_c;
            ca.ctx2 = ctx2;
            ca.expect_failed_unbind = expect_failed_unbind;

            if (pthread_barrier_init(&ca.b_bound, NULL, 2) != 0 ||
                pthread_barrier_init(&ca.b_destroyed, NULL, 2) != 0 ||
                pthread_barrier_init(&ca.b_after_switch, NULL, 2) != 0) {
                fprintf(stderr, "test_glx[ctd-fu]: ERROR barrier init failed\n");
                glXDestroyContext(dpy, ctx2);
                XDestroyWindow(dpy, win_c);
                fu_errors++;
            } else {
                pthread_t th_a, th_b;
                if (pthread_create(&th_a, NULL, ctd_fu_thread_a, &ca) != 0) {
                    fprintf(stderr, "test_glx[ctd-fu]: ERROR pthread_create(A) failed\n");
                    fu_errors++;
                } else if (pthread_create(&th_b, NULL, ctd_fu_thread_b, &ca) != 0) {
                    fprintf(stderr, "test_glx[ctd-fu]: ERROR pthread_create(B) failed\n");
                    pthread_barrier_wait(&ca.b_bound);
                    pthread_barrier_wait(&ca.b_destroyed);
                    pthread_barrier_wait(&ca.b_after_switch);
                    pthread_join(th_a, NULL);
                    fu_errors++;
                } else {
                    pthread_join(th_a, NULL);
                    pthread_join(th_b, NULL);
                }

                pthread_barrier_destroy(&ca.b_bound);
                pthread_barrier_destroy(&ca.b_destroyed);
                pthread_barrier_destroy(&ca.b_after_switch);

                XDestroyWindow(dpy, win_c);
                XSync(dpy, False);

                fu_frames += ca.frames_a + ca.frames_b;
                fu_errors += ca.errors_a + ca.errors_b;
                if (!ca.failed_switch_ok) {
                    fprintf(stderr, "test_glx[ctd-fu]: ERROR failed_switch_ok was false\n");
                    fu_errors++;
                }
                if (expect_failed_unbind && !ca.failed_unbind_ok) {
                    fprintf(stderr, "test_glx[ctd-fu]: ERROR failed_unbind_ok was false\n");
                    fu_errors++;
                }
            }
        }

        int fd_after = count_open_fds();
        int fd_delta = (fd_baseline >= 0 && fd_after >= 0) ? (fd_after - fd_baseline) : 999;
        if (fd_baseline < 0 || fd_after < 0 || fd_delta > 2) {
            fprintf(stderr, "test_glx[ctd-fu]: ERROR FD leak detected (baseline=%d after=%d delta=%d)\n",
                    fd_baseline, fd_after, fd_delta);
            fu_errors++;
        }

        printf("test_glx[cross-thread-destroy-failed-unbind]: failed_switch_ok=%d failed_unbind_ok=%d frames=%lu fd_baseline=%d fd_after=%d fd_delta=%d errors=%lu\n",
               ca.failed_switch_ok ? 1 : 0,
               ca.failed_unbind_ok ? 1 : 0,
               fu_frames, fd_baseline, fd_after, fd_delta, fu_errors);

        XFree(vi);
        XFreeColormap(dpy, cmap);
        XCloseDisplay(dpy);
        return (fu_errors == 0 && fu_frames > 0) ? 0 : 1;
    }

    if (test_concurrent_stress) {
        unsigned long ctx_created = 0;
        unsigned long ctx_destroyed = 0;
        unsigned long ctx_reuses = 0;
        unsigned long surf_created = 0;
        unsigned long surf_destroyed = 0;
        unsigned long interleavings = 0;
        unsigned long frames = 0;
        unsigned long errors = 0;

        bool native_mode = (getenv("GLX_VK_DISABLE") != NULL &&
                            strcmp(getenv("GLX_VK_DISABLE"), "1") == 0);

        /* Warmup on main thread + worker thread (+ native passthrough) so one-time FDs settle */
        {
            Window w_mw = create_test_window(dpy, screen, vi, cmap, 160, 120, true, "test_glx (cs warmup main)");
            GLXContext c_mw = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
            if (w_mw != None && c_mw != NULL && glXMakeCurrent(dpy, w_mw, c_mw)) {
                draw_triangle(5.0f, 160, 120);
                glXSwapBuffers(dpy, w_mw);
                glXMakeCurrent(dpy, None, NULL);
            }
            if (c_mw) glXDestroyContext(dpy, c_mw);
            if (w_mw != None) XDestroyWindow(dpy, w_mw);
            XSync(dpy, False);
        }
        CsWarmupArgs wargs = {
            .dpy = dpy, .screen = screen, .fbc = fbc, .vi = vi, .cmap = cmap, .ok = false
        };
        pthread_t th_w;
        if (pthread_create(&th_w, NULL, cs_warmup_worker, &wargs) == 0) {
            pthread_join(th_w, NULL);
        }
        if (!wargs.ok) {
            fprintf(stderr, "test_glx[concurrent-stress]: ERROR warmup failed\n");
            errors++;
        }

        int fd_baseline = count_open_fds();

        /* ---------------- Stage 1: Context Capacity (> 32 slots) ---------------- */
        Window w_s1 = create_test_window(dpy, screen, vi, cmap, 320, 240, true, "test_glx (cs s1)");
        if (w_s1 == None) {
            fprintf(stderr, "test_glx[cs-s1]: ERROR w_s1 create failed\n");
            errors++;
        } else {
            surf_created++;
            GLXContext c32[32];
            memset(c32, 0, sizeof(c32));
            for (int i = 0; i < 32; i++) {
                c32[i] = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
                if (!c32[i] || !glXMakeCurrent(dpy, w_s1, c32[i])) {
                    fprintf(stderr, "test_glx[cs-s1]: ERROR ctx[%d] create/bind failed\n", i);
                    errors++;
                    continue;
                }
                ctx_created++;
                draw_triangle((float)(i * 10.0), 320, 240);
                glXSwapBuffers(dpy, w_s1);
                frames++;
                if (glGetError() != GL_NO_ERROR) {
                    fprintf(stderr, "test_glx[cs-s1]: ERROR ctx[%d] GL error\n", i);
                    errors++;
                }
                glXMakeCurrent(dpy, None, NULL);
            }

            /* 33rd context -> must succeed cleanly via native fallback */
            GLXContext c33 = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
            if (!c33 || !glXMakeCurrent(dpy, w_s1, c33)) {
                fprintf(stderr, "test_glx[cs-s1]: ERROR 33rd context bind failed\n");
                errors++;
            } else {
                ctx_created++;
                draw_triangle(330.0f, 320, 240);
                glXSwapBuffers(dpy, w_s1);
                frames++;
                GLenum ge = glGetError();
                GLXDrawable cd = glXGetCurrentDrawable();
                if (ge != GL_NO_ERROR || cd != w_s1) {
                    fprintf(stderr, "test_glx[cs-s1]: ERROR 33rd context ge=0x%x draw=0x%lx\n",
                            ge, (unsigned long)cd);
                    errors++;
                }
                glXMakeCurrent(dpy, None, NULL);
            }
            if (c33) { glXDestroyContext(dpy, c33); ctx_destroyed++; }

            /* Destroy all 32 contexts -> reclaim all 32 slots */
            for (int i = 0; i < 32; i++) {
                if (c32[i]) { glXDestroyContext(dpy, c32[i]); ctx_destroyed++; }
            }

            GLXContext c_re[32];
            memset(c_re, 0, sizeof(c_re));
            for (int i = 0; i < 32; i++) {
                c_re[i] = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
                if (!c_re[i] || !glXMakeCurrent(dpy, w_s1, c_re[i])) {
                    fprintf(stderr, "test_glx[cs-s1]: ERROR reclaim ctx[%d] bind failed\n", i);
                    errors++;
                    continue;
                }
                ctx_created++;
                ctx_reuses++;
                draw_triangle((float)(i * 12.0), 320, 240);
                glXSwapBuffers(dpy, w_s1);
                frames++;
                if (glGetError() != GL_NO_ERROR) {
                    fprintf(stderr, "test_glx[cs-s1]: ERROR reclaim ctx[%d] GL error\n", i);
                    errors++;
                }
                glXMakeCurrent(dpy, None, NULL);
            }
            for (int i = 0; i < 32; i++) {
                if (c_re[i]) { glXDestroyContext(dpy, c_re[i]); ctx_destroyed++; }
            }
            XDestroyWindow(dpy, w_s1);
            XSync(dpy, False);
            surf_destroyed++;
        }

        /* Stage 1b: Barrier-synchronized 2-thread first-bind race (4 rounds) */
        for (int r = 0; r < 4; r++) {
            Window w_race = create_test_window(dpy, screen, vi, cmap, 240, 180, true, "test_glx (cs s1 race)");
            GLXContext c_race = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
            if (w_race == None || !c_race) {
                if (c_race) glXDestroyContext(dpy, c_race);
                if (w_race != None) XDestroyWindow(dpy, w_race);
                errors++;
                continue;
            }
            surf_created++;
            ctx_created++;

            CsFirstBindRaceArgs ra;
            memset(&ra, 0, sizeof(ra));
            ra.dpy = dpy;
            ra.win = w_race;
            ra.ctx = c_race;
            pthread_barrier_init(&ra.b_go, NULL, 2);
            pthread_barrier_init(&ra.b_after_bind, NULL, 2);

            int (*old_handler)(Display *, XErrorEvent *) = XSetErrorHandler(ctd_ignore_x_error);
            pthread_t t1, t2;
            if (pthread_create(&t1, NULL, cs_first_bind_race_worker, &ra) == 0 &&
                pthread_create(&t2, NULL, cs_first_bind_race_worker, &ra) == 0) {
                pthread_join(t1, NULL);
                pthread_join(t2, NULL);
            } else {
                errors++;
            }
            XSync(dpy, False);
            XSetErrorHandler(old_handler);

            pthread_barrier_destroy(&ra.b_go);
            pthread_barrier_destroy(&ra.b_after_bind);

            if (ra.wins != 1) {
                fprintf(stderr, "test_glx[cs-s1-race]: ERROR round %d expected 1 winner, got %d\n", r, ra.wins);
                errors++;
            }
            frames += ra.frames;
            errors += ra.errors;
            interleavings++;

            glXDestroyContext(dpy, c_race);
            ctx_destroyed++;
            XDestroyWindow(dpy, w_race);
            XSync(dpy, False);
            surf_destroyed++;
        }

        /* Stage 1c: Repeated cross-thread glXDestroyContext while owner swaps (4 rounds) */
        for (int r = 0; r < 4; r++) {
            Window w_ctd = create_test_window(dpy, screen, vi, cmap, 240, 180, true, "test_glx (cs s1 ctd)");
            GLXContext c_ctd = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
            if (w_ctd == None || !c_ctd) {
                if (c_ctd) glXDestroyContext(dpy, c_ctd);
                if (w_ctd != None) XDestroyWindow(dpy, w_ctd);
                errors++;
                continue;
            }
            surf_created++;
            ctx_created++;

            CsCtdSwapArgs ca;
            memset(&ca, 0, sizeof(ca));
            ca.dpy = dpy;
            ca.win = w_ctd;
            ca.ctx = c_ctd;
            pthread_barrier_init(&ca.b_bound, NULL, 2);

            pthread_t ta, tb;
            if (pthread_create(&ta, NULL, cs_ctd_swap_owner, &ca) == 0 &&
                pthread_create(&tb, NULL, cs_ctd_swap_destroyer, &ca) == 0) {
                pthread_join(ta, NULL);
                pthread_join(tb, NULL);
            } else {
                errors++;
            }
            pthread_barrier_destroy(&ca.b_bound);

            ctx_destroyed++;
            frames += ca.frames;
            errors += ca.errors;
            interleavings++;

            XDestroyWindow(dpy, w_ctd);
            XSync(dpy, False);
            surf_destroyed++;
        }

        /* ---------------- Stage 2: Surface Capacity (> 16) & Concurrent Teardown ---------------- */
        Window w_cap[17];
        GLXContext c_cap[17];
        memset(w_cap, 0, sizeof(w_cap));
        memset(c_cap, 0, sizeof(c_cap));
        for (int i = 0; i < 17; i++) {
            w_cap[i] = create_test_window(dpy, screen, vi, cmap, 160, 120, true, "test_glx (cs s2 cap)");
            c_cap[i] = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
            if (w_cap[i] != None) surf_created++;
            if (c_cap[i]) ctx_created++;
            if (w_cap[i] == None || !c_cap[i] || !glXMakeCurrent(dpy, w_cap[i], c_cap[i])) {
                fprintf(stderr, "test_glx[cs-s2-cap]: ERROR window[%d] bind failed\n", i);
                errors++;
                continue;
            }
            draw_triangle((float)(i * 20.0), 160, 120);
            glXSwapBuffers(dpy, w_cap[i]);
            frames++;
            GLenum ge = glGetError();
            GLXDrawable cd = glXGetCurrentDrawable();
            if (ge != GL_NO_ERROR || cd != w_cap[i]) {
                fprintf(stderr, "test_glx[cs-s2-cap]: ERROR window[%d] ge=0x%x draw=0x%lx\n",
                        i, ge, (unsigned long)cd);
                errors++;
            }
            glXMakeCurrent(dpy, None, NULL);
        }
        for (int i = 0; i < 17; i++) {
            if (c_cap[i]) { glXDestroyContext(dpy, c_cap[i]); ctx_destroyed++; }
        }
        for (int i = 0; i < 17; i++) {
            if (w_cap[i] != None) { XDestroyWindow(dpy, w_cap[i]); surf_destroyed++; }
        }
        XSync(dpy, False);

        /* Stage 2b: glXDestroyWindow from Thread D while Thread A actively swaps */
        {
            Window xwin = create_test_window(dpy, screen, vi, cmap, 320, 240, true, "test_glx (cs s2 dw)");
            GLXWindow gwin = (xwin != None) ? glXCreateWindow(dpy, fbc, xwin, NULL) : None;
            GLXContext ctx_a = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
            if (xwin == None || gwin == None || !ctx_a) {
                if (ctx_a) glXDestroyContext(dpy, ctx_a);
                if (gwin != None) glXDestroyWindow(dpy, gwin);
                if (xwin != None) XDestroyWindow(dpy, xwin);
                errors++;
            } else {
                surf_created++;
                ctx_created++;
                CsDestroyWinSwapArgs da;
                memset(&da, 0, sizeof(da));
                da.dpy = dpy;
                da.gwin = gwin;
                da.ctx = ctx_a;
                pthread_barrier_init(&da.b_bound, NULL, 2);

                int (*old_dw_handler)(Display *, XErrorEvent *) = NULL;
                if (native_mode) {
                    old_dw_handler = XSetErrorHandler(ctd_ignore_x_error);
                }
                pthread_t ta, td;
                if (pthread_create(&ta, NULL, cs_dw_swap_owner, &da) == 0 &&
                    pthread_create(&td, NULL, cs_dw_destroyer, &da) == 0) {
                    pthread_join(ta, NULL);
                    pthread_join(td, NULL);
                } else {
                    errors++;
                }
                if (native_mode) {
                    XSync(dpy, False);
                    XSetErrorHandler(old_dw_handler);
                }
                pthread_barrier_destroy(&da.b_bound);
                ctx_destroyed++;
                frames += da.frames;
                errors += da.errors;
                interleavings++;

                XDestroyWindow(dpy, xwin);
                XSync(dpy, False);
                surf_destroyed++;
            }
        }

        /* Stage 2c: P1-B simultaneous 2-context same-window test */
        {
            Window w_p1b = create_test_window(dpy, screen, vi, cmap, 320, 240, true, "test_glx (cs s2 p1b)");
            GLXContext ctx_a = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
            GLXContext ctx_b = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
            if (w_p1b == None || !ctx_a || !ctx_b) {
                if (ctx_a) glXDestroyContext(dpy, ctx_a);
                if (ctx_b) glXDestroyContext(dpy, ctx_b);
                if (w_p1b != None) XDestroyWindow(dpy, w_p1b);
                errors++;
            } else {
                surf_created++;
                ctx_created += 2;
                CsP1bArgs pa;
                memset(&pa, 0, sizeof(pa));
                pa.dpy = dpy;
                pa.win = w_p1b;
                pa.ctx_a = ctx_a;
                pa.ctx_b = ctx_b;
                pthread_barrier_init(&pa.b_a_ready, NULL, 2);
                pthread_barrier_init(&pa.b_b_bound, NULL, 2);
                pthread_barrier_init(&pa.b_render_done, NULL, 2);
                pthread_barrier_init(&pa.b_b_done, NULL, 2);

                pthread_t ta, tb;
                if (pthread_create(&ta, NULL, cs_p1b_thread_a, &pa) == 0 &&
                    pthread_create(&tb, NULL, cs_p1b_thread_b, &pa) == 0) {
                    pthread_join(ta, NULL);
                    pthread_join(tb, NULL);
                } else {
                    errors++;
                }
                pthread_barrier_destroy(&pa.b_a_ready);
                pthread_barrier_destroy(&pa.b_b_bound);
                pthread_barrier_destroy(&pa.b_render_done);
                pthread_barrier_destroy(&pa.b_b_done);

                ctx_destroyed += 2;
                frames += pa.frames;
                errors += pa.errors;
                interleavings++;

                XDestroyWindow(dpy, w_p1b);
                XSync(dpy, False);
                surf_destroyed++;
            }
        }

        /* ---------------- Stage 3: 4-Thread Lifecycle Interleaving + Watchdog ---------------- */
        {
            Window w1 = create_test_window(dpy, screen, vi, cmap, 400, 300, true, "test_glx (cs s3 W1)");
            if (w1 == None) {
                fprintf(stderr, "test_glx[cs-s3]: ERROR W1 create failed\n");
                errors++;
            } else {
                surf_created++;
                CsStage3State st;
                memset(&st, 0, sizeof(st));
                st.dpy = dpy;
                st.screen = screen;
                st.fbc = fbc;
                st.vi = vi;
                st.cmap = cmap;
                st.w1 = w1;
                st.w1_w = 400;
                st.w1_h = 300;
                st.native_mode = native_mode;
                pthread_barrier_init(&st.b_start, NULL, 4);
                pthread_mutex_init(&st.ctx1_mu, NULL);
                uint64_t t0_ns = mono_now_ns_test();
                st.stage_start_ns = t0_ns;
                st.watchdog_timeout_sec = cs_get_watchdog_timeout_sec(&st.watchdog_from_env);
                for (int t = 0; t < 4; t++) {
                    st.heartbeat_ns[t] = t0_ns;
                    st.progress_count[t] = 0;
                    st.thread_phase[t] = "starting";
                }

                pthread_t th_wd, th_a, th_b, th_c, th_d;
                bool wd_ok = (pthread_create(&th_wd, NULL, cs_stage3_watchdog, &st) == 0);
                if (pthread_create(&th_a, NULL, cs_stage3_thread_a, &st) == 0 &&
                    pthread_create(&th_b, NULL, cs_stage3_thread_b, &st) == 0 &&
                    pthread_create(&th_c, NULL, cs_stage3_thread_c, &st) == 0 &&
                    pthread_create(&th_d, NULL, cs_stage3_thread_d, &st) == 0) {
                    pthread_join(th_b, NULL);
                    pthread_join(th_c, NULL);
                    pthread_join(th_d, NULL);
                    pthread_join(th_a, NULL);
                } else {
                    errors++;
                }

                __atomic_store_n(&st.stop_watchdog, 1, __ATOMIC_RELEASE);
                if (wd_ok) pthread_join(th_wd, NULL);

                pthread_barrier_destroy(&st.b_start);
                pthread_mutex_destroy(&st.ctx1_mu);

                ctx_created += st.ctx_created;
                ctx_destroyed += st.ctx_destroyed;
                ctx_reuses += st.ctx_reuses;
                surf_created += st.surf_created;
                surf_destroyed += st.surf_destroyed;
                interleavings += st.interleavings;
                frames += st.frames;
                errors += st.errors;

                XDestroyWindow(dpy, w1);
                XSync(dpy, False);
                surf_destroyed++;
            }
        }

        /* ---------------- Stage 4: FD Leak Check & Summary Metrics ---------------- */
        int fd_after = count_open_fds();
        int fd_delta = (fd_baseline >= 0 && fd_after >= 0) ? (fd_after - fd_baseline) : 999;
        if (fd_baseline < 0 || fd_after < 0 || fd_delta != 0) {
            fprintf(stderr, "test_glx[concurrent-stress]: ERROR FD delta non-zero (baseline=%d after=%d delta=%d)\n",
                    fd_baseline, fd_after, fd_delta);
            errors++;
        }

        printf("test_glx[concurrent-stress]: stages=4 ctx_created=%lu ctx_destroyed=%lu ctx_reuses=%lu surf_created=%lu surf_destroyed=%lu interleavings=%lu frames=%lu fd_baseline=%d fd_after=%d fd_delta=%d errors=%lu\n",
               ctx_created, ctx_destroyed, ctx_reuses,
               surf_created, surf_destroyed, interleavings,
               frames, fd_baseline, fd_after, fd_delta, errors);

        XFree(vi);
        XFreeColormap(dpy, cmap);
        XCloseDisplay(dpy);
        return (errors == 0 && frames > 0) ? 0 : 1;
    }

    if (test_concurrent_stress_fi) {
        unsigned long errors = 0;

        /* Warmup: 1 swap (swap #1) + worker thread so one-time FDs settle */
        CsWarmupArgs wargs = {
            .dpy = dpy, .screen = screen, .fbc = fbc, .vi = vi, .cmap = cmap, .ok = false
        };
        pthread_t th_w;
        if (pthread_create(&th_w, NULL, cs_warmup_worker, &wargs) == 0) {
            pthread_join(th_w, NULL);
        }
        if (!wargs.ok) {
            fprintf(stderr, "test_glx[concurrent-stress-fi]: ERROR warmup failed\n");
            errors++;
        }

        int fd_baseline = count_open_fds();

        Window xwin = create_test_window(dpy, screen, vi, cmap, 320, 240, true, "test_glx (cs p1a fi)");
        GLXWindow gwin = (xwin != None) ? glXCreateWindow(dpy, fbc, xwin, NULL) : None;
        static const int pbuf_attr[] = {
            GLX_PBUFFER_WIDTH, 1,
            GLX_PBUFFER_HEIGHT, 1,
            GLX_PRESERVED_CONTENTS, False,
            None
        };
        GLXPbuffer pbuf = glXCreatePbuffer(dpy, fbc, pbuf_attr);
        GLXContext ctx1 = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
        GLXContext ctx2 = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);

        CsP1aFiArgs fa;
        memset(&fa, 0, sizeof(fa));
        if (xwin == None || gwin == None || pbuf == None || !ctx1 || !ctx2) {
            fprintf(stderr, "test_glx[concurrent-stress-fi]: ERROR setup failed\n");
            if (ctx1) glXDestroyContext(dpy, ctx1);
            if (ctx2) glXDestroyContext(dpy, ctx2);
            errors++;
        } else {
            fa.dpy = dpy;
            fa.screen = screen;
            fa.fbc = fbc;
            fa.vi = vi;
            fa.cmap = cmap;
            fa.gwin = gwin;
            fa.pbuf = pbuf;
            fa.ctx1 = ctx1;
            fa.ctx2 = ctx2;
            pthread_barrier_init(&fa.b_step1_done, NULL, 2);
            pthread_barrier_init(&fa.b_step2_done, NULL, 2);
            pthread_barrier_init(&fa.b_pbuf_bound, NULL, 2);
            pthread_barrier_init(&fa.b_fill_done, NULL, 2);

            pthread_t ta, tb, tc;
            if (pthread_create(&ta, NULL, cs_p1a_fi_thread_a, &fa) == 0 &&
                pthread_create(&tb, NULL, cs_p1a_fi_thread_b, &fa) == 0 &&
                pthread_create(&tc, NULL, cs_p1a_fi_thread_c, &fa) == 0) {
                pthread_join(tb, NULL);
                pthread_join(tc, NULL);
                pthread_join(ta, NULL);
            } else {
                errors++;
            }

            pthread_barrier_destroy(&fa.b_step1_done);
            pthread_barrier_destroy(&fa.b_step2_done);
            pthread_barrier_destroy(&fa.b_pbuf_bound);
            pthread_barrier_destroy(&fa.b_fill_done);

            errors += fa.errors;
            if (!fa.p1a_failed_mc_ok) {
                fprintf(stderr, "test_glx[concurrent-stress-fi]: ERROR p1a_failed_mc_ok was false\n");
                errors++;
            }
        }

        if (gwin != None) glXDestroyWindow(dpy, gwin);
        if (xwin != None) XDestroyWindow(dpy, xwin);
        if (pbuf != None) glXDestroyPbuffer(dpy, pbuf);
        XSync(dpy, False);

        int fd_after = count_open_fds();
        int fd_delta = (fd_baseline >= 0 && fd_after >= 0) ? (fd_after - fd_baseline) : 999;
        if (fd_baseline < 0 || fd_after < 0 || fd_delta != 0) {
            fprintf(stderr, "test_glx[concurrent-stress-fi]: ERROR FD delta non-zero (baseline=%d after=%d delta=%d)\n",
                    fd_baseline, fd_after, fd_delta);
            errors++;
        }

        printf("test_glx[concurrent-stress-fi]: p1a_failed_mc_ok=%d fill_windows=16 frames=%lu fd_baseline=%d fd_after=%d fd_delta=%d errors=%lu\n",
               fa.p1a_failed_mc_ok ? 1 : 0, fa.frames, fd_baseline, fd_after, fd_delta, errors);

        XFree(vi);
        XFreeColormap(dpy, cmap);
        XCloseDisplay(dpy);
        return (errors == 0 && fa.frames > 0) ? 0 : 1;
    }
    XSetWindowAttributes swa;
    memset(&swa, 0, sizeof(swa));
    swa.colormap = cmap;
    swa.event_mask = StructureNotifyMask | KeyPressMask;

    Window win = XCreateWindow(
        dpy, RootWindow(dpy, screen),
        0, 0, (unsigned int)width, (unsigned int)height, 0,
        vi->depth, InputOutput, vi->visual,
        CWColormap | CWEventMask, &swa
    );
    XFree(vi);

    Atom wm_delete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(dpy, win, &wm_delete, 1);
    XStoreName(dpy, win,
               test_gl_error_preserve ? "test_glx (GL error preserve)" :
               (test_dlsym ? "test_glx (dlsym)" :
               (test_stage2 ? "test_glx (Stage 2)" : "test_glx (GLX -> Vulkan Present)")));
    XMapWindow(dpy, win);
    XSync(dpy, False);

    GLXContext ctx = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
    if (!ctx) {
        fprintf(stderr, "test_glx: glXCreateNewContext failed\n");
        XDestroyWindow(dpy, win);
        XFreeColormap(dpy, cmap);
        XCloseDisplay(dpy);
        return 1;
    }

    if (test_gl_error_preserve) {
        unsigned long gep_errors = 0;
        unsigned long gep_frames = 0;
        GLXContext ctx2 = NULL;

        static const int pbuf_attribs[] = {
            GLX_PBUFFER_WIDTH, 1,
            GLX_PBUFFER_HEIGHT, 1,
            GLX_PRESERVED_CONTENTS, False,
            None
        };
        GLXPbuffer pbuf = glXCreatePbuffer(dpy, fbc, pbuf_attribs);
        if (pbuf == None) {
            fprintf(stderr, "test_glx[gl-error-preserve]: ERROR glXCreatePbuffer failed\n");
            glXDestroyContext(dpy, ctx);
            XDestroyWindow(dpy, win);
            XFreeColormap(dpy, cmap);
            XCloseDisplay(dpy);
            return 1;
        }

        /* Check 1: Pre-MakeCurrent / Init + Interop Sync error preservation */
        if (!glXMakeCurrent(dpy, pbuf, ctx)) {
            fprintf(stderr, "test_glx[gl-error-preserve]: ERROR glXMakeCurrent(pbuf) failed\n");
            gep_errors++;
        } else {
            while (glGetError() != GL_NO_ERROR) {}
            glEnable((GLenum)0xDEADBEEF); /* queues GL_INVALID_ENUM */

            if (!glXMakeCurrent(dpy, win, ctx)) {
                fprintf(stderr, "test_glx[gl-error-preserve]: ERROR glXMakeCurrent(win) failed\n");
                gep_errors++;
            } else {
                GLenum ge1 = glGetError();
                GLenum ge2 = glGetError();
                if (ge1 != GL_INVALID_ENUM || ge2 != GL_NO_ERROR) {
                    fprintf(stderr, "test_glx[gl-error-preserve]: ERROR check1 pre-init GL error not preserved (got 0x%x, next 0x%x)\n",
                            ge1, ge2);
                    gep_errors++;
                }

                GLXDrawable cur_d = glXGetCurrentDrawable();
                GLint dfb = -1, rfb = -1;
                glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
                glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
                if (cur_d != win || dfb != 0 || rfb != 0) {
                    fprintf(stderr, "test_glx[gl-error-preserve]: ERROR check1 state mismatch draw=0x%lx dfb=%d rfb=%d\n",
                            (unsigned long)cur_d, dfb, rfb);
                    gep_errors++;
                }

                /* Check 2: Pre-Swap error preservation */
                draw_triangle(0.0f, width, height);
                glXSwapBuffers(dpy, win);
                gep_frames++;
                GLenum ge_norm = glGetError();
                if (ge_norm != GL_NO_ERROR) {
                    fprintf(stderr, "test_glx[gl-error-preserve]: ERROR check2 baseline frame GL error 0x%x\n", ge_norm);
                    gep_errors++;
                }

                draw_triangle(15.0f, width, height);
                glEnable((GLenum)0xDEADBEEF);
                glXSwapBuffers(dpy, win);
                gep_frames++;
                ge1 = glGetError();
                ge2 = glGetError();
                if (ge1 != GL_INVALID_ENUM || ge2 != GL_NO_ERROR) {
                    fprintf(stderr, "test_glx[gl-error-preserve]: ERROR check2 pre-swap GL error not preserved (got 0x%x, next 0x%x)\n",
                            ge1, ge2);
                    gep_errors++;
                }

                /* Check 3: Pre-Swap-Interval switch error preservation */
                PFNGLXSWAPINTERVALEXTPROC p_si_ext =
                    (PFNGLXSWAPINTERVALEXTPROC)glXGetProcAddressARB((const GLubyte *)"glXSwapIntervalEXT");
                if (p_si_ext) {
                    glEnable((GLenum)0xDEADBEEF);
                    p_si_ext(dpy, win, 0);
                    ge1 = glGetError();
                    ge2 = glGetError();
                    if (ge1 != GL_INVALID_ENUM || ge2 != GL_NO_ERROR) {
                        fprintf(stderr, "test_glx[gl-error-preserve]: ERROR check3a pre-swap-interval(0) GL error not preserved (got 0x%x, next 0x%x)\n",
                                ge1, ge2);
                        gep_errors++;
                    }

                    glEnable((GLenum)0xDEADBEEF);
                    p_si_ext(dpy, win, 1);
                    ge1 = glGetError();
                    ge2 = glGetError();
                    if (ge1 != GL_INVALID_ENUM || ge2 != GL_NO_ERROR) {
                        fprintf(stderr, "test_glx[gl-error-preserve]: ERROR check3b pre-swap-interval(1) GL error not preserved (got 0x%x, next 0x%x)\n",
                                ge1, ge2);
                        gep_errors++;
                    }
                }

                /* Check 4: Pre-Context-Handoff interop resync error preservation */
                ctx2 = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
                if (!ctx2) {
                    fprintf(stderr, "test_glx[gl-error-preserve]: ERROR glXCreateNewContext(ctx2) failed\n");
                    gep_errors++;
                } else {
                    glEnable((GLenum)0xDEADBEEF); /* queue on ctx before switching away */

                    if (!glXMakeCurrent(dpy, pbuf, ctx2)) {
                        fprintf(stderr, "test_glx[gl-error-preserve]: ERROR glXMakeCurrent(pbuf, ctx2) failed\n");
                        gep_errors++;
                    } else {
                        while (glGetError() != GL_NO_ERROR) {}
                        glEnable((GLenum)0xDEADBEEF); /* queue on ctx2 before handoff to win */

                        if (!glXMakeCurrent(dpy, win, ctx2)) {
                            fprintf(stderr, "test_glx[gl-error-preserve]: ERROR glXMakeCurrent(win, ctx2) failed\n");
                            gep_errors++;
                        } else {
                            ge1 = glGetError();
                            ge2 = glGetError();
                            if (ge1 != GL_INVALID_ENUM || ge2 != GL_NO_ERROR) {
                                fprintf(stderr, "test_glx[gl-error-preserve]: ERROR check4a handoff ctx2 GL error not preserved (got 0x%x, next 0x%x)\n",
                                        ge1, ge2);
                                gep_errors++;
                            }
                            for (int f = 0; f < 2; f++) {
                                draw_triangle((float)(f * 30.0), width, height);
                                glXSwapBuffers(dpy, win);
                                gep_frames++;
                                GLenum ge = glGetError();
                                if (ge != GL_NO_ERROR) {
                                    fprintf(stderr, "test_glx[gl-error-preserve]: ERROR check4 ctx2 frame %d GL error 0x%x\n", f, ge);
                                    gep_errors++;
                                }
                            }
                        }
                    }

                    if (!glXMakeCurrent(dpy, win, ctx)) {
                        fprintf(stderr, "test_glx[gl-error-preserve]: ERROR glXMakeCurrent(win, ctx rebind) failed\n");
                        gep_errors++;
                    } else {
                        ge1 = glGetError();
                        ge2 = glGetError();
                        if (ge1 != GL_INVALID_ENUM || ge2 != GL_NO_ERROR) {
                            fprintf(stderr, "test_glx[gl-error-preserve]: ERROR check4b handoff ctx rebind GL error not preserved (got 0x%x, next 0x%x)\n",
                                    ge1, ge2);
                            gep_errors++;
                        }
                    }
                }

                /* Check 5: 20 subsequent normal frames with GL_NO_ERROR */
                for (int f = 0; f < 20; f++) {
                    draw_triangle((float)(f * 18.0), width, height);
                    GLenum ge_pre = glGetError();
                    if (ge_pre != GL_NO_ERROR) {
                        fprintf(stderr, "test_glx[gl-error-preserve]: ERROR check5 frame %d pre-swap GL error 0x%x\n", f, ge_pre);
                        gep_errors++;
                    }
                    glXSwapBuffers(dpy, win);
                    gep_frames++;
                    GLenum ge_post = glGetError();
                    if (ge_post != GL_NO_ERROR) {
                        fprintf(stderr, "test_glx[gl-error-preserve]: ERROR check5 frame %d post-swap GL error 0x%x\n", f, ge_post);
                        gep_errors++;
                    }
                }
            }
        }

        printf("test_glx[gl-error-preserve]: frames=%lu errors=%lu\n", gep_frames, gep_errors);

        glXMakeCurrent(dpy, None, NULL);
        if (ctx2) glXDestroyContext(dpy, ctx2);
        glXDestroyContext(dpy, ctx);
        glXDestroyPbuffer(dpy, pbuf);
        XDestroyWindow(dpy, win);
        XFreeColormap(dpy, cmap);
        XCloseDisplay(dpy);
        return (gep_errors == 0 && gep_frames > 0) ? 0 : 1;
    }

    if (test_fault || test_fault_handoff) {
        unsigned long fi_errors = 0;
        unsigned long fi_frames = 0;

        if (!glXMakeCurrent(dpy, win, ctx)) {
            fprintf(stderr, "test_glx[fault]: ERROR initial glXMakeCurrent failed\n");
            glXDestroyContext(dpy, ctx);
            XDestroyWindow(dpy, win);
            XFreeColormap(dpy, cmap);
            XCloseDisplay(dpy);
            return 1;
        }

        GLXDrawable cur_d = glXGetCurrentDrawable();
        GLint dfb = -1, rfb = -1;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
        if (cur_d != win || dfb != 0 || rfb != 0) {
            fprintf(stderr, "test_glx[fault]: ERROR post-MakeCurrent state mismatch draw=0x%lx (expected 0x%lx) dfb=%d rfb=%d\n",
                    (unsigned long)cur_d, (unsigned long)win, dfb, rfb);
            fi_errors++;
        }

        if (test_fault) {
            for (int f = 0; f < fault_frames; f++) {
                draw_triangle((float)(f * 15.0), width, height);
                GLenum ge = glGetError();
                if (ge != GL_NO_ERROR) {
                    fprintf(stderr, "test_glx[fault]: frame %d pre-swap GL error 0x%x\n", f, ge);
                    fi_errors++;
                }
                glXSwapBuffers(dpy, win);
                fi_frames++;

                cur_d = glXGetCurrentDrawable();
                dfb = -1;
                rfb = -1;
                glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
                glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
                if (cur_d != win || dfb != 0 || rfb != 0) {
                    fprintf(stderr, "test_glx[fault]: ERROR frame %d state mismatch draw=0x%lx (expected 0x%lx) dfb=%d rfb=%d\n",
                            f, (unsigned long)cur_d, (unsigned long)win, dfb, rfb);
                    fi_errors++;
                }
                ge = glGetError();
                if (ge != GL_NO_ERROR) {
                    fprintf(stderr, "test_glx[fault]: frame %d post-swap GL error 0x%x\n", f, ge);
                    fi_errors++;
                }
            }
            printf("test_glx[fault]: frames=%lu gl_errors=%lu\n", fi_frames, fi_errors);
        } else {
            GLXContext ctx2 = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
            if (!ctx2) {
                fprintf(stderr, "test_glx[fault-handoff]: ERROR glXCreateNewContext(ctx2) failed\n");
                fi_errors++;
            } else {
                /* Phase 1: ctx1 renders 4 frames */
                for (int f = 0; f < 4; f++) {
                    draw_triangle((float)(f * 20.0), width, height);
                    glXSwapBuffers(dpy, win);
                    fi_frames++;
                    GLenum ge = glGetError();
                    if (ge != GL_NO_ERROR) {
                        fprintf(stderr, "test_glx[fault-handoff]: ctx1-p1 frame %d GL error 0x%x\n", f, ge);
                        fi_errors++;
                    }
                }

                /* Phase 2: switch to ctx2 (triggers handoff_ring_refresh fault -> native fallback) */
                if (!glXMakeCurrent(dpy, win, ctx2)) {
                    fprintf(stderr, "test_glx[fault-handoff]: ERROR glXMakeCurrent(ctx2) failed\n");
                    fi_errors++;
                } else {
                    for (int f = 0; f < 10; f++) {
                        draw_triangle((float)(f * 20.0), width, height);
                        glXSwapBuffers(dpy, win);
                        fi_frames++;
                        cur_d = glXGetCurrentDrawable();
                        dfb = -1;
                        rfb = -1;
                        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
                        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
                        GLenum ge = glGetError();
                        if (cur_d != win || dfb != 0 || rfb != 0 || ge != GL_NO_ERROR) {
                            fprintf(stderr, "test_glx[fault-handoff]: ERROR ctx2 frame %d draw=0x%lx dfb=%d rfb=%d ge=0x%x\n",
                                    f, (unsigned long)cur_d, dfb, rfb, ge);
                            fi_errors++;
                        }
                    }
                }

                /* Phase 3: switch back to ctx1 (must detach stale interop FBO and run natively) */
                if (!glXMakeCurrent(dpy, win, ctx)) {
                    fprintf(stderr, "test_glx[fault-handoff]: ERROR glXMakeCurrent(ctx1 rebind) failed\n");
                    fi_errors++;
                } else {
                    for (int f = 0; f < 10; f++) {
                        draw_triangle((float)(f * 20.0), width, height);
                        glXSwapBuffers(dpy, win);
                        fi_frames++;
                        cur_d = glXGetCurrentDrawable();
                        dfb = -1;
                        rfb = -1;
                        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
                        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
                        GLenum ge = glGetError();
                        if (cur_d != win || dfb != 0 || rfb != 0 || ge != GL_NO_ERROR) {
                            fprintf(stderr, "test_glx[fault-handoff]: ERROR ctx1-p3 frame %d draw=0x%lx dfb=%d rfb=%d ge=0x%x\n",
                                    f, (unsigned long)cur_d, dfb, rfb, ge);
                            fi_errors++;
                        }
                    }
                }

                glXMakeCurrent(dpy, None, NULL);
                glXDestroyContext(dpy, ctx2);
            }
            printf("test_glx[fault-handoff]: frames=%lu gl_errors=%lu\n", fi_frames, fi_errors);
        }

        glXMakeCurrent(dpy, None, NULL);
        glXDestroyContext(dpy, ctx);
        XDestroyWindow(dpy, win);
        XFreeColormap(dpy, cmap);
        XCloseDisplay(dpy);
        return (fi_errors == 0 && fi_frames > 0) ? 0 : 1;
    }

    if (test_dlsym) {
        typedef GLXWindow (*PFN_CreateWindow)(Display *, GLXFBConfig, Window, const int *);
        typedef void (*PFN_DestroyWindow)(Display *, GLXWindow);
        typedef Bool (*PFN_MakeContextCurrent)(Display *, GLXDrawable, GLXDrawable, GLXContext);
        typedef void (*PFN_SwapBuffers)(Display *, GLXDrawable);
        typedef __GLXextFuncPtr (*PFN_GetProcAddressARB)(const GLubyte *);
        typedef void (*PFN_DestroyContext)(Display *, GLXContext);
        typedef GLXDrawable (*PFN_GetCurrentDrawable)(void);

        void *libgl = dlopen("libGL.so.1", RTLD_LAZY | RTLD_LOCAL);
        if (!libgl) {
            fprintf(stderr, "test_glx[dlsym]: ERROR dlopen(libGL.so.1) failed: %s\n", dlerror());
            glXDestroyContext(dpy, ctx);
            XDestroyWindow(dpy, win);
            XFreeColormap(dpy, cmap);
            XCloseDisplay(dpy);
            return 1;
        }

        PFN_CreateWindow       p_cw  = (PFN_CreateWindow)dlsym(libgl, "glXCreateWindow");
        PFN_DestroyWindow      p_dw  = (PFN_DestroyWindow)dlsym(libgl, "glXDestroyWindow");
        PFN_MakeContextCurrent p_mcc = (PFN_MakeContextCurrent)dlsym(libgl, "glXMakeContextCurrent");
        PFN_SwapBuffers        p_sb  = (PFN_SwapBuffers)dlsym(libgl, "glXSwapBuffers");
        PFN_GetProcAddressARB  p_gpa = (PFN_GetProcAddressARB)dlsym(libgl, "glXGetProcAddressARB");
        PFN_DestroyContext     p_dc  = (PFN_DestroyContext)dlsym(libgl, "glXDestroyContext");
        PFN_GetCurrentDrawable p_gcd = (PFN_GetCurrentDrawable)dlsym(libgl, "glXGetCurrentDrawable");

        if (!p_cw || !p_dw || !p_mcc || !p_sb || !p_gpa || !p_dc || !p_gcd) {
            fprintf(stderr, "test_glx[dlsym]: ERROR dlsym resolution failed\n");
            dlclose(libgl);
            glXDestroyContext(dpy, ctx);
            XDestroyWindow(dpy, win);
            XFreeColormap(dpy, cmap);
            XCloseDisplay(dpy);
            return 1;
        }

        unsigned long dlsym_errors = 0;
        GLXWindow glx_win = p_cw(dpy, fbc, win, NULL);
        if (glx_win == None) {
            fprintf(stderr, "test_glx[dlsym]: ERROR glXCreateWindow returned None\n");
            dlsym_errors++;
        } else if (!p_mcc(dpy, glx_win, glx_win, ctx)) {
            fprintf(stderr, "test_glx[dlsym]: ERROR glXMakeContextCurrent(glx_win) failed\n");
            dlsym_errors++;
        }

        if (p_gcd() != glx_win) {
            fprintf(stderr, "test_glx[dlsym]: ERROR glXGetCurrentDrawable=0x%lx != glx_win=0x%lx\n",
                    (unsigned long)p_gcd(), (unsigned long)glx_win);
            dlsym_errors++;
        }

        printf("test_glx[dlsym/glxwin]: GL_RENDERER = %s\n", (const char *)glGetString(GL_RENDERER));
        printf("test_glx[dlsym/glxwin]: GL_VERSION  = %s\n", (const char *)glGetString(GL_VERSION));

        PFNGLBINDFRAMEBUFFERPROC p_bind_fb =
            (PFNGLBINDFRAMEBUFFERPROC)p_gpa((const GLubyte *)"glBindFramebuffer");
        if (p_bind_fb) p_bind_fb(GL_FRAMEBUFFER, 0);

        GLint fb = -1;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fb);
        if (fb != 0) {
            fprintf(stderr, "test_glx[dlsym/glxwin]: ERROR expected spoofed FBO 0, got %d\n", fb);
            dlsym_errors++;
        }

        double t0 = now_sec();
        unsigned long frames = 0;
        while (max_seconds <= 0.0 || (now_sec() - t0) < max_seconds) {
            draw_triangle((float)((now_sec() - t0) * 90.0), width, height);
            GLenum ge = glGetError();
            if (ge != GL_NO_ERROR) {
                fprintf(stderr, "test_glx[dlsym/glxwin]: frame %lu GL error 0x%x\n", frames, ge);
                dlsym_errors++;
            }
            p_sb(dpy, glx_win);
            frames++;
        }

        double elapsed = now_sec() - t0;
        printf("test_glx[dlsym/glxwin]: elapsed=%.3fs frames=%lu fps=%.1f gl_errors=%lu\n",
               elapsed, frames, (elapsed > 0.0) ? ((double)frames / elapsed) : 0.0, dlsym_errors);

        p_mcc(dpy, None, None, NULL);
        p_dc(dpy, ctx);
        if (glx_win != None) p_dw(dpy, glx_win);
        dlclose(libgl);
        XDestroyWindow(dpy, win);
        XFreeColormap(dpy, cmap);
        XCloseDisplay(dpy);
        return (dlsym_errors == 0 && frames > 0) ? 0 : 1;
    }

    if (!glXMakeCurrent(dpy, win, ctx)) {
        fprintf(stderr, "test_glx: glXMakeCurrent failed\n");
        glXDestroyContext(dpy, ctx);
        XDestroyWindow(dpy, win);
        XFreeColormap(dpy, cmap);
        XCloseDisplay(dpy);
        return 1;
    }

    printf("test_glx: GL_RENDERER = %s\n", (const char *)glGetString(GL_RENDERER));
    printf("test_glx: GL_VERSION  = %s\n", (const char *)glGetString(GL_VERSION));

    unsigned long gl_errors = 0;

    /* Common FBO 0 & buffer query verification */
    GLint draw_fb = -1, read_fb = -1;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_fb);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_fb);
    if (draw_fb != 0 || read_fb != 0) {
        fprintf(stderr, "test_glx: ERROR expected spoofed FBO 0, got draw=%d read=%d\n", draw_fb, read_fb);
        gl_errors++;
    }

    glDrawBuffer(GL_BACK);
    glReadBuffer(GL_BACK);
    PFNGLBINDFRAMEBUFFERPROC p_glBindFramebuffer =
        (PFNGLBINDFRAMEBUFFERPROC)glXGetProcAddressARB((const GLubyte *)"glBindFramebuffer");
    if (p_glBindFramebuffer) {
        p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    if (test_stage2) {
        GLint draw_buf = 0, draw_buf0 = 0, read_buf = 0;
        glGetIntegerv(GL_DRAW_BUFFER, &draw_buf);
        glGetIntegerv(GL_DRAW_BUFFER0, &draw_buf0);
        glGetIntegerv(GL_READ_BUFFER, &read_buf);
        if (draw_buf != GL_BACK || draw_buf0 != GL_BACK || read_buf != GL_BACK) {
            fprintf(stderr, "test_glx[stage2]: ERROR buffer query translation failed (draw=0x%x draw0=0x%x read=0x%x)\n",
                    draw_buf, draw_buf0, read_buf);
            gl_errors++;
        }

        PFNGLDRAWBUFFERSARBPROC p_glDrawBuffersARB =
            (PFNGLDRAWBUFFERSARBPROC)glXGetProcAddressARB((const GLubyte *)"glDrawBuffersARB");
        if (p_glDrawBuffersARB) {
            GLenum b = GL_BACK;
            p_glDrawBuffersARB(1, &b);
        }

        PFNGLBINDFRAMEBUFFEREXTPROC p_glBindFramebufferEXT =
            (PFNGLBINDFRAMEBUFFEREXTPROC)glXGetProcAddressARB((const GLubyte *)"glBindFramebufferEXT");
        PFNGLBINDFRAMEBUFFERPROC p_glBindFramebufferARB =
            (PFNGLBINDFRAMEBUFFERPROC)glXGetProcAddressARB((const GLubyte *)"glBindFramebufferARB");
        if (p_glBindFramebufferEXT) p_glBindFramebufferEXT(GL_FRAMEBUFFER, 0);
        if (p_glBindFramebufferARB) p_glBindFramebufferARB(GL_FRAMEBUFFER, 0);

        PFNGLGETFRAMEBUFFERATTACHMENTPARAMETERIVPROC p_glGetFboAtt =
            (PFNGLGETFRAMEBUFFERATTACHMENTPARAMETERIVPROC)glXGetProcAddressARB(
                (const GLubyte *)"glGetFramebufferAttachmentParameteriv");
        if (p_glGetFboAtt) {
            GLint red_bits = 0, depth_bits = 0, stencil_bits = 0;
            p_glGetFboAtt(GL_FRAMEBUFFER, GL_BACK_LEFT, GL_FRAMEBUFFER_ATTACHMENT_RED_SIZE, &red_bits);
            p_glGetFboAtt(GL_FRAMEBUFFER, GL_DEPTH, GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE, &depth_bits);
            p_glGetFboAtt(GL_FRAMEBUFFER, GL_STENCIL, GL_FRAMEBUFFER_ATTACHMENT_STENCIL_SIZE, &stencil_bits);
            printf("test_glx[stage2]: FBO0 attachment queries: red=%d depth=%d stencil=%d\n",
                   red_bits, depth_bits, stencil_bits);
            if (red_bits != 8 || depth_bits != 24 || stencil_bits != 8) {
                fprintf(stderr, "test_glx[stage2]: ERROR unexpected FBO0 attachment bits\n");
                gl_errors++;
            }
        }
    }

    GLenum err = glGetError();
    if (err != GL_NO_ERROR) {
        fprintf(stderr, "test_glx: init GL error 0x%x\n", err);
        gl_errors++;
    }

    double t_start = now_sec();
    unsigned long frames = 0;
    bool running = true;

    if (test_stage2) {
        double phase_sec = (max_seconds > 0.0) ? (max_seconds / 3.0) : 1.0;

        /* Phase 1: Main thread renders with default swap_interval=1 */
        double p1_start = now_sec();
        while (now_sec() - p1_start < phase_sec) {
            draw_triangle((float)((now_sec() - t_start) * 90.0), width, height);
            if ((err = glGetError()) != GL_NO_ERROR) {
                fprintf(stderr, "test_glx[main-p1]: GL error 0x%x\n", err);
                gl_errors++;
            }
            glXSwapBuffers(dpy, win);
            frames++;
        }

        /* Phase 2: Hand off context to worker thread */
        if (!glXMakeCurrent(dpy, None, NULL)) {
            fprintf(stderr, "test_glx[stage2]: ERROR main glXMakeCurrent(None) failed\n");
            gl_errors++;
        }

        WorkerArgs wa = {
            .dpy = dpy,
            .win = win,
            .ctx = ctx,
            .width = width,
            .height = height,
            .duration_sec = phase_sec,
            .frames = 0,
            .errors = 0,
            .split_blit_ok = false,
            .swap_interval_ok = false
        };
        pthread_t th;
        if (pthread_create(&th, NULL, stage2_worker_thread, &wa) != 0) {
            fprintf(stderr, "test_glx[stage2]: ERROR pthread_create failed\n");
            gl_errors++;
        } else {
            pthread_join(th, NULL);
        }
        frames += wa.frames;
        gl_errors += wa.errors;

        printf("test_glx[stage2]: worker handoff frames=%lu split_blit=%s swap_interval=%s worker_errors=%lu\n",
               wa.frames,
               wa.split_blit_ok ? "OK" : "FAIL",
               wa.swap_interval_ok ? "OK" : "FAIL",
               wa.errors);
        if (!wa.split_blit_ok || !wa.swap_interval_ok || wa.frames == 0) {
            gl_errors++;
        }

        /* Phase 3: Main thread re-acquires context and renders final phase */
        if (!glXMakeCurrent(dpy, win, ctx)) {
            fprintf(stderr, "test_glx[stage2]: ERROR main re-acquire glXMakeCurrent failed\n");
            gl_errors++;
        } else {
            double p3_start = now_sec();
            while (now_sec() - p3_start < phase_sec) {
                draw_triangle((float)((now_sec() - t_start) * 90.0), width, height);
                if ((err = glGetError()) != GL_NO_ERROR) {
                    fprintf(stderr, "test_glx[main-p3]: GL error 0x%x\n", err);
                    gl_errors++;
                }
                glXSwapBuffers(dpy, win);
                frames++;
            }
        }
    } else {
        while (running) {
            while (XPending(dpy) > 0) {
                XEvent ev;
                XNextEvent(dpy, &ev);
                if (ev.type == ClientMessage && (Atom)ev.xclient.data.l[0] == wm_delete) {
                    running = false;
                } else if (ev.type == KeyPress) {
                    KeySym ks = XLookupKeysym(&ev.xkey, 0);
                    if (ks == XK_Escape || ks == XK_q) running = false;
                } else if (ev.type == ConfigureNotify) {
                    if (ev.xconfigure.width > 0 && ev.xconfigure.height > 0) {
                        width = ev.xconfigure.width;
                        height = ev.xconfigure.height;
                    }
                }
            }

            double elapsed = now_sec() - t_start;
            if (max_seconds > 0.0 && elapsed >= max_seconds) {
                break;
            }

            draw_triangle((float)(elapsed * 90.0), width, height);
            err = glGetError();
            if (err != GL_NO_ERROR) {
                fprintf(stderr, "test_glx: frame %lu GL error 0x%x\n", frames, err);
                gl_errors++;
            }

            glXSwapBuffers(dpy, win);
            frames++;
        }
    }

    double total = now_sec() - t_start;
    double fps = (total > 0.0) ? ((double)frames / total) : 0.0;
    printf("test_glx: elapsed=%.3fs frames=%lu fps=%.1f gl_errors=%lu\n",
           total, frames, fps, gl_errors);

    glXMakeCurrent(dpy, None, NULL);
    glXDestroyContext(dpy, ctx);
    XDestroyWindow(dpy, win);
    XFreeColormap(dpy, cmap);
    XCloseDisplay(dpy);

    return (gl_errors == 0 && frames > 0) ? 0 : 1;
}
