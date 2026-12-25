#!/usr/bin/env python3
"""The Vita's screen is 16 : 9 and the engine knows no other shape. This writes copies of the few files where that shows, for a picture
of any size (data/quality.txt: res=720x480): the renderer's table of sizes, the camera, what is measured in screens, and the interface,
which keeps its proportions and moves to the edges (kes_screen.h). Every line it changes has to be there exactly as often as said."""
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
    ],
    "game/camera.c": [("tan_y * s->aspect", "tan_y * kes_aspect()", 1)],
    "app/mover_shadows.c": [("wd = h * 960.f / 544.f", "wd = h * kes_aspect()", 1)],
    "fx/particles.c": [(RATIO, "kes_aspect()", 3)],
    "gfx/vita/gfx_weather.c": [("(f32)GFX_W / (f32)GFX_H", "kes_aspect()", 1)],
    "gfx/vita/gfx_post.c": [("h * (f32)GFX_H / (f32)GFX_W", "h / kes_aspect()", 1)],
    "ui/ui_model.c": [("sy = 1.f / half_tan, sx = sy * (544.f / 960.f)", "sx = 544.f / 960.f / half_tan, sy = sx * kes_aspect()", 1)],
    "ui/ui_swf_map.c": [
        ("tx = ty * (f32)UI_SCREEN_W / (f32)UI_SCREEN_H;", "tx = ty * kes_aspect();", 1),
        ("*y = 0.5f - 0.5f * (along * sd + dz * cd) / (z * ty);", "*y = 0.5f - 0.5f * (along * sd + dz * cd) / (z * ty) * (kes_ui_height() / 544.f);", 1),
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