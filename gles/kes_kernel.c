/* The few system calls OpenSK-Vita's renderer makes besides SceGxm and memory blocks. Its switch files
 * (ux0:data/opensk/NAME) are looked for in the folder KES_FILES names. */
#include "kes.h"

#include <fcntl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

u64 kes_time_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (u64)t.tv_sec * 1000000u + (u64)t.tv_nsec / 1000u;
}
int kes_env(const char *name, int def) {
    const char *e = getenv(name);
    return e && *e ? atoi(e) : def;
}

SceUInt64 sceKernelGetProcessTimeWide(void) {
    static u64 start;
    if (!start) start = kes_time_us() - 1000000u;
    return kes_time_us() - start;
}
int sceKernelGetThreadId(void) { return (int)syscall(SYS_gettid); }

int sceClibPrintf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    const int n = vprintf(fmt, ap);
    va_end(ap);
    return n;
}

/* The end of the program. The threads are in the middle of something: nothing is taken down, the system does that. */
int sceKernelExitProcess(int res) {
    extern void osk_platform_shutdown(void);
    usleep(300000); /* a save being written */
    osk_platform_shutdown();
    fflush(NULL);
    _exit(res);
}

#define NO_FILE ((int)0x80010002)
static FILE *s_file[16];

static FILE *file_open(const char *path, const char *mode) {
    static const char k_root[] = "ux0:data/opensk/";
    const char *dir = getenv("KES_FILES");
    if (strncmp(path, k_root, sizeof k_root - 1u)) return NULL;
    char p[512];
    snprintf(p, sizeof p, "%s/%s", dir && *dir ? dir : "ux0:data/opensk", path + sizeof k_root - 1u);
    return fopen(p, mode);
}
SceUID sceIoOpen(const char *path, int flags, SceMode mode) {
    (void)mode;
    for (int i = 0; i < 16; i++)
        if (!s_file[i]) return (s_file[i] = file_open(path, flags & SCE_O_WRONLY ? "wb" : "rb")) ? i + 1 : NO_FILE;
    return NO_FILE;
}
int sceIoClose(SceUID fd) {
    if (fd < 1 || fd > 16 || !s_file[fd - 1]) return NO_FILE;
    fclose(s_file[fd - 1]);
    s_file[fd - 1] = NULL;
    return 0;
}
SceSSize sceIoRead(SceUID fd, void *buf, SceSize n) {
    return fd < 1 || fd > 16 || !s_file[fd - 1] ? NO_FILE : (SceSSize)fread(buf, 1, n, s_file[fd - 1]);
}
SceSSize sceIoWrite(SceUID fd, const void *buf, SceSize n) {
    return fd < 1 || fd > 16 || !s_file[fd - 1] ? NO_FILE : (SceSSize)fwrite(buf, 1, n, s_file[fd - 1]);
}
int sceIoGetstat(const char *path, SceIoStat *st) {
    FILE *f = file_open(path, "rb");
    if (!f) return NO_FILE;
    memset(st, 0, sizeof *st);
    fseek(f, 0, SEEK_END);
    st->st_size = ftell(f);
    fclose(f);
    return 0;
}

void osk_usb_link_start(void) {} /* app/vita/usblink.c: test runs over a Vita's cable */
