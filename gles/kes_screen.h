/* A picture of another shape than the Vita's 16 : 9 (screen.py puts these into the engine). The interface is drawn on a sheet of
 * 960 x 544: it keeps its proportions, across the whole width, and the height that is left over goes between its parts. */
#ifndef KES_SCREEN_H
#define KES_SCREEN_H
#include <stddef.h>

int kes_size_take(unsigned w, unsigned h); /* res= of quality.txt: 1 if it is a size of our own, which it is from then on */
int kes_size_is(unsigned w, unsigned h);
float kes_aspect(void);
float kes_ui_height(void); /* of the whole screen, in the sheet's units: 544, 640 on a 3 : 2 screen, 720 on a 4 : 3 one */
const unsigned *kes_light(unsigned *phase, unsigned busy); /* pixels of the picture for the eye adaptation (gxm_gles.c); NULL: none of this one */
void kes_place(float *xy, size_t stride, int fixed); /* moves a quad's four corners; fixed: a map with things drawn over it */

#endif