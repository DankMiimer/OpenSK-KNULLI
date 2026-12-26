/* SceGxm on OpenGL ES 3.1, as far as OpenSK-Vita's renderer uses it.
 *
 * The calls of the renderer are written into a queue and played back by a thread that owns the OpenGL context (kes thread), a
 * little later: SceGxm's GPU works like that too, so the renderer already leaves the memory it handed over alone until the
 * frame's notification says it is done. Two more threads wait for the GPU: one writes the notifications, one shows pictures at
 * the display's pace and runs the renderer's display callback.
 *
 * GPU memory: every memory block is one GL buffer, mapped for good. Vertices, indices and uniforms are read from it in place.
 * (Drivers that cannot keep a buffer mapped, or are slow with one, get copies of the pages that were written to: "watched
 * memory" below.)
 * Textures are uploaded from it when they are first drawn with, and again after kes_dirty. A block address is 4 bits of block
 * number and 28 bits of offset, which is what the descriptors hold. */
#include "kes.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <psp2/display.h>
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <sched.h>
#include <semaphore.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

#include "gfx/gfx_texlayout.h"
#include "kes_api.h"
#include "kes_hooks.h"
#include "kes_vsync.h"
#include "shaders/embed_shaders.h"

#define ERR(...) fprintf(stderr, "kes: " __VA_ARGS__)

#ifndef GL_MAP_PERSISTENT_BIT_EXT
#define GL_MAP_PERSISTENT_BIT_EXT 0x0040
#define GL_MAP_COHERENT_BIT_EXT 0x0080
#endif
typedef void (*BufferStorage)(GLenum target, GLsizeiptr size, const void *data, GLbitfield flags);
static BufferStorage buffer_storage(void) { return kes_env("KES_NO_STORAGE", 0) ? NULL : (BufferStorage)kes_gl_proc("glBufferStorageEXT"); }

KesStats kes_st;

/* ---- threads: a lock and two conditions for everything that waits -------------------------------------------------------- */
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_work = PTHREAD_COND_INITIALIZER; /* for the kes thread: the queue has grown */
static pthread_cond_t s_done = PTHREAD_COND_INITIALIZER; /* for everybody: something is finished */
static pthread_t s_thread, s_fence_thread, s_show_thread;
static int s_running;

static void wait_done(int ms) { /* with s_lock held */
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_nsec += (long)ms * 1000000;
    t.tv_sec += t.tv_nsec / 1000000000, t.tv_nsec %= 1000000000;
    pthread_cond_timedwait(&s_done, &s_lock, &t);
}

/* ---- memory blocks ------------------------------------------------------------------------------------------------------- */
#define BLOCKS 15u
typedef struct Block { u8 *base; u32 size; GLuint buf; u8 *dirty, used; } Block; /* the last two: watched memory */
static Block s_block[BLOCKS + 1u]; /* from 1 */

static u32 addr_of(const void *p) {
    static __thread u32 last = 1;
    const u8 *b = (const u8 *)p;
    if (!p) return 0;
    const Block *k = &s_block[last];
    if (k->base && (size_t)(b - k->base) < k->size) return last << 28 | (u32)(b - k->base);
    for (u32 i = 1; i <= BLOCKS; i++)
        if (s_block[i].base && (size_t)(b - s_block[i].base) < s_block[i].size) return (last = i) << 28 | (u32)(b - s_block[i].base);
    return 0;
}
static inline u8 *ptr_of(u32 a) { return s_block[a >> 28].base + (a & 0x0FFFFFFFu); }

/* ---- watched memory: for drivers without GL_EXT_buffer_storage, and for Panfrost ------------------------------------------
 * A block is ordinary memory then, and its GL buffer a copy. Once a draw has used the block it can only be read; the first write
 * to a piece of it ends in the signal handler here, which notes the piece and lets the write through. Before the kes thread plays
 * what was queued it copies the pieces noted and watches them again. Everything a draw needs was written before it was handed
 * over, so that is enough. Blocks that hold textures only are never used by a draw and cost nothing.
 *
 * Panfrost (Mesa) has the extension, but it wants to know which vertices a draw uses, and looks through the indices itself if it
 * is not told. The CPU reads a mapped buffer there without a cache: that took longer than all the rest of a frame. The copy here
 * is cached, so the range is found in no time and handed over with the draw (range_of). */
static u32 s_piece = 16384u; /* or a page of the system's, if that is larger */
#define PIECE s_piece
static int s_watching, s_ranges;
static atomic_flag s_watch_lock = ATOMIC_FLAG_INIT;
static u32 s_note[BLOCKS * 16384u], s_taken[BLOCKS * 16384u], s_length[BLOCKS * 16384u]; /* block << 16 | piece */
static atomic_uint s_notes;
static struct sigaction s_segv;

static void watch_lock(void) { while (atomic_flag_test_and_set_explicit(&s_watch_lock, memory_order_acquire)) sched_yield(); }
static void watch_unlock(void) { atomic_flag_clear_explicit(&s_watch_lock, memory_order_release); }
static void piece_open(u32 i, u32 k) { /* with the lock */
    Block *b = &s_block[i];
    if (!b->used || b->dirty[k]) return;
    b->dirty[k] = 1;
    s_note[atomic_fetch_add(&s_notes, 1u)] = i << 16 | k;
    mprotect(b->base + (size_t)k * PIECE, PIECE, PROT_READ | PROT_WRITE);
}
static void on_segv(int sig, siginfo_t *info, void *u) {
    const u8 *p = (const u8 *)info->si_addr;
    const int e = errno;
    (void)sig, (void)u;
    for (u32 i = 1; i <= BLOCKS; i++) {
        const Block *b = &s_block[i];
        if (!b->base || (size_t)(p - b->base) >= b->size) continue;
        watch_lock();
        piece_open(i, (u32)((size_t)(p - b->base) / PIECE));
        watch_unlock();
        errno = e;
        return;
    }
    sigaction(SIGSEGV, &s_segv, NULL); /* a real one: it happens again, to whoever was here before */
}
int kes_touch(void *p, size_t n) {
    const u32 a = s_watching && n ? addr_of(p) : 0;
    if (!a) return 0;
    const u32 at = a & 0x0FFFFFFFu;
    watch_lock();
    for (u32 k = at / PIECE; k <= (at + n - 1u) / PIECE; k++) piece_open(a >> 28, k);
    watch_unlock();
    return 1;
}
static void piece_copy(const Block *b, u32 at, u32 n) {
    if (at + n > b->size) n = b->size - at;
    glBindBuffer(GL_COPY_WRITE_BUFFER, b->buf);
    void *p = glMapBufferRange(GL_COPY_WRITE_BUFFER, at, n, GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
    if (p) memcpy(p, b->base + at, n), glUnmapBuffer(GL_COPY_WRITE_BUFFER);
    else ERR("a buffer cannot be written to: GL error %x\n", glGetError());
}
static GLuint watch_use(u32 i) { /* the first draw from this block */
    Block *b = &s_block[i];
    GLint vao = 0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glBindVertexArray(0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, b->buf); /* made as this, Mesa remembers the ranges of instanced draws */
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, b->size, NULL, GL_DYNAMIC_DRAW);
    glBindVertexArray((GLuint)vao);
    watch_lock();
    mprotect(b->base, b->size, PROT_READ);
    b->used = 1;
    watch_unlock();
    for (u32 at = 0; at < b->size; at += 4u << 20) piece_copy(b, at, 4u << 20);
    return b->buf;
}
static inline GLuint buffer_of(u32 i) { return s_watching && !s_block[i].used ? watch_use(i) : s_block[i].buf; }
static int by_place(const void *a, const void *b) { return *(const u32 *)a < *(const u32 *)b ? -1 : 1; }
static void watch_sync(void) {
    watch_lock();
    const u32 n = atomic_load(&s_notes);
    memcpy(s_taken, s_note, n * 4u);
    atomic_store(&s_notes, 0);
    if (n > 1u) qsort(s_taken, n, 4, by_place);
    u32 runs = 0; /* neighbours together; a run is one piece or more, so the runs fit where the pieces were */
    for (u32 i = 0, e; i < n; i = e) {
        for (e = i + 1u; e < n && s_taken[e] == s_taken[e - 1u] + 1u; e++) {}
        Block *b = &s_block[s_taken[i] >> 16];
        const u32 k = s_taken[i] & 0xFFFFu, first = s_taken[i], m = e - i;
        if (!b->used || !b->dirty[k]) continue; /* the block was given back in the meantime */
        memset(b->dirty + k, 0, m);
        mprotect(b->base + (size_t)k * PIECE, (size_t)m * PIECE, PROT_READ);
        s_taken[runs] = first, s_length[runs++] = m;
    }
    watch_unlock();
    for (u32 r = 0; r < runs; r++) piece_copy(&s_block[s_taken[r] >> 16], (s_taken[r] & 0xFFFFu) * PIECE, s_length[r] * PIECE);
}

/* The game's memory is the graphics chip's, too, and slow to read: in pairs that pass the caches by it takes half as long. */
static void slow_copy(u8 *d, const u8 *s, size_t n) {
#ifdef __aarch64__
    for (; n >= 64u; n -= 64u, s += 64, d += 64)
        __asm__ volatile("ldnp q0, q1, [%0]\n ldnp q2, q3, [%0, #32]\n stp q0, q1, [%1]\n stp q2, q3, [%1, #32]" ::"r"(s), "r"(d) : "v0", "v1", "v2", "v3", "memory");
#endif
    memcpy(d, s, n);
}

/* Which vertices a list of indices uses. A driver that is not told looks through the list itself when it sees one for the first time,
 * and it reads this memory without a cache: a tenth of a millisecond for each mesh, so a view full of new ones came late. The lists
 * of meshes stay as they were loaded (kes_still, screen.py), so theirs are found once and kept. */
#define STILL 256u /* bytes that share a number */
static u16 *s_still[BLOCKS + 1u]; /* which mesh lies there; 0: anything can */
static struct Range { u32 at, n; u16 of, lo, hi; } s_range[1u << 16];
static void still_note(u32 a, u32 b, int is) {
    static u16 number;
    u16 *s = s_still[a >> 28];
    if (!s && !is) return;
    if (!s && !(s = s_still[a >> 28] = (u16 *)calloc((1u << 28) / STILL, 2))) return;
    if (is && !++number) memset(s_range, 0, sizeof s_range), number = 1;
    for (u32 i = (a & 0x0FFFFFFFu) / STILL; i <= ((b - 1u) & 0x0FFFFFFFu) / STILL; i++) s[i] = is ? number : 0;
}

static void range_in(const u16 *p, u32 n, u16 *lowest, u16 *highest) {
    u16 lo = *lowest, hi = *highest;
    u32 i = 0;
#ifdef __ARM_NEON
    uint16x8_t l = vdupq_n_u16(lo), h = vdupq_n_u16(hi);
    for (; i + 8u <= n; i += 8u) {
        const uint16x8_t v = vld1q_u16(p + i);
        l = vminq_u16(l, v), h = vmaxq_u16(h, v);
    }
    lo = vminvq_u16(l), hi = vmaxvq_u16(h);
#endif
    for (; i < n; i++) lo = p[i] < lo ? p[i] : lo, hi = p[i] > hi ? p[i] : hi;
    *lowest = lo, *highest = hi;
}
static int range_of(u32 addr, u32 n, GLuint *lowest, GLuint *highest) { /* 0: the driver has to look */
    static u16 part[4096 + 32];
    const u16 *p = (const u16 *)ptr_of(addr), of = s_still[addr >> 28] ? s_still[addr >> 28][(addr & 0x0FFFFFFFu) / STILL] : 0;
    struct Range *r = &s_range[(addr * 0x9E3779B1u ^ n * 0x85EBCA6Bu) >> 16];
    if (!of && !s_ranges) return 0;
    if (!of || r->at != addr || r->n != n || r->of != of) {
        u16 lo = 0xFFFF, hi = 0;
        if (s_watching) range_in(p, n, &lo, &hi);
        else for (u32 i = 0; i < n; i += 4096u) {
            const u32 k = n - i < 4096u ? n - i : 4096u;
            slow_copy((u8 *)part, (const u8 *)(p + i), k * 2u);
            range_in(part, k, &lo, &hi);
        }
        *lowest = lo, *highest = hi;
        if (of) *r = (struct Range){addr, n, of, lo, hi};
        return 1;
    }
    *lowest = r->lo, *highest = r->hi;
    return 1;
}

/* ---- the queue ----------------------------------------------------------------------------------------------------------- */
enum { OP_WRAP, OP_CALL, OP_BEGIN, OP_END, OP_NOTIFY, OP_PRESENT, OP_DRAW, OP_VP, OP_FP, OP_UB, OP_TEX, OP_STREAM, OP_VIEWPORT, OP_CLIP, OP_STATE, OP_WORLD };
#define Q_WORDS (1u << 20)
static u32 *s_q;
static u32 s_qw;                /* written up to here, not handed over yet (counts on, the place is its low bits) */
static atomic_uint s_qhead;     /* handed over */
static atomic_uint s_qtail;     /* played back */
static atomic_int s_sleeping;

static void publish(void) {
    if (atomic_load_explicit(&s_qhead, memory_order_relaxed) == s_qw) return;
    atomic_store(&s_qhead, s_qw);
    if (atomic_load(&s_sleeping)) {
        pthread_mutex_lock(&s_lock);
        pthread_cond_signal(&s_work);
        pthread_mutex_unlock(&s_lock);
    }
}
static u32 *emit(u32 op, u32 n) { /* n words behind the header */
    const u32 at = s_qw & (Q_WORDS - 1u), need = n + 1u + (at + n + 1u > Q_WORDS ? Q_WORDS - at : 0u);
    while (Q_WORDS - (s_qw - atomic_load_explicit(&s_qtail, memory_order_acquire)) < need) {
        publish();
        usleep(100);
    }
    if (at + n + 1u > Q_WORDS) {
        s_q[at] = OP_WRAP | (Q_WORDS - at - 1u) << 8;
        s_qw += Q_WORDS - at;
    }
    u32 *w = &s_q[s_qw & (Q_WORDS - 1u)];
    w[0] = op | n << 8;
    s_qw += n + 1u;
    return w + 1;
}
static void put_ptr(u32 *w, const void *p) { memcpy(w, &p, sizeof p); }
static void *get_ptr(const u32 *w) { void *p; memcpy(&p, w, sizeof p); return p; }

/* Run fn on the kes thread, behind all that is queued, and wait for it. */
static void call(void (*fn)(void *), void *arg) {
    if (!s_running || pthread_equal(pthread_self(), s_thread)) { fn(arg); return; }
    sem_t done;
    sem_init(&done, 0, 0);
    u32 *w = emit(OP_CALL, 6);
    void *f;
    memcpy(&f, &fn, sizeof f);
    put_ptr(w, f), put_ptr(w + 2, arg), put_ptr(w + 4, &done);
    publish();
    while (sem_wait(&done)) {}
    sem_destroy(&done);
}

/* ---- what happens to memory, told out of the queue's order ----------------------------------------------------------------
 * A piece is only given back once the GPU is done with it, and used again by draws that are queued after that: so the kes
 * thread may take these in as soon as it sees them. */
enum { EV_FREE, EV_DIRTY, EV_IMAGE, EV_BC, EV_STILL };
typedef struct Event { u32 kind, a, b; SceGxmTexture t; } Event;
#define EVENTS 8192u
static Event s_ev[EVENTS];
static atomic_uint s_nev;
static pthread_mutex_t s_ev_lock = PTHREAD_MUTEX_INITIALIZER;

static void event(u32 kind, u32 a, u32 b, const SceGxmTexture *t) {
    for (;;) {
        pthread_mutex_lock(&s_ev_lock);
        const u32 n = atomic_load(&s_nev);
        Event *l = n ? &s_ev[n - 1u] : NULL;
        if (l && kind == EV_DIRTY && l->kind == EV_DIRTY && a >= l->a && a <= l->b) {
            if (b > l->b) l->b = b;
        } else if (n < EVENTS) {
            s_ev[n] = (Event){kind, a, b, t ? *t : (SceGxmTexture){{0}}};
            atomic_store(&s_nev, n + 1u);
        } else {
            pthread_mutex_unlock(&s_ev_lock);
            pthread_mutex_lock(&s_lock);
            pthread_cond_signal(&s_work);
            pthread_mutex_unlock(&s_lock);
            usleep(200);
            continue;
        }
        pthread_mutex_unlock(&s_ev_lock);
        return;
    }
}
void kes_note_alloc(void *p, u32 size) { (void)p, (void)size; }
void kes_note_free(void *p, u32 size) {
    const u32 a = addr_of(p);
    if (a) event(EV_FREE, a, a + size, NULL);
}
void kes_dirty(const void *p, u32 size) {
    const u32 a = addr_of(p);
    if (a) event(EV_DIRTY, a, a + size, NULL);
}
void kes_still(const void *p, u32 size) {
    const u32 a = addr_of(p);
    if (a) event(EV_STILL, a, a + size, NULL);
}
void kes_real_bc(const void *p) {
    const u32 a = addr_of(p);
    if (a) event(EV_BC, a, a + 1u, NULL);
}
void *kes_memcpy(void *d, const void *s, size_t n) {
    memcpy(d, s, n);
    if (n >= 64u) kes_dirty(d, (u32)n);
    return d;
}

/* ================================================= the kes thread ========================================================= */

/* ---- formats ---- */
static const struct Format {
    u8 elem, block, osk;   /* bytes of a texel or 4 x 4 block, its width */
    GLenum internal, format, type;
    u8 swizzle[4];         /* 0 red, 1 green, 2 blue, 3 alpha, 4 zero, 5 one */
} k_fmt[KES_TEXTURE_FORMATS] = {
    [SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR] = {8, 4, OSK_TEX_UBC1, GL_COMPRESSED_RGB8_PUNCHTHROUGH_ALPHA1_ETC2, 0, 0, {0, 1, 2, 3}},
    [SCE_GXM_TEXTURE_FORMAT_UBC2_ABGR] = {16, 4, OSK_TEX_UBC2, GL_COMPRESSED_RGBA8_ETC2_EAC, 0, 0, {0, 1, 2, 3}},
    [SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR] = {16, 4, OSK_TEX_UBC3, GL_COMPRESSED_RGBA8_ETC2_EAC, 0, 0, {0, 1, 2, 3}},
    [SCE_GXM_TEXTURE_FORMAT_UBC4_1RRR] = {8, 4, OSK_TEX_UBC4, GL_COMPRESSED_R11_EAC, 0, 0, {0, 0, 0, 5}},
    [SCE_GXM_TEXTURE_FORMAT_UBC5_00GR] = {16, 4, OSK_TEX_UBC5, GL_COMPRESSED_RG11_EAC, 0, 0, {0, 1, 4, 4}},
    [SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR] = {4, 1, OSK_TEX_RGBA8, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, {0, 1, 2, 3}},
    [SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1BGR] = {4, 1, OSK_TEX_RGBA8, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, {0, 1, 2, 5}},
    [SCE_GXM_TEXTURE_FORMAT_U5U6U5_RGB] = {2, 1, OSK_TEX_RGB565, GL_RGB565, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, {0, 1, 2, 5}},
    [SCE_GXM_TEXTURE_FORMAT_U8_1RRR] = {1, 1, OSK_TEX_L8, GL_R8, GL_RED, GL_UNSIGNED_BYTE, {0, 0, 0, 5}},
    [SCE_GXM_TEXTURE_FORMAT_U8_R111] = {1, 1, OSK_TEX_L8, GL_R8, GL_RED, GL_UNSIGNED_BYTE, {5, 5, 5, 0}},
    [SCE_GXM_TEXTURE_FORMAT_U8_RRRR] = {1, 1, OSK_TEX_L8, GL_R8, GL_RED, GL_UNSIGNED_BYTE, {0, 0, 0, 0}},
    [SCE_GXM_TEXTURE_FORMAT_F16F16_00GR] = {4, 1, OSK_TEX_RGBA8, GL_RG16F, GL_RG, GL_HALF_FLOAT, {0, 1, 4, 4}},
};

