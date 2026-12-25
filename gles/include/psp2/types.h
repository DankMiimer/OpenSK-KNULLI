/* The few names of the Vita's system interface that OpenSK-Vita's renderer and main program use, declared for the layer in
 * this folder. Written for it, not taken from an SDK: the values of the constants are the layer's own wherever only the
 * layer reads them, so nothing built with these headers runs on a Vita. */
#ifndef KES_PSP2_TYPES_H
#define KES_PSP2_TYPES_H
#include <stddef.h>
#include <stdint.h>
typedef int SceUID;
typedef int SceBool;
typedef int SceMode;
typedef unsigned int SceSize;
typedef int SceSSize;
typedef unsigned int SceUInt32;
typedef uint64_t SceUInt64;
#endif
