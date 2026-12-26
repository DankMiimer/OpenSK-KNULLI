/* What stands between the program and the C library (CMake, -Wl,--wrap): starting with an old glibc, the engine's file names, and
 * reads into memory that is watched (kes_touch, gxm_gles.c). */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "kes.h"

/* ---- start: before 2.34 the C library left the constructors to the program, now the program leaves them to the library. This
 * hands them over in the old way, which every glibc takes. ---- */
typedef int Main(int, char **, char **);
typedef void Init(int, char **, char **);
extern int old_start(Main *, int, char **, Init *, void (*)(void), void (*)(void), void *);
__asm__(".symver old_start,__libc_start_main@GLIBC_2.17");
extern Init *__init_array_start[] __attribute__((visibility("hidden"))), *__init_array_end[] __attribute__((visibility("hidden")));
static void constructors(int argc, char **argv, char **env) {
    for (Init **f = __init_array_start; f < __init_array_end; f++) (*f)(argc, argv, env);
}
int __wrap___libc_start_main(Main *m, int argc, char **argv, Init *init, void (*fini)(void), void (*rtld_fini)(void), void *stack) {
    (void)init, (void)fini;
    return old_start(m, argc, argv, constructors, NULL, rtld_fini, stack);
}

/* ---- "ux0:data/opensk/NAME" is NAME in the folder KES_DATA (data): a colon is no letter for a FAT card's file names ---- */
static const char *path_of(const char *p, char *out, size_t cap) {
    static const char k_root[] = "ux0:data/opensk";
    const size_t n = sizeof k_root - 1u;
    if (!p || strncmp(p, k_root, n) || (p[n] && p[n] != '/')) return p;
    const char *dir = getenv("KES_DATA");
    return (size_t)snprintf(out, cap, "%s%s", dir && *dir ? dir : "data", p + n) < cap ? out : p;
}
#define PATH(p) char b_##p[1024]; p = path_of(p, b_##p, sizeof b_##p)

extern FILE *__real_fopen(const char *, const char *);
extern int __real_open(const char *, int, ...), __real_mkdir(const char *, mode_t), __real_rename(const char *, const char *);
extern int __real_unlink(const char *), __real_remove(const char *);
extern int __xstat(int, const char *, struct stat *), __fxstat(int, int, struct stat *); /* stat and fstat before 2.33 */

FILE *__wrap_fopen(const char *p, const char *mode) { PATH(p); return __real_fopen(p, mode); }
int __wrap_open(const char *p, int flags, ...) {
    PATH(p);
    va_list a;
    va_start(a, flags);
    const mode_t mode = flags & O_CREAT ? (mode_t)va_arg(a, int) : 0;
    va_end(a);
    return __real_open(p, flags, mode);
}
int __wrap_mkdir(const char *p, mode_t m) { if (!strcmp(p, "ux0:data")) return 0; PATH(p); return __real_mkdir(p, m); }
int __wrap_rename(const char *a, const char *b) { PATH(a); PATH(b); return __real_rename(a, b); }
int __wrap_unlink(const char *p) { PATH(p); return __real_unlink(p); }
int __wrap_remove(const char *p) { PATH(p); return __real_remove(p); }
int __wrap_stat(const char *p, struct stat *s) { PATH(p); return __xstat(0, p, s); }
int __wrap_fstat(int fd, struct stat *s) { return __fxstat(0, fd, s); }

/* ---- the system does not write into watched memory, it says EFAULT ---- */
extern ssize_t __real_pread(int, void *, size_t, off_t);
extern size_t __real_fread(void *, size_t, size_t, FILE *);
ssize_t __wrap_pread(int fd, void *p, size_t n, off_t at) {
    ssize_t r;
    do {
        const int watched = kes_touch(p, n);
        r = __real_pread(fd, p, n, at);
        if (r >= 0 || errno != EFAULT || !watched) return r;
    } while (1); /* watched again in the meantime */
}
size_t __wrap_fread(void *p, size_t size, size_t n, FILE *f) {
    if (!size || !n || !kes_touch(p, size * n)) return __real_fread(p, size, n, f);
    u8 part[16384];
    size_t got = 0, all = size * n;
    while (got < all) {
        const size_t want = all - got < sizeof part ? all - got : sizeof part, r = __real_fread(part, 1, want, f);
        memcpy((u8 *)p + got, part, r);
        got += r;
        if (r < want) break;
    }
    return got / size;
}