/* A descriptor: w[0] address, w[1] format 0-4 | layout 5-6 | mips 8-11 | how it is sampled 16-, w[2] width | height << 16. */
enum { LAY_LINEAR, LAY_SWIZZLED, LAY_TILED, LAY_CUBE };
#define TW_KEY 0x00000F7Fu
#define TW_MIN (1u << 16)
#define TW_MAG (1u << 17)
#define TW_MIP (1u << 18)
#define TW_UCLAMP (1u << 19)
#define TW_VCLAMP (1u << 20)
#define TW_BIAS_SHIFT 24
#define tw_format(w1) ((w1) & 31u)
#define tw_layout(w1) ((w1) >> 5 & 3u)
#define tw_mips(w1) ((w1) >> 8 & 15u)

/* ---- pictures drawn into ---- */
typedef struct Image {
    u32 addr, bytes;
    u16 w, row, h;
    u8 f16, swizzled, used, cleared; /* cleared: this frame's first scene has been */
    GLuint tex, fbo, fbo_depth, fbo_smooth;
    struct Image *low; /* the world is in this smaller one so far (world_done) */
    u8 ahead[2], shaded; /* how often targets_ahead has been here; shaded: a shadow picture, all of which is drawn with depth */
} Image;
#define IMAGES 24
#define AHEAD 3u /* the driver keeps up to this many of each while pictures are on their way */
static Image s_img[IMAGES];
static struct { u16 w, h; int samples; GLuint rb; } s_depth[16];

/* ---- textures ---- */
typedef struct Tex {
    u32 key[3];
    GLuint gl, whole; /* whole: the one that is being filled, until then gl has only its small levels */
    u32 bytes, gpu, part, at;
    int next;
    u8 used, stale, image, cube, level, more; /* more: its large levels are still to come */
} Tex;
#define TEXTURES 12288
#define TEX_HASH 16384u
static Tex s_tex[TEXTURES];
static int s_tex_head[TEX_HASH], s_tex_free = -1, s_tex_n;
static u16 s_tex_page[BLOCKS + 1u][16384]; /* textures that lie on a 16 KB page */
static u32 s_tex_kb;
static u32 s_bc[1024], s_nbc; /* addresses of textures that hold DXT blocks although the paks were converted */
static int s_etc2;

static void tex_pages(const Tex *t, int add) {
    for (u32 p = (t->key[0] & 0x0FFFFFFFu) >> 14, e = ((t->key[0] & 0x0FFFFFFFu) + t->bytes - 1u) >> 14; p <= e && p < 16384u; p++)
        s_tex_page[t->key[0] >> 28][p] = (u16)(s_tex_page[t->key[0] >> 28][p] + add);
}
static u32 tex_hash(const u32 *k) { return (k[0] * 0x9E3779B1u ^ k[1] * 0x85EBCA6Bu ^ k[2] * 0xC2B2AE35u) >> 18 & (TEX_HASH - 1u); }

/* Taking a texture away costs the driver a tenth of a millisecond and more, and when the game leaves a place behind they go by the
 * hundred: so a few with each picture. */
static GLuint s_trash[TEXTURES];
static u32 s_trash_n;
static void trash_empty(u32 us) {
    const u64 end = kes_time_us() + us;
    while (s_trash_n && kes_time_us() < end) {
        const u32 n = s_trash_n < 4u ? s_trash_n : 4u;
        glDeleteTextures((GLsizei)n, &s_trash[s_trash_n -= n]);
    }
}
static void trash(GLuint gl) {
    if (s_trash_n == TEXTURES) trash_empty(1000000u);
    s_trash[s_trash_n++] = gl;
}

static void tex_remove(int i) {
    Tex *t = &s_tex[i];
    int *at = &s_tex_head[tex_hash(t->key)];
    while (*at != i) at = &s_tex[*at].next;
    *at = t->next;
    if (!t->image) trash(t->gl);
    if (t->whole) trash(t->whole);
    tex_pages(t, -1);
    s_tex_kb -= t->gpu >> 10;
    t->used = 0;
    t->next = s_tex_free, s_tex_free = i;
}
static int pages_used(u32 a, u32 b) {
    if (b <= a) return 0;
    const u16 *p = s_tex_page[a >> 28];
    for (u32 i = (a & 0x0FFFFFFFu) >> 14, e = (((a & 0x0FFFFFFFu) + (b - a) - 1u) >> 14); i <= e && i < 16384u; i++)
        if (p[i]) return 1;
    return 0;
}

static struct { /* what GL is set to */
    GLuint prog, vao, fbo;
    u32 ub[6];
    GLuint tex[16], sampler[16];
    u32 active;
    float vp[6];
    int scissor[4], scissor_on;
    struct Fixed { u8 cull, two_sided, depth_func, depth_write, off, ref[2]; struct Side { u8 func, fail, zfail, pass, rmask, wmask; } st[2]; signed char bias, units; u8 pad; } fixed;
    int fixed_known;
    const void *blend;
    int blend_known;
} G;

typedef struct Attr { u8 loc, stream, comps, norm; u16 offset; GLenum type; } Attr;
struct SceGxmVertexProgram {
    int prog;
    u32 nattr, nstream, def_bytes;
    Attr attr[SCE_GXM_MAX_VERTEX_ATTRIBUTES];
    u16 stride[4];
    u8 instanced[4];
    GLuint vao;
    u32 bound[4], elements; /* the vertex array's own state */
    SceGxmVertexProgram *next;
};
struct SceGxmFragmentProgram {
    int prog;
    u32 def_bytes;
    SceGxmBlendInfo blend;
    u8 has_blend, f16;
    SceGxmFragmentProgram *next;
};
typedef struct Const { float v[4]; GLint loc; u16 off; u8 from; } Const; /* a constant of the fragment program (cg2essl.py, plain_constants) */
typedef struct Link { u32 key; GLuint gl; u16 units, cubes; u8 ubs, made, nconst; Const *consts; u32 seen[3], turn; } Link;
static u32 s_turn; /* scenes begun: within one, what is at an address stays */
#define LINKS 8192u
static Link s_link[LINKS];

static struct { /* what the renderer has asked for */
    Image *img;
    int ox, oy, w, h, depth, keep;
    Image *low; /* drawn into in its place */
    SceGxmVertexProgram *vp;
    SceGxmFragmentProgram *fp;
    Link *link;
    u32 ub[2][2], stream[4];
    SceGxmTexture tex[16]; /* fragment units, then vertex units from 8 */
    u32 tex_dirty;
    float view[6];
    int clip[5];
    struct Fixed fixed;
    int view_dirty;
} C;

static void image_drop(Image *m) {
    for (int i = 0; i < s_tex_n; i++)
        if (s_tex[i].used && s_tex[i].image && s_tex[i].gl == m->tex) tex_remove(i);
    if (m->fbo) glDeleteFramebuffers(1, &m->fbo);
    if (m->fbo_depth) glDeleteFramebuffers(1, &m->fbo_depth);
    if (m->fbo_smooth) glDeleteFramebuffers(1, &m->fbo_smooth);
    glDeleteTextures(1, &m->tex);
    if (C.img == m) C.img = NULL;
    memset(m, 0, sizeof *m);
    memset(G.tex, 0, sizeof G.tex);
    G.fbo = ~0u;
}

static void bind_scratch(GLenum target, GLuint tex) { /* on a unit no program uses */
    glActiveTexture(GL_TEXTURE0 + 15);
    G.active = 15;
    glBindTexture(target, tex);
    G.tex[15] = 0;
}

/* w: what is seen of it, row: from one line to the next in memory. A picture 720 wide has lines of 768, and what reads all of it (the
 * blurs of gfx_post.c, by coordinates of 0 to 1) must not find the rest. */
static float half_float(u32 h) {
    const int e = (int)(h >> 10 & 31u), m = (int)(h & 1023u);
    const float v = e == 31 ? 65504.f : e ? ldexpf((float)(1024 + m), e - 25) : ldexpf((float)m, -24);
    return h & 0x8000u ? -v : v;
}
static GLuint image_fbo(Image *m, int depth);
static void scissor(int on, int x, int y, int w, int h);
static Image *image_make(u32 addr, u32 w, u32 row, u32 h, int f16, int swizzled) {
    Image *m = NULL;
    for (int i = 0; i < IMAGES && !m; i++)
        if (!s_img[i].used) m = &s_img[i];
    if (!m) { ERR("no room for a picture of %ux%u\n", w, h); return NULL; }
    memset(m, 0, sizeof *m);
    m->addr = addr, m->bytes = row * h * 4u, m->w = (u16)w, m->row = (u16)row, m->h = (u16)h, m->f16 = (u8)f16, m->swizzled = (u8)swizzled, m->used = 1;
    glGenTextures(1, &m->tex);
    bind_scratch(GL_TEXTURE_2D, m->tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, f16 ? GL_RG16F : GL_RGBA8, (GLsizei)w, (GLsizei)h);
    if (f16) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_ZERO);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ZERO);
        const u32 v = *(const u32 *)ptr_of(addr); /* the value the renderer has put there, the same all over */
        const GLfloat all[4] = {half_float(v & 0xFFFFu), half_float(v >> 16), 0.f, 0.f};
        const GLuint was = G.fbo;
        image_fbo(m, 0);
        scissor(0, 0, 0, 0, 0);
        glColorMask(1, 1, 1, 1);
        glClearBufferfv(GL_COLOR, 0, all);
        G.blend_known = G.fixed_known = 0, C.view_dirty = 1;
        glBindFramebuffer(GL_FRAMEBUFFER, was), G.fbo = was;
        m->shaded = 1;
    }
    return m;
}

/* Smooth edges: a tile is drawn with several samples a pixel and leaves the graphics chip as one, so neither memory nor bandwidth is
 * needed for them (GL_EXT_multisampled_render_to_texture). KES_AA: 0, 2 or 4 samples; without it 4 where there is time (kes_smooth.c). */
static int s_aa, s_smooth, s_aa_auto;
typedef void (*RbSamples)(GLenum target, GLsizei samples, GLenum format, GLsizei w, GLsizei h);
typedef void (*FbSamples)(GLenum target, GLenum attachment, GLenum textarget, GLuint tex, GLint level, GLsizei samples);
static RbSamples p_rb_samples;
static FbSamples p_fb_samples;
static void aa_open(void) {
    const int want = kes_env("KES_AA", 1);
    const char *e = (const char *)glGetString(GL_EXTENSIONS);
    if (want < 1 || !e || !strstr(e, "GL_EXT_multisampled_render_to_texture")) return;
    p_rb_samples = (RbSamples)kes_gl_proc("glRenderbufferStorageMultisampleEXT");
    p_fb_samples = (FbSamples)kes_gl_proc("glFramebufferTexture2DMultisampleEXT");
    if (p_rb_samples && p_fb_samples) s_aa = want == 2 || want == 3 ? 2 : 4, s_smooth = 1, s_aa_auto = want == 1;
}
static GLuint depth_for(u32 w, u32 h, int samples) {
    for (u32 i = 0; i < 16; i++) {
        if (s_depth[i].rb && s_depth[i].w == w && s_depth[i].h == h && s_depth[i].samples == samples) return s_depth[i].rb;
        if (s_depth[i].rb) continue;
        s_depth[i].w = (u16)w, s_depth[i].h = (u16)h, s_depth[i].samples = samples;
        glGenRenderbuffers(1, &s_depth[i].rb);
        glBindRenderbuffer(GL_RENDERBUFFER, s_depth[i].rb);
        if (samples) p_rb_samples(GL_RENDERBUFFER, samples, GL_DEPTH24_STENCIL8, (GLsizei)w, (GLsizei)h);
        else glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, (GLsizei)w, (GLsizei)h);
        return s_depth[i].rb;
    }
    return 0;
}

static GLuint image_fbo(Image *m, int depth) {
    const int samples = depth && !m->f16 && s_smooth ? s_aa : 0;
    GLuint *f = samples ? &m->fbo_smooth : depth ? &m->fbo_depth : &m->fbo;
    if (*f) return *f;
    glGenFramebuffers(1, f);
    glBindFramebuffer(GL_FRAMEBUFFER, *f);
    if (samples) p_fb_samples(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m->tex, 0, samples);
    else glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m->tex, 0);
    if (depth) glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth_for(m->w, m->h, samples));
    const GLenum e = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (e != GL_FRAMEBUFFER_COMPLETE) ERR("a %ux%u picture cannot be drawn into (%x)\n", m->w, m->h, e);
    G.fbo = *f;
    return *f;
}

/* The world drawn smaller. Where the graphics chip has no time for the whole picture, the world is drawn with fewer pixels and made as
 * large as the screen before the texts and menus are drawn over it, at full size (OP_WORLD, screen.py). How large: kes_smooth.c. */
static int s_size = 100; /* percent of the width and the height */
static Image s_low[4];
static u32 s_world_draws; /* in the last picture's scene; few: a menu, or nothing to save */
static u32 s_draws_before;
#define FEW 60u
static void low_drop(Image *m) {
    if (m->fbo_depth) glDeleteFramebuffers(1, &m->fbo_depth);
    if (m->fbo_smooth) glDeleteFramebuffers(1, &m->fbo_smooth);
    glDeleteTextures(1, &m->tex);
    memset(m, 0, sizeof *m);
}
static Image *low_of(const Image *of, int size) {
    const u32 w = ((u32)of->w * (u32)size / 100u + 4u) & ~7u, h = ((u32)of->h * (u32)size / 100u + 4u) & ~7u;
    static u32 turn;
    Image *m = NULL;
    for (int i = 0; i < 4 && !m; i++)
        if (s_low[i].used && s_low[i].w == w && s_low[i].h == h) return &s_low[i];
        else if (!s_low[i].used) m = &s_low[i];
    if (!m) low_drop(m = &s_low[turn++ & 3u]);
    m->w = m->row = (u16)w, m->h = (u16)h, m->used = 1;
    glGenTextures(1, &m->tex);
    bind_scratch(GL_TEXTURE_2D, m->tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, (GLsizei)w, (GLsizei)h);
    return m;
}
static Image *low_for(const Image *of) { return s_size >= 100 || s_world_draws < FEW ? NULL : low_of(of, s_size); }

/* ---- DXT blocks, for the few textures the converter leaves alone ---- */
static void bc_colours(const u8 *b, int four, u8 c[4][4]) {
    const u32 a = (u32)b[0] | (u32)b[1] << 8, d = (u32)b[2] | (u32)b[3] << 8;
    const u32 v[2] = {a, d};
    for (int i = 0; i < 2; i++) {
        c[i][0] = (u8)((v[i] >> 11) * 255u / 31u), c[i][1] = (u8)((v[i] >> 5 & 63u) * 255u / 63u), c[i][2] = (u8)((v[i] & 31u) * 255u / 31u);
        c[i][3] = 255;
    }
    for (int k = 0; k < 3; k++) {
        if (four || a > d) c[2][k] = (u8)((2 * c[0][k] + c[1][k]) / 3), c[3][k] = (u8)((c[0][k] + 2 * c[1][k]) / 3);
        else c[2][k] = (u8)((c[0][k] + c[1][k]) / 2), c[3][k] = 0;
    }
    c[2][3] = 255, c[3][3] = four || a > d ? 255 : 0;
}
static void bc_ramp(const u8 *b, u8 out[16]) {
    u8 v[8] = {b[0], b[1]};
    if (v[0] > v[1]) for (int i = 1; i < 7; i++) v[i + 1] = (u8)(((7 - i) * v[0] + i * v[1]) / 7);
    else {
        for (int i = 1; i < 5; i++) v[i + 1] = (u8)(((5 - i) * v[0] + i * v[1]) / 5);
        v[6] = 0, v[7] = 255;
    }
    u64 bits = 0;
    for (int i = 0; i < 6; i++) bits |= (u64)b[2 + i] << (8 * i);
    for (int i = 0; i < 16; i++) out[i] = v[bits >> (3 * i) & 7u];
}
static void bc_block(u32 fmt, const u8 *b, u8 px[16][4]) {
    u8 c[4][4], r[16];
    if (fmt == OSK_TEX_UBC4 || fmt == OSK_TEX_UBC5) {
        bc_ramp(b, r);
        for (int i = 0; i < 16; i++) px[i][0] = r[i], px[i][1] = px[i][2] = r[i], px[i][3] = 255;
        if (fmt == OSK_TEX_UBC5) {
            bc_ramp(b + 8, r);
            for (int i = 0; i < 16; i++) px[i][1] = r[i];
        }
        return;
    }
    const u8 *col = fmt == OSK_TEX_UBC1 ? b : b + 8;
    bc_colours(col, fmt != OSK_TEX_UBC1, c);
    const u32 bits = (u32)col[4] | (u32)col[5] << 8 | (u32)col[6] << 16 | (u32)col[7] << 24;
    for (int i = 0; i < 16; i++) memcpy(px[i], c[bits >> (2 * i) & 3u], 4);
    if (fmt == OSK_TEX_UBC3) {
        bc_ramp(b, r);
        for (int i = 0; i < 16; i++) px[i][3] = r[i];
    } else if (fmt == OSK_TEX_UBC2) {
        for (int i = 0; i < 16; i++) px[i][3] = (u8)((b[i >> 1] >> ((i & 1) * 4) & 15u) * 17u);
    }
}
static void bc_decode(u32 fmt, const u8 *src, u32 eb, u32 w, u32 h, u8 *rgba) {
    const u32 bw = (w + 3u) / 4u, bh = (h + 3u) / 4u;
    for (u32 y = 0; y < bh; y++)
        for (u32 x = 0; x < bw; x++) {
            u8 px[16][4];
            bc_block(fmt, src + (y * bw + x) * eb, px);
            for (u32 j = 0; j < 4 && y * 4 + j < h; j++)
                for (u32 i = 0; i < 4 && x * 4 + i < w; i++) memcpy(rgba + ((y * 4 + j) * w + x * 4 + i) * 4u, px[j * 4 + i], 4);
        }
}

/* ---- uploading ---- */
static u8 *scratch(int which, size_t n) {
    static u8 *p[3];
    static size_t have[3];
    if (have[which] < n) {
        free(p[which]);
        p[which] = (u8 *)malloc(n);
        have[which] = p[which] ? n : 0;
    }
    return p[which];
}

static u32 even_bits(u32 v) {
    v &= 0x55555555u;
    v = (v | v >> 1) & 0x33333333u, v = (v | v >> 2) & 0x0F0F0F0Fu, v = (v | v >> 4) & 0x00FF00FFu;
    return (v | v >> 8) & 0xFFFFu;
}

static void unswizzle(u8 *dst, const u8 *src, u32 ew, u32 eh, u32 eb) {
    const u32 m = ew < eh ? ew : eh, k = gfx_tl_log2(m);
    u32 xs[4096];
    for (u32 x = 0; x < ew && x < 4096u; x++) xs[x] = (gfx_tl_part1by1(x & (m - 1u)) << 1) + ((x >> k) << (2u * k));
    for (u32 y = 0; y < eh; y++) {
        const u32 ys = gfx_tl_part1by1(y & (m - 1u)) + ((y >> k) << (2u * k));
        switch (eb) {
        case 16: for (u32 x = 0; x < ew; x++, dst += 16) memcpy(dst, src + (size_t)(ys + xs[x]) * 16u, 16); break;
        case 8: for (u32 x = 0; x < ew; x++, dst += 8) memcpy(dst, src + (size_t)(ys + xs[x]) * 8u, 8); break;
        case 4: for (u32 x = 0; x < ew; x++, dst += 4) memcpy(dst, src + (size_t)(ys + xs[x]) * 4u, 4); break;
        case 2: for (u32 x = 0; x < ew; x++, dst += 2) memcpy(dst, src + (size_t)(ys + xs[x]) * 2u, 2); break;
        default: for (u32 x = 0; x < ew; x++) *dst++ = src[ys + xs[x]]; break;
        }
    }
}

static u32 face_bytes(u32 osk, u32 w, u32 h, u32 mips) { /* as gfx_resource.c's cube_faces lays them out */
    u32 bw, bh, full = 1;
    const u32 bytes = gfx_tl_element(osk, &bw, &bh);
    while ((w >> full) || (h >> full)) full++;
    u32 face = gfx_tl_chain_size(osk, w, h, full);
    const u32 side = bw > 1 || bytes == 1u ? 32u : bytes <= 4u ? 16u : 8u;
    if (w >= side && h >= side) face = (face + 2047u) & ~2047u;
    (void)mips;
    return face;
}

