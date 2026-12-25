/* Sound through SDL (engine/audio/device.h): 48 kHz, stereo. Without a sound device the game runs on, silent. */
#include "audio/device.h"

#include <SDL2/SDL.h>
#include <stdio.h>

static SDL_AudioDeviceID s_dev;
static u32 s_bytes;

int osk_audio_device_open(u32 grain) {
    SDL_AudioSpec want = {.freq = 48000, .format = AUDIO_S16SYS, .channels = 2, .samples = (Uint16)(grain < 1024u ? 1024u : grain)}, have;
    s_bytes = grain * 4u;
    if (SDL_WasInit(SDL_INIT_AUDIO) || SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) s_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!s_dev) {
        fprintf(stderr, "kes: no sound: %s\n", SDL_GetError());
        return 0;
    }
    printf("kes: sound through %s, %d frames\n", SDL_GetCurrentAudioDriver(), have.samples);
    SDL_PauseAudioDevice(s_dev, 0);
    return 0;
}
int osk_audio_device_write(const s16 *buf) {
    if (!s_dev) { SDL_Delay(s_bytes / 192u); return 0; } /* 192 bytes a millisecond */
    const u32 most = s_bytes > 6144u ? s_bytes : 6144u; /* kept ahead: 32 ms */
    for (int i = 0; SDL_GetQueuedAudioSize(s_dev) > most; i++) {
        if (i > 500) { /* it does not play any more */
            fprintf(stderr, "kes: the sound stopped\n");
            osk_audio_device_close();
            return 0;
        }
        SDL_Delay(2);
    }
    return SDL_QueueAudio(s_dev, buf, s_bytes) < 0 ? -1 : 0;
}
void osk_audio_device_close(void) {
    if (s_dev) SDL_CloseAudioDevice(s_dev);
    s_dev = 0;
}