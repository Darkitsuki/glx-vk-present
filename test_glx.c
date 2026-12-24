#define _POSIX_C_SOURCE 200809L
#define GL_GLEXT_PROTOTYPES

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>
#include <time.h>

#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/glx.h>

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

int main(int argc, char **argv) {
    double max_seconds = 3.0;
    int width = 800;
    int height = 600;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--seconds") == 0 && i + 1 < argc) {
            max_seconds = atof(argv[++i]);
        } else if (strcmp(argv[i], "--width") == 0 && i + 1 < argc) {
            width = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--height") == 0 && i + 1 < argc) {
            height = atoi(argv[++i]);
        }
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
    XStoreName(dpy, win, "test_glx (GLX -> Vulkan Present)");
    XMapWindow(dpy, win);
    XSync(dpy, False);

    GLXContext ctx = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
    if (!ctx || !glXMakeCurrent(dpy, win, ctx)) {
        fprintf(stderr, "test_glx: context creation / glXMakeCurrent failed\n");
        if (ctx) glXDestroyContext(dpy, ctx);
        XDestroyWindow(dpy, win);
        XFreeColormap(dpy, cmap);
        XCloseDisplay(dpy);
        return 1;
    }

    printf("test_glx: GL_RENDERER = %s\n", (const char *)glGetString(GL_RENDERER));
    printf("test_glx: GL_VERSION  = %s\n", (const char *)glGetString(GL_VERSION));

    /* Verify hooked FBO/buffer state spoofing */
    unsigned long gl_errors = 0;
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
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_fb);
    if (draw_fb != 0) {
        fprintf(stderr, "test_glx: ERROR after glBindFramebuffer(0), got draw=%d\n", draw_fb);
        gl_errors++;
    }
    GLenum err = glGetError();
    if (err != GL_NO_ERROR) {
        fprintf(stderr, "test_glx: init GL error 0x%x\n", err);
        gl_errors++;
    }

    glViewport(0, 0, width, height);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);

    double t_start = now_sec();
    unsigned long frames = 0;
    bool running = true;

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
                    glViewport(0, 0, width, height);
                }
            }
        }

        double elapsed = now_sec() - t_start;
        if (max_seconds > 0.0 && elapsed >= max_seconds) {
            break;
        }

        float angle = (float)(elapsed * 90.0);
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

        err = glGetError();
        if (err != GL_NO_ERROR) {
            fprintf(stderr, "test_glx: frame %lu GL error 0x%x\n", frames, err);
            gl_errors++;
        }

        glXSwapBuffers(dpy, win);
        frames++;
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
