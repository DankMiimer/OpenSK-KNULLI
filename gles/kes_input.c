/* Buttons and sticks from SDL (engine/platform/input.h). Holding the menu button for a second and a half ends the game. */
#include "platform/input.h"

#include <SDL2/SDL.h>
#include <psp2/kernel/processmgr.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "kes.h"

int osk_ui_active(void);          /* ui/ui.h */
int osk_app_race_menu_open(void); /* app/app.h */

#define EXT_L3 0x0002u /* as game/settings.h has them */
#define EXT_R3 0x0004u
#define EXT_L2 0x0400u
#define EXT_R2 0x0800u

static SDL_GameController *s_pad;
static u32 s_prev;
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
    if (s_pad) printf("kes: controller '%s'\n", SDL_GameControllerName(s_pad));
}
static f32 axis(SDL_GameControllerAxis a) {
    const f32 v = (f32)SDL_GameControllerGetAxis(s_pad, a) / 32767.f;
    return v < -1.f ? -1.f : v;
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
    /* SDL names the four buttons by their place (A at the bottom); these handhelds print A on the right one. The printed
     * letters count, KES_PAD=position turns that off. */
    static int by_label = -1;
    if (by_label < 0) { const char *e = getenv("KES_PAD"); by_label = !(e && !strcmp(e, "position")); }
    static u64 held;
    memset(out, 0, sizeof *out);
    if (!s_signals) s_signals = 1, signal(SIGTERM, on_quit), signal(SIGINT, on_quit);
    if (s_quit) sceKernelExitProcess(0);
    if (s_pad && !SDL_GameControllerGetAttached(s_pad)) SDL_GameControllerClose(s_pad), s_pad = NULL;
    if (!s_pad) pad_open();
    if (s_pad) {
        SDL_GameControllerUpdate();
        for (u32 i = 0; i < sizeof k / sizeof *k; i++)
            if (SDL_GameControllerGetButton(s_pad, by_label && k[i].sdl < 4 ? k[i].sdl ^ 1 : k[i].sdl)) out->buttons |= k[i].osk;
        if (SDL_GameControllerGetAxis(s_pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 8000) out->buttons |= OSK_BTN_L;
        if (SDL_GameControllerGetAxis(s_pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 8000) out->buttons |= OSK_BTN_R;
        out->lx = axis(SDL_CONTROLLER_AXIS_LEFTX), out->ly = -axis(SDL_CONTROLLER_AXIS_LEFTY);
        out->rx = axis(SDL_CONTROLLER_AXIS_RIGHTX), out->ry = -axis(SDL_CONTROLLER_AXIS_RIGHTY);
        if (!SDL_GameControllerGetButton(s_pad, SDL_CONTROLLER_BUTTON_GUIDE)) held = 0;
        else if (!held) held = kes_time_us();
        else if (kes_time_us() - held > 1500000u) sceKernelExitProcess(0);
    }
    /* Menus know one pair of shoulder buttons, and their hints name now the upper and now the lower one: there both are it. */
    static int s_menu;
    const int menu = osk_ui_active() || osk_app_race_menu_open();
    if (menu) {
        if (out->buttons & EXT_L2) out->buttons |= OSK_BTN_L;
        if (out->buttons & EXT_R2) out->buttons |= OSK_BTN_R;
        out->buttons &= ~(EXT_L2 | EXT_R2);
    }
    keys_file(out);
    if (menu != s_menu) s_menu = menu, s_prev |= out->buttons & (OSK_BTN_L | OSK_BTN_R); /* held since before is no press */
    osk_input_apply_deadzone(&out->lx, &out->ly, s_deadzone);
    osk_input_apply_deadzone(&out->rx, &out->ry, s_deadzone);
    out->pressed = out->buttons & ~s_prev;
    s_prev = out->buttons;
}
