/* Included before everything (CMake, -include): the program is built with a new glibc and has to start with an old one (ArkOS has
 * 2.30). Newer versions of these functions are the same or a little faster; the first ones are in every glibc for ARM64. What did
 * not exist under its present name is in kes_compat.c. build_gles.sh checks the result. */
#ifndef KES_GLIBC_H
#define KES_GLIBC_H
#define KES_OLD_AS(f, name) __asm__(".symver " #f "," #name "@GLIBC_2.17");
#define KES_OLD(f) KES_OLD_AS(f, f)
KES_OLD(pthread_create) KES_OLD(pthread_join) KES_OLD(pthread_detach) KES_OLD(pthread_once) KES_OLD(pthread_attr_setstacksize)
KES_OLD(sem_init) KES_OLD(sem_destroy) KES_OLD(sem_post) KES_OLD(sem_wait)
KES_OLD(exp) KES_OLD(log) KES_OLD(pow) KES_OLD(expf) KES_OLD(logf) KES_OLD(powf) KES_OLD(hypotf) KES_OLD(fmod) KES_OLD(fmodf)
KES_OLD(dlopen) KES_OLD(dlsym) KES_OLD(dlerror)
KES_OLD_AS(__isoc23_strtol, strtol) KES_OLD_AS(__isoc23_strtoul, strtoul)
KES_OLD_AS(__isoc23_sscanf, __isoc99_sscanf) KES_OLD_AS(__isoc23_fscanf, __isoc99_fscanf)
#endif