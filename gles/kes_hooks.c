/* See kes_hooks.h. */
#include "gfx/vita/gfx_internal.h"

#include "kes.h"

#include <stdio.h>
#include <stdlib.h>

u32 kes_hook_range_alloc(GfxRange *r, u32 size, u32 align, u32 *offset);
void kes_hook_range_free(GfxRange *r, u32 node);

const char *kes_detail(void) { /* what the engine leaves out to be in time (gfx_governor.h) */
    static char s[80];
    const OskGovStats *g = &g_gfx_extra.gov;
    snprintf(s, sizeof s, "%u of %u draws left out, under %.0f px, LOD x%.1f", g->culled_draws, g->draws, (double)g->cull_px, (double)g->lod_mult);
    return s;
}

float kes_cull_px(void) { return g_gfx_extra.gov.cull_px; }
float kes_cull_lod(void) { return g_gfx_extra.gov.lod_mult; }
float kes_shine_px(void) { const float px = 2.5f * kes_cull_px(); return px > 3.f ? px : 3.f; } /* 3: the engine's own limit */

const char *kes_skinned(const char *vname) {
    static const char *const k[][2] = {{"effect_v", "effect_skin_v"}, {"effect2_v", "effect2_skin_v"}, {"effect2_add_v", "effect2_add_skin_v"},
                                       {"effect2_fit_v", "effect2_fit_skin_v"}, {"effect2_pal_v", "effect2_pal_skin_v"}};
    if (!strncmp(vname, "effect", 6))
        for (unsigned i = 0; i < sizeof k / sizeof *k; i++)
            if (!strcmp(vname, k[i][0])) return k[i][1];
    return vname;
}

/* KES_BANDS="600,1500,4000": where the bands of kes_band end, at most 7; 0: none, the Vita's order */
static float s_band[8];
static int s_bands = -1;
int kes_bands(void) {
    if (s_bands >= 0) return s_bands;
    const char *p = getenv("KES_BANDS");
    if (!p || !*p) p = "800,3000";
    int n = 0;
    while (n < 7 && *p) {
        char *end;
        const float d = strtof(p, &end);
        if (end == p || d <= 0.f) break;
        s_band[n++] = d;
        p = *end ? end + 1 : end;
    }
    return s_bands = n;
}
unsigned kes_band(float distance) {
    unsigned b = 0;
    while (b < (unsigned)s_bands && distance >= s_band[b]) b++;
    return b;
}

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
