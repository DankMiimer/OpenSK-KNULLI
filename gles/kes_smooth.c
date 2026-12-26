/* What is there time for? Two things can be had for less of the graphics chip's time: the world drawn with fewer pixels and made
 * larger (70 % of the width and height save two to three milliseconds a picture on a Mali-G31), and edges that are not smooth (four
 * samples a pixel: one and a half to two). Fewer pixels are hardly seen on screens as small as these, jagged edges are. So where the
 * chip does not keep up, one after the other: the world at 80 %, tiny things in the distance left out, the world at 70 %, larger
 * things left out, and last of all the smooth edges. Where there is time it all comes back, the other way round.
 *
 * Too much is when pictures come late (late_note, gxm_gles.c) and the chip is busy. How busy says little about how much more fits in:
 * with a turn to keep, a picture's triangles and its pixels are worked on one after the other, with more to do the next one's
 * triangles overlap with them, so the time measured comes near the whole turn long before pictures are late. So things come back on
 * trial, and wait twice as long after each time that went wrong. The time is that at the chip's highest clock: with little to do it
 * runs slower.
 *
 * And where nothing is left to give and there still are fewer than 34 pictures a second, now one refresh late and now two, there are 30,
 * always two refreshes each, which looks smoother. After a while the next place that is loaded has another try at 40. */
#include "kes.h"
#include "kes_hooks.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* of a picture's turn */
#define BUSY 0.88f  /* below, it is not the chip that is late */
#define MORE 0.975f /* up to here things that were left out come back */
#define ROOM 0.985f /* up to here the smooth edges are tried again */
#define SIZE 0.92f  /* and up to here a larger world */
#define TINY 16.f   /* pixels */
#define WAIT 4000000u
#define WAIT_MOST 64000000u /* each time they turned out to be too much soon after, it waits twice as long */

static int s_clock = -1;
static float s_top;

static void clock_open(void) {
    DIR *d = opendir("/sys/class/devfreq");
    const struct dirent *e;
    while (d && s_clock < 0 && (e = readdir(d))) {
        if (!strstr(e->d_name, "gpu") && !strstr(e->d_name, "mali")) continue;
        char path[400], text[512];
        snprintf(path, sizeof path, "/sys/class/devfreq/%s/available_frequencies", e->d_name);
        FILE *f = fopen(path, "r");
        if (f && fgets(text, sizeof text, f))
            for (char *p = text, *q;; p = q) {
                const double v = strtod(p, &q);
                if (q == p) break;
                if (v > s_top) s_top = (float)v;
            }
        if (f) fclose(f);
        snprintf(path, sizeof path, "/sys/class/devfreq/%s/cur_freq", e->d_name);
        if (s_top > 0.f) s_clock = open(path, O_RDONLY | O_CLOEXEC);
    }
    if (d) closedir(d);
}
static float clock_share(void) { /* of the highest one; 1 where nobody says */
    char text[32];
    const ssize_t n = s_clock < 0 ? 0 : pread(s_clock, text, sizeof text - 1, 0);
    if (n <= 0) return 1.f;
    text[n] = 0;
    const float k = (float)atof(text) / s_top;
    return k > 0.05f && k < 1.f ? k : 1.f;
}

#define SLOW 34.f
/* once a picture; spent: nothing is left to leave out. Returns the pace there should be, 0: as it is. */
static int pace(u64 now, int gap, int spent) {
    static int on = -1, bad;
    static u32 n, out;
    static u64 from, since, wait = 60000000u;
    if (on < 0) on = !kes_env("KES_FPS", 0);
    if (!on) return 0;
    if (gap) {
        n = out = 0, bad = 0, from = now;
        if (kes_fps() != 30 || now - since < wait) return 0;
        if (wait < 1920000000u) wait *= 2u;
        return 40;
    }
    n++, out += spent != 0;
    if (now - from < 4000000u) return 0;
    const float fps = (float)n * 1e6f / (float)(now - from);
    bad = kes_fps() == 40 && fps < SLOW && out > n / 2u ? bad + 1 : 0;
    n = out = 0, from = now;
    if (bad < 4) return 0;
    bad = 0, since = now;
    return 30;
}

static const u8 k_size[] = {100, 80, 70}; /* percent of the width and the height */
#define SMALL 1 /* 80 %: so far before anything is left out */
int kes_size(u32 i) { return i < sizeof k_size ? k_size[i] : 0; }

/* once a picture; gpu: microseconds the graphics chip has worked so far; late: pictures do not keep their turn */
KesLook kes_smooth(u32 gpu, u64 now, int late, int edges, int sizes) {
    static int on = 1, at, least, ready, hold;
    static u32 before, n, tries;
    static u64 last, since, until;
    static u32 wait = WAIT;
    static float share, sum, mean;
    if (!ready) {
        ready = 1, clock_open();
        const int percent = kes_env("KES_LEAST", 70);
        while (least < (int)sizeof k_size - 1 && k_size[least + 1] >= percent) least++;
        at = SMALL < least ? SMALL : least; /* most places need it */
    }
    const float turn = 1e6f / (float)kes_fps(), took = (float)(gpu - before), px = kes_cull_px();
    const int gap = now - last > 100000u; /* a place was loaded */
    static int spent; /* the last time it was late nothing could be done about it */
    KesLook l = {on, k_size[at], 0, hold, pace(now, gap, spent)};
    before = gpu, last = now;
    if (l.fps) until = 0, since = 0, wait = WAIT; /* another measure of what there is time for */
    if (gap) { /* another place, another chance */
        if (sizes && at < SMALL) at = SMALL < least ? SMALL : least, l.size = k_size[at];
        n = 0, sum = 0.f, wait = WAIT, until = 0, tries = 0, spent = 0;
        return l;
    }
    if (n % 8u == 0) share = clock_share();
    sum += took * share, n++;
    if (n >= 16u || !mean) mean = sum / (float)n;
    if (late) {
        const int most = sizes ? least : 0, small = SMALL < most ? SMALL : most;
        const int again = since && now - since < 30000000u; /* more was tried here not long ago */
        const int all = px > 41.f && kes_cull_lod() > 4.5f; /* the engine leaves out as much as it ever does (gfx_governor.h) */
        n = 0, sum = 0.f, l.hold = hold = 1;
        spent = all && (mean < turn * BUSY || (at >= most && !(edges && on)));
        if (mean < turn * BUSY) { l.less = 1; return l; }
        if (at < small) at++;
        else if (!all && tries < (at < most ? 4u : 12u) && (px < TINY || at >= most)) { tries++, l.less = 1; return l; }
        else if (at < most) at++;
        else if (edges && on) on = 0;
        else return l;
        tries = 0, wait = again ? (wait < WAIT_MOST ? wait * 2u : WAIT_MOST) : WAIT;
        until = now + wait, since = 0;
    } else if (n >= 80u) {
        n = 0, sum = 0.f, tries = 0, spent = 0;
        l.hold = hold = mean > turn * MORE || (edges && !on);
        if (now < until) return l;
        if (edges && !on && mean < turn * ROOM) on = 1;
        else if (sizes && at && mean < turn * SIZE && px <= TINY + 1.f) at--;
        else return l;
        since = now;
    }
    l.smooth = on, l.size = k_size[at];
    return l;
}
