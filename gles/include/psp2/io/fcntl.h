#ifndef KES_PSP2_FCNTL_H
#define KES_PSP2_FCNTL_H
#include <psp2/types.h>
enum { SCE_O_RDONLY = 1, SCE_O_WRONLY = 2, SCE_O_CREAT = 0x200, SCE_O_TRUNC = 0x400 };
SceUID sceIoOpen(const char *path, int flags, SceMode mode);
int sceIoClose(SceUID fd);
SceSSize sceIoRead(SceUID fd, void *buf, SceSize n);
SceSSize sceIoWrite(SceUID fd, const void *buf, SceSize n);
#endif
