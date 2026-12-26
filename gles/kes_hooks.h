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
float kes_cull_lod(void); /* how much simpler things in the distance are, 1 to 5 */
float kes_shine_px(void); /* what is smaller mirrors nothing */
float kes_cull_px(void); /* what is smaller than this and far away is left out (gfx_governor.h) */
void kes_world_done(void); /* the world is drawn, now come the texts and menus (gxm_gles.c) */
void kes_still(const void *p, unsigned size); /* a mesh's indices, which stay as they are (gxm_gles.c) */
int kes_fps(void); /* pictures a second: 60, 40 or 30 (KES_FPS) */
/* The vertex program of an effect shader that follows the bones (cg2essl.py, skinned_effects); any other name as it is. */
const char *kes_skinned(const char *vname);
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