static u32 tex_bytes(const u32 *key) {
    const struct Format *f = &k_fmt[tw_format(key[1])];
    const u32 w = key[2] & 0xFFFFu, h = key[2] >> 16, mips = tw_mips(key[1]);
    if (tw_layout(key[1]) == LAY_CUBE) return face_bytes(f->osk, w, h, mips) * 6u;
    if (tw_layout(key[1]) == LAY_LINEAR && f->block == 1) return ((w + 7u) & ~7u) * h * f->elem;
    return gfx_tl_chain_size(f->osk, w, h, mips);
}

/* A large texture would keep a picture waiting: a megabyte takes some 15 ms. So it is seen without its large levels first, and
 * these come in pieces, a few milliseconds of them with each picture, to a second one that takes its place when it is whole.
 * Every piece is read when something is drawn with the texture, that is, when the game takes it for there. */
#define SQUARE 64u         /* blocks or texels a side: together in memory */
#define AT_ONCE 24576u    /* bytes: smaller ones come whole */
#define FIRST 24576u      /* bytes of small levels to begin with */
#define NEW_PLACE 3072u   /* KB with one picture: this is another place, and nothing moves yet */
static struct { s64 left; u32 kb, place, w, h; } U = {.place = 2};
static void uploads_begin(u32 busy, u32 w, u32 h) { /* with each picture; busy: microseconds of work in the last one without them */
    const u32 turn = 1000000u / (u32)kes_fps() - 4000u;
    U.w = w, U.h = h;
    if (U.kb >= NEW_PLACE) U.place = 2;
    else if (U.place) U.place--;
    U.kb = 0;
    U.left = busy + 2500u > turn ? 2500 : turn - busy > 9000u ? 9000 : (s64)(turn - busy);
}
static int uploads_wait(void) { /* may what is drawn now wait for its details? What is drawn once and kept may not. */
    return !U.place && U.kb < NEW_PLACE && C.img && (C.img->f16 || (C.w == U.w && C.h == U.h));
}
static int tex_pieces(const Tex *t, GLuint gl, u32 skip, u32 *level, u32 *part, u32 *at, int all) { /* 1: it is whole */
    const u32 mips = tw_mips(t->key[1]), w = t->key[2] & 0xFFFFu, h = t->key[2] >> 16;
    const struct Format *f = &k_fmt[tw_format(t->key[1])];
    const u32 bs = f->block;
    const u8 *mem = (const u8 *)ptr_of(t->key[0]);
    u8 *src = scratch(0, SQUARE * SQUARE * 16u + 64u), *dst = scratch(1, SQUARE * SQUARE * 16u);
    if (!src || !dst) return 1;
    bind_scratch(GL_TEXTURE_2D, gl);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (; *level < mips; ++*level, *part = 0) {
        const u32 l = *level, lw = w >> l ? w >> l : 1u, lh = h >> l ? h >> l : 1u, ew = (lw + bs - 1u) / bs, eh = (lh + bs - 1u) / bs, m = ew < eh ? ew : eh;
        const u32 side = m < SQUARE ? m : SQUARE, size = side * side * f->elem, square = (m / side) * (m / side), n = (ew / side) * (eh / side);
        while (*part < n) {
            const u64 t0 = kes_time_us();
            if (!all && U.left <= 0) return 0;
            const u32 q = *part / square, k = *part % square, x = (even_bits(k >> 1) * side + (ew > eh ? q * m : 0u)) * bs, y = (even_bits(k) * side + (ew > eh ? 0u : q * m)) * bs;
            const GLsizei pw = (GLsizei)(lw - x < side * bs ? lw - x : side * bs), ph = (GLsizei)(lh - y < side * bs ? lh - y : side * bs);
            slow_copy(src, mem + *at, size);
            unswizzle(dst, src, side, side, f->elem);
            if (bs == 4u) glCompressedTexSubImage2D(GL_TEXTURE_2D, (GLint)(l - skip), (GLint)x, (GLint)y, pw, ph, f->internal, (GLsizei)size, dst);
            else glTexSubImage2D(GL_TEXTURE_2D, (GLint)(l - skip), (GLint)x, (GLint)y, pw, ph, f->format, f->type, dst);
            *at += size, ++*part;
            const u32 us = (u32)(kes_time_us() - t0);
            U.left -= us, kes_st.upload_us += us;
        }
    }
    return 1;
}
static void tex_gone(GLuint gl) {
    trash(gl);
    for (u32 i = 0; i < 16u; i++)
        if (G.tex[i] == gl) G.tex[i] = 0;
}
static void swizzle_set(GLenum target, const struct Format *f) {
    static const GLenum k_sw[6] = {GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA, GL_ZERO, GL_ONE};
    for (int c = 0; c < 4; c++)
        if (f->swizzle[c] != c) glTexParameteri(target, GL_TEXTURE_SWIZZLE_R + (GLenum)c, (GLint)k_sw[f->swizzle[c]]);
}
static GLuint tex_make(const Tex *t, u32 skip) {
    const u32 mips = tw_mips(t->key[1]), w = t->key[2] & 0xFFFFu, h = t->key[2] >> 16;
    GLuint gl;
    glGenTextures(1, &gl);
    bind_scratch(GL_TEXTURE_2D, gl);
    glTexStorage2D(GL_TEXTURE_2D, (GLsizei)(mips - skip), k_fmt[tw_format(t->key[1])].internal, (GLsizei)(w >> skip ? w >> skip : 1u), (GLsizei)(h >> skip ? h >> skip : 1u));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, (GLint)(mips - skip) - 1);
    swizzle_set(GL_TEXTURE_2D, &k_fmt[tw_format(t->key[1])]);
    return gl;
}
static void tex_more(Tex *t, int all) {
    if (!all && U.left <= 0) return;
    if (!t->whole) { /* its memory alone takes the driver up to a millisecond */
        const u64 t0 = kes_time_us();
        t->whole = tex_make(t, 0);
        const u32 us = (u32)(kes_time_us() - t0);
        U.left -= us, kes_st.upload_us += us;
        if (!all && U.left <= 0) return;
    }
    u32 level = t->level;
    const int whole = tex_pieces(t, t->whole, 0, &level, &t->part, &t->at, all);
    t->level = (u8)level;
    if (!whole) return;
    const GLenum e = glGetError();
    if (e) ERR("texture %ux%u in pieces: GL error %x\n", t->key[2] & 0xFFFFu, t->key[2] >> 16, e);
    if (t->gl) tex_gone(t->gl);
    t->gl = t->whole, t->whole = 0, t->more = 0;
}
static int tex_begin(Tex *t, int again) { /* 0: it has to come whole */
    static int pieces = -1;
    if (pieces < 0) pieces = kes_env("KES_PIECES", 1);
    const u32 mips = tw_mips(t->key[1]), w = t->key[2] & 0xFFFFu, h = t->key[2] >> 16;
    const struct Format *f = &k_fmt[tw_format(t->key[1])];
    if (!pieces || t->bytes <= AT_ONCE || (f->block == 4 && !s_etc2) || tw_layout(t->key[1]) != LAY_SWIZZLED || mips < 3u || (w & (w - 1u)) || (h & (h - 1u)) || !uploads_wait()) return 0;
    for (u32 i = 0; i < s_nbc && f->block == 4; i++)
        if (s_bc[i] == t->key[0]) return 0;
    u32 skip = 0, from = 0, part = 0;
    while (t->bytes - from > FIRST && skip + 1u < mips) {
        const u32 lw = w >> skip ? w >> skip : 1u, lh = h >> skip ? h >> skip : 1u;
        from += (lw + f->block - 1u) / f->block * ((lh + f->block - 1u) / f->block) * f->elem, skip++;
    }
    if (from >= t->bytes) return 0;
    if (t->whole) trash(t->whole), t->whole = 0;
    if (again) tex_gone(t->gl);
    else t->gpu = t->bytes, s_tex_kb += t->gpu >> 10;
    u32 level = skip;
    t->cube = 0;
    t->gl = tex_make(t, skip);
    tex_pieces(t, t->gl, skip, &level, &part, &from, 1);
    t->more = 1;
    t->level = 0, t->part = t->at = 0, t->stale = 0;
    kes_st.uploads++, kes_st.upload_kb += t->bytes >> 10, U.kb += t->bytes >> 10;
    return 1;
}

static void tex_upload(Tex *t, int again) {
    if (tex_begin(t, again)) return;
    if (t->more) { /* it was on its way, and now it is another one */
        if (!t->whole) t->whole = tex_make(t, 0);
        tex_gone(t->gl);
        t->gl = t->whole, t->whole = 0, t->more = 0;
    }
    U.kb += t->bytes >> 10;
    const u64 t0 = kes_time_us();
    const u32 fi = tw_format(t->key[1]), lay = tw_layout(t->key[1]), mips = tw_mips(t->key[1]), w = t->key[2] & 0xFFFFu, h = t->key[2] >> 16;
    const struct Format *f = &k_fmt[fi];
    int raw_bc = f->block == 4 && !s_etc2;
    if (f->block == 4 && lay == LAY_CUBE) raw_bc = 1;
    for (u32 i = 0; i < s_nbc && !raw_bc; i++) raw_bc = s_bc[i] == t->key[0] && f->block == 4;
    const GLenum target = lay == LAY_CUBE ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
    const u32 bytes = t->bytes;
    u8 *src = scratch(0, bytes + 64u);
    if (!src) return;
    slow_copy(src, ptr_of(t->key[0]), bytes);
    if (!again) glGenTextures(1, &t->gl);
    bind_scratch(target, t->gl);
    if (!again) {
        const GLenum internal = raw_bc ? GL_RGBA8 : f->internal;
        glTexStorage2D(target, (GLsizei)mips, internal, (GLsizei)w, (GLsizei)h);
        swizzle_set(target, f);
        glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, (GLint)mips - 1);
        t->gpu = raw_bc ? bytes * (32u / f->elem) : bytes;
        s_tex_kb += t->gpu >> 10;
        t->cube = lay == LAY_CUBE;
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    const u32 faces = lay == LAY_CUBE ? 6u : 1u, face = faces == 6u ? bytes / 6u : 0u;
    for (u32 fc = 0; fc < faces; fc++) {
        const u8 *s = src + fc * face;
        const GLenum tt = faces == 6u ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + fc : GL_TEXTURE_2D;
        for (u32 l = 0; l < mips; l++) {
            const u32 lw = w >> l ? w >> l : 1u, lh = h >> l ? h >> l : 1u, ew = (lw + f->block - 1u) / f->block, eh = (lh + f->block - 1u) / f->block;
            const u32 size = ew * eh * f->elem;
            const u8 *data = s;
            u32 row = 0;
            if (lay == LAY_SWIZZLED || lay == LAY_CUBE) {
                u8 *d = scratch(1, size);
                if (!d) return;
                unswizzle(d, s, ew, eh, f->elem);
                data = d;
            } else if (lay == LAY_TILED && f->block == 1) {
                u8 *d = scratch(1, size);
                const u32 tw = (lw + 31u) / 32u;
                if (!d) return;
                for (u32 y = 0; y < lh; y++)
                    for (u32 x = 0; x < lw; x++)
                        memcpy(d + (y * lw + x) * f->elem, s + ((((y >> 5) * tw + (x >> 5)) * 1024u + (y & 31u) * 32u + (x & 31u)) * f->elem), f->elem);
                data = d;
            } else if (f->block == 1) row = (lw + 7u) & ~7u;
            if (raw_bc) {
                u8 *d = scratch(2, (size_t)lw * lh * 4u);
                if (!d) return;
                bc_decode(f->osk, data, f->elem, lw, lh, d);
                glTexSubImage2D(tt, (GLint)l, 0, 0, (GLsizei)lw, (GLsizei)lh, GL_RGBA, GL_UNSIGNED_BYTE, d);
            } else if (f->block == 4) {
                glCompressedTexSubImage2D(tt, (GLint)l, 0, 0, (GLsizei)lw, (GLsizei)lh, f->internal, (GLsizei)size, data);
            } else {
                glPixelStorei(GL_UNPACK_ROW_LENGTH, (GLint)row);
                glTexSubImage2D(tt, (GLint)l, 0, 0, (GLsizei)lw, (GLsizei)lh, f->format, f->type, data);
                glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            }
            s += row ? row * lh * f->elem : size;
        }
    }
    const GLenum e = glGetError();
    if (e) ERR("texture %ux%u, %u levels, format %u, layout %u: GL error %x\n", w, h, mips, fi, lay, e);
    t->stale = 0;
    kes_st.uploads++, kes_st.upload_kb += bytes >> 10, kes_st.upload_us += (u32)(kes_time_us() - t0);
}

static Tex *tex_find(const SceGxmTexture *d) {
    const u32 key[3] = {d->w[0], d->w[1] & TW_KEY, d->w[2]};
    const u32 hsh = tex_hash(key);
    for (int i = s_tex_head[hsh]; i >= 0; i = s_tex[i].next)
        if (!memcmp(s_tex[i].key, key, sizeof key)) {
            if (s_tex[i].stale) tex_upload(&s_tex[i], 1);
            if (s_tex[i].more) tex_more(&s_tex[i], !uploads_wait());
            return &s_tex[i];
        }
    int i = s_tex_free;
    if (i >= 0) s_tex_free = s_tex[i].next;
    else if (s_tex_n < TEXTURES) i = s_tex_n++;
    else { ERR("texture table full\n"); return NULL; }
    Tex *t = &s_tex[i];
    memset(t, 0, sizeof *t);
    memcpy(t->key, key, sizeof key);
    t->used = 1, t->bytes = tex_bytes(key);
    t->next = s_tex_head[hsh], s_tex_head[hsh] = i;
    tex_pages(t, 1);
    for (int k = 0; k < IMAGES; k++)
        if (s_img[k].used && s_img[k].addr == key[0] && s_img[k].f16 == (tw_format(key[1]) == SCE_GXM_TEXTURE_FORMAT_F16F16_00GR)) {
            t->image = 1, t->gl = s_img[k].tex;
            return t;
        }
    tex_upload(t, 0);
    return t;
}

static GLuint sampler_for(u32 w1) {
    static GLuint s[64];
    const u32 k = (w1 >> 16 & 31u) | (tw_mips(w1) > 1u ? 32u : 0u);
    if (!s[k]) {
        static int trilinear = -1;
        if (trilinear < 0) trilinear = kes_env("KES_TRILINEAR", 1);
        const int lin = (k & 1u) != 0, mip = (k & 32u) != 0, tri = mip && (k & 4u) && trilinear;
        glGenSamplers(1, &s[k]);
        glSamplerParameteri(s[k], GL_TEXTURE_MIN_FILTER, !mip ? (lin ? GL_LINEAR : GL_NEAREST) : tri ? (lin ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR)
                                                                                                   : (lin ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST));
        glSamplerParameteri(s[k], GL_TEXTURE_MAG_FILTER, k & 2u ? GL_LINEAR : GL_NEAREST);
        glSamplerParameteri(s[k], GL_TEXTURE_WRAP_S, k & 8u ? GL_CLAMP_TO_EDGE : GL_REPEAT);
        glSamplerParameteri(s[k], GL_TEXTURE_WRAP_T, k & 16u ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    }
    return s[k];
}

/* Leaving a place gives back thousands of pieces at once: in order of address, so that every texture is compared with all of them in one go. */
typedef struct Span { u32 a, b; } Span;
static int span_order(const void *x, const void *y) {
    const u32 a = ((const Span *)x)->a, b = ((const Span *)y)->a;
    return a < b ? -1 : a > b;
}
static u32 spans_join(Span *s, u32 n) {
    u32 k = 0;
    qsort(s, n, sizeof *s, span_order);
    for (u32 i = 0; i < n; i++)
        if (k && s[i].a <= s[k - 1u].b) s[k - 1u].b = s[i].b > s[k - 1u].b ? s[i].b : s[k - 1u].b;
        else s[k++] = s[i];
    return k;
}
static int span_hit(const Span *s, u32 n, u32 a, u32 b) {
    u32 lo = 0, hi = n; /* the first one that ends behind a */
    while (lo < hi) {
        const u32 m = (lo + hi) / 2u;
        if (s[m].b > a) hi = m;
        else lo = m + 1u;
    }
    return lo < n && s[lo].a < b;
}

static void events_take(void) {
    static Event e[EVENTS];
    static Span gone[EVENTS], written[EVENTS];
    u32 ng = 0, nw = 0;
    pthread_mutex_lock(&s_ev_lock);
    const u32 n = atomic_load(&s_nev);
    memcpy(e, s_ev, n * sizeof *e);
    atomic_store(&s_nev, 0);
    pthread_mutex_unlock(&s_ev_lock);
    for (u32 k = 0; k < n; k++) {
        const u32 a = e[k].a, b = e[k].b;
        if (e[k].kind == EV_BC) {
            u32 i = 0;
            while (i < s_nbc && s_bc[i] != a) i++;
            if (i == s_nbc && s_nbc < 1024u) s_bc[s_nbc++] = a;
            continue;
        }
        if (b > a && e[k].kind != EV_IMAGE) still_note(a, b, e[k].kind == EV_STILL);
        if (e[k].kind == EV_STILL) continue;
        if (e[k].kind == EV_IMAGE) {
            Image *m = NULL;
            for (int i = 0; i < IMAGES; i++)
                if (s_img[i].used && s_img[i].addr == a) m = &s_img[i];
            const u32 w = e[k].t.w[2] & 0xFFFFu, h = e[k].t.w[2] >> 16;
            if (m && (m->w != w || m->h != h)) image_drop(m), m = NULL;
            if (!m) image_make(a, w, w, h, 1, tw_layout(e[k].t.w[1]) == LAY_SWIZZLED);
            continue;
        }
        if (e[k].kind == EV_FREE) {
            for (int i = 0; i < IMAGES; i++)
                if (s_img[i].used && s_img[i].addr >= a && s_img[i].addr < b) image_drop(&s_img[i]);
            for (u32 i = 0; i < s_nbc;)
                if (s_bc[i] >= a && s_bc[i] < b) s_bc[i] = s_bc[--s_nbc];
                else i++;
        }
        if (!pages_used(a, b)) continue;
        if (e[k].kind == EV_FREE) gone[ng++] = (Span){a, b};
        else written[nw++] = (Span){a, b};
    }
    if (ng || nw) {
        ng = spans_join(gone, ng), nw = spans_join(written, nw);
        for (int i = 0; i < s_tex_n; i++) {
            Tex *t = &s_tex[i];
            if (!t->used) continue;
            const u32 a = t->key[0], b = a + t->bytes;
            if (span_hit(gone, ng, a, b)) tex_remove(i);
            else if (!t->image && span_hit(written, nw, a, b)) t->stale = 1;
        }
    }
    memset(G.tex, 0, sizeof G.tex);
    C.tex_dirty = 0xFFFFu;
}

/* ---- programs ---- */
static GLuint compile(GLenum kind, const char *head, const char *text, const char *name) {
    const char *s[2] = {head, text};
    const GLuint sh = glCreateShader(kind);
    glShaderSource(sh, 2, s, NULL);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = "";
        glGetShaderInfoLog(sh, sizeof log, NULL, log);
        ERR("%s does not compile: %s\n", name, log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}
static int vary_width(const char *list, const char *sem, size_t n) {
    for (const char *p = list; (p = strstr(p, sem)); p += n)
        if ((p == list || p[-1] == ' ') && p[n] == ':') return atoi(p + n + 1);
    return 0;
}
/* the fragment program's text with its inputs as wide as the vertex program writes them */
static char *fragment_text(const KesProgram *v, const KesProgram *f, char *head, size_t cap) {
    static const char *const k_type[5] = {"", "float", "vec2", "vec3", "vec4"}, *const k_part[5] = {"", ".x", ".xy", ".xyz", ""};
    char *text = strdup(f->text);
    size_t at = (size_t)snprintf(head, cap, "#version 310 es\n#define KES_WPOS vec2(1.0)\n");
    for (const char *p = f->vary; text && *p;) {
        const char *c = strchr(p, ':');
        const size_t n = (size_t)(c - p);
        const int want = atoi(c + 1);
        char sem[32];
        snprintf(sem, sizeof sem, "%.*s", (int)n, p);
        const int got = vary_width(v->vary, sem, n);
        at += (size_t)snprintf(head + at, cap - at, "#define T_%s %s\n", sem, k_type[got ? got : want]);
        if (!got || got < want) {
            const int miss = want - got;
            at += (size_t)snprintf(head + at, cap - at, "#define G_%s(v) %s(%s%s)\n", sem, k_type[want], got ? "v, " : "",
                                   !got ? "0.0" : miss == 1 ? "0.0" : miss == 2 ? "vec2(0.0)" : "vec3(0.0)");
        } else {
            at += (size_t)snprintf(head + at, cap - at, "#define G_%s(v) %s%s\n", sem, "v", got > want && got > 1 ? k_part[want] : "");
        }
        if (!got) { /* nobody writes it: no input at all */
            char decl[64];
            snprintf(decl, sizeof decl, " T_%s v_%s;", sem, sem);
            char *d = strstr(text, decl);
            if (d) {
                char *b = d;
                while (b > text && b[-1] != '\n') b--;
                memset(b, ' ', (size_t)(d - b) + strlen(decl));
            }
        }
        p = c + 1;
        while (*p && *p != ' ') p++;
        while (*p == ' ') p++;
    }
    return text;
}

static u64 hash_text(u64 h, const char *s) {
    for (; *s; s++) h = (h ^ (u8)*s) * 0x100000001B3ull;
    return h;
}
static void cache_path(char *out, size_t cap, u64 h) {
    const char *dir = getenv("KES_CACHE");
    snprintf(out, cap, "%s/%016llx", dir && *dir ? dir : ".", (unsigned long long)h);
}
static GLuint program_load(u64 h) {
    char path[512];
    if (!getenv("KES_CACHE")) return 0;
    cache_path(path, sizeof path, h);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    GLenum fmt = 0;
    GLuint p = 0;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f) - (long)sizeof fmt;
    rewind(f);
    void *b = n > 0 ? malloc((size_t)n) : NULL;
    if (b && fread(&fmt, sizeof fmt, 1, f) == 1 && fread(b, 1, (size_t)n, f) == (size_t)n) {
        GLint ok = 0;
        p = glCreateProgram();
        glProgramBinary(p, fmt, b, (GLsizei)n);
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) glDeleteProgram(p), p = 0;
        while (glGetError()) {}
    }
    free(b);
    fclose(f);
    return p;
}
static void program_save(GLuint p, u64 h) {
    if (!getenv("KES_CACHE")) return;
    GLint n = 0;
    glGetProgramiv(p, GL_PROGRAM_BINARY_LENGTH, &n);
    void *b = n > 0 ? malloc((size_t)n) : NULL;
    if (!b) return;
    GLenum fmt = 0;
    GLsizei got = 0;
    glGetProgramBinary(p, n, &got, &fmt, b);
    char path[512], tmp[540];
    cache_path(path, sizeof path, h);
    snprintf(tmp, sizeof tmp, "%s.%lx.tmp", path, (unsigned long)pthread_self()); /* the thread below may be at the same one */
    FILE *f = fopen(tmp, "wb");
    if (f) {
        const int ok = fwrite(&fmt, sizeof fmt, 1, f) == 1 && fwrite(b, 1, (size_t)got, f) == (size_t)got;
        if (fclose(f) == 0 && ok) rename(tmp, path);
        else remove(tmp);
    }
    free(b);
}

