#ifndef KES_PSP2_DISPLAY_H
#define KES_PSP2_DISPLAY_H
#include <psp2/types.h>
typedef struct SceDisplayFrameBuf {
    SceSize size;
    void *base;
    unsigned int pitch, pixelformat, width, height;
} SceDisplayFrameBuf;
enum { SCE_DISPLAY_PIXELFORMAT_A8B8G8R8 = 0 };
typedef enum SceDisplaySetBufSync { SCE_DISPLAY_SETBUF_NEXTFRAME = 1 } SceDisplaySetBufSync;
int sceDisplaySetFrameBuf(const SceDisplayFrameBuf *fb, SceDisplaySetBufSync sync);
int sceDisplayWaitSetFrameBufMulti(unsigned int vblanks);
int sceDisplayGetVcount(void);
#endif
