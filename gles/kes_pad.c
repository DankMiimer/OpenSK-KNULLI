/* What the buttons do and are called (kes_pad.h). */
#include "kes_pad.h"

#include "game/settings.h"
#include "kes.h"
#include "platform/input.h"
#include "ui/ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_xbox = -1, s_swapped;
static const char *file(void) {
    static char path[512];
    const char *data = getenv("KES_DATA");
    if (!path[0]) snprintf(path, sizeof path, "%s/buttons.txt", data && *data ? data : "data");
    return path;
}
int kes_xbox(void) {
    if (s_xbox < 0) {
        char is[32] = "";
        FILE *f = fopen(file(), "r");
        if (f) { if (!fgets(is, sizeof is, f)) is[0] = 0; fclose(f); }
        s_xbox = strncmp(is, "playstation", 11) != 0, s_swapped = strstr(is, "swapped") != NULL;
    }
    return s_xbox;
}
int kes_swapped(void) { return kes_xbox() >= 0 && s_swapped; }
static void keep(int xbox, int swapped) {
    if (kes_xbox() == xbox && s_swapped == swapped) return;
    s_xbox = xbox, s_swapped = swapped;
    FILE *f = fopen(file(), "w");
    if (f) fprintf(f, "%s%s\n", xbox ? "xbox" : "playstation", swapped ? " swapped" : ""), fclose(f);
}
void kes_xbox_set(int on) { keep(!!on, kes_swapped()); }
void kes_swapped_set(int on) { keep(kes_xbox(), !!on); }

/* Bindings of the Xbox layout carry a mark in the settings' file; those without it were chosen for the other one. */
#define MARK 0x80000000u
void kes_binds_xbox(unsigned *b) {
    b[OSK_ACT_TWEEN] = OSK_BTN_CIRCLE;
    b[OSK_ACT_SPRINT] = OSK_BTN_EXT_L2, b[OSK_ACT_SHOUT] = OSK_BTN_EXT_R2;
    b[OSK_ACT_SNEAK] = OSK_BTN_EXT_L3, b[OSK_ACT_POV] = OSK_BTN_EXT_R3;
    for (int i = 0; i < OSK_ACT_COUNT; i++) b[i] |= MARK;
}
unsigned kes_bind(unsigned button) { return kes_xbox() ? button | MARK : button; }
void kes_binds_fit(unsigned *b, const unsigned *vita) {
    unsigned xbox[OSK_ACT_COUNT], was[OSK_ACT_COUNT];
    memcpy(xbox, vita, sizeof xbox);
    kes_binds_xbox(xbox);
    const unsigned mark = kes_xbox() ? MARK : 0u, *from = kes_xbox() ? vita : xbox, *to = kes_xbox() ? xbox : vita;
    memcpy(was, b, sizeof was);
    for (int i = 0; i < OSK_ACT_COUNT; i++) {
        if ((was[i] & MARK) == mark) continue;
        int own = was[i] != from[i]; /* the player's choice stays, and what it took from another action */
        for (int j = 0; j < OSK_ACT_COUNT && !own; j++) own = was[j] != from[j] && (was[j] & ~MARK) == (to[i] & ~MARK);
        b[i] = own ? (was[i] & ~MARK) | mark : to[i];
    }
}
static int s_back;
void kes_pad_back(int shown) { s_back = shown; }

/* On the Xbox: both ways up and down of the D-pad are the favorites, left and right are the quick keys, Back waits. The engine has
 * those as pairs of buttons with SELECT, which is what it gets to see for a moment. Back with another button is SELECT with it. */