static u64 program_hash(const KesProgram *v, const KesProgram *f) {
    static u64 s_driver; /* (the same from both threads) */
    if (!s_driver) s_driver = hash_text(hash_text(0xCBF29CE484222325ull, (const char *)glGetString(GL_VERSION)), (const char *)glGetString(GL_RENDERER));
    return hash_text(hash_text(hash_text(s_driver, v->vary), v->text), f->text);
}
static GLuint program_build(const KesProgram *v, const KesProgram *f, u64 h) {
    char head[2048];
    char *ft = fragment_text(v, f, head, sizeof head);
    const GLuint a = compile(GL_VERTEX_SHADER, "#version 310 es\n", v->text, v->name), b = ft ? compile(GL_FRAGMENT_SHADER, head, ft, f->name) : 0;
    GLuint p = 0;
    free(ft);
    if (a && b) {
        GLint ok = 0;
        p = glCreateProgram();
        glProgramParameteri(p, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
        glAttachShader(p, a), glAttachShader(p, b);
        glLinkProgram(p);
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) {
            char log[1024] = "";
            glGetProgramInfoLog(p, sizeof log, NULL, log);
            ERR("%s + %s do not link: %s\n", v->name, f->name, log);
            glDeleteProgram(p), p = 0;
        } else program_save(p, h);
    }
    glDeleteShader(a), glDeleteShader(b);
    return p;
}

static void consts_find(Link *l);
static void link_make(Link *l, int vi, int fi, int ahead) { /* ahead: only if it is in KES_CACHE */
    const KesProgram *v = &kes_programs[vi], *f = &kes_programs[fi];
    const u64 t0 = kes_time_us(), h = program_hash(v, f);
    l->gl = program_load(h);
    if (ahead && !l->gl) return;
    l->made = 1;
    if (ahead) kes_st.ahead++;
    else if (l->gl) kes_st.loaded++;
    else l->gl = program_build(v, f, h), kes_st.compiled++;
    static FILE *s_list; /* KES_PAIRS=FILE: what was needed and not fetched ahead, in order (kes_pairs.h was made this way, with KES_AHEAD=0) */
    static int s_listing = -1;
    if (s_listing < 0) s_listing = getenv("KES_PAIRS") && (s_list = fopen(getenv("KES_PAIRS"), "a"));
    if (s_listing && !ahead) fprintf(s_list, "%s %s\n", v->name, f->name), fflush(s_list);
    u32 n;
    const OskShaderBlob *blob = osk_shader_blobs(&n);
    for (int s = 0; s < 2; s++) {
        const SceGxmProgram *p = (const SceGxmProgram *)blob[s ? fi : vi].data;
        for (unsigned i = 0; i < sceGxmProgramGetParameterCount(p); i++) {
            const SceGxmProgramParameter *q = sceGxmProgramGetParameter(p, i);
            const SceGxmParameterCategory c = sceGxmProgramParameterGetCategory(q);
            if (c == SCE_GXM_PARAMETER_CATEGORY_SAMPLER) l->units |= (u16)(1u << (sceGxmProgramParameterGetResourceIndex(q) + (s ? 0u : 8u)));
            else if (c == SCE_GXM_PARAMETER_CATEGORY_UNIFORM && sceGxmProgramParameterGetContainerIndex(q) < 2u)
                if (!s) l->ubs |= (u8)(1u << sceGxmProgramParameterGetContainerIndex(q));
        }
    }
    if (l->gl) consts_find(l);
    if (!ahead) kes_st.compile_us += (u32)(kes_time_us() - t0);
}

static void consts_find(Link *l) {
    GLint n = 0;
    Const c[32];
    u32 k = 0;
    glGetProgramiv(l->gl, GL_ACTIVE_UNIFORMS, &n);
    for (GLint i = 0; i < n && k < 32u; i++) {
        char name[32];
        GLint size;
        GLenum type;
        char from;
        unsigned at;
        glGetActiveUniform(l->gl, (GLuint)i, sizeof name, NULL, &size, &type, name);
        if (type != GL_FLOAT_VEC4 || sscanf(name, "k%c%u", &from, &at) != 2) continue;
        memset(&c[k], 0, sizeof c[k]); /* as GL's own begin */
        c[k].loc = glGetUniformLocation(l->gl, name), c[k].off = (u16)(at * 16u), c[k].from = from == 'F' ? 0 : from == 'M' ? 1 : 2, k++;
    }
    if (k && (l->consts = (Const *)malloc(k * sizeof *c))) memcpy(l->consts, c, k * sizeof *c), l->nconst = (u8)k;
}
static void consts_apply(Link *l, u32 def) {
    const u32 from[3] = {C.ub[1][0], C.ub[1][1], def};
    if (l->turn == s_turn && !memcmp(l->seen, from, sizeof from)) return;
    const int all = l->turn != s_turn;
    for (Const *c = l->consts, *e = c + l->nconst; c < e; c++) {
        const u32 a = from[c->from];
        if (!a || (!all && a == l->seen[c->from]) || (a & 0x0FFFFFFFu) + c->off + 16u > s_block[a >> 28].size) continue;
        float v[4];
        memcpy(v, ptr_of(a) + c->off, sizeof v);
        if (!memcmp(v, c->v, sizeof v)) continue;
        memcpy(c->v, v, sizeof v);
        glUniform4fv(c->loc, 1, v);
        kes_st.uniform_binds++;
    }
    memcpy(l->seen, from, sizeof from), l->turn = s_turn;
}

static Link *link_at(int vi, int fi) {
    const u32 key = (u32)vi << 12 | (u32)fi | 1u << 31;
    for (u32 i = (key * 0x9E3779B1u) >> 19;; i = (i + 1u) & (LINKS - 1u)) {
        Link *l = &s_link[i];
        if (!l->key) l->key = key;
        if (l->key == key) return l;
    }
}
static Link *link_for(int vi, int fi) {
    Link *l = link_at(vi, fi);
    if (!l->made) link_make(l, vi, fi, 0);
    return l;
}

/* Building a program takes these chips a tenth of a second or two, and a place seen for the first time needs a dozen. So the ones
 * most places need are built ahead, once: on a thread of low priority with a context of its own, which leaves them in KES_CACHE,
 * where link_make finds them.
 * From there it is still a millisecond (libmali) to six (Mesa) for each, so the kes thread fetches them while it has time: on the
 * title screen, in menus, while a place is loaded. */
static EGLDisplay s_dpy; /* the fences' */
static atomic_uint s_ahead; /* so many of k_pairs are done with */
static const char *const k_pairs[] = {
#include "kes_pairs.h"
    NULL};
static int program_named(const char *s, size_t n) {
    for (int i = 0; kes_programs[i].name; i++)
        if (strlen(kes_programs[i].name) == n && !memcmp(kes_programs[i].name, s, n)) return i;
    return -1;
}
static int pair_named(const char *s, int *vi, int *fi) {
    const char *gap = strchr(s, ' ');
    *vi = program_named(s, (size_t)(gap - s)), *fi = program_named(gap + 1, strlen(gap + 1));
    return *vi >= 0 && *fi >= 0; /* else another version's */
}
static struct { u64 shown, spent, last; u32 next, now; } s_time = {.last = ~0ull}; /* the kes thread's: of a picture, without waiting */
static int fetch_ahead(void) { /* 0: nothing to do, or no time for it */
    if (s_time.next >= atomic_load_explicit(&s_ahead, memory_order_acquire)) return 0;
    if ((s_time.last > 5000u || s_time.now) && kes_time_us() - s_time.shown < 50000u) return 0;
    int vi, fi;
    if (!pair_named(k_pairs[s_time.next++], &vi, &fi)) return 1;
    Link *l = link_at(vi, fi);
    if (!l->made) link_make(l, vi, fi, 1), s_time.now++;
    return 1;
}
static void early_build(void);
static void *early_main(void *arg) {
    (void)arg;
    early_build();
    atomic_store_explicit(&s_ahead, sizeof k_pairs / sizeof *k_pairs - 1u, memory_order_release);
    return NULL;
}
static void early_build(void) {
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 15);
#define E(f) __typeof__(f) *p_##f = (__typeof__(f) *)kes_gl_proc(#f)
    E(eglChooseConfig); E(eglCreateContext); E(eglCreatePbufferSurface); E(eglMakeCurrent); E(eglDestroyContext); E(eglDestroySurface);
#undef E
    if (!s_dpy || !p_eglChooseConfig || !p_eglCreateContext || !p_eglCreatePbufferSurface || !p_eglMakeCurrent || !p_eglDestroyContext || !p_eglDestroySurface) return;
    const EGLint any[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, 0x40 /* ES3 */, EGL_NONE}, *none = any + 2;
    const EGLint size[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE}, version[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLConfig cfg;
    EGLint n = 0;
    EGLSurface surface = EGL_NO_SURFACE; /* a console's display has none that are not for its screen: without one, then */
    if (p_eglChooseConfig(s_dpy, any, &cfg, 1, &n) && n) surface = p_eglCreatePbufferSurface(s_dpy, cfg, size);
    else if (!p_eglChooseConfig(s_dpy, none, &cfg, 1, &n) || !n) return;
    const EGLContext ctx = p_eglCreateContext(s_dpy, cfg, EGL_NO_CONTEXT, version);
    if (ctx == EGL_NO_CONTEXT || !p_eglMakeCurrent(s_dpy, surface, surface, ctx)) { printf("kes: no second context, no programs ahead\n"); return; }
    const u64 t0 = kes_time_us();
    u32 built = 0;
    for (u32 i = 0; k_pairs[i] && s_running > 0; i++) {
        atomic_store_explicit(&s_ahead, i, memory_order_release);
        int vi, fi;
        if (!pair_named(k_pairs[i], &vi, &fi)) continue;
        const u64 h = program_hash(&kes_programs[vi], &kes_programs[fi]);
        char path[512];
        cache_path(path, sizeof path, h);
        if (access(path, R_OK) == 0) continue;
        glDeleteProgram(program_build(&kes_programs[vi], &kes_programs[fi], h));
        built++;
    }
    p_eglMakeCurrent(s_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    p_eglDestroyContext(s_dpy, ctx);
    if (surface != EGL_NO_SURFACE) p_eglDestroySurface(s_dpy, surface);
    if (built) printf("kes: %u programs built ahead in %u s\n", built, (u32)((kes_time_us() - t0) / 1000000u));
}

static void vao_make(SceGxmVertexProgram *p) {
    glGenVertexArrays(1, &p->vao);
    glBindVertexArray(p->vao);
    G.vao = p->vao;
    for (u32 i = 0; i < p->nattr; i++) {
        const Attr *a = &p->attr[i];
        glEnableVertexAttribArray(a->loc);
        glVertexAttribFormat(a->loc, a->comps, a->type, a->norm, a->offset);
        glVertexAttribBinding(a->loc, a->stream);
    }
    for (u32 i = 0; i < p->nstream; i++) glVertexBindingDivisor(i, p->instanced[i]);
}

/* ---- scenes ---- */
static void scissor(int on, int x, int y, int w, int h) {
    if (on && (!G.scissor_on || G.scissor[0] != x || G.scissor[1] != y || G.scissor[2] != w || G.scissor[3] != h)) {
        glScissor(x, y, w, h);
        G.scissor[0] = x, G.scissor[1] = y, G.scissor[2] = w, G.scissor[3] = h;
    }
    if (on != G.scissor_on) {
        if (on) glEnable(GL_SCISSOR_TEST);
        else glDisable(GL_SCISSOR_TEST);
        G.scissor_on = on;
    }
}

static void blit_sampler(void);
static void scene_begin(const u32 *w) {
    SceGxmColorSurface s;
    float depth;
    memcpy(&s, w, sizeof s);
    memcpy(&depth, w + 4, 4);
    const int has_depth = (int)(w[3] & 1u), keep = (int)(w[3] >> 1 & 1u);
    if (atomic_load_explicit(&s_nev, memory_order_acquire)) events_take();
    const int f16 = s.format == SCE_GXM_COLOR_FORMAT_F16F16_GR;
    Image *m = NULL;
    C.ox = C.oy = 0;
    for (int i = 0; i < IMAGES && !m; i++) {
        Image *k = &s_img[i];
        if (!k->used || s.addr < k->addr || s.addr >= k->addr + k->bytes || k->f16 != f16) continue;
        if (s.addr == k->addr && !f16 && (k->w != s.width || k->row != s.stride || k->h != s.height)) { image_drop(k); continue; }
        const u32 at = (s.addr - k->addr) / 4u;
        if (k->swizzled) C.oy = (int)even_bits(at), C.ox = (int)even_bits(at >> 1);
        else C.oy = (int)(at / k->row), C.ox = (int)(at % k->row);
        m = k;
    }
    if (!m) m = image_make(s.addr, f16 ? s.stride : s.width, s.stride, s.height, f16, s.type == SCE_GXM_COLOR_SURFACE_SWIZZLED);
    C.img = m;
    C.vp = NULL, C.fp = NULL, C.link = NULL;
    memset(C.ub, 0, sizeof C.ub), memset(C.stream, 0, sizeof C.stream), memset(C.tex, 0, sizeof C.tex);
    C.tex_dirty = 0;
    C.clip[0] = 0, C.view_dirty = 1;
    C.w = s.width, C.h = s.height, C.depth = has_depth, C.keep = keep, C.low = NULL;
    if (!m) return;
    if (!f16 && has_depth && C.w == m->w && C.h == m->h && (u32)C.w == U.w && (u32)C.h == U.h) {
        if (!m->cleared) m->low = low_for(m), s_draws_before = kes_st.draws;
        C.low = m->low;
    }
    const GLuint fbo = image_fbo(C.low ? C.low : m, has_depth);
    if (G.fbo != fbo) glBindFramebuffer(GL_FRAMEBUFFER, fbo), G.fbo = fbo;
    const int whole = C.w == m->w && C.h == m->h;
    if (f16 && whole) { /* the renderer fills it before anything else */
        const GLenum a = GL_COLOR_ATTACHMENT0;
        glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &a);
    }
    GLbitfield bits = 0;
    if (!f16 && !m->cleared) glClearColor(0, 0, 0, 0), bits |= GL_COLOR_BUFFER_BIT;
    m->cleared = 1;
    if (has_depth) {
        if (!G.fixed_known || !G.fixed.depth_write) glDepthMask(GL_TRUE);
        glStencilMask(0xFF);
        glClearDepthf(depth), glClearStencil(0);
        bits |= GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT;
    }
    if (bits) {
        glColorMask(1, 1, 1, 1);
        scissor(!whole, C.ox, C.oy, C.w, C.h);
        glClear(bits);
        G.fixed_known = G.blend_known = 0;
    }
    kes_st.scenes++;
}

static GLuint s_grow, s_grow_vao, s_blit_sampler;
static void world_done(void) { /* what comes now is drawn over the world, with all the pixels there are */
    if (C.img && C.depth) s_world_draws = kes_st.draws - s_draws_before;
    if (!C.img || !C.low) return;
    Image *m = C.img, *low = C.low;
    const GLenum d[2] = {GL_DEPTH_ATTACHMENT, GL_STENCIL_ATTACHMENT}, c = GL_COLOR_ATTACHMENT0;
    glInvalidateFramebuffer(GL_FRAMEBUFFER, 2, d);
    C.low = m->low = NULL, C.depth = 0;
    if (!s_grow) {
        static const char v[] = "#version 310 es\nout highp vec2 t; void main(){vec2 p=vec2(gl_VertexID==1?3.0:-1.0,gl_VertexID==2?3.0:-1.0); gl_Position=vec4(p,0,1); t=p*0.5+0.5;}";
        static const char f[] = "#version 310 es\nprecision mediump float; layout(binding=0) uniform sampler2D s; in highp vec2 t; out vec4 c; void main(){c=vec4(texture(s,t).rgb,1.0);}";
        const GLuint a = compile(GL_VERTEX_SHADER, "", v, "grow"), b = compile(GL_FRAGMENT_SHADER, "", f, "grow");
        s_grow = glCreateProgram();
        glAttachShader(s_grow, a), glAttachShader(s_grow, b), glLinkProgram(s_grow);
        glGenVertexArrays(1, &s_grow_vao);
        blit_sampler();
    }
    const GLuint fbo = image_fbo(m, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo), G.fbo = fbo;
    glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &c);
    glColorMask(1, 1, 1, 1);
    glDisable(GL_BLEND), glDisable(GL_DEPTH_TEST), glDisable(GL_STENCIL_TEST), glDisable(GL_CULL_FACE), glDisable(GL_POLYGON_OFFSET_FILL);
    scissor(0, 0, 0, 0, 0);
    glViewport(0, 0, m->w, m->h);
    glBindVertexArray(s_grow_vao), G.vao = s_grow_vao;
    glActiveTexture(GL_TEXTURE0), G.active = 0;
    glBindTexture(GL_TEXTURE_2D, low->tex), G.tex[0] = low->tex;
    glBindSampler(0, s_blit_sampler), G.sampler[0] = s_blit_sampler;
    glUseProgram(s_grow), G.prog = s_grow;
    glDrawArrays(GL_TRIANGLES, 0, 3);
    G.fixed_known = G.blend_known = 0;
    C.view_dirty = 1, C.tex_dirty = 0xFFFFu;
}

