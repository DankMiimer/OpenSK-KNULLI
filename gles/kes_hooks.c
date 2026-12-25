/* See kes_hooks.h. */
#include "gfx/vita/gfx_internal.h"

#include "kes.h"

u32 kes_hook_range_alloc(GfxRange *r, u32 size, u32 align, u32 *offset);
void kes_hook_range_free(GfxRange *r, u32 node);

static u8 *range_base(const GfxRange *r) {
    for (u32 i = 0; i < GFX_POOL_COUNT; i++)
        if (r == &g_gfx.pool[i].range) return g_gfx.pool[i].base;
    return NULL; /* the renderer's own arenas */
}

u32 kes_hook_range_alloc(GfxRange *r, u32 size, u32 align, u32 *offset) {
    const u32 node = gfx_range_alloc(r, size, align, offset);
    u8 *base = node != GFX_NONE ? range_base(r) : NULL;
    if (base) kes_note_alloc(base + *offset, size);
    return node;
}

void kes_hook_range_free(GfxRange *r, u32 node) {
    u8 *base = node != GFX_NONE && node < r->node_cap && r->nodes[node].used == 1u ? range_base(r) : NULL;
    if (base) kes_note_free(base + r->nodes[node].offset, r->nodes[node].size);
    gfx_range_free(r, node);
}
