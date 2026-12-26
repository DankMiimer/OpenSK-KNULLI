/* SceGxm on OpenGL ES 3.1, for OpenSK-Vita's own renderer (engine/gfx/vita, unchanged) on ARM64 Linux handhelds. See README.md. */
#ifndef KES_H
#define KES_H

#include <osk/types.h>
#include <stddef.h>

typedef struct KesProgram {
    const char *name;
    const char *vary; /* "TEXCOORD0:2 COLOR0:4": varyings and how many numbers each has */
    const char *text; /* GLSL ES without #version */
} KesProgram;
extern const KesProgram kes_programs[]; /* ends with a NULL name; the order is gxc_program_table's */

/* kes_gl.c: the context and the screen */
int kes_gl_open(void);          /* KES_SCREEN=1: a window, else off-screen */
void *kes_gl_proc(const char *name);
void *kes_gl_display(void);     /* EGL's */
void kes_gl_close(void);
void kes_gl_size(int *w, int *h);
void kes_gl_swap(void);
int kes_gl_on_screen(void);
const char *kes_detail(void);

/* gxm_gles.c */
void kes_reset(void);
void kes_dirty(const void *p, u32 size); /* the CPU wrote here: textures in it are uploaded again */
void *kes_memcpy(void *d, const void *s, size_t n);
int kes_touch(void *p, size_t n); /* memory that is watched for writes: about to be written by the system; 0: it is not watched */
void kes_note_alloc(void *p, u32 size);
void kes_note_free(void *p, u32 size);
int kes_screenshot(const char *path);    /* the picture shown last, as PPM */
u64 kes_time_us(void);
int kes_env(const char *name, int def);

typedef struct KesStats {
    u32 frames, scenes, draws, instances, tris, programs, uniform_binds, texture_binds, stream_binds, state_changes;
    u32 uploads, upload_kb, compiled, loaded, ahead, skipped;
    u32 draw_us, upload_us, compile_us, wait_us, swap_us;
    u32 turned; /* smooth edges on or off (kes_smooth.c) */
    u32 gpu_us; /* the graphics chip at work, from fence to fence */
} KesStats;
int kes_smooth(u32 gpu, u64 now); /* kes_smooth.c: smooth edges for the next picture? 2: yes, but leave more out for them */
extern KesStats kes_st; /* since the last kes_stats_take */
KesStats kes_stats_take(void);
u32 kes_texture_mb(void);

#endif
