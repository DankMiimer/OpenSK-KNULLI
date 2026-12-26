/* See kes_vsync.h. The kernel's DRM drivers tell the time of a refresh. Allwinner's display driver, where FBIO_WAITFORVSYNC returns at
 * once, only counts its interrupts, so the count is watched around the time the next one is due. Both a few times a minute: in
 * between the time is worked out, as a screen's clock and the processor's do not drift apart by more than some microseconds. */
#include "kes_vsync.h"
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

int kes_env(const char *name, int otherwise);
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static double s_zero, s_every = 1e6 / 60.; /* the time of refresh 0, microseconds */
static const char *s_from = "nothing";
static int s_fd = -1, s_pipe;

static double now_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e6 + (double)t.tv_nsec * 1e-3;
}
static void rest(double us) {
    if (us > 0) usleep((useconds_t)us);
}

/* ---- a refresh: its time and its number ---- */
typedef int (*Look)(double *at, uint32_t *n, double due);

union Vblank { /* drm_wait_vblank */
    struct { uint32_t type, sequence; unsigned long signal; } ask;
    struct { uint32_t type, sequence; long sec, usec; } told;
};
static int look_drm(double *at, uint32_t *n, double due) {
    (void)due;
    union Vblank v = {.ask = {.type = 1u | ((uint32_t)s_pipe << 1 & 0x3Eu), .sequence = 1}}; /* the next one */
    if (ioctl(s_fd, _IOWR('d', 0x3A, union Vblank), &v)) return -1;
    *at = (double)v.told.sec * 1e6 + (double)v.told.usec, *n = v.told.sequence;
    return fabs(now_us() - *at) < 1e6 ? 0 : -1; /* another clock */
}
static int count(uint32_t *n) {
    char b[2048];
    const ssize_t k = pread(s_fd, b, sizeof b - 1, 0);
    if (k <= 0) return -1;
    b[k] = 0;
    const char *p = strstr(b, "irq:");
    if (!p) return -1;
    *n = (uint32_t)strtoul(p + 4, NULL, 10);
    return 0;
}
static int look_disp(double *at, uint32_t *n, double due) {
    uint32_t was, is;
    if (due > 0) rest(due - 800. - now_us());
    const double end = now_us() + 40000.;
    double t0 = now_us(), t1;
    for (int i = count(&was); !i && t0 < end; t0 = t1, was = is) {
        rest(40);
        if (count(&is)) return -1;
        t1 = now_us();
        if (is != was) { *at = 0.5 * (t0 + t1), *n = is; return is - was == 1u ? 0 : 1; }
    }
    return -1;
}

static void *watch(void *arg) {
    const Look look = (Look)arg;
    double at0 = 0, at, due = 0;
    uint32_t n0 = 0, n;
    for (int looks = 0, lost = 0; lost < 50;) {
        const int r = look(&at, &n, due);
        if (r) { lost += r < 0, looks = 0, due = 0, usleep(r < 0 ? 200000 : 5000); continue; } /* asleep, the screen off */
        lost = 0;
        double every = s_every;
        if (looks) {
            every = (at - at0) / (double)(n - n0);
            if (n == n0 || every < 5000. || every > 45000. || (looks > 2 && fabs(every - s_every) > 60.)) { looks = 0; continue; }
        }
        if (!looks++) at0 = at, n0 = n;
        pthread_mutex_lock(&s_lock);
        const double k = floor((at - s_zero) / s_every + 0.5); /* the numbers go on */
        s_zero = at - k * every, s_every = every;
        pthread_mutex_unlock(&s_lock);
        const double wait = looks < 6 ? 200000. : 3000000.;
        due = at + every * ceil(wait / every);
        rest(wait - 2. * every);
    }
    return NULL;
}

void kes_vsync_start(int hz) {
    Look look = NULL;
    double at;
    uint32_t n;
    s_zero = now_us();
    if (hz >= 24 && hz <= 240 && hz != 59) s_every = 1e6 / hz; /* until it is known better */
    const int pipe = kes_env("KES_PIPE", -1);
    if (!kes_env("KES_REFRESH", 1)) return;
    char name[32];
    for (int i = 0; i < 3 && !look; i++) {
        snprintf(name, sizeof name, "/dev/dri/card%d", i);
        if ((s_fd = open(name, O_RDWR | O_CLOEXEC)) < 0) continue;
        for (s_pipe = pipe < 0 ? 0 : pipe; !look && s_pipe < (pipe < 0 ? 4 : pipe + 1); s_pipe++) /* one that is on */
            if (!look_drm(&at, &n, 0)) { look = look_drm, s_from = "DRM"; break; }
        if (!look) close(s_fd);
    }
    if (!look && (s_fd = open("/sys/class/disp/disp/attr/sys", O_RDONLY | O_CLOEXEC)) >= 0) {
        if (!look_disp(&at, &n, 0)) look = look_disp, s_from = "the display's interrupts";
        else close(s_fd);
    }
    pthread_t t;
    if (look && !pthread_create(&t, NULL, watch, (void *)look)) pthread_detach(t);
    printf("kes: %s tells when the screen refreshes\n", s_from);
}
int64_t kes_vsync_at(uint64_t us) {
    pthread_mutex_lock(&s_lock);
    const double n = floor(((double)us - s_zero) / s_every);
    pthread_mutex_unlock(&s_lock);
    return (int64_t)n;
}
uint64_t kes_vsync_time(int64_t n) {
    pthread_mutex_lock(&s_lock);
    const double t = s_zero + (double)n * s_every;
    pthread_mutex_unlock(&s_lock);
    return (uint64_t)t;
}
float kes_vsync_every(void) { return (float)s_every; }
const char *kes_vsync_from(void) { return s_from; }