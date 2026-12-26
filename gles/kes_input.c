/* Buttons and sticks from SDL (engine/platform/input.h). Holding the menu button, or Select and Start, for a second and a half
 * ends the game. */
#include "platform/input.h"

#include <SDL2/SDL.h>
#include <psp2/kernel/processmgr.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "kes.h"
#include "kes_pad.h"

int osk_ui_active(void);          /* ui/ui.h */
int osk_app_race_menu_open(void); /* app/app.h */

#define EXT_L3 0x0002u /* as game/settings.h has them */
#define EXT_R3 0x0004u
#define EXT_L2 0x0400u
#define EXT_R2 0x0800u

static SDL_GameController *s_pad;
static int s_sticks; /* how many the handheld has */
static u32 s_prev, s_frame, s_own; /* s_own: of the last look, before a menu made LB and LT one */
unsigned kes_pad_frame(void) { return s_frame; }
unsigned kes_pad_pressed(unsigned pressed) { return s_own & (EXT_L2 | EXT_R2) ? s_own : pressed; }
static f32 s_deadzone = 0.2f;
static volatile sig_atomic_t s_quit;
static int s_signals;

/* SDL turns the signals that end a program into an event; here they end it, at the next look at the buttons */
static void on_quit(int sig) { if (s_quit++) _exit(128 + sig); }

void osk_input_set_deadzone(f32 d) { s_deadzone = d < 0 ? 0 : d > 0.9f ? 0.9f : d; }

static void pad_open(void) {
    static u64 next;
    const u64 now = kes_time_us();
    if (now < next) return;
    next = now + 2000000u;
    if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER)) {
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
        SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
        if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) < 0) { fprintf(stderr, "kes: no controllers: %s\n", SDL_GetError()); return; }
    }
    for (int i = 0; i < SDL_NumJoysticks() && !s_pad; i++)
        if (SDL_IsGameController(i)) s_pad = SDL_GameControllerOpen(i);
    if (!s_pad) return;
    s_sticks = SDL_GameControllerGetBindForAxis(s_pad, SDL_CONTROLLER_AXIS_LEFTX).bindType == SDL_CONTROLLER_BINDTYPE_NONE    ? 0
               : SDL_GameControllerGetBindForAxis(s_pad, SDL_CONTROLLER_AXIS_RIGHTX).bindType == SDL_CONTROLLER_BINDTYPE_NONE ? 1
                                                                                                                              : 2;
    s_sticks = kes_env("KES_STICKS", s_sticks);
    printf("kes: controller '%s', sticks: %d%s, buttons as on %s\n", SDL_GameControllerName(s_pad), s_sticks, kes_pad_has(EXT_L3) ? " that click" : "", kes_xbox() ? "an Xbox" : "a PlayStation");
}
int kes_pad_has(unsigned button) {
    const SDL_GameControllerButton b = button == EXT_L3 ? SDL_CONTROLLER_BUTTON_LEFTSTICK : SDL_CONTROLLER_BUTTON_RIGHTSTICK;
    return s_pad && SDL_GameControllerGetBindForButton(s_pad, b).bindType != SDL_CONTROLLER_BINDTYPE_NONE;
}
static f32 axis(SDL_GameControllerAxis a) {
    const f32 v = (f32)SDL_GameControllerGetAxis(s_pad, a) / 32767.f;
    return v < -1.f ? -1.f : v;
}

/* Handhelds with one stick or none. Without a second one the four letters look around while L1 is held (which is no sprint then),
 * slowly at first; without any the D-pad walks, and is itself while the menu button is held. */
static void sticks_missing(OskInput *in, int guide) {
    static u64 since;
    if (s_sticks < 1 && !guide) {
        in->lx = (f32)!!(in->buttons & OSK_BTN_RIGHT) - (f32)!!(in->buttons & OSK_BTN_LEFT);
        in->ly = (f32)!!(in->buttons & OSK_BTN_UP) - (f32)!!(in->buttons & OSK_BTN_DOWN);
        in->buttons &= ~(OSK_BTN_UP | OSK_BTN_DOWN | OSK_BTN_LEFT | OSK_BTN_RIGHT);
    }
    const u32 look = in->buttons & (OSK_BTN_CROSS | OSK_BTN_CIRCLE | OSK_BTN_SQUARE | OSK_BTN_TRIANGLE); /* A right, B below, X above, Y left */
    if (s_sticks > 1 || !(in->buttons & EXT_L2)) { since = 0; return; }
    in->buttons &= ~(EXT_L2 | look);
    if (!look) { since = 0; return; }
    if (!since) since = kes_time_us();
    f32 v = 0.4f + (f32)(kes_time_us() - since) * 1.2e-6f;
    if (v > 0.9f) v = 0.9f;
    in->rx = v * ((f32)!!(look & OSK_BTN_CROSS) - (f32)!!(look & OSK_BTN_TRIANGLE));
    in->ry = v * ((f32)!!(look & OSK_BTN_SQUARE) - (f32)!!(look & OSK_BTN_CIRCLE));
}

/* KES_KEYS names a file with "buttons lx ly rx ry" (buttons as a hexadecimal number): test runs without hands. */
static int keys_file(OskInput *in) {
    static const char *path;
    static int looked;
    if (!looked) looked = 1, path = getenv("KES_KEYS");
    FILE *f = path ? fopen(path, "r") : NULL;
    if (!f) return 0;
    const int n = fscanf(f, "%x %f %f %f %f", &in->buttons, &in->lx, &in->ly, &in->rx, &in->ry);
    fclose(f);
    return n >= 1;
}

