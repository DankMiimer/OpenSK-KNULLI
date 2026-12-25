/* The OpenGL ES context: the one that is current already (SDL's), a window on the framebuffer, or none to be seen. */
#include "kes.h"

#include <EGL/egl.h>
#include <GLES3/gl31.h>
#include <stdio.h>
#include <stdlib.h>

static EGLDisplay s_dpy = EGL_NO_DISPLAY;
static EGLSurface s_surf = EGL_NO_SURFACE;
static EGLContext s_ctx = EGL_NO_CONTEXT;
static int s_w, s_h, s_own, s_screen;
static struct { unsigned short w, h; } s_window; /* the Mali fbdev driver's native window */

int kes_gl_open(void) {
    s_w = kes_env("KES_W", 720), s_h = kes_env("KES_H", 480);
    if (eglGetCurrentContext() != EGL_NO_CONTEXT) {
        s_dpy = eglGetCurrentDisplay(), s_surf = eglGetCurrentSurface(EGL_DRAW), s_ctx = eglGetCurrentContext();
        s_own = 0, s_screen = 1;
        EGLint w = 0, h = 0;
        eglQuerySurface(s_dpy, s_surf, EGL_WIDTH, &w), eglQuerySurface(s_dpy, s_surf, EGL_HEIGHT, &h);
        if (w > 0 && h > 0) s_w = w, s_h = h;
        return 0;
    }
    s_screen = kes_env("KES_SCREEN", 0), s_own = 1;
    EGLint major, minor, n = 0;
    s_dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (s_dpy == EGL_NO_DISPLAY || !eglInitialize(s_dpy, &major, &minor)) return -1;
    const EGLint attr[] = {EGL_SURFACE_TYPE, s_screen ? EGL_WINDOW_BIT : EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, 0x40 /* ES3 */,
                           EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
    EGLConfig cfg;
    if (!eglChooseConfig(s_dpy, attr, &cfg, 1, &n) || !n) return -1;
    if (s_screen) {
        s_window.w = (unsigned short)s_w, s_window.h = (unsigned short)s_h;
        s_surf = eglCreateWindowSurface(s_dpy, cfg, (EGLNativeWindowType)&s_window, NULL);
    } else {
        const EGLint pb[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
        s_surf = eglCreatePbufferSurface(s_dpy, cfg, pb);
    }
    const EGLint ca[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    s_ctx = eglCreateContext(s_dpy, cfg, EGL_NO_CONTEXT, ca);
    if (s_surf == EGL_NO_SURFACE || s_ctx == EGL_NO_CONTEXT || !eglMakeCurrent(s_dpy, s_surf, s_surf, s_ctx)) {
        fprintf(stderr, "kes: no OpenGL ES 3 context (EGL %x)\n", eglGetError());
        return -1;
    }
    eglSwapInterval(s_dpy, kes_env("KES_VSYNC", 1));
    return 0;
}

void kes_gl_close(void) {
    if (!s_own || s_dpy == EGL_NO_DISPLAY) return;
    eglMakeCurrent(s_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(s_dpy, s_ctx);
    eglDestroySurface(s_dpy, s_surf);
    eglTerminate(s_dpy);
    s_dpy = EGL_NO_DISPLAY;
}

void kes_gl_size(int *w, int *h) { *w = s_w, *h = s_h; }
int kes_gl_on_screen(void) { return s_screen; }
void kes_gl_swap(void) {
    if (s_screen) eglSwapBuffers(s_dpy, s_surf);
    else glFlush();
}