static void scene_end(void) {
    if (!C.img) return;
    if (C.keep) world_done();
    if (C.keep && !C.img->f16) { /* the renderer is about to read this picture itself (the menus' backdrop) */
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glPixelStorei(GL_PACK_ROW_LENGTH, C.img->row);
        u8 *tmp = scratch(0, (size_t)C.img->row * C.img->h * 4u);
        if (tmp) {
            glReadPixels(0, 0, C.img->w, C.img->h, GL_RGBA, GL_UNSIGNED_BYTE, tmp);
            memcpy(ptr_of(C.img->addr), tmp, (size_t)C.img->row * C.img->h * 4u);
        }
        glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    }
    if (C.depth) {
        const GLenum a[2] = {GL_DEPTH_ATTACHMENT, GL_STENCIL_ATTACHMENT};
        glInvalidateFramebuffer(GL_FRAMEBUFFER, 2, a);
    }
    C.img = NULL;
    const GLenum e = glGetError();
    if (e) {
        static u32 said;
        if (said++ < 20u) ERR("GL error %x in a scene\n", e);
    }
}

static const GLenum k_func[3] = {GL_ALWAYS, GL_EQUAL, GL_NOTEQUAL}, k_op[4] = {GL_KEEP, GL_REPLACE, GL_INCR_WRAP, GL_DECR_WRAP};
static void fixed_apply(void) {
    const struct Fixed *w = &C.fixed;
    struct Fixed *g = &G.fixed;
    const int all = !G.fixed_known;
    if (!all && !memcmp(w, g, sizeof *w)) return;
    if (all || w->cull != g->cull) {
        if (w->cull == SCE_GXM_CULL_NONE) glDisable(GL_CULL_FACE);
        else glEnable(GL_CULL_FACE), glCullFace(w->cull == SCE_GXM_CULL_CW ? GL_FRONT : GL_BACK);
    }
    if (all) glEnable(GL_DEPTH_TEST);
    if (all || w->depth_func != g->depth_func)
        glDepthFunc(w->depth_func == SCE_GXM_DEPTH_FUNC_ALWAYS ? GL_ALWAYS : w->depth_func == SCE_GXM_DEPTH_FUNC_EQUAL ? GL_EQUAL : GL_LEQUAL);
    if (all || w->depth_write != g->depth_write) glDepthMask(w->depth_write);
    if (all || w->bias != g->bias || w->units != g->units) {
        if (w->bias || w->units) glEnable(GL_POLYGON_OFFSET_FILL), glPolygonOffset(w->bias, w->units);
        else glDisable(GL_POLYGON_OFFSET_FILL);
    }
    if (all || memcmp(&w->two_sided, &g->two_sided, 1) || memcmp(w->ref, g->ref, sizeof w->ref) || memcmp(w->st, g->st, sizeof w->st)) {
        const struct Side *f = &w->st[0], *b = w->two_sided ? &w->st[1] : f;
        const int off = f->func == SCE_GXM_STENCIL_FUNC_ALWAYS && !f->fail && !f->zfail && !f->pass && b->func == SCE_GXM_STENCIL_FUNC_ALWAYS && !b->fail && !b->zfail && !b->pass;
        if (off) glDisable(GL_STENCIL_TEST);
        else {
            glEnable(GL_STENCIL_TEST); /* the side the renderer calls the front goes round as GL's back does (y is turned over) */
            const u8 br = w->two_sided ? w->ref[1] : w->ref[0];
            glStencilFuncSeparate(GL_BACK, k_func[f->func], w->ref[0], f->rmask), glStencilFuncSeparate(GL_FRONT, k_func[b->func], br, b->rmask);
            glStencilOpSeparate(GL_BACK, k_op[f->fail], k_op[f->zfail], k_op[f->pass]), glStencilOpSeparate(GL_FRONT, k_op[b->fail], k_op[b->zfail], k_op[b->pass]);
            glStencilMaskSeparate(GL_BACK, f->wmask), glStencilMaskSeparate(GL_FRONT, b->wmask);
        }
    }
    if (all || w->off != g->off) G.blend_known = 0; /* colour writes */
    *g = *w, G.fixed_known = 1;
    kes_st.state_changes++;
}

static GLenum blend_factor(u32 f) {
    static const GLenum k[11] = {GL_ZERO, GL_ONE, GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_COLOR,
                                 GL_ONE_MINUS_DST_COLOR, GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA, GL_SRC_ALPHA_SATURATE};
    return f < 11u ? k[f] : GL_ONE;
}
static void blend_apply(const SceGxmFragmentProgram *f) {
    if (G.blend_known && G.blend == f) return;
    const int mask = !C.fixed.off && (!f->has_blend || f->blend.colorMask);
    glColorMask((GLboolean)mask, (GLboolean)mask, (GLboolean)mask, (GLboolean)mask);
    if (f->has_blend && f->blend.colorFunc != SCE_GXM_BLEND_FUNC_NONE) {
        glEnable(GL_BLEND);
        glBlendFuncSeparate(blend_factor(f->blend.colorSrc), blend_factor(f->blend.colorDst), blend_factor(f->blend.alphaSrc), blend_factor(f->blend.alphaDst));
    } else glDisable(GL_BLEND);
    G.blend = f, G.blend_known = 1;
}

static void ub_bind(u32 binding, u32 addr, u32 bytes) {
    if (!addr || G.ub[binding] == addr) return;
    const Block *b = &s_block[addr >> 28];
    const u32 off = addr & 0x0FFFFFFFu;
    if (off + bytes > b->size) return;
    glBindBufferRange(GL_UNIFORM_BUFFER, binding, buffer_of(addr >> 28), off, bytes);
    G.ub[binding] = addr;
    kes_st.uniform_binds++;
}

static void draw(const u32 *w) { /* indices, how many, instances, default buffers of both programs */
    if (!C.img || !C.vp || !C.fp || !w[0]) { kes_st.skipped++; return; }
    if (atomic_load_explicit(&s_nev, memory_order_acquire)) events_take();
    if (!C.link) C.link = link_for(C.vp->prog, C.fp->prog);
    Link *l = C.link;
    if (!l->gl) { kes_st.skipped++; return; }
    if (G.prog != l->gl) glUseProgram(l->gl), G.prog = l->gl, kes_st.programs++;
    SceGxmVertexProgram *vp = C.vp;
    if (!vp->vao) vao_make(vp);
    if (G.vao != vp->vao) glBindVertexArray(vp->vao), G.vao = vp->vao;
    for (u32 i = 0; i < vp->nstream; i++) {
        const u32 a = C.stream[i];
        if (vp->bound[i] == a || !a) continue;
        glBindVertexBuffer(i, buffer_of(a >> 28), a & 0x0FFFFFFFu, vp->stride[i]);
        vp->bound[i] = a;
        kes_st.stream_binds++;
    }
    if (vp->elements != w[0] >> 28) vp->elements = w[0] >> 28, glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer_of(vp->elements));
    if (l->ubs & 1u) ub_bind(0, C.ub[0][0], 1024);
    if (l->ubs & 2u) ub_bind(1, C.ub[0][1], 128);
    if (vp->def_bytes) ub_bind(2, w[3], vp->def_bytes);
    if (l->nconst) consts_apply(l, w[4]);
    for (u32 u = l->units & C.tex_dirty; u; u &= u - 1u) {
        const u32 i = (u32)__builtin_ctz(u);
        const SceGxmTexture *d = &C.tex[i];
        C.tex_dirty &= ~(1u << i);
        if (!d->w[0]) continue;
        const Tex *t = tex_find(d);
        if (!t) continue;
        GLuint gl = t->gl;
        if (t->image)
            for (int k = 0; k < IMAGES; k++)
                if (s_img[k].tex == gl && s_img[k].low) { gl = s_img[k].low->tex; break; }
        if (G.tex[i] != gl) {
            if (G.active != i) glActiveTexture(GL_TEXTURE0 + i), G.active = i;
            glBindTexture(t->cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D, gl);
            G.tex[i] = gl;
            kes_st.texture_binds++;
        }
        const GLuint s = sampler_for(d->w[1]);
        if (G.sampler[i] != s) glBindSampler(i, s), G.sampler[i] = s;
    }
    fixed_apply();
    blend_apply(C.fp);
    if (C.view_dirty) {
        const float x = C.view[0] - C.view[1], y = C.view[2] + C.view[3], vw = 2.f * C.view[1], vh = -2.f * C.view[3];
        const float kx = C.low ? (float)C.low->w / (float)C.w : 1.f, ky = C.low ? (float)C.low->h / (float)C.h : 1.f;
        glViewport(C.ox + (int)lrintf(x * kx), C.oy + (int)lrintf(y * ky), (int)lrintf(vw * kx), (int)lrintf(vh * ky));
        glDepthRangef(C.view[4], C.view[4] + C.view[5]);
        if (C.clip[0] && C.low) {
            const int x0 = (int)((float)C.clip[1] * kx), y0 = (int)((float)C.clip[2] * ky);
            scissor(1, x0, y0, (int)ceilf((float)(C.clip[3] + 1) * kx) - x0, (int)ceilf((float)(C.clip[4] + 1) * ky) - y0);
        } else if (C.clip[0]) scissor(1, C.ox + C.clip[1], C.oy + C.clip[2], C.clip[3] - C.clip[1] + 1, C.clip[4] - C.clip[2] + 1);
        else scissor(C.w != C.img->w || C.h != C.img->h, C.ox, C.oy, C.w, C.h);
        C.view_dirty = 0;
    }
    const void *at = (const void *)(uintptr_t)(w[0] & 0x0FFFFFFFu);
    GLuint lo, hi;
    if (w[2] > 1u || vp->instanced[1] || vp->instanced[2]) glDrawElementsInstanced(GL_TRIANGLES, (GLsizei)w[1], GL_UNSIGNED_SHORT, at, (GLsizei)w[2]);
    else if (w[1] && range_of(w[0], w[1], &lo, &hi)) glDrawRangeElements(GL_TRIANGLES, lo, hi, (GLsizei)w[1], GL_UNSIGNED_SHORT, at);
    else glDrawElements(GL_TRIANGLES, (GLsizei)w[1], GL_UNSIGNED_SHORT, at);
    kes_st.draws++, kes_st.instances += w[2], kes_st.tris += w[1] / 3u * w[2];
}

/* Fewer pictures than refreshes (KES_FPS, 40): a picture is drawn for the screen as soon as it is done, but goes up when its turn
 * has come, and until then the next one is being drawn. So one that takes longer than its turn is not seen to be late, if the one
 * after it takes less. At 40 on a screen of 60 the pictures stay for one refresh and for two in turn, as even as it can be. */
static struct {
    int waiting;         /* one is drawn, but not up */
    u64 due;             /* when it may go: just after the refresh before its own, so that the screen takes it with that one */
    s64 up;              /* the refresh that brought the last one; under s_lock */
    int stayed;          /* refreshes, the one before it */
    u32 steps[5], even;  /* for the line of numbers: pictures up for 1, 2, 3, 4 and more refreshes; those in the right turn */
    volatile u32 swaps;  /* under s_lock */
    u32 drawn;
} T;
#define TURN_US 1500u /* after a refresh: its time is known that well */
static int s_fps;
int kes_fps(void) {
    if (!s_fps) {
        const int want = kes_env("KES_FPS", 40);
        s_fps = want >= 50 || want <= 0 ? 60 : want > 35 ? 40 : 30;
    }
    return s_fps;
}

/* ---- done with a frame: fences ------------------------------------------------------------------------------------------- */
typedef struct Fence { EGLSyncKHR sync; volatile unsigned *at; u32 value; u64 ring; int shown; u64 put; } Fence;
static Fence s_fence[64];
static u32 s_fence_w, s_fence_r; /* under s_lock */
static pthread_cond_t s_fence_work = PTHREAD_COND_INITIALIZER;
static PFNEGLCREATESYNCKHRPROC p_create_sync;
static PFNEGLDESTROYSYNCKHRPROC p_destroy_sync;
static PFNEGLCLIENTWAITSYNCKHRPROC p_wait_sync;
static EGLDisplay s_dpy;
static u64 s_ring_done;          /* the default uniform buffers' ring: given back up to here */

static void fence_put(Fence f) {
    if (p_create_sync) {
        f.sync = p_create_sync(s_dpy, EGL_SYNC_FENCE_KHR, NULL);
        glFlush();
    } else glFinish();
    f.put = kes_time_us();
    pthread_mutex_lock(&s_lock);
    while (s_fence_w - s_fence_r == 64u) wait_done(5);
    s_fence[s_fence_w++ & 63u] = f;
    pthread_cond_signal(&s_fence_work);
    pthread_mutex_unlock(&s_lock);
}

/* ---- the display --------------------------------------------------------------------------------------------------------- */
typedef struct Show { u8 data[64]; int ready; } Show;
static Show s_show[8];
static u32 s_show_w, s_show_r, s_show_max = 2; /* under s_lock */
static SceGxmDisplayQueueCallback *s_callback;
static u32 s_callback_size;

static void stayed(int refreshes, int one) { /* counted for the line of numbers */
    if (refreshes < 12) T.steps[refreshes > 5 ? 4 : refreshes < 1 ? 0 : refreshes - 1] += (u32)one;
}
static u32 s_gpu_us; /* the graphics chip at work */
static void *fence_main(void *arg) {
    (void)arg;
    pthread_mutex_lock(&s_lock);
    for (;;) {
        while (s_running && s_fence_r == s_fence_w) pthread_cond_wait(&s_fence_work, &s_lock);
        if (s_fence_r == s_fence_w) break;
        const Fence f = s_fence[s_fence_r & 63u];
        pthread_mutex_unlock(&s_lock);
        if (f.sync) {
            p_wait_sync(s_dpy, f.sync, 0, 2000000000ull);
            p_destroy_sync(s_dpy, f.sync);
            static u64 done; /* it does one after the other */
            const u64 now = kes_time_us(), from = f.put > done ? f.put : done;
            if (!f.shown) __atomic_fetch_add(&kes_st.gpu_us, (u32)(now - from), __ATOMIC_RELAXED), __atomic_fetch_add(&s_gpu_us, (u32)(now - from), __ATOMIC_RELAXED);
            done = now;
        }
        pthread_mutex_lock(&s_lock);
        s_fence_r++;
        if (f.at) *f.at = f.value;
        if (f.ring > s_ring_done) s_ring_done = f.ring;
        if (f.shown && kes_fps() < 60 && T.swaps == (u32)f.shown) { /* done after it went to the screen: that takes it with the next refresh */
            const s64 up = kes_vsync_at(kes_time_us()) + 1;
            if (up > T.up) stayed(T.stayed, -1), T.stayed += (int)(up - T.up), T.up = up, stayed(T.stayed, 1);
        }
        if (f.shown)
            for (u32 i = s_show_r; i != s_show_w; i++)
                if (!s_show[i & 7u].ready) { s_show[i & 7u].ready = 1; break; }
        pthread_cond_broadcast(&s_done);
    }
    pthread_mutex_unlock(&s_lock);
    return NULL;
}
/* The picture's light. When a picture has gone on the screen the renderer reads some of its pixels for the eye adaptation
 * (engine/gfx/gfx_luma.h: 32 x 9 points of 4 pixels, other ones in each of four pictures; every second picture while nothing
 * changes). Pictures never leave the GPU here, so a shader copies those pixels to a buffer, where the renderer reads them
 * (kes_light, screen.py). */
#define LIGHT_W 128u
#define LIGHT_H 9u
static struct {
    GLuint prog, buf;
    int off;
    const u32 *px;    /* 8 of them */
    struct { u8 there, phase; } of[8];
    u32 taken, given; /* pictures */
    u32 phase;
    atomic_uint busy; /* the light changes: look at every picture */
    const u32 *now;   /* for the renderer: the picture that has just gone up */
    u32 now_phase;
} L = {.busy = 1};
static void light_give(void) { /* the display thread, before the renderer's look at the picture */
    const u32 k = L.given++ & 7u;
    L.now = L.of[k].there ? L.px + k * LIGHT_W * LIGHT_H : NULL, L.now_phase = L.of[k].phase;
}
const u32 *kes_light(u32 *phase, u32 busy) {
    atomic_store_explicit(&L.busy, busy, memory_order_relaxed);
    *phase = L.now_phase;
    return L.now;
}
static u32 light_mean(void) { /* 0..255, for the line of numbers */
    u32 sum = 0;
    if (L.px) for (u32 i = 0; i < LIGHT_W * LIGHT_H; i++) sum += L.px[i] >> 8 & 0xFFu;
    return sum / (LIGHT_W * LIGHT_H);
}
static void *show_main(void *arg) {
    (void)arg;
    pthread_mutex_lock(&s_lock);
    while (s_running || s_show_r != s_show_w) {
        if (s_show_r == s_show_w || !s_show[s_show_r & 7u].ready) { wait_done(20); continue; }
        Show s = s_show[s_show_r & 7u];
        pthread_mutex_unlock(&s_lock);
        light_give();
        if (s_callback) s_callback(s.data);
        pthread_mutex_lock(&s_lock);
        s_show_r++;
        pthread_cond_broadcast(&s_done);
    }
    pthread_mutex_unlock(&s_lock);
    return NULL;
}

/* the display's clock: 60 pictures a second */
#define VBLANK_US 16667u
static u64 s_flip; /* the picture on the screen went up at this one */
int sceDisplayGetVcount(void) { return (int)(kes_time_us() / VBLANK_US); }
int sceDisplaySetFrameBuf(const SceDisplayFrameBuf *fb, SceDisplaySetBufSync sync) { (void)fb, (void)sync; return 0; }
int sceDisplayWaitSetFrameBufMulti(unsigned int n) {
    if (kes_fps() < 60) { /* by the real screen: this picture has gone up, or soon must have */
        const u64 t0 = kes_time_us();
        pthread_mutex_lock(&s_lock);
        while (s_running && (int)(T.swaps - s_show_r) <= 0 && kes_time_us() - t0 < 60000u) wait_done(5);
        pthread_mutex_unlock(&s_lock);
        return 0;
    }
    const u64 now = kes_time_us() / VBLANK_US, to = s_flip + n > now ? s_flip + n : now + 1u;
    const u64 us = to * VBLANK_US, t = kes_time_us();
    if (us > t) usleep((useconds_t)(us - t));
    s_flip = to;
    return 0;
}
/* Do the pictures come in time? The engine shows as many small and distant things as there is time for (gfx_governor.h). It finds
 * that out from how long after a refresh a picture is done, which says nothing here: the pictures keep pace with the real screen,
 * done at any point between two ticks of the clock above, and it took every one of them for late and left out all it may.
 * So it is told how many the screen had to go without. Screens lose one now and then: up to 2 of 128 there is time for more
 * (0), from 8 on it is too much (3 ms late), and between them it stays as it is, or things would come and go. For the same
 * reason it waits longer, up to half a minute, each time that more turned out to be too much in this place. */
