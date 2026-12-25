/* The shape of the picture (kes_screen.h). */
#include "kes_screen.h"

#include "kes.h"
#include "swf/swf.h"

#include <stdio.h>
#include <string.h>

int osk_ui_active(void);          /* ui/ui.h */
int osk_app_race_menu_open(void); /* app/app.h */

static unsigned s_w, s_h;

int kes_size_take(unsigned w, unsigned h) {
    s_w = s_h = 0;
    if ((w == 960 && h == 544) || (w == 720 && h == 408) || (w == 640 && h == 368) || (w == 480 && h == 272)) return 0;
    /* what the engine set aside for a frame and its depth has to do */
    if (w < 160 || h < 120 || w > 960 || h > w || ((w + 63u) & ~63u) * ((h + 31u) & ~31u) > 960u * 544u || w * 544u > h * 1000u) {
        printf("kes: no picture of %ux%u\n", w, h);
        return 0;
    }
    s_w = w, s_h = h;
    return 1;
}
int kes_size_is(unsigned w, unsigned h) { return s_w && w == s_w && h == s_h; }
float kes_aspect(void) { return s_w ? (float)s_w / (float)s_h : 960.f / 544.f; }
float kes_ui_height(void) { return s_w ? 960.f * (float)s_h / (float)s_w : 544.f; }

/* No part of a menu needs more than 960 x 620 of its 1280 x 720: that much stays in sight unless KES_UI asks for more. */
static float s_zoom = 1.f;
float kes_ui_size(void) {
    static int asked = -1;
    if (asked < 0) asked = kes_env("KES_UI", 0);
    if (asked > 0) return asked < 100 ? 1.f : asked > 170 ? 1.7f : (float)asked * 0.01f;
    const float high = kes_ui_height() / 0.75f / 620.f, most = 1280.f / 960.f;
    return high < 1.f ? 1.f : high < most ? high : most;
}
static float zoom_of(const char *file) {
    static const char *const as_is[] = {"bookmenu"}; /* its pages lie on a book in 3D */
    for (size_t i = 0; i < sizeof as_is / sizeof *as_is; i++)
        if (!strcmp(file, as_is[i])) return 1.f;
    return kes_ui_size();
}
void kes_ui_movie(const char *file) { s_zoom = file ? zoom_of(file) : 1.f; }
void kes_ui_rect(float w, float h, double rect[4]) {
    const float vw = w / s_zoom, all = kes_ui_height() * w / 960.f / s_zoom, vh = s_zoom > 1.f && all < h ? all : h;
    rect[0] = 0.5 * (w - vw), rect[1] = 0.5 * (h - vh), rect[2] = vw, rect[3] = vh;
}
float kes_ui_wide(void) { return 1280.f / kes_ui_size(); }
float kes_ui_cut(void) {
    const float cut = 360.f - kes_ui_height() / 1.5f / kes_ui_size();
    return kes_ui_size() > 1.f && cut > 0.f ? cut : 0.f;
}

/* The original locks its lists and panels to the edges, but no bottom bar: they fit every television as they are. Here they are moved
 * by as little as brings their box (x0 .. x1, y0 .. y1 of the stage; 0, 0: not that way) inside, or first made as small as it takes. */
