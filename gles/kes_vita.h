/* Included before everything else in the engine's sources (CMake, -include): the Vita's code paths on 64-bit Linux. The engine
 * reads its files at "ux0:data/opensk/", which is a folder of that name below the one the program is started in. */
#ifndef KES_VITA_H
#define KES_VITA_H
#include "common/draw.h" /* checks a structure's size on the Vita, where pointers are smaller */
#define __vita__ 1
#endif