#define LATE_ROOM 0
#define LATE_STAY 800 /* its limits are 0.6 and 1.2 ms */
#define LATE_MUCH 3000
static atomic_int s_late = -1; /* microseconds, -1: no new picture */
int kes_late(void) { return atomic_exchange_explicit(&s_late, -1, memory_order_relaxed); }
static int s_late_new; /* pictures became cheaper: count from here */
static int s_late_is, s_late_asks; /* pictures do not keep their turn; and kes_smooth decides what to do about it */
static int s_late_hold; /* nothing comes back (kes_smooth.c) */
static int s_late_more; /* leave more out: for so many pictures (every other one says so; what does not grow is not taken for late) */
static void late_note(u64 now) { /* a picture has gone to the screen */
    static u64 last;
    static u32 n, sum, few, few_sum, wait, again; /* the last two in 128 pictures */
    static int is = LATE_ROOM;
    const u64 step = now - last;
    const u32 want = kes_fps() == 60 ? 16750u : kes_fps() == 40 ? 25200u : 33550u; /* 0.3, 1 and 3.2 ms more: see above */
    const int full = s_late_hold || (s_size < 100 && kes_cull_px() <= 16.f); /* only tiny things are missing: the world's size comes first (kes_smooth.c) */
    int late;
    last = now;
    if (step > 100000u) n = sum = few = few_sum = wait = again = 0; /* a place was loaded */
    else if (s_late_new) n = sum = few = few_sum = 0;
    else n++, few++, sum += (u32)step, few_sum += (u32)step;
    if (s_late_new) is = full ? LATE_STAY : LATE_ROOM, wait = again = 0;
    late = is, s_late_new = 0;
    if (s_late_more) {
        late = s_late_more-- & 1 ? LATE_STAY : LATE_MUCH, is = LATE_STAY;
        if (!again) again = 1u;
        if (wait < again) wait = again;
    }
    if ((few == 16u && few_sum > 16u * (want + 3250u)) || (n == 48u && sum > 48u * (want + 1200u)) || (n == 128u && sum > 128u * (want + (kes_fps() == 40 ? 600u : 1050u)))) {
        if (is == LATE_ROOM) again = again ? (again < 8u ? again * 2u : 16u) : 1u;
        s_late_is = 1;
        late = s_late_asks ? LATE_STAY : LATE_MUCH, is = LATE_STAY, wait = again, n = sum = few = few_sum = 0;
    }
    if (few == 16u) few = few_sum = 0;
    if (n == 128u) {
        late = is = sum < 128u * (want + 310u) && !wait && !full ? LATE_ROOM : LATE_STAY, n = sum = 0;
        if (wait) wait--;
    }
    atomic_store_explicit(&s_late, late, memory_order_relaxed);
}

static GLuint s_blit, s_blit_vao;
static void blit_sampler(void) {
    if (s_blit_sampler) return;
    glGenSamplers(1, &s_blit_sampler);
    glSamplerParameteri(s_blit_sampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR), glSamplerParameteri(s_blit_sampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glSamplerParameteri(s_blit_sampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), glSamplerParameteri(s_blit_sampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}
static volatile sig_atomic_t s_shot;
static void shot_signal(int n) { (void)n, s_shot = 1; }
static char s_shot_path[256];

static void ppm_write(const char *path, int w, int h) { /* of the framebuffer that is bound */
    u8 *p = (u8 *)malloc((size_t)w * (size_t)h * 4u);
    FILE *f = p ? fopen(path, "wb") : NULL;
    if (f) {
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, p);
        fprintf(f, "P6\n%d %d\n255\n", w, h);
        for (int i = 0; i < w * h; i++) fwrite(p + (size_t)i * 4u, 1, 3, f);
        fclose(f);
    }
    free(p);
}

/* Drawn in a corner of the screen under the picture that follows: a pass of its own and a read-back (glReadPixels into a
 * buffer) held the whole GPU up, 3 ms a frame on a Mali-G31. */
static void light_take(u32 w, u32 h) { /* no width: nothing to see, but every picture has its turn */
    const u32 k = L.taken++ & 7u;
    L.of[k].there = 0;
    if (w < 64u || h < 64u || L.off || ((k & 1u) && !atomic_load_explicit(&L.busy, memory_order_relaxed))) return;
    if (!L.prog) {
        static const char v[] = "#version 310 es\nvoid main(){gl_Position=vec4(gl_VertexID==1?3.0:-1.0,gl_VertexID==2?3.0:-1.0,0,1);}";
        static const char f[] = "#version 310 es\nprecision highp float; precision highp int; layout(location=0) uniform ivec4 k; layout(binding=0) uniform sampler2D s;"
                                "layout(std430,binding=0) writeonly buffer B{uint px[];}; out vec4 c;"
                                "void main(){ivec2 o=ivec2(gl_FragCoord.xy); int x=((8*(o.x>>2)+((k.w*5+o.y*3)&7))*k.x+k.x/2)/256;" /* osk_luma_point */
                                "px[k.z+o.y*128+o.x]=packUnorm4x8(texelFetch(s,ivec2(min(x,k.x-4)+(o.x&3),((2*(4*o.y+k.w)+1)*k.y)/72),0)); c=vec4(0,0,0,1);}";
        const BufferStorage storage = buffer_storage();
        const GLbitfield how = GL_MAP_READ_BIT | GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT;
        const GLsizeiptr all = 8 * LIGHT_W * LIGHT_H * 4;
        GLint blocks = 0;
        glGetIntegerv(GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS, &blocks);
        L.off = blocks < 1 || !storage || !kes_env("KES_LIGHT", 1);
        if (L.off) { printf("kes: no eye adaptation\n"); return; }
        const GLuint a = compile(GL_VERTEX_SHADER, "", v, "light"), b = compile(GL_FRAGMENT_SHADER, "", f, "light");
        L.prog = glCreateProgram();
        glAttachShader(L.prog, a), glAttachShader(L.prog, b), glLinkProgram(L.prog);
        glGenBuffers(1, &L.buf);
        glBindBuffer(GL_COPY_WRITE_BUFFER, L.buf);
        storage(GL_COPY_WRITE_BUFFER, all, NULL, how);
        L.px = (const u32 *)glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, all, how);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, L.buf);
        if (!L.px) { L.off = 1, ERR("no eye adaptation: GL error %x\n", glGetError()); return; }
    }
    glViewport(0, 0, LIGHT_W, LIGHT_H);
    glUseProgram(L.prog), G.prog = L.prog;
    glUniform4i(0, (int)w, (int)h, (int)(k * LIGHT_W * LIGHT_H), (int)(L.phase & 3u));
    glDrawArrays(GL_TRIANGLES, 0, 3);
    L.of[k].there = 1, L.of[k].phase = (u8)(L.phase++ & 3u); /* the buffer is coherent: the picture's fence is all it takes */
}
static u64 s_busy; /* the kes thread has worked since then */
static void swap(void) {
    const u64 t0 = kes_time_us();
    const s64 up = kes_vsync_at(t0) + 1;
    kes_gl_swap();
    const u64 t1 = kes_time_us();
    pthread_mutex_lock(&s_lock);
    const s64 k = up > T.up ? up - T.up : 1;
    stayed(k < 12 ? (int)k : 12, 1), T.even += k + T.stayed == 3;
    T.stayed = k < 12 ? (int)k : 1, T.up = up, T.waiting = 0;
    T.swaps++;
    pthread_cond_broadcast(&s_done);
    pthread_mutex_unlock(&s_lock);
    late_note(kes_fps() < 60 ? kes_vsync_time(up) : t1);
    kes_st.frames++, kes_st.swap_us += (u32)(t1 - t0);
    s_time.spent -= t1 - t0 /* taken off again when the batch is counted */, s_time.shown = t1, s_time.now = 0;
}

/* How many refreshes a picture is up for: one and two in turn, so that there are 40 of them on a screen of 60 Hz; on faster ones what
 * comes nearest. Under s_lock. */
static int refreshes(void) {
    static float owed;
    const float all = 1e6f / (kes_vsync_every() * (float)kes_fps()), near = floorf(all + 0.5f);
    if (all > 1.3f && all < 1.7f) return T.stayed != 1 ? 1 : 2;
    if (fabsf(all - near) < 0.06f) return near < 1.f ? 1 : (int)near;
    const int n = all + owed < 1.f ? 1 : (int)(all + owed);
    owed = all + owed - (float)n;
    if (owed < 0.f || owed > 1.f) owed = 0.f;
    return n;
}

/* Between two passes, where it costs nothing to turn to the screen. Returns if there was a picture whose time had come. */
static int swap_due(void) {
    if (!T.waiting || kes_time_us() < T.due) return 0;
    swap();
    return 1;
}
/* The driver gives a picture its memory when it is first drawn into, which takes up to 40 ms with several samples a pixel: a jerk each
 * time the size or the edges change. So all there can be is drawn into once at the start, one with each picture that is shown. */
static void targets_ahead(const Image *shown, int sizes) {
    static u32 pictures;
    const int smooth = s_smooth;
    if (++pictures < 8u) return; /* until then not all that are shown are there */
    for (u32 i = 0; sizes && i < 4u; i++)
        if (kes_size(i) && kes_size(i) < 100) low_of(shown, kes_size(i));
    for (u32 k = 0; k < 2u * (4u + IMAGES); k++) {
        Image *m = k < 8u ? &s_low[k >> 1] : &s_img[(k >> 1) - 4u];
        const int plain = (int)(k & 1u);
        if (!m->used || m->ahead[plain] >= AHEAD) continue;
        if (m->f16 ? !plain || !m->shaded : (!s_aa_auto && plain == smooth) || (k >= 8u && (m->w != shown->w || m->h != shown->h))) continue;
        const GLenum a[2] = {GL_DEPTH_ATTACHMENT, GL_STENCIL_ATTACHMENT};
        m->ahead[plain]++;
        s_smooth = !plain;
        const GLuint fbo = image_fbo(m, 1);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo), G.fbo = fbo;
        glDepthMask(GL_TRUE), glStencilMask(0xFF), glColorMask(1, 1, 1, 1);
        scissor(0, 0, 0, 0, 0);
        glClear((m->f16 ? 0u : GL_COLOR_BUFFER_BIT) | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        glInvalidateFramebuffer(GL_FRAMEBUFFER, 2, a);
        glFlush();
        G.fixed_known = G.blend_known = 0;
        break;
    }
    s_smooth = smooth;
}

static void present(const u32 *w) { /* address, width, height */
    static int every = -1;
    if (every < 0) every = kes_env("KES_STATS", 0);
    const int slow = kes_env("KES_SLOW", 0);
    static int size = -1;
    if (size < 0) size = kes_env("KES_SIZE", 0), size = size > 100 ? 100 : size > 0 && size < 40 ? 40 : size, s_size = size ? size : 100;
    if (every > 0 || s_aa_auto || !size) fence_put((Fence){0}); /* what comes now can have to wait for the screen: not counted */
    if ((s_late_asks = s_aa_auto || !size)) {
        const KesLook l = kes_smooth(__atomic_load_n(&s_gpu_us, __ATOMIC_RELAXED), kes_time_us(), s_late_is, s_aa_auto, !size);
        s_late_is = 0;
        s_late_hold = l.hold;
        if (l.fps && l.fps != kes_fps()) s_fps = l.fps, s_late_new = 1, printf("kes: from here %d pictures a second\n", l.fps);
        if (l.less) s_late_more = 4;
        if ((s_aa_auto && l.smooth != s_smooth) || (!size && l.size != s_size)) kes_st.turned++;
        if ((s_aa_auto && l.smooth < s_smooth) || (!size && l.size < s_size)) s_late_new = 1;
        if (s_aa_auto) s_smooth = l.smooth;
        if (!size) s_size = l.size;
    }
    if (T.waiting) { /* two are done: the first has the time it needs */
        const u64 now = kes_time_us();
        if (now < T.due) usleep((useconds_t)(T.due - now)), s_time.spent -= T.due - now, kes_st.swap_us += (u32)(T.due - now);
        swap();
    }
    Image *m = NULL;
    for (int i = 0; i < IMAGES; i++)
        if (s_img[i].used && s_img[i].addr == w[0]) m = &s_img[i];
    if (m && !m->f16) {
        int sw, sh;
        kes_gl_size(&sw, &sh);
        if (s_shot) {
            s_shot = 0;
            glBindFramebuffer(GL_FRAMEBUFFER, image_fbo(m, 0));
            ppm_write(s_shot_path, (int)w[1], (int)w[2]);
        }
        if (!s_blit) {
            static const char v[] = "#version 310 es\nlayout(location=0) uniform vec2 k; layout(location=1) uniform vec2 r; out highp vec2 t; void main(){vec2 p=vec2(gl_VertexID==1?3.0:-1.0,gl_VertexID==2?3.0:-1.0);"
                                    "gl_Position=vec4(p.x*r.x+p.y*r.y,p.y*r.x-p.x*r.y,0,1); t=vec2(p.x*0.5+0.5,0.5-p.y*0.5)*k;}";
            static const char f[] = "#version 310 es\nprecision mediump float; layout(binding=0) uniform sampler2D s; in highp vec2 t; out vec4 c; void main(){c=vec4(texture(s,t).rgb,1.0);}";
            const GLuint a = compile(GL_VERTEX_SHADER, "", v, "blit"), b = compile(GL_FRAGMENT_SHADER, "", f, "blit");
            s_blit = glCreateProgram();
            glAttachShader(s_blit, a), glAttachShader(s_blit, b), glLinkProgram(s_blit);
            glGenVertexArrays(1, &s_blit_vao);
            blit_sampler();
        }
        const GLuint seen = m->low ? m->low->tex : m->tex;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        G.fbo = 0;
        const GLenum a = GL_COLOR;
        glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &a);
        glColorMask(1, 1, 1, 1);
        glDisable(GL_BLEND), glDisable(GL_DEPTH_TEST), glDisable(GL_STENCIL_TEST), glDisable(GL_CULL_FACE), glDisable(GL_POLYGON_OFFSET_FILL);
        scissor(0, 0, 0, 0, 0);
        glClearColor(0, 0, 0, 1), glClear(GL_COLOR_BUFFER_BIT);
        const int turn = kes_env("KES_ROTATE", sh > sw ? 90 : 0) / 90 & 3, pw = turn & 1 ? sh : sw, ph = turn & 1 ? sw : sh; /* clockwise */
        int vw = pw, vh = ph;
        if (!kes_env("KES_STRETCH", 0)) { /* the picture's own shape */
            if (pw * (int)w[2] > ph * (int)w[1]) vw = ph * (int)w[1] / (int)w[2];
            else vh = pw * (int)w[2] / (int)w[1];
        }
        if (turn & 1) { const int x = vw; vw = vh, vh = x; }
        glDepthRangef(0, 1);
        glBindVertexArray(s_blit_vao), G.vao = s_blit_vao;
        glActiveTexture(GL_TEXTURE0), G.active = 0;
        glBindTexture(GL_TEXTURE_2D, seen), G.tex[0] = seen;
        glBindSampler(0, s_blit_sampler), G.sampler[0] = s_blit_sampler;
        if (m->low) light_take(m->low->w, m->low->h);
        else light_take(w[1], w[2]);
        glViewport((sw - vw) / 2, (sh - vh) / 2, vw, vh);
        glUseProgram(s_blit), G.prog = s_blit;
        glUniform2f(0, (float)w[1] / m->w, (float)w[2] / m->h);
        glUniform2f(1, turn & 1 ? 0.f : turn ? -1.f : 1.f, turn == 1 ? 1.f : turn == 3 ? -1.f : 0.f);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        G.fixed_known = G.blend_known = 0;
        for (int i = 0; i < IMAGES; i++)
            if (s_img[i].used && i != (int)(m - s_img)) s_img[i].cleared = 0;
        m->cleared = 0, m->low = NULL;
        targets_ahead(m, !size);
    } else light_take(0, 0);
    trash_empty(s_trash_n > 512u ? 3000u : 700u);
    s_time.last = s_time.spent, s_time.spent = 0;
    {
        static u32 up;
        const u32 us = kes_st.upload_us - (kes_st.upload_us >= up ? up : 0u);
        up = kes_st.upload_us;
        uploads_begin(s_time.last > us ? (u32)(s_time.last - us) : 0u, w[1], w[2]);
    }
    if (kes_fps() < 60) {
        pthread_mutex_lock(&s_lock);
        const s64 turn = T.up + refreshes(); /* when the one that is up has had its time */
        pthread_mutex_unlock(&s_lock);
        T.due = kes_vsync_time(turn - 1) + TURN_US;
    }
    T.waiting = 1;
    if (kes_fps() == 60 || kes_time_us() >= T.due) swap();
    else glFlush();
    if (slow > 0) { /* KES_SLOW: what a picture that took longer than so many milliseconds had to do */
        static KesStats was;
        static u64 last;
        static u32 pictures;
        const u64 now = kes_time_us();
        if (s_busy) kes_st.draw_us += (u32)(now - s_busy), s_time.spent += now - s_busy, s_busy = now;
        const KesStats s = kes_st;
        if (s.frames < was.frames) memset(&was, 0, sizeof was); /* the numbers have been taken */
        pictures++;
        if (last && now - last > (u64)slow * 1000u)
            printf("kes: slow: picture %u, %.1f ms: busy %.1f, uploads %u (%u KB, %.1f ms), compiled %u loaded %u (%.1f ms), swap %.1f, gpu %.1f, draws %u%s\n", pictures,
                   (double)(now - last) / 1e3, (s.draw_us - was.draw_us) / 1e3, s.uploads - was.uploads, s.upload_kb - was.upload_kb, (s.upload_us - was.upload_us) / 1e3,
                   s.compiled - was.compiled, s.loaded - was.loaded, (s.compile_us - was.compile_us) / 1e3, (s.swap_us - was.swap_us) / 1e3, (s.gpu_us - was.gpu_us) / 1e3,
                   s.draws - was.draws, s.turned != was.turned ? ", edges turned" : "");
        was = s, last = now;
    }
    if (every > 0 && kes_st.frames >= (u32)every) {
        static u64 last;
        const u64 now = kes_time_us();
        if (s_busy) kes_st.draw_us += (u32)(now - s_busy), s_time.spent += now - s_busy, s_busy = now;
        const KesStats s = kes_stats_take();
        const float n = (float)s.frames;
        if (kes_fps() < 60) printf("kes: refreshes a picture was up for: 1 x%u, 2 x%u, 3 x%u, 4 x%u, more x%u; %u%% in turn; a refresh is %.0f us\n",
                                   T.steps[0], T.steps[1], T.steps[2], T.steps[3], T.steps[4], 100u * T.even / (s.frames ? s.frames : 1u), (double)kes_vsync_every());
        memset(T.steps, 0, sizeof T.steps), T.even = 0;
        printf("kes: %.1f fps | a frame: scenes %.1f draws %.0f tris %.0f programs %.0f ub %.0f tex %.0f streams %.0f | uploads %u (%u KB, %.1f ms) compiled %u loaded %u (%.1f ms) ahead %u skipped %u | "
               "busy %.1f ms, swap %.1f ms, gpu %.1f ms | textures %u MB, light %u | edges %s at %d%%%s | detail: %s\n",
               (double)(n * 1e6f / (float)(now - last)), (double)(s.scenes / n), (double)(s.draws / n), (double)(s.tris / n), (double)(s.programs / n), (double)(s.uniform_binds / n),
               (double)(s.texture_binds / n), (double)(s.stream_binds / n), s.uploads, s.upload_kb, s.upload_us / 1e3, s.compiled, s.loaded, s.compile_us / 1e3, s.ahead, s.skipped,
               (double)(s.draw_us / n / 1e3f), (double)(s.swap_us / n / 1e3f), (double)(s.gpu_us / n / 1e3f), kes_texture_mb(), light_mean(), s_aa && s_smooth ? "smooth" : "plain", s_size, s.turned ? " (turned)" : "", kes_detail());
        fflush(stdout);
        last = now;
    }
}

/* ---- playing back ---- */
static void play(const u32 *w, u32 op) {
    switch (op) {
    case OP_CALL: {
        void (*fn)(void *);
        void *f = get_ptr(w);
        memcpy(&fn, &f, sizeof fn);
        fn(get_ptr(w + 2));
        sem_post((sem_t *)get_ptr(w + 4));
        break;
    }
    case OP_BEGIN: s_turn++, swap_due(), scene_begin(w); break;
    case OP_END: scene_end(); break;
    case OP_NOTIFY: fence_put((Fence){0, (volatile unsigned *)get_ptr(w), w[2], (u64)w[3] | (u64)w[4] << 32, 0}); break;
    case OP_PRESENT: present(w); fence_put((Fence){0, NULL, 0, (u64)w[3] | (u64)w[4] << 32, (int)++T.drawn}); break;
    case OP_DRAW: draw(w); break;
    case OP_VP: C.vp = (SceGxmVertexProgram *)get_ptr(w), C.link = NULL; break;
    case OP_FP: C.fp = (SceGxmFragmentProgram *)get_ptr(w), C.link = NULL; break;
    case OP_UB: C.ub[w[0] >> 4][w[0] & 1u] = w[1]; break;
    case OP_TEX: memcpy(&C.tex[w[0]], w + 1, sizeof(SceGxmTexture)), C.tex_dirty |= 1u << w[0]; break;
    case OP_STREAM: C.stream[w[0]] = w[1]; break;
    case OP_VIEWPORT: memcpy(C.view, w, sizeof C.view), C.view_dirty = 1; break;
    case OP_CLIP: memcpy(C.clip, w, sizeof C.clip), C.view_dirty = 1; break;
    case OP_STATE: memcpy(&C.fixed, w, sizeof C.fixed); break;
    case OP_WORLD: world_done(); break;
    default: break;
    }
}

