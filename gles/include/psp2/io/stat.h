#ifndef KES_PSP2_STAT_H
#define KES_PSP2_STAT_H
#include <psp2/types.h>
typedef struct SceIoStat { long long st_size; } SceIoStat;
int sceIoGetstat(const char *path, SceIoStat *st);
#endif
