#!/usr/bin/env python3
"""The Vita's screen is 16 : 9 and the engine knows no other shape. This writes copies of the few files where that shows, for a picture
of any size (data/quality.txt: res=720x480): the renderer's table of sizes, the camera, what is measured in screens, and the interface,
which keeps its proportions and moves to the edges (kes_screen.h). A few lines suit the engine to the graphics chips of these
handhelds instead (kes_hooks.h); they are marked. Every line it changes has to be there exactly as often as said."""
import argparse
import pathlib

RATIO = "(960.f / 544.f)"
FILES = {
    "app/quality.c": [
        ("void osk_quality_snap_res(u32 *w, u32 *h) {\n", "void osk_quality_snap_res(u32 *w, u32 *h) {\n    if (kes_size_take(*w, *h)) return;\n", 1),
        ("        q->pacing = OSK_QUALITY_PACING_VBLANK;\n        q->vblank_interval = 1;\n        q->frame_budget_ms = 16.7f;\n        q->frame_dt = 1.f / 60.f;\n", # KES_FPS
         "        q->pacing = kes_fps() < 60 ? OSK_QUALITY_PACING_40 : OSK_QUALITY_PACING_VBLANK;\n        q->vblank_interval = 1;\n"
         "        q->frame_budget_ms = 1000.f / (f32)kes_fps();\n        q->frame_dt = 1.f / (f32)kes_fps();\n", 1),
        ("        q->grass_radius = 864.f;", "        q->grass_radius = 2600.f;\n        q->grass_far_density = 0.45f;", 1), # three times as far
    ],
    "grass/grass.c": [
        ("#define G_MAX_CHUNKS 48\n", "#define G_MAX_CHUNKS 64\n", 1),
        ("    c->density_lod_distance = 384.f;\n", "    c->density_lod_distance = 1100.f;\n", 1),
        ("    c->max_chunks = 48;\n", "    c->max_chunks = 64;\n", 1),
        ("static void chunk_builds(u32 slice_us) {\n", "static void chunk_builds(u32 slice_us) {\n    u8 tried[G_MAX_CHUNKS] = {0};\n", 1),
        ("static void select_chunks(const f32 cam[3]) {\n", "static f32 s_cam[3];\nstatic void select_chunks(const f32 cam[3]) {\n    memcpy(s_cam, cam, sizeof s_cam);\n", 1),
        ("    for (u32 i = 0; i < G_MAX_CHUNKS && builds < G.cfg.max_builds_per_frame; i++) {\n        Chunk *c = &G.ch[i];\n        if (!c->used || c->built) continue;\n", # the nearest first
         "    while (builds < G.cfg.max_builds_per_frame) {\n        Chunk *c = NULL;\n        f32 best = 0.f;\n        for (u32 i = 0; i < G_MAX_CHUNKS; i++) {\n"
         "            if (tried[i] || !G.ch[i].used || G.ch[i].built) continue;\n            const f32 d = chunk_dist(&G.ch[i], s_cam);\n            if (!c || d < best) c = &G.ch[i], best = d;\n        }\n"
         "        if (!c) break;\n        tried[c - G.ch] = 1;\n", 1),
    ],
    "app/app.c": [ # every core is the game's here: what is hidden behind walls and hills is found out on one of them, and not drawn
        ("            const int open = osk_core3_probe(why, sizeof why);\n", "            const int open = 1;\n            snprintf(why, sizeof why, \"any of the processor's\");\n", 1),
        ("            if (open) cores = OSK_CORE_3;\n", "            if (open) cores = OSK_CORE_2;\n", 1),
    ],
    "app/app_chargen.c": [ # what the converter leaves out of what can be worn (tools/extras.sh)
        ('    mount_opt(data_root, "chargen_tex.osk");\n', '    mount_opt(data_root, "chargen_tex.osk");\n    mount_opt(data_root, "worn.osk");\n    mount_opt(data_root, "worn_tex.osk");\n', 1),
    ],
    "gfx/vita/gfx_gxm.c": [
        ("static const u16 k_res[GFX_RES_COUNT][2]", "static u16 k_res[GFX_RES_COUNT][2]", 1),
        ("static u32 res_index(u32 w, u32 h) {\n", "static u32 res_index(u32 w, u32 h) {\n    if (kes_size_is(w, h)) { k_res[3][0] = (u16)w, k_res[3][1] = (u16)h; return 3; }\n", 1),
        # not the shape: pictures stay on the GPU, the light of one is read from a buffer (kes_light)
        (" || (!busy && (d->frame & 1u))) return;\n    const u32 *px = (const u32 *)d->address;\n", ") return;\n    const u32 *px = kes_light(&phase, busy);\n    if (!px) return;\n", 1),
        ("vld1q_u32(px + y * d->pitch + x)", "vld1q_u32(px + k * OSK_LUMA_RUN)", 1),
        ("{ return atomic_exchange_explicit(&s_flip_late_us, -1, memory_order_relaxed); }", "{ return kes_late(); }", 1), # whether there is time left
        ("    gfx_fade_screen();\n    gfx_text_flush();\n", "    gfx_fade_screen();\n    kes_world_done();\n    gfx_text_flush();\n", 1), # which can have been drawn smaller
    ],
    "gfx/vita/gfx_submit.c": [
        # what a metal mirrors is a draw of its own: small ones go without where there is no time
        ("d2 * SHINE_MIN_PX * SHINE_MIN_PX) return;", "d2 * kes_shine_px() * kes_shine_px()) return;", 1),
        ("    const f32 far_k = (SHINE_FAR - (sqrtf(d2) - r)) * (1.0f / 300.0f); /* its nearest side */\n",
         "    f32 far_k = (SHINE_FAR - (sqrtf(d2) - r)) * (1.0f / 300.0f); /* its nearest side */\n"
         "    const f32 px_k = (r * view->proj[5] * (GFX_H * 0.5f) / (sqrtf(d2) * kes_shine_px()) - 1.0f) * 4.0f;\n"
         "    if (px_k < far_k) far_k = px_k;\n", 1),
        ("(u8)full, full != 255u ? 255u : 0u};", "(u8)full, full != 255u ? 1u : 0u};", 1), # half gone is half as bright, not 127 times
        # not the shape either: solid things near ones first (kes_band)
        ("        } else if (c->at_bands && pass == OSK_PASS_ALPHA_TEST) {\n",
         "        } else if (pass == OSK_PASS_OPAQUE && kes_bands()) {\n"
         "            const u32 grp = d->mat_slot != GFX_MAT_SLOT_NONE ? d->mat_slot : (0x100u | (it->mesh & 0xFFu));\n"
         "            const u32 band = kes_band(c->view->z_near + (f32)(u32)(key & 0xFFFFFFu) * (1.0f / 16777215.0f) * c->z_range);\n"
         "            key = ((u64)pass << 60) | ((u64)(band & 7u) << 57) | ((u64)((u32)sort_prog & 0xFFFu) << 45) |\n"
         "                  ((u64)(d->diffuse & 0xFFFu) << 33) | ((u64)(grp & 0x1FFu) << 24) | (key & 0xFFFFFFu);\n"
         "        } else if (c->at_bands && pass == OSK_PASS_ALPHA_TEST) {\n", 1),
        ("(at_bands && pass == OSK_PASS_ALPHA_TEST) ? ~", "(pass == OSK_PASS_OPAQUE ? kes_bands() : at_bands) ? ~", 1),
    ],
    "gfx/vita/gfx_resource.c": [ # nor this: the driver is told which vertices a mesh's indices use (range_of)
        ("    int plant = h->submesh_count > 0;\n", "    if (!osk_synth_kind(h) && p->size > h->index_offset) kes_still(base + h->index_offset, p->size - h->index_offset);\n    int plant = h->submesh_count > 0;\n", 1),
    ],
    "game/player_body.c": [ # nor this: a blow struck while walking turns the hips too (kes_body.inc.h)
        ("    int spine, spines[3];\n", "    int spine, spines[3], hips, thigh[2];\n", 1),
        ("    r->spine = r->spines[0] = spine;\n",
         "    r->spine = r->spines[0] = spine;\n    r->hips = find_bone(&r->skel, \"NPC Pelvis [Pelv]\");\n"
         "    r->thigh[0] = find_bone(&r->skel, \"NPC L Thigh [LThg]\"), r->thigh[1] = find_bone(&r->skel, \"NPC R Thigh [RThg]\");\n", 1),
        ("/* The sway's own clock: its speed", "#include \"kes_body.inc.h\"\n\n/* The sway's own clock: its speed", 1),
        ("                spine_keep(r, B.pa, B.pb);\n", "                kes_strike(r, B.pa, B.pb, B.act_w);\n", 1),
    ],
    "game/mount.c": [ # nor this: a horse that skips over a kerb or down a bank gallops on; it falls where the ground is gone
        ("        m->grounded = b->grounded, m->swimming = b->swimming;\n",
         "        static f32 off;\n        off = b->grounded || b->swimming ? 0.f : off + dt;\n"
         "        const int hop = off < 0.7f && b->fall_peak_z - b->pos[2] < 100.f * m->scale && !b->in_jump && !b->swimming;\n"
         "        m->grounded = b->grounded || hop, m->swimming = b->swimming;\n", 1),
    ],
    "gfx/vita/gfx_program.c": [ # nor this: effect shaders on what a body wears move with it (kes_skinned)
        ("int gfx_program_get(const char *vname, const char *fname, int layout, int blend) {\n",
         "int gfx_program_get(const char *vname, const char *fname, int layout, int blend) {\n    if (layout == GFX_VL_SKINNED) vname = kes_skinned(vname);\n", 1),
    ],
    "game/camera.c": [("tan_y * s->aspect", "tan_y * kes_aspect()", 1)],
    "app/mover_shadows.c": [("wd = h * 960.f / 544.f", "wd = h * kes_aspect()", 1)],
    "fx/particles.c": [(RATIO, "kes_aspect()", 3)],
    "gfx/vita/gfx_weather.c": [("(f32)GFX_W / (f32)GFX_H", "kes_aspect()", 1)],
    "gfx/vita/gfx_post.c": [("h * (f32)GFX_H / (f32)GFX_W", "h / kes_aspect()", 1)],
    "swf/swf_lib.c": [ # what a menu sees of its stage
        ("    Val ra[4] = {V_num(0), V_num(0), V_num(w), V_num(h)}, sa[4]",
         "    double seen[4];\n    kes_ui_rect(w, h, seen);\n    Val ra[4] = {V_num(seen[0]), V_num(seen[1]), V_num(seen[2]), V_num(seen[3])}, sa[4]", 1),
    ],
    "ui/ui_swf.c": [
        ("    W.p = swf_open(M.pak, M.size, request, NULL);\n    if (!W.p) return -1;\n    W.menu->open();\n",
         "    kes_ui_movie(k_menus[M.cur].file);\n    W.p = swf_open(M.pak, M.size, request, NULL);\n"
         "    if (!W.p) return kes_ui_movie(NULL), -1;\n    W.menu->open();\n    kes_ui_fit(W.p, k_menus[M.cur].file);\n    kes_ui_movie(NULL);\n", 1),
        ("    if (W.p && W.menu->draw) W.menu->draw();\n", "    if (W.p) kes_ui_movie(k_menus[M.cur].file);\n    if (W.p && W.menu->draw) W.menu->draw();\n", 1),
        ("    snprintf(out, n, \"%s, %d:%02d %s, %u%s%s%s, 4E %u\",", # the line below has room for less where it is large
         "    if (kes_ui_wide() < 900.f) {\n        snprintf(out, n, \"%d:%02d %s, %u%s%s%s\", h % 12 ? h % 12 : 12, mi, ui_say(h < 12 ? \"AM\" : \"PM\"), (unsigned)d, ui_say(suf), ui_say(\" of \"), ui_say(mo[m]));\n"
         "        return;\n    }\n    snprintf(out, n, \"%s, %d:%02d %s, %u%s%s%s, 4E %u\",", 1),
        ("void swfm_call(const char *path, int argc, const SwfVal *argv) { swf_call", # which pictures of buttons it shows
         "void swfm_call(const char *path, int argc, const SwfVal *argv) {\n    const size_t n = strlen(path);\n    SwfVal xbox[2];\n"
         "    if (argc == 2 && kes_xbox() && n >= 11 && !strcmp(path + n - 11, \"SetPlatform\")) xbox[0] = swf_num(2), xbox[1] = argv[1], argv = xbox;\n    swf_call", 1),
        ("    if (W.p) swf_draw(W.p, emit, NULL);\n", "    if (W.p) kes_ui_movie(k_menus[M.cur].file), kes_ui_step(W.p, k_menus[M.cur].file), swf_draw(W.p, emit, NULL), kes_ui_movie(NULL);\n", 2),
    ],
    "ui/ui_swf_talk.c": [ # the engine's larger text stops at the edges that are left
        ("#define LIST_MAX_WIDTH 555.f\n", "#define LIST_MAX_WIDTH fminf(555.f, (0.5f * kes_ui_wide() - 159.f + KES_TALK_X) / 0.8f)\n", 1),
        ("#define LIST_BOTTOM 440.f\n", "#define LIST_BOTTOM (440.f - (kes_ui_cut() - KES_TALK_Y) / 0.8f)\n", 1),
        ("#define SUB_MAX_WIDTH 1180.f\n", "#define SUB_MAX_WIDTH fminf(1180.f, kes_ui_wide() - 40.f)\n", 1),
        ("#define SUB_BOTTOM 355.f\n", "#define SUB_BOTTOM (355.f - kes_ui_cut() + KES_TALK_Y)\n", 1),
        ("#define SUB_MAX_HEIGHT 190.f ", "#define SUB_MAX_HEIGHT (190.f - kes_ui_cut() + 1.15f * KES_TALK_Y) ", 1),
        ("    const f32 w = scale <= 1.f ? b->w : fminf(b->w * scale, fmaxf(b->w, SUB_MAX_WIDTH));\n", "    const f32 w = fminf(b->w * fmaxf(scale, 1.f), SUB_MAX_WIDTH);\n", 1),
        ("    swfm_setn(f, \"_x\", b->x + (b->w - w) * 0.5f);\n    swfm_setn(f, \"_y\", fminf(", "    swfm_setn(f, \"_x\", b->x + (b->w - w) * 0.5f + KES_TALK_X);\n    swfm_setn(f, \"_y\", fminf(", 1),
    ],
    "ui/ui_swf_menus.c": [('"[Select] "', 'kes_xbox() ? "[Back] " : "[Select] "', 1)],
    "ui/racemenu.c": [
        ("static void icon_before(", "#define kes_find(name) osk_hud_view_sprite(&m->v, name)\nstatic void icon_before(", 1),
        ('"btn_PS3_LB"', 'KES_PICS(kes_find, "LT", "LB")', 1), ('"btn_PS3_RB"', 'KES_PICS(kes_find, "RT", "RB")', 1),
        ('"btn_PS3_X"', 'KES_PIC(kes_find, "X")', 1), ('"btn_PS3_B"', 'KES_PIC(kes_find, "B")', 1),
    ],
    "hud/hud_art.c": [
        ('sprite("btn_PS3_A")', 'sprite(KES_PIC(sprite, "A"))', 1), ('sprite("btn_PS3_B")', 'sprite(KES_PIC(sprite, "B"))', 1),
        ("    if (in->back && !in->dead) {\n", "    kes_pad_back(in->back && !in->dead);\n    if (in->back && !in->dead) {\n", 1),
        ("grow(o, g0, mid_x, ra ? ra->y : mid_y, hs);\n", "grow(o, g0, mid_x, ra ? ra->y : mid_y, hs);\n        kes_prompt(&o->quads[g0].x, sizeof o->quads[0], o->quad_count - g0);\n", 1),
        # where the compass is large: the texts of the upper corners under it; the meters, which cannot be wider, higher
        ("/* top-left messages, grown from the corner they are locked to */\n",
         "static f32 kes_under(f32 y, f32 k) { /* the height to grow from, to end below the compass */\n    const OskHudSprite *c = sprite(\"compass_frame\");\n"
         "    const f32 down = c && k > 1.5f ? c->y + c->h * k + 2.f - y : 0.f;\n    return down > 0.f ? y - down / (k - 1.f) : y;\n}\n"
         "static void kes_higher(OskHudList *o, u32 i0, f32 bottom, f32 k) {\n    k = clampf(k, 1.f, 1.4f);\n"
         "    for (u32 i = i0; i < o->quad_count; i++) o->quads[i].y = bottom + (o->quads[i].y - bottom) * k, o->quads[i].h *= k;\n}\n"
         "/* top-left messages, grown from the corner they are locked to */\n", 1),
        ("if (a) grow(o, i0, a->x, a->y, s_hud_scale);", "if (a) grow(o, i0, a->x, kes_under(a->y, s_hud_scale), s_hud_scale);", 1),
        ("grow(o, g0, la->x + la->aux[0], la->y, hs);", "grow(o, g0, la->x + la->aux[0], kes_under(la->y, hs), hs);", 1),
        ("me->x, me->y + me->h, ms);\n", "me->x, me->y + me->h, ms), kes_higher(o, g0, me->y + me->h, hs / ms);\n", 1),
        ("he->x + he->w * 0.5f, he->y + he->h, ms);\n", "he->x + he->w * 0.5f, he->y + he->h, ms), kes_higher(o, g0, he->y + he->h, hs / ms);\n", 1),
        ("se->x + se->w, se->y + se->h, ms);\n", "se->x + se->w, se->y + se->h, ms), kes_higher(o, g0, se->y + se->h, hs / ms);\n", 1),
        ("clampf(hud, 1.f, OSK_HUD_SCALE_MAX)", "clampf(hud * kes_ui_size(), 1.f, fmaxf(OSK_HUD_SCALE_MAX, 1.2f * kes_ui_size()))", 1),
        ("clampf(subtitles, 1.f, OSK_HUD_SUBTITLE_SCALE_MAX)", "clampf(subtitles * kes_ui_size(), 1.f, fmaxf(OSK_HUD_SUBTITLE_SCALE_MAX, 1.2f * kes_ui_size()))", 1),
    ],
    "actor/actor.c": [ # nor this: only the middle of a horse was stopped by walls, its hindquarters went through
        ("static u32 actors_separate(const OskCollisionWorld *col, f32 dt) {\n", """/* Head and tail of a long beast: what a wall behind it covers, it steps forward, if there is room, and the other way round. */
static void off_the_wall(Actor *a, const OskCollisionWorld *col, const OskBody *o, f32 dt) {
    const f32 fwd[3] = {sinf(o->heading), cosf(o->heading), 0.f}, back[3] = {-fwd[0], -fwd[1], 0.f}, len = o->half_len + o->radius;
    const f32 from[3] = {o->pos[0], o->pos[1], o->pos[2] + 0.55f * o->height};
    f32 room[2] = {60.f, 60.f};
    for (int k = 0; k < 2; k++) {
        OskRayHit hit;
        if (osk_collision_raycast(col, from, k ? back : fwd, len + 60.f, &hit) && !hit.terrain && fabsf(hit.normal[2]) < 0.5f) room[k] = hit.distance - len;
    }
    const int behind = room[1] < room[0];
    const f32 in = -room[behind], there = room[!behind];
    if (in < 2.f || there < 2.f) return;
    f32 step = in < there ? in : 0.5f * (in + there);
    if (step > 60.f * dt) step = 60.f * dt;
    f32 p[3] = {a->pos[0] + (behind ? step : -step) * fwd[0], a->pos[1] + (behind ? step : -step) * fwd[1], a->pos[2]};
    s_sep_of[0] = a;
    if (sep_ground((void *)(uintptr_t)col, 0, p)) memcpy(a->pos, p, sizeof a->pos);
}
static u32 actors_separate(const OskCollisionWorld *col, f32 dt) {
""", 1),
        ("    if (n < 2) return 0;\n    const u32 pairs = osk_bodies_separate(", """    for (u32 i = 0; i < n && col; i++) {
        Actor *a = &G.actors[s_sep_of[i] - G.actors];
        if (!b[i].inv_mass || b[i].half_len < 24.f || a->dist > 1500.f || !G.sets[a->set].quadruped) continue;
        const Actor *first = s_sep_of[0];
        off_the_wall(a, col, &b[i], dt), s_sep_of[0] = first;
        memcpy(b[i].pos, a->pos, sizeof b[i].pos);
    }
    if (n < 2) return 0;
    const u32 pairs = osk_bodies_separate(""", 1),
    ],
    "asset/resource.c": [
        # over its memory, one texture a try is made small again; the next try came 60 pictures later: seconds of blur
        ("static u32 downgrade_lowest(f32 below, u32 need) {\n", "static u32 s_freed_at; /* R.frame + 1 when that last gave something back */\nstatic u32 downgrade_lowest(f32 below, u32 need) {\n", 1),
        ("        freed += s->bytes - bytes;\n", "        freed += s->bytes - bytes;\n        s_freed_at = R.frame + 1u;\n", 1),
        ("(R.frame + 1u - R.upg_stall_frame) < 60u;", "(R.frame + 1u - R.upg_stall_frame) < (s_freed_at == R.upg_stall_frame ? 2u : 60u);", 1),
    ],
    "ui/ui_swf_craft.c": [ # a pot, a rack or a smelter needs no skill: the movie's own sample figures stood there
        ("    if (!s || !osk_av_is_skill(craft.f.skill)) return;\n    char name[OSK_NAME_LEN];\n",
         "    if (!osk_av_is_skill(craft.f.skill)) swf_set(W.p, swf_path(W.p, \"Menu.BottomBarInfo.PlayerInfoCard_mc\"), \"_visible\", swf_bool(0));\n"
         "    if (!s || !osk_av_is_skill(craft.f.skill)) return;\n    char name[OSK_NAME_LEN];\n", 1),
    ],
    "ui/ui_model.c": [
        ("    OskUiModelPlace p = magic ? k_magic : k_item;\n", "    OskUiModelPlace p = magic ? k_magic : k_item;\n    kes_ui_item(p.pos, &p.scale, magic);\n", 1),
        ("{ camera(v, CAMERA_TAN); }", "{ camera(v, CAMERA_TAN / kes_ui_size()); }", 1), # the item beside its card
        ("camera(&M.view, BOOK_TAN);", "camera(&M.view, BOOK_TAN / kes_ui_book());", 1),
        ("sy = 1.f / half_tan, sx = sy * (544.f / 960.f)", "sx = 544.f / 960.f / half_tan, sy = sx * kes_aspect()", 1)],
    "ui/ui_swf_map.c": [
        ("tx = ty * (f32)UI_SCREEN_W / (f32)UI_SCREEN_H;", "tx = ty * kes_aspect();", 1),
        ("*y = 0.5f - 0.5f * (along * sd + dz * cd) / (z * ty);", "*y = 0.5f - 0.5f * (along * sd + dz * cd) / (z * ty) * kes_ui_over();", 1),
    ],
    # the buttons (kes_pad.h)
    "ui/ui.c": [
        ("void osk_ui_controls_defaults(u32 out_binds[OSK_ACT_COUNT]) {\n    if (!out_binds) return;\n",
         "void kes_controls_vita(u32 out_binds[OSK_ACT_COUNT]) {\n    if (!out_binds) return;\n", 1),
        ("const char *osk_ui_controls_action_name(int action) {\n",
         "void osk_ui_controls_defaults(u32 out_binds[OSK_ACT_COUNT]) {\n    if (!out_binds) return;\n    kes_controls_vita(out_binds);\n"
         "    if (kes_xbox()) kes_binds_xbox(out_binds);\n}\n\nconst char *osk_ui_controls_action_name(int action) {\n", 1),
        ("const char *osk_ui_controls_button_name(u32 vita_btn) {\n", "const char *osk_ui_controls_button_name(u32 vita_btn) {\n    return kes_button_picture(vita_btn);\n", 1),
        ("                        OSK_BTN_UP | OSK_BTN_DOWN | OSK_BTN_LEFT | OSK_BTN_RIGHT;\n    u32 bit =",
         "                        OSK_BTN_UP | OSK_BTN_DOWN | OSK_BTN_LEFT | OSK_BTN_RIGHT |\n"
         "                        (kes_xbox() ? OSK_BTN_EXT_L2 | OSK_BTN_EXT_R2 | OSK_BTN_EXT_L3 | OSK_BTN_EXT_R3 : 0u);\n    u32 bit =", 1),
        ("        if (!any_bind) osk_ui_controls_defaults(s.keybinds);\n",
         "        u32 vita[OSK_ACT_COUNT];\n        kes_controls_vita(vita);\n"
         "        if (!any_bind) osk_ui_controls_defaults(s.keybinds);\n        else kes_binds_fit(s.keybinds, vita);\n", 1),
        ("    bit &= (u32)(-(s32)bit);\n", "    bit &= (u32)(-(s32)bit);\n    bit = kes_bind(bit);\n", 1),
        ('#include "ui/ui.h"\n', '#include "ui/ui.h"\n#include "game/settings.h"\n', 1),
    ],
    "ui/ui_help.c": [
        ("static const char *button_word(u32 b) {\n", "void kes_controls_vita(u32 out_binds[OSK_ACT_COUNT]);\nstatic const char *button_word(u32 b) {\n    if (kes_xbox()) return kes_button_word(b);\n", 1),
        ('return "X"; /* the menus\' keys', "return kes_button_word(OSK_BTN_CROSS); /* the menus' keys", 1),
        ("    for (u32 i = 0; i < OSK_ARRAY_COUNT(k_fixed); i++)\n        if (strlen(k_fixed[i][0])",
         "    if (kes_control_word(t, n)) return kes_control_word(t, n);\n    for (u32 i = 0; i < OSK_ARRAY_COUNT(k_fixed); i++)\n        if (strlen(k_fixed[i][0])", 1),
        ("    osk_ui_controls_defaults(plain);\n", "    kes_controls_vita(plain);\n    if (kes_xbox()) {\n        kes_play(&in->buttons, &in->pressed, mine, plain);\n        return;\n    }\n", 1),
    ],
    "ui/ui_swf_journal.c": [
        ("    OPT_SHADOWS\n};\n", "    OPT_SHADOWS, OPT_KES_PAD, OPT_KES_SWAP\n};\n", 1),
        ("    case OPT_SHADOWS: return !s->no_shadows;\n", "    case OPT_SHADOWS: return !s->no_shadows;\n    case OPT_KES_PAD: return !kes_xbox();\n    case OPT_KES_SWAP: return kes_swapped();\n", 1),
        ("    case OPT_SHADOWS: s->no_shadows = v == 0; break;\n",
         "    case OPT_SHADOWS: s->no_shadows = v == 0; break;\n    case OPT_KES_SWAP: kes_swapped_set(v != 0); break;\n    case OPT_KES_PAD: {\n        u32 vita[OSK_ACT_COUNT];\n        kes_controls_vita(vita);\n"
         "        kes_xbox_set(v == 0);\n        kes_binds_fit(s->keybinds, vita);\n        SwfVal plat[2] = {swf_num(3), swf_bool(0)};\n"
         "        swfm_call(J \".SetPlatform\", 2, plat);\n        break;\n    }\n", 1),
        ("static f32 clamp01(f32 v)", "void kes_controls_vita(u32 out_binds[OSK_ACT_COUNT]);\nstatic f32 clamp01(f32 v)", 1),
        ("        options(a0);\n", "        options(a0);\n        ensure_opt(a0, \"PlayStation Buttons\", 2, OPT_KES_PAD, 0);\n        ensure_opt(a0, \"Swap A/B and X/Y\", 2, OPT_KES_SWAP, 0);\n", 1),
        ('{{"Move", "PS3_LS"}, {"Look", "PS3_RS"}}', '{{"Move", "PS3_LS"}, {"Look", "PS3_RS"}}, *const xbox[2] = {"360_LS", "360_RS"}', 1),
        ('swfm_sets(e, "buttonName", stick[i][1])', 'swfm_sets(e, "buttonName", kes_xbox() ? xbox[i] : stick[i][1])', 1),
        ("osk_ui_controls_remap(J_.remap_action, pressed)", "osk_ui_controls_remap(J_.remap_action, kes_xbox() ? kes_pad_pressed(pressed) : pressed)", 1),
    ],
    "ui/ui_swf_skills.c": [ # its sky, piece by piece
        ('snprintf(req, sizeof req, "Press Triangle to make Legendary")', 'snprintf(req, sizeof req, "Press %s to make Legendary", kes_button_word(OSK_BTN_TRIANGLE))', 1),
        ("fmaxf(y[2], y[3]) < 0 || fminf(y[0], y[1]) > 544)", "fmaxf(y[2], y[3]) < 272.f - 0.5f * kes_ui_height() || fminf(y[0], y[1]) > 272.f + 0.5f * kes_ui_height())", 1),
    ],
    "gfx/vita/gfx_text.c": [
        ("    s_quad_img[s_quads] = s_cur_img;\n", "    kes_place(&v[0].x, sizeof *v, s_cur_img && s_cur_img == gfx_localmap_image());\n    s_quad_img[s_quads] = s_cur_img;\n", 1),
        ("        v[at[i]].add = add & 0xFFFFFFu;\n    }\n", "        v[at[i]].add = add & 0xFFFFFFu;\n    }\n    kes_place(&v[0].x, sizeof *v, image && image == gfx_localmap_image());\n", 1),
        ("{2.0f / GFX_W, -2.0f / GFX_H, -1.0f, 1.0f}", "{2.0f / GFX_W, -2.0f / kes_ui_height(), -1.0f, 1.0f}", 1),
        ("(TextVertex){0.f, GFX_H, 0.f, 1.f, c, 0}", "(TextVertex){0.f, kes_ui_height(), 0.f, 1.f, c, 0}", 1),
        ("(TextVertex){GFX_W, GFX_H, 1.f, 1.f, c, 0}", "(TextVertex){GFX_W, kes_ui_height(), 1.f, 1.f, c, 0}", 1),
    ],
}


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--engine", type=pathlib.Path, help="OpenSK-Vita's engine/")
    ap.add_argument("--out", type=pathlib.Path)
    ap.add_argument("--list", action="store_true", help="only print the files' names")
    a = ap.parse_args()
    if a.list:
        print(";".join(FILES), end="")
        return
    for name, changes in FILES.items():
        text = (a.engine / name).read_text(encoding="utf-8")
        for old, new, times in changes:
            if text.count(old) != times:
                raise SystemExit("%s: '%s' is there %d times, not %d: another version of OpenSK-Vita?" % (name, old.strip(), text.count(old), times))
            text = text.replace(old, new)
        out = a.out / name
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text('#include "kes_screen.h"\n#line 1 "%s"\n' % name + text, encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()