static void *kes_main(void *arg) {
    sem_t *up = (sem_t *)arg;
    for (u32 i = 0; i < TEX_HASH; i++) s_tex_head[i] = -1;
    G.fbo = ~0u, G.active = ~0u;
    if (kes_gl_open() < 0) s_running = -1;
    else {
        s_dpy = kes_gl_display();
        p_create_sync = (PFNEGLCREATESYNCKHRPROC)kes_gl_proc("eglCreateSyncKHR");
        p_destroy_sync = (PFNEGLDESTROYSYNCKHRPROC)kes_gl_proc("eglDestroySyncKHR");
        p_wait_sync = (PFNEGLCLIENTWAITSYNCKHRPROC)kes_gl_proc("eglClientWaitSyncKHR");
        if (!s_dpy || !p_wait_sync || !p_destroy_sync) p_create_sync = NULL, printf("kes: no fences\n");
        const char *gpu = (const char *)glGetString(GL_RENDERER);
        const int panfrost = gpu && strstr(gpu, "Panfrost");
        if (sysconf(_SC_PAGESIZE) > (long)s_piece) s_piece = (u32)sysconf(_SC_PAGESIZE);
        s_watching = !buffer_storage() || kes_env("KES_COPY", panfrost), s_ranges = s_watching && kes_env("KES_RANGES", panfrost);
        if (s_watching) {
            struct sigaction a = {.sa_sigaction = on_segv, .sa_flags = SA_SIGINFO | SA_NODEFER};
            sigaction(SIGSEGV, &a, &s_segv);
            printf("kes: memory is watched and copied%s\n", s_ranges ? ", draws come with their range" : "");
        }
        if (kes_fps() < 60) kes_vsync_start(kes_gl_hz());
        GLint formats = 0;
        glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &formats);
        if (formats < 1) unsetenv("KES_CACHE"), printf("kes: this driver gives no programs away, they are built each time\n");
        aa_open();
        if (s_aa) printf("kes: %d samples a pixel%s\n", s_aa, s_aa_auto ? " where there is time" : "");
        glEnable(GL_DITHER), glDisable(GL_DITHER);
        printf("kes: %s, %s\n", (const char *)glGetString(GL_RENDERER), (const char *)glGetString(GL_VERSION));
    }
    sem_post(up);
    if (s_running < 0) return NULL;
    u32 r = 0, idle = 0;
    for (;;) {
        const u32 h = atomic_load_explicit(&s_qhead, memory_order_acquire);
        if (r == h) {
            if (s_busy) s_busy = kes_time_us() - s_busy, kes_st.draw_us += (u32)s_busy, s_time.spent += s_busy, s_busy = 0;
            if (!s_running) break;
            if (swap_due()) continue;
            if (atomic_load(&s_nev) > EVENTS / 2u) events_take();
            if (idle >= 20u && fetch_ahead()) continue;
            if (++idle < 200u) { __asm__ volatile("yield"); continue; }
            pthread_mutex_lock(&s_lock);
            atomic_store(&s_sleeping, 1);
            if (atomic_load(&s_qhead) == r && s_running) {
                if (T.waiting) { /* until its time */
                    struct timespec t;
                    const u64 now = kes_time_us(), left = T.due > now ? T.due - now : 0;
                    clock_gettime(CLOCK_REALTIME, &t);
                    t.tv_nsec += (long)left * 1000, t.tv_sec += t.tv_nsec / 1000000000, t.tv_nsec %= 1000000000;
                    pthread_cond_timedwait(&s_work, &s_lock, &t);
                } else pthread_cond_wait(&s_work, &s_lock);
            }
            atomic_store(&s_sleeping, 0);
            pthread_mutex_unlock(&s_lock);
            continue;
        }
        idle = 0;
        if (!s_busy) s_busy = kes_time_us();
        if (atomic_load_explicit(&s_notes, memory_order_relaxed)) watch_sync();
        for (u32 n = 0; r != h; n++) {
            const u32 *w = &s_q[r & (Q_WORDS - 1u)];
            const u32 op = w[0] & 0xFFu, len = w[0] >> 8;
            if (op != OP_WRAP) play(w + 1, op);
            r += len + 1u;
            if ((n & 63u) == 63u) atomic_store_explicit(&s_qtail, r, memory_order_release);
        }
        atomic_store_explicit(&s_qtail, r, memory_order_release);
    }
    kes_gl_close();
    return NULL;
}

/* ================================================= the renderer's side ==================================================== */

struct SceGxmContext { int x; };
struct SceGxmRenderTarget { int x; };
struct SceGxmShaderPatcher { SceGxmVertexProgram *vp; SceGxmFragmentProgram *fp; };
struct SceGxmRegisteredProgram { int prog; const SceGxmProgram *gxp; };
struct SceGxmSyncObject { u32 addr; u16 w, h; };

static SceGxmContext s_ctx;
static struct SceGxmShaderPatcher s_patcher;
static struct SceGxmRegisteredProgram s_registered[1024];
static volatile unsigned s_notify[512];

static struct {
    struct Fixed fixed, sent;
    int sent_known;
    const SceGxmVertexProgram *vp;
    const SceGxmFragmentProgram *fp;
    u32 vdef, fdef;
    u32 draws;
    SceGxmSyncObject *sync;
} P;

static u8 *s_ring;            /* default uniform buffers */
static u32 s_ring_addr;
static u64 s_ring_at;         /* counts on */
#define RING_BYTES (8u << 20)

static void leave(void) { fflush(NULL), _exit(0); } /* before the driver's own clean-up, under threads that still use it */
int sceGxmInitialize(const SceGxmInitializeParams *p) {
    if (s_running) return SCE_GXM_ERROR_INVALID_VALUE;
    atexit(leave);
    extern void gxc_programs_load(void);
    gxc_programs_load();
    s_callback = p->displayQueueCallback, s_callback_size = p->displayQueueCallbackDataSize;
    if (s_callback_size > sizeof s_show[0].data) return SCE_GXM_ERROR_INVALID_VALUE;
    s_show_max = p->displayQueueMaxPendingCount ? p->displayQueueMaxPendingCount : 1u;
    struct stat st;
    s_etc2 = stat("ux0:data/opensk/etc2.txt", &st) == 0;
    snprintf(s_shot_path, sizeof s_shot_path, "%s", getenv("KES_SHOT") ? getenv("KES_SHOT") : "/tmp/opensk.ppm");
    if (getenv("KES_SHOT")) signal(SIGUSR1, shot_signal);
    if (getenv("KES_CACHE")) mkdir(getenv("KES_CACHE"), 0755);
    s_q = (u32 *)malloc(Q_WORDS * 4u);
    if (!s_q) return SCE_GXM_ERROR_OUT_OF_MEMORY;
    sem_t up;
    sem_init(&up, 0, 0);
    s_running = 1;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 4u << 20);
    pthread_create(&s_thread, &at, kes_main, &up);
    while (sem_wait(&up)) {}
    if (s_running < 0) fflush(NULL), _exit(3); /* kes_gl.c has said why, the launcher shows it */
    pthread_create(&s_fence_thread, NULL, fence_main, NULL);
    pthread_create(&s_show_thread, NULL, show_main, NULL);
    pthread_t early;
    if (getenv("KES_CACHE") && kes_env("KES_AHEAD", 1) && !pthread_create(&early, NULL, early_main, NULL)) pthread_detach(early);
    P.fixed.depth_write = 1, P.fixed.st[0].rmask = P.fixed.st[0].wmask = P.fixed.st[1].rmask = P.fixed.st[1].wmask = 0xFF;
    const SceUID b = sceKernelAllocMemBlock("kes_uniforms", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, RING_BYTES, NULL);
    void *base = NULL;
    if (b < 0 || sceKernelGetMemBlockBase(b, &base) < 0) return SCE_GXM_ERROR_OUT_OF_MEMORY;
    s_ring = (u8 *)base, s_ring_addr = addr_of(base);
    printf("kes: %s textures\n", s_etc2 ? "ETC2" : "unpacked DXT");
    return 0;
}
int sceGxmTerminate(void) {
    if (!s_running) return 0;
    sceGxmFinish(NULL);
    pthread_mutex_lock(&s_lock);
    s_running = 0;
    pthread_cond_broadcast(&s_work), pthread_cond_broadcast(&s_fence_work), pthread_cond_broadcast(&s_done);
    pthread_mutex_unlock(&s_lock);
    pthread_join(s_thread, NULL), pthread_join(s_fence_thread, NULL), pthread_join(s_show_thread, NULL);
    return 0;
}

/* ---- memory ---- */
typedef struct BlockAsk { u32 size, block; int ok; } BlockAsk;
static void block_make(void *arg) {
    BlockAsk *a = (BlockAsk *)arg;
    const BufferStorage storage = buffer_storage();
    const GLbitfield f = GL_MAP_READ_BIT | GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT;
    Block *b = &s_block[a->block];
    if (s_watching) {
        void *m = mmap(NULL, a->size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        b->dirty = m == MAP_FAILED ? NULL : (u8 *)calloc(a->size / PIECE + 1u, 1);
        if (!b->dirty) { ERR("no memory block of %u KB\n", a->size >> 10); return; }
        glGenBuffers(1, &b->buf);
        b->used = 0, b->size = a->size, b->base = (u8 *)m, a->ok = 1;
        return;
    }
    while (glGetError()) {}
    glGenBuffers(1, &b->buf);
    glBindBuffer(GL_COPY_WRITE_BUFFER, b->buf);
    storage(GL_COPY_WRITE_BUFFER, a->size, NULL, f);
    u8 *p = (u8 *)glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, a->size, f);
    if (!p || glGetError()) {
        ERR("no memory block of %u KB\n", a->size >> 10);
        glDeleteBuffers(1, &b->buf);
        return;
    }
    memset(p, 0, a->size);
    b->size = a->size, b->base = p, a->ok = 1;
}
static void block_free(void *arg) {
    Block *b = &s_block[*(u32 *)arg];
    events_take();
    glFinish();
    glDeleteBuffers(1, &b->buf);
    const Block old = *b;
    if (s_watching) watch_lock();
    memset(b, 0, sizeof *b);
    if (s_watching) watch_unlock(), munmap(old.base, old.size), free(old.dirty);
    memset(G.ub, 0, sizeof G.ub);
    for (SceGxmVertexProgram *p = s_patcher.vp; p; p = p->next) memset(p->bound, 0, sizeof p->bound), p->elements = 0;
}
SceUID sceKernelAllocMemBlock(const char *name, SceKernelMemBlockType type, SceSize size, void *opt) {
    (void)type, (void)opt;
    if (!size || size >= 1u << 28 || !s_running) return SCE_GXM_ERROR_INVALID_VALUE;
    BlockAsk a = {(size + PIECE - 1u) & ~(PIECE - 1u), 1, 0};
    while (a.block <= BLOCKS && s_block[a.block].base) a.block++;
    if (a.block > BLOCKS) return SCE_GXM_ERROR_OUT_OF_MEMORY;
    call(block_make, &a);
    if (kes_env("KES_STATS", 0)) printf("kes: block %u '%s' %u KB%s\n", a.block, name, a.size >> 10, a.ok ? "" : " FAILED");
    return a.ok ? (SceUID)a.block : SCE_GXM_ERROR_OUT_OF_MEMORY;
}
int sceKernelFreeMemBlock(SceUID uid) {
    u32 i = (u32)uid;
    if (i < 1u || i > BLOCKS || !s_block[i].base) return SCE_GXM_ERROR_INVALID_VALUE;
    event(EV_FREE, i << 28, (i << 28) + s_block[i].size, NULL);
    call(block_free, &i);
    return 0;
}
int sceKernelGetMemBlockBase(SceUID uid, void **base) {
    if (uid < 1 || uid > (SceUID)BLOCKS || !s_block[uid].base) return SCE_GXM_ERROR_INVALID_VALUE;
    *base = s_block[uid].base;
    return 0;
}
int sceKernelGetFreeMemorySize(SceKernelFreeMemorySizeInfo *info) {
    u32 used = 0;
    for (u32 i = 1; i <= BLOCKS; i++) used += s_block[i].size;
    const u32 most = 192u << 20;
    info->size_user = info->size_cdram = info->size_phycont = (int)(used < most ? most - used : 0u);
    return 0;
}
int sceGxmMapMemory(void *base, SceSize size, unsigned int attr) { (void)size, (void)attr; return addr_of(base) ? 0 : SCE_GXM_ERROR_INVALID_POINTER; }
int sceGxmUnmapMemory(void *base) { (void)base; return 0; }
int sceGxmMapVertexUsseMemory(void *base, SceSize size, unsigned int *offset) { (void)base, (void)size, *offset = 0; return 0; }
int sceGxmUnmapVertexUsseMemory(void *base) { (void)base; return 0; }
int sceGxmMapFragmentUsseMemory(void *base, SceSize size, unsigned int *offset) { (void)base, (void)size, *offset = 0; return 0; }
int sceGxmUnmapFragmentUsseMemory(void *base) { (void)base; return 0; }

/* ---- context, waiting ---- */
int sceGxmCreateContext(const SceGxmContextParams *p, SceGxmContext **ctx) { (void)p, *ctx = &s_ctx; return 0; }
int sceGxmDestroyContext(SceGxmContext *ctx) { (void)ctx; return 0; }
static void finish(void *arg) { (void)arg, glFinish(); }
void sceGxmFinish(SceGxmContext *ctx) {
    (void)ctx;
    call(finish, NULL);
    pthread_mutex_lock(&s_lock);
    while (s_fence_r != s_fence_w) wait_done(20);
    pthread_mutex_unlock(&s_lock);
}
volatile unsigned int *sceGxmGetNotificationRegion(void) { return s_notify; }
int sceGxmNotificationWait(const SceGxmNotification *n) {
    const u64 t0 = kes_time_us();
    publish();
    pthread_mutex_lock(&s_lock);
    while (*n->address != n->value && s_running) {
        wait_done(20);
        if (kes_time_us() - t0 > 3000000u) { ERR("a frame is not done after 3 seconds\n"); break; }
    }
    pthread_mutex_unlock(&s_lock);
    kes_st.wait_us += (u32)(kes_time_us() - t0);
    return 0;
}
int sceGxmCreateRenderTarget(const SceGxmRenderTargetParams *p, SceGxmRenderTarget **rt) { static SceGxmRenderTarget one; (void)p, *rt = &one; return 0; }
int sceGxmDestroyRenderTarget(SceGxmRenderTarget *rt) { (void)rt; return 0; }
int sceGxmSyncObjectCreate(SceGxmSyncObject **s) { return (*s = (SceGxmSyncObject *)calloc(1, sizeof **s)) ? 0 : SCE_GXM_ERROR_OUT_OF_MEMORY; }
int sceGxmSyncObjectDestroy(SceGxmSyncObject *s) { free(s); return 0; }

int sceGxmDisplayQueueAddEntry(SceGxmSyncObject *old, SceGxmSyncObject *now, const void *data) {
    (void)old;
    publish();
    pthread_mutex_lock(&s_lock);
    while (s_show_w - s_show_r >= s_show_max && s_running) wait_done(20);
    memcpy(s_show[s_show_w & 7u].data, data, s_callback_size);
    s_show[s_show_w & 7u].ready = 0;
    s_show_w++;
    pthread_mutex_unlock(&s_lock);
    u32 *w = emit(OP_PRESENT, 5);
    w[0] = now->addr, w[1] = now->w, w[2] = now->h, w[3] = (u32)s_ring_at, w[4] = (u32)(s_ring_at >> 32);
    publish();
    return 0;
}
int sceGxmDisplayQueueFinish(void) {
    publish();
    pthread_mutex_lock(&s_lock);
    while (s_show_w != s_show_r && s_running) wait_done(20);
    pthread_mutex_unlock(&s_lock);
    return 0;
}
int sceGxmPadHeartbeat(const SceGxmColorSurface *s, SceGxmSyncObject *o) { (void)s, (void)o; return 0; }

/* ---- surfaces and scenes ---- */
int sceGxmColorSurfaceInit(SceGxmColorSurface *s, SceGxmColorFormat f, SceGxmColorSurfaceType t, SceGxmColorSurfaceScaleMode m,
                           SceGxmOutputRegisterSize r, unsigned int w, unsigned int h, unsigned int stride, void *data) {
    (void)m, (void)r;
    s->addr = addr_of(data), s->width = (u16)w, s->height = (u16)h, s->stride = (u16)stride, s->format = (u8)f, s->type = (u8)t;
    return s->addr ? 0 : SCE_GXM_ERROR_INVALID_POINTER;
}
int sceGxmDepthStencilSurfaceInit(SceGxmDepthStencilSurface *s, SceGxmDepthStencilFormat f, SceGxmDepthStencilSurfaceType t,
                                  unsigned int stride, void *depth, void *stencil) {
    (void)f, (void)t, (void)stride, (void)depth, (void)stencil;
    *s = (SceGxmDepthStencilSurface){.depth = 1.f, .valid = 1};
    return 0;
}
void sceGxmDepthStencilSurfaceSetBackgroundDepth(SceGxmDepthStencilSurface *s, float d) { s->depth = d; }
void sceGxmDepthStencilSurfaceSetBackgroundStencil(SceGxmDepthStencilSurface *s, unsigned char v) { s->stencil = v; }
void sceGxmDepthStencilSurfaceSetForceLoadMode(SceGxmDepthStencilSurface *s, SceGxmDepthStencilForceLoadMode m) { s->load = (u8)m; }
void sceGxmDepthStencilSurfaceSetForceStoreMode(SceGxmDepthStencilSurface *s, SceGxmDepthStencilForceStoreMode m) { s->store = (u8)m; }

int sceGxmBeginScene(SceGxmContext *ctx, unsigned int flags, const SceGxmRenderTarget *rt, const void *valid,
                     SceGxmSyncObject *vs, SceGxmSyncObject *fs, const SceGxmColorSurface *c, const SceGxmDepthStencilSurface *d) {
    (void)ctx, (void)flags, (void)rt, (void)valid, (void)vs;
    if (!c || !c->addr) return SCE_GXM_ERROR_INVALID_VALUE;
    if (fs) fs->addr = c->addr, fs->w = c->width, fs->h = c->height;
    u32 *w = emit(OP_BEGIN, 5);
    memcpy(w, c, sizeof *c);
    w[3] = (d ? 1u : 0u) | (d && d->store ? 2u : 0u);
    const float depth = d ? d->depth : 1.f;
    memcpy(w + 4, &depth, 4);
    P.vp = NULL, P.fp = NULL, P.vdef = P.fdef = 0;
    return 0;
}
int sceGxmEndScene(SceGxmContext *ctx, const SceGxmNotification *v, const SceGxmNotification *f) {
    (void)ctx, (void)v;
    emit(OP_END, 0);
    if (f) {
        u32 *w = emit(OP_NOTIFY, 5);
        put_ptr(w, (const void *)(uintptr_t)f->address), w[2] = f->value, w[3] = (u32)s_ring_at, w[4] = (u32)(s_ring_at >> 32);
    }
    publish();
    return 0;
}

void kes_world_done(void) { emit(OP_WORLD, 0); }

/* ---- drawing ---- */
void sceGxmSetVertexProgram(SceGxmContext *ctx, const SceGxmVertexProgram *p) { (void)ctx, P.vp = p, put_ptr(emit(OP_VP, 2), p); }
void sceGxmSetFragmentProgram(SceGxmContext *ctx, const SceGxmFragmentProgram *p) { (void)ctx, P.fp = p, put_ptr(emit(OP_FP, 2), p); }