void osk_input_poll(OskInput *out) {
    /* The layout Skyrim has on consoles: the hands on the lower shoulder buttons (the Vita has them on its only pair), sprint
     * and shout on the upper ones. */
    static const struct { u8 sdl; u32 osk; } k[] = {
        {SDL_CONTROLLER_BUTTON_A, OSK_BTN_CROSS}, {SDL_CONTROLLER_BUTTON_B, OSK_BTN_CIRCLE}, {SDL_CONTROLLER_BUTTON_X, OSK_BTN_SQUARE},
        {SDL_CONTROLLER_BUTTON_Y, OSK_BTN_TRIANGLE}, {SDL_CONTROLLER_BUTTON_BACK, OSK_BTN_SELECT}, {SDL_CONTROLLER_BUTTON_START, OSK_BTN_START},
        {SDL_CONTROLLER_BUTTON_LEFTSTICK, EXT_L3}, {SDL_CONTROLLER_BUTTON_RIGHTSTICK, EXT_R3}, {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, EXT_L2},
        {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, EXT_R2}, {SDL_CONTROLLER_BUTTON_DPAD_UP, OSK_BTN_UP}, {SDL_CONTROLLER_BUTTON_DPAD_DOWN, OSK_BTN_DOWN},
        {SDL_CONTROLLER_BUTTON_DPAD_LEFT, OSK_BTN_LEFT}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, OSK_BTN_RIGHT}};
    /* The letters printed on the buttons count: these handhelds have A on the right. Most systems tell SDL so, KNULLI names the
     * buttons by their place (A at the bottom) and needs KES_SWAP=1, which the launcher sets. Where it is wrong the player turns it
     * round in the game's settings. */
    static int by_place = -1;
    if (by_place < 0) by_place = kes_env("KES_SWAP", 0) != 0;
    const int swap = by_place != kes_swapped();
    static u64 held;
    int guide = 0;
    memset(out, 0, sizeof *out);
    s_frame++;
    if (!s_signals) s_signals = 1, signal(SIGTERM, on_quit), signal(SIGINT, on_quit);
    if (s_quit) sceKernelExitProcess(0);
    if (s_pad && !SDL_GameControllerGetAttached(s_pad)) SDL_GameControllerClose(s_pad), s_pad = NULL;
    if (!s_pad) pad_open();
    if (s_pad) {
        SDL_GameControllerUpdate();
        for (u32 i = 0; i < sizeof k / sizeof *k; i++)
            if (SDL_GameControllerGetButton(s_pad, swap && k[i].sdl < 4 ? k[i].sdl ^ 1 : k[i].sdl)) out->buttons |= k[i].osk;
        if (SDL_GameControllerGetAxis(s_pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 8000) out->buttons |= OSK_BTN_L;
        if (SDL_GameControllerGetAxis(s_pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 8000) out->buttons |= OSK_BTN_R;
        out->lx = axis(SDL_CONTROLLER_AXIS_LEFTX), out->ly = -axis(SDL_CONTROLLER_AXIS_LEFTY);
        out->rx = axis(SDL_CONTROLLER_AXIS_RIGHTX), out->ry = -axis(SDL_CONTROLLER_AXIS_RIGHTY);
        guide = SDL_GameControllerGetButton(s_pad, SDL_CONTROLLER_BUTTON_GUIDE);
        if (!guide && (out->buttons & (OSK_BTN_SELECT | OSK_BTN_START)) != (OSK_BTN_SELECT | OSK_BTN_START)) held = 0;
        else if (!held) held = kes_time_us();
        else if (guide && (out->buttons & (OSK_BTN_UP | OSK_BTN_DOWN | OSK_BTN_LEFT | OSK_BTN_RIGHT))) held = kes_time_us(); /* see below */
        else if (kes_time_us() - held > 1500000u) sceKernelExitProcess(0);
    }
    const int keys = keys_file(out);
    static u32 before;
    s_own = out->buttons & ~before, before = out->buttons;
    /* Menus know one pair of shoulder buttons, and their hints name now the upper and now the lower one: there both are it. */
    static int s_menu;
    const int menu = osk_ui_active() || osk_app_race_menu_open();
    if (menu) {
        if (out->buttons & EXT_L2) out->buttons |= OSK_BTN_L;
        if (out->buttons & EXT_R2) out->buttons |= OSK_BTN_R;
        out->buttons &= ~(EXT_L2 | EXT_R2);
    } else if (s_pad && s_sticks < 2 && !keys) sticks_missing(out, guide);
    if (menu != s_menu) s_menu = menu, s_prev |= out->buttons & (OSK_BTN_L | OSK_BTN_R); /* held since before is no press */
    osk_input_apply_deadzone(&out->lx, &out->ly, s_deadzone);
    osk_input_apply_deadzone(&out->rx, &out->ry, s_deadzone);
    out->pressed = out->buttons & ~s_prev;
    /* Start while Select is held shows the engine's numbers. Here that waits until Start is let go, soon: held, the two end the
     * game. */
    static u64 both;
    const int select = !!(out->buttons & OSK_BTN_SELECT), start = !!(out->buttons & OSK_BTN_START);
    if (select && (out->pressed & OSK_BTN_START)) both = kes_time_us(), out->pressed &= ~OSK_BTN_START;
    s_prev = out->buttons;
    if (both && !start) {
        if (select && kes_time_us() - both < 700000u) out->buttons |= OSK_BTN_START, out->pressed |= OSK_BTN_START;
        both = 0;
    }
}