static const struct { const char *file, *path; short x0, x1, y0, y1, shrink; } k_fit[] = {
    {"inventorymenu", "Menu_mc.BottomBar_mc", 0, 0, 645, 720, 0},
    {"inventorymenu", "Menu_mc.InventoryLists_mc", 0, 0, 45, 720, 0}, /* its last row stands on the bar */
    {"inventorymenu", "Menu_mc.ItemCardFadeHolder_mc", 0, 0, 410, 700, 0},
    {"magicmenu", "Menu_mc.BottomBar_mc", 0, 0, 645, 720, 0},
    {"magicmenu", "Menu_mc.InventoryLists_mc", 0, 0, 45, 720, 0}, /* its last row stands on the bar */
    {"magicmenu", "Menu_mc.ItemCardFadeHolder_mc", 0, 0, 410, 700, 0},
    {"containermenu", "Menu_mc.BottomBar_mc", 0, 0, 645, 720, 0},
    {"containermenu", "Menu_mc.InventoryLists_mc", 0, 0, 45, 720, 0}, /* its last row stands on the bar */
    {"containermenu", "Menu_mc.ItemCardFadeHolder_mc", 0, 0, 410, 700, 0},
    {"bartermenu", "Menu_mc.BottomBar_mc", 0, 0, 645, 720, 0},
    {"bartermenu", "Menu_mc.InventoryLists_mc", 0, 0, 45, 720, 0}, /* its last row stands on the bar */
    {"bartermenu", "Menu_mc.ItemCardFadeHolder_mc", 0, 0, 410, 700, 0},
    {"giftmenu", "Menu_mc.BottomBar_mc", 0, 0, 645, 720, 0},
    {"giftmenu", "Menu_mc.InventoryLists_mc", 0, 0, 45, 720, 0}, /* its last row stands on the bar */
    {"giftmenu", "Menu_mc.ItemCardFadeHolder_mc", 0, 0, 410, 700, 0},
    {"craftingmenu", "Menu.BottomBarInfo", 0, 0, 647, 722, 0},
    {"craftingmenu", "Menu.InventoryLists", 0, 0, 45, 720, 0},
    {"craftingmenu", "Menu.ItemInfoHolder", 0, 0, 410, 720, 0},
    {"craftingmenu", "Menu.MenuNameHolder", 0, 0, 17, 72, 0},
    {"craftingmenu", "Menu.MenuDescriptionHolder", 0, 0, 38, 134, 0},
    {"tweenmenu", "TweenMenu_mc.BottomBarTweener_mc.BottomBar_mc.DateText", 904, 1204, 0, 0, 0},
    {"quest_journal", "QuestJournalFader.Menu_mc.BottomBar.DateText", 893, 1193, 0, 0, 0},
    {"quest_journal", "QuestJournalFader.Menu_mc.BottomBar.ButtonRect", 89, 369, 0, 0, 0},
    {"map", "Bottom", 86, 1194, 0, 0, 1},
    {"trainingmenu", "TrainingMenuObj", 0, 0, 460, 700, 0},
    {"statsmenu", "StatsMenuBaseInstance.BottomBarInstance", 165, 1170, 645, 720, 1},
    {"statsmenu", "StatsMenuBaseInstance.DescriptionCardInstance", 278, 1002, 554, 720, 0},
    {"statsmenu", "StatsMenuBaseInstance.TopPlayerInfo", 221, 1059, 33, 83, 0},
};
void kes_ui_fit(SwfPlayer *p, const char *file) {
    if (s_zoom <= 1.f) return;
    double seen[4];
    kes_ui_rect(1280.f, 720.f, seen);
    const double left = seen[0] + 23, right = seen[0] + seen[2] - 23, top = seen[1], bottom = seen[1] + seen[3];
    for (size_t i = 0; i < sizeof k_fit / sizeof *k_fit; i++) {
        if (strcmp(file, k_fit[i].file)) continue;
        const SwfVal part = swf_path(p, k_fit[i].path);
        double x0 = k_fit[i].x0, x1 = k_fit[i].x1, x = swf_tonum(p, swf_get(p, part, "_x")), y = swf_tonum(p, swf_get(p, part, "_y"));
        if (x != x || y != y) continue; /* no such part */
        if (k_fit[i].shrink && x1 - x0 > right - left) {
            const double by = (right - left) / (x1 - x0);
            swf_set(p, part, "_xscale", swf_num(100 * by)), swf_set(p, part, "_yscale", swf_num(100 * by));
            x = left - (x0 - x) * by, x0 = left, x1 = right;
        }
        if (x1 > 0) x += x0 < left ? left - x0 : x1 > right ? right - x1 : 0;
        if (k_fit[i].y1) y += k_fit[i].y1 > bottom ? bottom - k_fit[i].y1 : k_fit[i].y0 < top ? top - k_fit[i].y0 : 0;
        swf_set(p, part, "_x", swf_num(x)), swf_set(p, part, "_y", swf_num(y));
    }
}
float kes_ui_book(void) { /* until it fills the width, where there is the height for it */
    const float room = kes_ui_height() / 544.f, size = kes_ui_size() < room ? kes_ui_size() : room;
    return size < 1.2f ? size : 1.2f;
}
float kes_ui_over(void) {
    const float over = kes_ui_height() / 544.f / zoom_of("map");
    return over > 1.f ? over : 1.f;
}

/* In a menu everything stays together in the middle, and what is wide and reaches the sheet's upper or lower edge (shades), or goes
 * from one to the other (panels, their lines), goes on to the screen's. In play there are only the few things of the HUD: those above
 * go up, those below go down. */
void kes_place(float *xy, size_t stride, int fixed) {
    const float z = s_zoom, extra = kes_ui_height() - 544.f * z;
#define V(i) ((float *)((char *)xy + (i) * stride))
    if (extra < 1.f) { /* the menu's stage reaches beyond the screen */
        if (z > 1.f)
            for (int i = 0; i < 4; i++) V(i)[0] = 480.f + (V(i)[0] - 480.f) * z, V(i)[1] = V(i)[1] * z + 0.5f * extra;
        return;
    }
    float x0 = V(0)[0], x1 = x0, y0 = V(0)[1], y1 = y0;
    for (int i = 1; i < 4; i++) {
        const float x = V(i)[0], y = V(i)[1];
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
    }
    float move = 0.5f * extra;
    const float middle = 0.5f * (y0 + y1);
    const int wide = !fixed && (x1 - x0 > 200.f || (y0 < 4.f && y1 > 540.f)), menu = z > 1.f || osk_ui_active() || osk_app_race_menu_open();
    if (!menu && !(wide && y1 - y0 > 400.f)) move = middle < 150.f ? 0.f : middle > 400.f ? extra : move;
    for (int i = 0; i < 4; i++) {
        float *y = &V(i)[1];
        if (wide && *y < 4.f) *y = *y < 0.f ? *y * z : 0.f;
        else if (wide && *y > 540.f) *y = (*y < 544.f ? 544.f : *y) * z + extra;
        else *y = *y * z + move;
        V(i)[0] = 480.f + (V(i)[0] - 480.f) * z;
    }
#undef V
}