static int ring_take(u32 bytes, void **p, u32 *addr) {
    if (!bytes) bytes = 16;
    u32 at = (u32)(s_ring_at % RING_BYTES);
    if (at + bytes > RING_BYTES) s_ring_at += RING_BYTES - at, at = 0;
    if (s_ring_at + bytes - __atomic_load_n(&s_ring_done, __ATOMIC_ACQUIRE) > RING_BYTES) {
        publish();
        const u64 t0 = kes_time_us();
        pthread_mutex_lock(&s_lock);
        while (s_ring_at + bytes - s_ring_done > RING_BYTES && kes_time_us() - t0 < 500000u) wait_done(10);
        const int stuck = s_ring_at + bytes - s_ring_done > RING_BYTES;
        pthread_mutex_unlock(&s_lock);
        if (stuck) { /* one frame uses all of it */
            sceGxmFinish(NULL);
            pthread_mutex_lock(&s_lock);
            s_ring_done = s_ring_at;
            pthread_mutex_unlock(&s_lock);
        }
    }
    *p = s_ring + at, *addr = s_ring_addr + at;
    s_ring_at += bytes;
    return 0;
}
int sceGxmReserveVertexDefaultUniformBuffer(SceGxmContext *ctx, void **p) { (void)ctx; return ring_take(P.vp ? P.vp->def_bytes : 0u, p, &P.vdef); }
int sceGxmReserveFragmentDefaultUniformBuffer(SceGxmContext *ctx, void **p) { (void)ctx; return ring_take(P.fp ? P.fp->def_bytes : 0u, p, &P.fdef); }

int sceGxmSetVertexStream(SceGxmContext *ctx, unsigned int i, const void *p) {
    (void)ctx;
    if (i > 3u) return SCE_GXM_ERROR_INVALID_VALUE;
    u32 *w = emit(OP_STREAM, 2);
    w[0] = i, w[1] = addr_of(p);
    return 0;
}
static int ub_set(u32 stage, u32 i, const void *p) {
    if (i > 1u) return SCE_GXM_ERROR_INVALID_VALUE;
    u32 *w = emit(OP_UB, 2);
    w[0] = stage << 4 | i, w[1] = addr_of(p);
    return 0;
}
int sceGxmSetVertexUniformBuffer(SceGxmContext *ctx, unsigned int i, const void *p) { (void)ctx; return ub_set(0, i, p); }
int sceGxmSetFragmentUniformBuffer(SceGxmContext *ctx, unsigned int i, const void *p) { (void)ctx; return ub_set(1, i, p); }
static int tex_set(u32 unit, const SceGxmTexture *t) {
    if (unit > 14u || !t) return SCE_GXM_ERROR_INVALID_VALUE;
    u32 *w = emit(OP_TEX, 5);
    w[0] = unit;
    memcpy(w + 1, t, sizeof *t);
    return 0;
}
int sceGxmSetVertexTexture(SceGxmContext *ctx, unsigned int i, const SceGxmTexture *t) { (void)ctx; return tex_set(i + 8u, t); }
int sceGxmSetFragmentTexture(SceGxmContext *ctx, unsigned int i, const SceGxmTexture *t) { (void)ctx; return i > 7u ? SCE_GXM_ERROR_INVALID_VALUE : tex_set(i, t); }

static int draw_put(const void *indices, u32 n, u32 instances) {
    if (!P.sent_known || memcmp(&P.fixed, &P.sent, sizeof P.sent)) {
        memcpy(emit(OP_STATE, sizeof P.fixed / 4u), &P.fixed, sizeof P.fixed);
        P.sent = P.fixed, P.sent_known = 1;
    }
    const u32 a = addr_of(indices);
    u32 *w = emit(OP_DRAW, 5);
    w[0] = a, w[1] = n, w[2] = instances, w[3] = P.vdef, w[4] = P.fdef;
    if (!(++P.draws & 31u) && !s_watching) publish();
    if (!a) {
        static int said;
        if (!said++) ERR("indices outside the GPU's memory\n");
        return SCE_GXM_ERROR_INVALID_POINTER;
    }
    return 0;
}
int sceGxmDraw(SceGxmContext *ctx, SceGxmPrimitiveType t, SceGxmIndexFormat f, const void *indices, unsigned int n) {
    (void)ctx, (void)t, (void)f;
    return draw_put(indices, n, 1);
}
int sceGxmDrawInstanced(SceGxmContext *ctx, SceGxmPrimitiveType t, SceGxmIndexFormat f, const void *indices, unsigned int n, unsigned int wrap) {
    (void)ctx, (void)t, (void)f;
    return wrap ? draw_put(indices, wrap, n / wrap) : SCE_GXM_ERROR_INVALID_VALUE;
}
void sceGxmSetViewport(SceGxmContext *ctx, float ox, float sx, float oy, float sy, float oz, float sz) {
    (void)ctx;
    const float v[6] = {ox, sx, oy, sy, oz, sz};
    memcpy(emit(OP_VIEWPORT, 6), v, sizeof v);
}
void sceGxmSetRegionClip(SceGxmContext *ctx, SceGxmRegionClipMode m, unsigned int x0, unsigned int y0, unsigned int x1, unsigned int y1) {
    (void)ctx;
    const int c[5] = {m == SCE_GXM_REGION_CLIP_OUTSIDE, (int)x0, (int)y0, (int)x1, (int)y1};
    memcpy(emit(OP_CLIP, 5), c, sizeof c);
}
void sceGxmSetCullMode(SceGxmContext *ctx, SceGxmCullMode m) { (void)ctx, P.fixed.cull = (u8)m; }
void sceGxmSetTwoSidedEnable(SceGxmContext *ctx, SceGxmTwoSidedMode m) { (void)ctx, P.fixed.two_sided = (u8)m; }
void sceGxmSetFrontDepthFunc(SceGxmContext *ctx, SceGxmDepthFunc f) { (void)ctx, P.fixed.depth_func = (u8)f; }
void sceGxmSetBackDepthFunc(SceGxmContext *ctx, SceGxmDepthFunc f) { (void)ctx, (void)f; } /* never another than the front's */
void sceGxmSetFrontDepthWriteEnable(SceGxmContext *ctx, SceGxmDepthWriteMode m) { (void)ctx, P.fixed.depth_write = (u8)m; }
void sceGxmSetBackDepthWriteEnable(SceGxmContext *ctx, SceGxmDepthWriteMode m) { (void)ctx, (void)m; }
void sceGxmSetFrontDepthBias(SceGxmContext *ctx, int factor, int units) { (void)ctx, P.fixed.bias = (signed char)factor, P.fixed.units = (signed char)units; }
void sceGxmSetFrontFragmentProgramEnable(SceGxmContext *ctx, SceGxmFragmentProgramMode m) { (void)ctx, P.fixed.off = m == SCE_GXM_FRAGMENT_PROGRAM_DISABLED; }
void sceGxmSetBackFragmentProgramEnable(SceGxmContext *ctx, SceGxmFragmentProgramMode m) { (void)ctx, (void)m; }
static void stencil_set(int i, u32 f, u32 fail, u32 zfail, u32 pass, u32 rmask, u32 wmask) {
    P.fixed.st[i].func = (u8)f, P.fixed.st[i].fail = (u8)fail, P.fixed.st[i].zfail = (u8)zfail, P.fixed.st[i].pass = (u8)pass;
    P.fixed.st[i].rmask = (u8)rmask, P.fixed.st[i].wmask = (u8)wmask;
}
void sceGxmSetFrontStencilFunc(SceGxmContext *ctx, SceGxmStencilFunc f, SceGxmStencilOp fail, SceGxmStencilOp zfail, SceGxmStencilOp pass, unsigned char rmask, unsigned char wmask) {
    (void)ctx, stencil_set(0, f, fail, zfail, pass, rmask, wmask);
}
void sceGxmSetBackStencilFunc(SceGxmContext *ctx, SceGxmStencilFunc f, SceGxmStencilOp fail, SceGxmStencilOp zfail, SceGxmStencilOp pass, unsigned char rmask, unsigned char wmask) {
    (void)ctx, stencil_set(1, f, fail, zfail, pass, rmask, wmask);
}
void sceGxmSetFrontStencilRef(SceGxmContext *ctx, unsigned int r) { (void)ctx, P.fixed.ref[0] = (u8)r; }
void sceGxmSetBackStencilRef(SceGxmContext *ctx, unsigned int r) { (void)ctx, P.fixed.ref[1] = (u8)r; }

/* ---- texture descriptors ---- */
static int tex_init(SceGxmTexture *t, const void *data, u32 f, u32 w, u32 h, u32 mips, u32 layout) {
    if (!mips) { /* as many as it can have: only asked for pictures with one */
        mips = 1;
    }
    if (f == SCE_GXM_TEXTURE_FORMAT_NONE || f >= KES_TEXTURE_FORMATS || !w || !h || w > 4096u || h > 4096u || mips > 13u) return SCE_GXM_ERROR_INVALID_VALUE;
    t->w[0] = addr_of(data);
    if (!t->w[0]) return SCE_GXM_ERROR_INVALID_POINTER;
    t->w[1] = f | layout << 5 | mips << 8 | 31u << TW_BIAS_SHIFT;
    t->w[2] = w | h << 16;
    t->w[3] = 1;
    if (f == SCE_GXM_TEXTURE_FORMAT_F16F16_00GR && layout != LAY_LINEAR) event(EV_IMAGE, t->w[0], t->w[0] + w * h * 4u, t);
    return 0;
}
int sceGxmTextureInitLinear(SceGxmTexture *t, const void *data, SceGxmTextureFormat f, unsigned int w, unsigned int h, unsigned int mips) { return tex_init(t, data, f, w, h, mips, LAY_LINEAR); }
int sceGxmTextureInitTiled(SceGxmTexture *t, const void *data, SceGxmTextureFormat f, unsigned int w, unsigned int h, unsigned int mips) { return tex_init(t, data, f, w, h, mips, LAY_TILED); }
int sceGxmTextureInitSwizzled(SceGxmTexture *t, const void *data, SceGxmTextureFormat f, unsigned int w, unsigned int h, unsigned int mips) { return tex_init(t, data, f, w, h, mips, LAY_SWIZZLED); }
int sceGxmTextureInitCube(SceGxmTexture *t, const void *data, SceGxmTextureFormat f, unsigned int w, unsigned int h, unsigned int mips) { return tex_init(t, data, f, w, h, mips, LAY_CUBE); }
static int tw_bit(SceGxmTexture *t, u32 bit, int on) { t->w[1] = on ? t->w[1] | bit : t->w[1] & ~bit; return 0; }
int sceGxmTextureSetMinFilter(SceGxmTexture *t, SceGxmTextureFilter f) { return tw_bit(t, TW_MIN, f == SCE_GXM_TEXTURE_FILTER_LINEAR); }
int sceGxmTextureSetMagFilter(SceGxmTexture *t, SceGxmTextureFilter f) { return tw_bit(t, TW_MAG, f == SCE_GXM_TEXTURE_FILTER_LINEAR); }
int sceGxmTextureSetMipFilter(SceGxmTexture *t, SceGxmTextureMipFilter f) { return tw_bit(t, TW_MIP, f == SCE_GXM_TEXTURE_MIP_FILTER_ENABLED); }
int sceGxmTextureSetMipmapCount(SceGxmTexture *t, unsigned int n) { t->w[1] = (t->w[1] & ~(15u << 8)) | (n ? n : 1u) << 8; return 0; }
int sceGxmTextureSetUAddrMode(SceGxmTexture *t, SceGxmTextureAddrMode m) { return tw_bit(t, TW_UCLAMP, m == SCE_GXM_TEXTURE_ADDR_CLAMP); }
int sceGxmTextureSetVAddrMode(SceGxmTexture *t, SceGxmTextureAddrMode m) { return tw_bit(t, TW_VCLAMP, m == SCE_GXM_TEXTURE_ADDR_CLAMP); }
int sceGxmTextureSetLodBias(SceGxmTexture *t, unsigned int b) { t->w[1] = (t->w[1] & 0x00FFFFFFu) | (b & 63u) << TW_BIAS_SHIFT; return 0; }
unsigned int sceGxmTextureGetLodBias(const SceGxmTexture *t) { return t->w[1] >> TW_BIAS_SHIFT & 63u; }

/* ---- the 2D engine: the renderer copies with the processor when it is told no ---- */
int sceGxmTransferCopy(uint32_t w, uint32_t h, uint32_t key, uint32_t keyMask, SceGxmTransferColorKeyMode km,
                       SceGxmTransferFormat sf, SceGxmTransferType st, const void *s, uint32_t sx, uint32_t sy, int32_t ss,
                       SceGxmTransferFormat df, SceGxmTransferType dt, void *d, uint32_t dx, uint32_t dy, int32_t ds,
                       SceGxmSyncObject *o, uint32_t flags, const SceGxmNotification *n) {
    (void)w, (void)h, (void)key, (void)keyMask, (void)km, (void)sf, (void)st, (void)s, (void)sx, (void)sy, (void)ss, (void)df, (void)dt, (void)d, (void)dx, (void)dy, (void)ds;
    (void)o, (void)flags, (void)n;
    return SCE_GXM_ERROR_INVALID_VALUE;
}
int sceGxmTransferDownscale(SceGxmTransferFormat sf, const void *s, unsigned int sx, unsigned int sy, unsigned int sw, unsigned int sh,
                            int ss, SceGxmTransferFormat df, void *d, unsigned int dx, unsigned int dy, int ds,
                            SceGxmSyncObject *o, unsigned int flags, const SceGxmNotification *n) {
    (void)sf, (void)s, (void)sx, (void)sy, (void)sw, (void)sh, (void)ss, (void)df, (void)d, (void)dx, (void)dy, (void)ds, (void)o, (void)flags, (void)n;
    return SCE_GXM_ERROR_INVALID_VALUE;
}
int sceGxmTransferFinish(void) { return 0; }

/* ---- the shader patcher ---- */
int sceGxmShaderPatcherCreate(const SceGxmShaderPatcherParams *p, SceGxmShaderPatcher **out) { (void)p, *out = &s_patcher; return 0; }
int sceGxmShaderPatcherDestroy(SceGxmShaderPatcher *sp) { (void)sp; return 0; }
int sceGxmShaderPatcherRegisterProgram(SceGxmShaderPatcher *sp, const SceGxmProgram *p, SceGxmShaderPatcherId *id) {
    (void)sp;
    u32 n;
    const OskShaderBlob *b = osk_shader_blobs(&n); /* in the order of kes_programs */
    for (u32 i = 0; i < n && i < 1024u; i++)
        if (b[i].data == (const void *)p) {
            s_registered[i].prog = (int)i, s_registered[i].gxp = p;
            *id = &s_registered[i];
            return 0;
        }
    return SCE_GXM_ERROR_INVALID_VALUE;
}
int sceGxmShaderPatcherUnregisterProgram(SceGxmShaderPatcher *sp, SceGxmShaderPatcherId id) { (void)sp, (void)id; return 0; }

int sceGxmShaderPatcherCreateVertexProgram(SceGxmShaderPatcher *sp, SceGxmShaderPatcherId id, const SceGxmVertexAttribute *a, unsigned int na,
                                           const SceGxmVertexStream *s, unsigned int ns, SceGxmVertexProgram **out) {
    static const struct { GLenum type; u8 norm; } k[] = {
        [SCE_GXM_ATTRIBUTE_FORMAT_U8] = {GL_UNSIGNED_BYTE, 0}, [SCE_GXM_ATTRIBUTE_FORMAT_U8N] = {GL_UNSIGNED_BYTE, 1}, [SCE_GXM_ATTRIBUTE_FORMAT_S8N] = {GL_BYTE, 1},
        [SCE_GXM_ATTRIBUTE_FORMAT_S16] = {GL_SHORT, 0}, [SCE_GXM_ATTRIBUTE_FORMAT_S16N] = {GL_SHORT, 1}, [SCE_GXM_ATTRIBUTE_FORMAT_U16N] = {GL_UNSIGNED_SHORT, 1},
        [SCE_GXM_ATTRIBUTE_FORMAT_F16] = {GL_HALF_FLOAT, 0}, [SCE_GXM_ATTRIBUTE_FORMAT_F32] = {GL_FLOAT, 0}};
    SceGxmVertexProgram q;
    memset(&q, 0, sizeof q);
    if (na > SCE_GXM_MAX_VERTEX_ATTRIBUTES || ns > 4u) return SCE_GXM_ERROR_INVALID_VALUE;
    q.prog = id->prog, q.nattr = na, q.nstream = ns, q.def_bytes = (sceGxmProgramGetDefaultUniformBufferSize(id->gxp) + 15u) & ~15u;
    for (u32 i = 0; i < na; i++)
        q.attr[i] = (Attr){(u8)(a[i].regIndex / 4u), (u8)a[i].streamIndex, a[i].componentCount, k[a[i].format].norm, a[i].offset, k[a[i].format].type};
    for (u32 i = 0; i < ns; i++) q.stride[i] = s[i].stride, q.instanced[i] = s[i].indexSource == SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT;
    for (SceGxmVertexProgram *p = sp->vp; p; p = p->next)
        if (p->prog == q.prog && p->nattr == na && p->nstream == ns && !memcmp(p->attr, q.attr, sizeof q.attr) && !memcmp(p->stride, q.stride, sizeof q.stride) &&
            !memcmp(p->instanced, q.instanced, sizeof q.instanced)) {
            *out = p;
            return 0;
        }
    SceGxmVertexProgram *p = (SceGxmVertexProgram *)malloc(sizeof *p);
    if (!p) return SCE_GXM_ERROR_OUT_OF_MEMORY;
    q.next = sp->vp;
    *p = q, sp->vp = p;
    *out = p;
    return 0;
}
int sceGxmShaderPatcherCreateFragmentProgram(SceGxmShaderPatcher *sp, SceGxmShaderPatcherId id, SceGxmOutputRegisterFormat f, SceGxmMultisampleMode m,
                                             const SceGxmBlendInfo *b, const SceGxmProgram *vp, SceGxmFragmentProgram **out) {
    (void)m, (void)vp;
    SceGxmFragmentProgram q;
    memset(&q, 0, sizeof q);
    q.prog = id->prog, q.def_bytes = (sceGxmProgramGetDefaultUniformBufferSize(id->gxp) + 15u) & ~15u, q.f16 = f == SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF2;
    if (b) q.blend = *b, q.has_blend = 1;
    for (SceGxmFragmentProgram *p = sp->fp; p; p = p->next)
        if (p->prog == q.prog && p->f16 == q.f16 && p->has_blend == q.has_blend && !memcmp(&p->blend, &q.blend, sizeof q.blend)) { *out = p; return 0; }
    SceGxmFragmentProgram *p = (SceGxmFragmentProgram *)malloc(sizeof *p);
    if (!p) return SCE_GXM_ERROR_OUT_OF_MEMORY;
    q.next = sp->fp;
    *p = q, sp->fp = p;
    *out = p;
    return 0;
}
int sceGxmShaderPatcherReleaseVertexProgram(SceGxmShaderPatcher *sp, SceGxmVertexProgram *p) { (void)sp, (void)p; return 0; } /* shared, and kept */
int sceGxmShaderPatcherReleaseFragmentProgram(SceGxmShaderPatcher *sp, SceGxmFragmentProgram *p) { (void)sp, (void)p; return 0; }
unsigned int sceGxmShaderPatcherGetVertexUsseMemAllocated(const SceGxmShaderPatcher *sp) { (void)sp; return 0; }
unsigned int sceGxmShaderPatcherGetFragmentUsseMemAllocated(const SceGxmShaderPatcher *sp) { (void)sp; return 0; }

/* ---- gxc_programs.c reports faults to these ---- */
int gxc_fault_new(int kind, u64 detail) { (void)kind, (void)detail; return 0; }
void gxc_fault_text(const char *fmt, ...) { (void)fmt; }

/* ---- numbers ---- */
KesStats kes_stats_take(void) {
    const KesStats s = kes_st;
    memset(&kes_st, 0, sizeof kes_st);
    return s;
}
u32 kes_texture_mb(void) { return s_tex_kb >> 10; }