void kes_play(unsigned *buttons, unsigned *pressed, const unsigned *mine, const unsigned *vita) {
    static unsigned frame, drain, back; /* back: 1 held, 2 used with another */
    unsigned b = *buttons, p = *pressed, ob = 0, op = 0, bound = 0;
    if (kes_pad_frame() != frame + 1u) drain = b & ~p, back = 0; /* a menu was open: what closed it does nothing until it is let go */
    frame = kes_pad_frame();
    drain &= b, b &= ~drain, p &= ~drain;
    const unsigned with = p & (OSK_BTN_SQUARE | OSK_BTN_L | OSK_BTN_START);
    for (int i = 0; i < OSK_ACT_COUNT; i++) {
        const unsigned to = i == OSK_ACT_SHOUT ? OSK_BTN_EXT_R2 : vita[i], my = s_back ? mine[i] & ~OSK_BTN_CIRCLE : mine[i];
        bound |= mine[i];
        if (b & my) ob |= to;
        if (p & my) op |= to;
    }
    if (s_back) op |= p & OSK_BTN_CIRCLE;
    b &= ~bound, p &= ~bound;
    const unsigned down = kes_pad_has(OSK_BTN_EXT_L3) || !(mine[OSK_ACT_SNEAK] & OSK_BTN_EXT_L3) ? OSK_BTN_UP : OSK_BTN_DOWN; /* else no way to sneak */
    const unsigned view = kes_pad_has(OSK_BTN_EXT_R3) || !(mine[OSK_ACT_POV] & OSK_BTN_EXT_R3) ? 0 : OSK_BTN_LEFT; /* nor to change the view */
    if (b & OSK_BTN_UP) ob |= OSK_BTN_UP;
    if (p & OSK_BTN_UP) op |= OSK_BTN_UP;
    if (b & OSK_BTN_DOWN) ob |= down;
    if (p & OSK_BTN_DOWN) op |= down;
    if (view && !(b & OSK_BTN_SELECT)) ob |= b & view, op |= p & view;
    else if (p & (OSK_BTN_LEFT | OSK_BTN_RIGHT)) ob |= OSK_BTN_SELECT | (p & (OSK_BTN_LEFT | OSK_BTN_RIGHT)), op |= p & (OSK_BTN_LEFT | OSK_BTN_RIGHT), back = back ? 2 : 0;
    if (b & OSK_BTN_SELECT) {
        if (p & OSK_BTN_SELECT) back = 1;
        if (with) ob |= OSK_BTN_SELECT | with, op |= with, back = 2;
    } else {
        if (back == 1) ob |= OSK_BTN_SELECT | OSK_BTN_TRIANGLE, op |= OSK_BTN_TRIANGLE;
        back = 0;
    }
    *buttons = ob, *pressed = op;
}

static const struct { unsigned button; const char *pic[2], *word[2]; } k_names[] = { /* PlayStation, Xbox */
    {OSK_BTN_CROSS, {"PS3_A", "360_A"}, {"X", "A"}}, {OSK_BTN_CIRCLE, {"PS3_B", "360_B"}, {"Circle", "B"}},
    {OSK_BTN_SQUARE, {"PS3_X", "360_X"}, {"Square", "X"}}, {OSK_BTN_TRIANGLE, {"PS3_Y", "360_Y"}, {"Triangle", "Y"}},
    {OSK_BTN_L, {"PS3_LT", "360_LT"}, {"L2", "LT"}}, {OSK_BTN_R, {"PS3_RT", "360_RT"}, {"R2", "RT"}},
    {OSK_BTN_EXT_L2, {"PS3_LB", "360_LB"}, {"L1", "LB"}}, {OSK_BTN_EXT_R2, {"PS3_RB", "360_RB"}, {"R1", "RB"}},
    {OSK_BTN_EXT_L3, {"PS3_L3", "360_L3"}, {"L3", "LS"}}, {OSK_BTN_EXT_R3, {"PS3_R3", "360_R3"}, {"R3", "RS"}},
    {OSK_BTN_START, {"PS3_Start", "360_Start"}, {"Start", "Start"}}, {OSK_BTN_SELECT, {"PS3_Back", "360_Back"}, {"Select", "Back"}},
    {OSK_BTN_UP, {"Up", "Up"}, {"Up", "Up"}}, {OSK_BTN_DOWN, {"Down", "Down"}, {"Down", "Down"}},
    {OSK_BTN_LEFT, {"Left", "Left"}, {"Left", "Left"}}, {OSK_BTN_RIGHT, {"Right", "Right"}, {"Right", "Right"}}};
static int name_of(unsigned button) {
    for (int i = 0; i < (int)(sizeof k_names / sizeof *k_names); i++)
        if (k_names[i].button & button) return i;
    return 0;
}
const char *kes_button_picture(unsigned button) { return k_names[name_of(button)].pic[kes_xbox()]; }
const char *kes_button_word(unsigned button) { return k_names[name_of(button)].word[kes_xbox()]; }
const char *kes_control_word(const char *t, unsigned n) {
    static const struct { const char *name; unsigned button; } k[] = {
        {"Accept", OSK_BTN_CROSS}, {"Cancel", OSK_BTN_CIRCLE}, {"LeftEquip", OSK_BTN_L}, {"RightEquip", OSK_BTN_R}, {"ChargeItem", OSK_BTN_SELECT},
        {"XButton", OSK_BTN_SQUARE}, {"YButton", OSK_BTN_TRIANGLE}, {"NextPage", OSK_BTN_EXT_R2}, {"PrevPage", OSK_BTN_EXT_L2}};
    if (n == 4 && !strncmp(t, "Wait", 4)) return kes_xbox() ? "Back" : NULL;
    for (unsigned i = 0; i < sizeof k / sizeof *k; i++)
        if (strlen(k[i].name) == n && !strncmp(k[i].name, t, n)) return kes_button_word(k[i].button);
    return NULL;
}