/* The screen and its OpenGL ES 3.1 context. A window of SDL's comes first: it knows the console's display (KMS/DRM), Wayland and
 * the framebuffer of the Allwinner systems. Where it has none, a window straight on Mali's framebuffer driver. Nothing here is
 * linked against: EGL and OpenGL ES are libraries of the device's own. */
#define KES_API_PLAIN
#include "kes_api.h"

#include <EGL/egl.h>
#include <SDL2/SDL.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "kes.h"

#define X(f) __typeof__(f) *kes_##f;
KES_API(X)
#undef X

static SDL_Window *s_window;
static SDL_GLContext s_sdl;
static int s_w, s_h, s_hz, s_screen;

/* ---- the libraries ---- */
static void *s_egl, *s_gles;
static void *(*s_proc)(const char *);

static void *library(const char *env, const char *const *names) {
    const char *e = getenv(env);
    void *l = e && *e ? dlopen(e, RTLD_NOW | RTLD_GLOBAL) : NULL;
    for (; !l && *names; names++) l = dlopen(*names, RTLD_NOW | RTLD_GLOBAL);
    return l;
}
void *kes_gl_proc(const char *name) {
    void *p = NULL;
    if (s_window) p = SDL_GL_GetProcAddress(name);
    if (!p && s_gles) p = dlsym(s_gles, name);
    if (!p && s_egl) p = dlsym(s_egl, name);
    if (!p && s_proc) p = s_proc(name);
    return p;
}
static int functions(void) {
    int missing = 0;
#define X(f) if (!(kes_##f = (__typeof__(f) *)kes_gl_proc(#f))) missing++, fprintf(stderr, "kes: no function %s\n", #f);
    KES_API(X)
#undef X
    if (missing) return -1;
    int major = 0, minor = 0;
    kes_glGetIntegerv(GL_MAJOR_VERSION, &major), kes_glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major * 10 + minor >= 31) return 0;
    fprintf(stderr, "kes: this needs OpenGL ES 3.1, the graphics driver here has %d.%d (%s)\n", major, minor, (const char *)kes_glGetString(GL_VERSION));
    return -1;
}

/* ---- SDL's window ---- */
static int window_sdl(void) {
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    SDL_SetHint("SDL_VIDEO_X11_FORCE_EGL", "1");
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) < 0) { fprintf(stderr, "kes: no window from SDL: %s\n", SDL_GetError()); return -1; }
    const int screens = SDL_GetNumVideoDisplays(), want = kes_env("KES_DISPLAY", 0), at = want > 0 && want < screens ? want : 0;
    SDL_DisplayMode m = {0};
    SDL_GetDesktopDisplayMode(at, &m), s_hz = m.refresh_rate;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8), SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8), SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0), SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0), SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    static const int k_version[4][2] = {{3, 1}, {3, 2}, {3, 0}, {3, 0}}; /* some drivers only take 3.0 and give the newest */
    const Uint32 how = SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN | (kes_env("KES_WINDOWED", 0) ? 0u : SDL_WINDOW_FULLSCREEN_DESKTOP);
    for (int i = 0; i < 4 && !s_sdl; i++) {
        if (i == 3) SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 5), SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 6), SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 5); /* a screen of 16 bits */
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, k_version[i][0]), SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, k_version[i][1]);
        if (!s_window) s_window = SDL_CreateWindow("Skyrim", (int)SDL_WINDOWPOS_UNDEFINED_DISPLAY(at), (int)SDL_WINDOWPOS_UNDEFINED_DISPLAY(at),
                                                   kes_env("KES_W", m.w > 0 ? m.w : 640), kes_env("KES_H", m.h > 0 ? m.h : 480), how);
        if (s_window) s_sdl = SDL_GL_CreateContext(s_window);
        if (s_window && !s_sdl) SDL_DestroyWindow(s_window), s_window = NULL;
    }
    if (!s_sdl) {
        fprintf(stderr, "kes: no OpenGL ES 3 window from SDL (%s): %s\n", SDL_GetCurrentVideoDriver(), SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        return -1;
    }
    SDL_ShowCursor(SDL_DISABLE);
    SDL_GL_SetSwapInterval(kes_env("KES_VSYNC", 1));
    SDL_GL_GetDrawableSize(s_window, &s_w, &s_h);
    printf("kes: screen %d of %d through SDL (%s), %dx%d\n", at + 1, screens, SDL_GetCurrentVideoDriver(), s_w, s_h);
    return 0;
}

/* ---- without SDL: Mali's framebuffer driver, or nothing to be seen ---- */
static EGLDisplay s_dpy = EGL_NO_DISPLAY;
static EGLSurface s_surf = EGL_NO_SURFACE;
static __typeof__(eglSwapBuffers) *s_swap;

