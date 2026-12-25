#ifndef KES_PSP2_PROCESSMGR_H
#define KES_PSP2_PROCESSMGR_H
#include <psp2/types.h>
SceUInt64 sceKernelGetProcessTimeWide(void); /* microseconds */
int sceKernelExitProcess(int code);
#endif
