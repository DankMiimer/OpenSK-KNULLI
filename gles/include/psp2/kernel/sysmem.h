#ifndef KES_PSP2_SYSMEM_H
#define KES_PSP2_SYSMEM_H
#include <psp2/types.h>
typedef enum SceKernelMemBlockType {
    SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE = 1,
    SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,
    SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW,
} SceKernelMemBlockType;
typedef struct SceKernelFreeMemorySizeInfo {
    int size, size_user, size_cdram, size_phycont;
} SceKernelFreeMemorySizeInfo;
SceUID sceKernelAllocMemBlock(const char *name, SceKernelMemBlockType type, SceSize size, void *opt);
int sceKernelFreeMemBlock(SceUID uid);
int sceKernelGetMemBlockBase(SceUID uid, void **base);
int sceKernelGetFreeMemorySize(SceKernelFreeMemorySizeInfo *info);
#endif
