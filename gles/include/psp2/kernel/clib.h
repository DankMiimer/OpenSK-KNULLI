#ifndef KES_PSP2_CLIB_H
#define KES_PSP2_CLIB_H
#include <psp2/types.h>
int sceClibPrintf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#endif