static int window_egl(void) {
    static const char *const k_egl[] = {"libEGL.so.1", "libEGL.so", "libmali.so.1", "libmali.so.0", "libmali.so", "libMali.so", NULL};
    static const char *const k_gles[] = {"libGLESv2.so.2", "libGLESv2.so", "libmali.so.1", "libmali.so.0", "libmali.so", "libMali.so", NULL};
    static struct { unsigned short w, h; } window; /* the driver's native window */
    s_egl = library("SDL_VIDEO_EGL_DRIVER", k_egl), s_gles = library("SDL_VIDEO_GL_DRIVER", k_gles);
    if (!s_egl || !s_gles) { fprintf(stderr, "kes: no EGL or OpenGL ES library: %s\n", dlerror()); return -1; }
#define E(f) __typeof__(f) *p_##f = (__typeof__(f) *)dlsym(s_egl, #f)
    E(eglGetProcAddress); E(eglGetDisplay); E(eglInitialize); E(eglChooseConfig); E(eglCreateWindowSurface); E(eglCreatePbufferSurface);
    E(eglCreateContext); E(eglMakeCurrent); E(eglSwapInterval); E(eglSwapBuffers); E(eglGetError);
#undef E
    if (!p_eglGetProcAddress || !p_eglGetDisplay || !p_eglInitialize || !p_eglChooseConfig || !p_eglCreateWindowSurface || !p_eglCreatePbufferSurface ||
        !p_eglCreateContext || !p_eglMakeCurrent || !p_eglSwapInterval || !p_eglSwapBuffers || !p_eglGetError) return -1;
    s_proc = (void *(*)(const char *))p_eglGetProcAddress, s_swap = p_eglSwapBuffers;
    s_w = 720, s_h = 480;
    const int fb = s_screen ? open("/dev/fb0", O_RDONLY) : -1;
    struct fb_var_screeninfo v;
    if (fb >= 0) {
        if (!ioctl(fb, FBIOGET_VSCREENINFO, &v) && v.xres && v.yres) s_w = (int)v.xres, s_h = (int)v.yres;
        close(fb);
    }
    s_w = kes_env("KES_W", s_w), s_h = kes_env("KES_H", s_h);
    EGLint major, minor, n = 0;
    s_dpy = p_eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (s_dpy == EGL_NO_DISPLAY || !p_eglInitialize(s_dpy, &major, &minor)) { fprintf(stderr, "kes: no display (EGL %x)\n", p_eglGetError()); return -1; }
    const EGLint attr[] = {EGL_SURFACE_TYPE, s_screen ? EGL_WINDOW_BIT : EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, 0x40 /* ES3 */,
                           EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
    const EGLint pb[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE}, ca[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLConfig cfg;
    if (!p_eglChooseConfig(s_dpy, attr, &cfg, 1, &n) || !n) { fprintf(stderr, "kes: no OpenGL ES 3 on this display\n"); return -1; }
    window.w = (unsigned short)s_w, window.h = (unsigned short)s_h;
    s_surf = s_screen ? p_eglCreateWindowSurface(s_dpy, cfg, (EGLNativeWindowType)(uintptr_t)&window, NULL) : p_eglCreatePbufferSurface(s_dpy, cfg, pb);
    const EGLContext ctx = p_eglCreateContext(s_dpy, cfg, EGL_NO_CONTEXT, ca);
    if (s_surf == EGL_NO_SURFACE || ctx == EGL_NO_CONTEXT || !p_eglMakeCurrent(s_dpy, s_surf, s_surf, ctx)) {
        fprintf(stderr, "kes: no OpenGL ES 3 context (EGL %x)\n", p_eglGetError());
        return -1;
    }
    p_eglSwapInterval(s_dpy, kes_env("KES_VSYNC", 1));
    printf("kes: %s, %dx%d\n", s_screen ? "the framebuffer" : "off-screen", s_w, s_h);
    return 0;
}

int kes_gl_open(void) {
    s_screen = kes_env("KES_SCREEN", 0);
    const char *kind = getenv("KES_WINDOW");
    if (!kind || !*kind) kind = "sdl";
    if (s_screen && !strcmp(kind, "sdl") && window_sdl() == 0) return functions();
    return window_egl() < 0 ? -1 : functions();
}
/* The program ends without taking this down (kes_kernel.c), but SDL gives a console its picture back. */
void kes_gl_close(void) {
    if (!s_window) return;
    SDL_GL_DeleteContext(s_sdl);
    SDL_DestroyWindow(s_window), s_window = NULL;
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

void *kes_gl_display(void) {
    __typeof__(eglGetCurrentDisplay) *p = (__typeof__(eglGetCurrentDisplay) *)kes_gl_proc("eglGetCurrentDisplay");
    return p ? p() : NULL;
}
void kes_gl_size(int *w, int *h) {
    if (s_window) SDL_GL_GetDrawableSize(s_window, &s_w, &s_h); /* a compositor may change it */
    *w = s_w, *h = s_h;
}
int kes_gl_on_screen(void) { return s_screen; }
int kes_gl_hz(void) { return s_hz; }
void kes_gl_swap(void) {
    if (!s_window) {
        if (s_screen) s_swap(s_dpy, s_surf);
        else kes_glFlush();
        return;
    }
    SDL_GL_SwapWindow(s_window);
    SDL_PumpEvents(); /* a compositor wants answers; the buttons are read elsewhere */
    if (SDL_HasEvent(SDL_QUIT)) raise(SIGTERM);
    SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
}
