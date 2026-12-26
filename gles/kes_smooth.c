/* Is there time for smooth edges? Four samples a pixel cost these graphics chips about two milliseconds of a picture. Most
 * places have them to spare; in the heaviest ones the game would fall behind instead. So the edges are smooth as long as the
 * graphics chip keeps up. Where it does not, tiny things in the distance go first, then the smooth edges, and only then more.
 *
 * What counts is the time a picture would take at the chip's highest clock: with little to do it runs slower and takes longer. */
#include "kes.h"
#include "kes_hooks.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FULL 0.965f /* of a picture's turn: from here on it does not last */
#define ROOM 0.87f  /* up to here the smooth edges fit in, too */
#define TINY 16.f     /* pixels */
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

/* once a picture; gpu: microseconds the graphics chip has worked so far */
int kes_smooth(u32 gpu, u64 now) {
    static int on = 1, ready;
    static u32 before, n, tries;
    static u64 last, since, until;
    static u32 wait = WAIT;
    static float share, sum;
    if (!ready) ready = 1, clock_open();
    const float turn = 1e6f / (float)kes_fps(), took = (float)(gpu - before);
    const int gap = now - last > 100000u; /* a place was loaded */
    before = gpu, last = now;
    if (gap) { n = 0, sum = 0.f, wait = WAIT, until = 0; return on; } /* another place, another chance */
    if (n % 8u == 0) share = clock_share();
    sum += took * share;
    if (++n < (on ? 40u : 80u)) return on;
    const float mean = sum / (float)n;
    n = 0, sum = 0.f;
    if (on && mean > turn * FULL && kes_cull_px() < TINY && tries++ < 8u) return 2;
    if (mean < turn * (FULL - 0.02f)) tries = 0;
    if (on && mean > turn * FULL) {
        wait = now - since < 30000000u ? (wait < WAIT_MOST ? wait * 2u : WAIT_MOST) : WAIT;
        on = 0, until = now + wait, tries = 0;
    } else if (!on && mean < turn * ROOM && now >= until) on = 1, since = now;
    return on;
}