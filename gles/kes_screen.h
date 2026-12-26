/* A picture of another shape than the Vita's 16 : 9 (screen.py puts these into the engine). The interface is drawn on a sheet of
 * 960 x 544: it keeps its proportions, across the whole width, and the height that is left over goes between its parts. */
#ifndef KES_SCREEN_H
#define KES_SCREEN_H
#include <stddef.h>
#include "kes_pad.h"

int kes_size_take(unsigned w, unsigned h); /* res= of quality.txt: 1 if it is a size of our own, which it is from then on */
int kes_size_is(unsigned w, unsigned h);
int kes_fps(void); /* pictures a second: 60, 40 or 30 (KES_FPS; gxm_gles.c) */
float kes_aspect(void);
float kes_ui_height(void); /* of the whole screen, in the sheet's units: 544, 640 on a 3 : 2 screen, 720 on a 4 : 3 one */
const unsigned *kes_light(unsigned *phase, unsigned busy); /* pixels of the picture for the eye adaptation (gxm_gles.c); NULL: none of this one */
/* The menus' size: they are the original's, which move their parts to the edges of the stage's "visible" rectangle, as they do on a
 * 4 : 3 television. They are told of a smaller one and drawn larger by as much. KES_UI=133: a third larger than on a Vita. */
float kes_ui_size(void);
void kes_ui_movie(const char *file); /* the menu that is opened or drawn from now on, NULL: none */
void kes_ui_rect(float w, float h, double rect[4]); /* what it sees of its stage: x, y, width, height */
struct SwfPlayer;
void kes_ui_fit(struct SwfPlayer *p, const char *file); /* the few parts that do not find their edge themselves */
void kes_ui_step(struct SwfPlayer *p, const char *file); /* and those that move while it is open */
float kes_ui_wide(void); /* a menu's stage: how much of its 1280 is seen, and how much of its 720 is cut off above and below */
float kes_ui_cut(void);
float kes_ui_over(void); /* the screen's height over that of what the map sees */
void kes_ui_item(float pos[3], float *size, int magic); /* where its item is shown */
#define KES_TALK_X (kes_ui_wide() < 900.f ? 117.f : 0.f) /* how far a conversation goes to the left and up, to show its choices */
#define KES_TALK_Y (kes_ui_wide() < 900.f ? 60.f : 0.f)
float kes_ui_book(void); /* how much larger the open book is */
void kes_prompt(const float *first, size_t stride, unsigned n); /* what stands under the crosshair (x, y, w, h each): stays together there */
void kes_place(float *xy, size_t stride, int fixed); /* moves a quad's four corners; fixed: a map with things drawn over it */

#endif