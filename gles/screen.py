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
    ],
    "gfx/vita/gfx_gxm.c": [
        ("static const u16 k_res[GFX_RES_COUNT][2]", "static u16 k_res[GFX_RES_COUNT][2]", 1),
        ("static u32 res_index(u32 w, u32 h) {\n", "static u32 res_index(u32 w, u32 h) {\n    if (kes_size_is(w, h)) { k_res[3][0] = (u16)w, k_res[3][1] = (u16)h; return 3; }\n", 1),
        # not the shape: pictures stay on the GPU, the light of one is read from a buffer (kes_light)
        (" || (!busy && (d->frame & 1u))) return;\n    const u32 *px = (const u32 *)d->address;\n", ") return;\n    const u32 *px = kes_light(&phase, busy);\n    if (!px) return;\n", 1),
        ("vld1q_u32(px + y * d->pitch + x)", "vld1q_u32(px + k * OSK_LUMA_RUN)", 1),
        ("{ return atomic_exchange_explicit(&s_flip_late_us, -1, memory_order_relaxed); }", "{ return kes_late(); }", 1), # whether there is time left
    ],
    "gfx/vita/gfx_submit.c": [ # not the shape either: solid things near ones first (kes_band)
        ("        } else if (c->at_bands && pass == OSK_PASS_ALPHA_TEST) {\n",
         "        } else if (pass == OSK_PASS_OPAQUE && kes_bands()) {\n"
         "            const u32 grp = d->mat_slot != GFX_MAT_SLOT_NONE ? d->mat_slot : (0x100u | (it->mesh & 0xFFu));\n"
         "            const u32 band = kes_band(c->view->z_near + (f32)(u32)(key & 0xFFFFFFu) * (1.0f / 16777215.0f) * c->z_range);\n"
         "            key = ((u64)pass << 60) | ((u64)(band & 7u) << 57) | ((u64)((u32)sort_prog & 0xFFFu) << 45) |\n"
         "                  ((u64)(d->diffuse & 0xFFFu) << 33) | ((u64)(grp & 0x1FFu) << 24) | (key & 0xFFFFFFu);\n"
         "        } else if (c->at_bands && pass == OSK_PASS_ALPHA_TEST) {\n", 1),
        ("(at_bands && pass == OSK_PASS_ALPHA_TEST) ? ~", "(pass == OSK_PASS_OPAQUE ? kes_bands() : at_bands) ? ~", 1),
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
        ("    if (W.p) swf_draw(W.p, emit, NULL);\n", "    if (W.p) kes_ui_movie(k_menus[M.cur].file), swf_draw(W.p, emit, NULL), kes_ui_movie(NULL);\n", 2),
    ],
    "ui/ui_swf_talk.c": [ # the engine's larger text stops at the edges that are left
        ("#define LIST_MAX_WIDTH 555.f\n", "#define LIST_MAX_WIDTH fminf(555.f, (0.5f * kes_ui_wide() - 159.f) / 0.8f)\n", 1),
        ("#define LIST_BOTTOM 440.f\n", "#define LIST_BOTTOM (440.f - kes_ui_cut() / 0.8f)\n", 1),
        ("#define SUB_MAX_WIDTH 1180.f\n", "#define SUB_MAX_WIDTH fminf(1180.f, kes_ui_wide() - 40.f)\n", 1),
        ("#define SUB_BOTTOM 355.f\n", "#define SUB_BOTTOM (355.f - kes_ui_cut())\n", 1),
        ("#define SUB_MAX_HEIGHT 190.f ", "#define SUB_MAX_HEIGHT (190.f - kes_ui_cut()) ", 1),
    ],
    "hud/hud_art.c": [
        ("clampf(hud, 1.f, OSK_HUD_SCALE_MAX)", "clampf(hud * kes_ui_size(), 1.f, OSK_HUD_SCALE_MAX)", 1),
        ("clampf(subtitles, 1.f, OSK_HUD_SUBTITLE_SCALE_MAX)", "clampf(subtitles * kes_ui_size(), 1.f, OSK_HUD_SUBTITLE_SCALE_MAX)", 1),
    ],
    "ui/ui_model.c": [
        ("{ camera(v, CAMERA_TAN); }", "{ camera(v, CAMERA_TAN / kes_ui_size()); }", 1), # the item beside its card
        ("camera(&M.view, BOOK_TAN);", "camera(&M.view, BOOK_TAN / kes_ui_book());", 1),
        ("sy = 1.f / half_tan, sx = sy * (544.f / 960.f)", "sx = 544.f / 960.f / half_tan, sy = sx * kes_aspect()", 1)],
    "ui/ui_swf_map.c": [
        ("tx = ty * (f32)UI_SCREEN_W / (f32)UI_SCREEN_H;", "tx = ty * kes_aspect();", 1),
        ("*y = 0.5f - 0.5f * (along * sd + dz * cd) / (z * ty);", "*y = 0.5f - 0.5f * (along * sd + dz * cd) / (z * ty) * kes_ui_over();", 1),
    ],
    "ui/ui_swf_skills.c": [ # its sky, piece by piece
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