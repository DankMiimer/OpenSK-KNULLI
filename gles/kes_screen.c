/* The shape of the picture (kes_screen.h). */
#include "kes_screen.h"

#include <stdio.h>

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

/* In a menu everything stays together in the middle, and what is wide and reaches the sheet's upper or lower edge (shades), or goes
 * from one to the other (panels, their lines), goes on to the screen's. In play there are only the few things of the HUD: those above
 * go up, those below go down. */
void kes_place(float *xy, size_t stride, int fixed) {
    const float extra = kes_ui_height() - 544.f;
    if (extra < 1.f) return;
#define V(i) ((float *)((char *)xy + (i) * stride))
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
    const int wide = !fixed && (x1 - x0 > 200.f || (y0 < 4.f && y1 > 540.f)), menu = osk_ui_active() || osk_app_race_menu_open();
    if (!menu && !(wide && y1 - y0 > 400.f)) move = middle < 150.f ? 0.f : middle > 400.f ? extra : move;
    for (int i = 0; i < 4; i++) {
        float *y = &V(i)[1];
        if (wide && *y < 4.f) *y = *y < 0.f ? *y : 0.f;
        else if (wide && *y > 540.f) *y = *y < 544.f ? 544.f + extra : *y + extra;
        else *y += move;
    }
#undef V
}
