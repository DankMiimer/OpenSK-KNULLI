/* Included before everything else in the renderer's sources (CMake, -include), like upstream's gxc_hooks.h: tells the layer
 * which pieces of GPU memory are given back, when the CPU copies into memory that may hold a texture, and which textures hold
 * DXT blocks although the paks were rewritten as ETC2 (the interface's own pictures). */
#ifndef KES_HOOKS_H
#define KES_HOOKS_H
#include <string.h>
/* The Vita's chip shades only what is seen in the end, in whatever order it comes, so the engine sorts solid things by material.
 * These chips shade what is nearest so far: the same order within bands of distance, the nearest band first (screen.py). */
int kes_bands(void);
unsigned kes_band(float distance);
int kes_late(void); /* gxm_gles.c */
#define gfx_range_alloc kes_hook_range_alloc
#define gfx_range_free kes_hook_range_free
#ifdef KES_WATCH_COPIES
#include "gfx/vita/gfx_internal.h"
void *kes_memcpy(void *d, const void *s, size_t n);
void kes_real_bc(const void *p);
#undef memcpy
#define memcpy kes_memcpy
#define gfx_texture_create_raw(p, f, ...) (kes_real_bc((f) == SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR ? (p) : NULL), gfx_texture_create_raw(p, f, __VA_ARGS__))
#endif
#endif