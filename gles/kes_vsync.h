/* When the screen refreshes. Neither eglSwapBuffers nor SDL says it: on Mali's framebuffer driver the call is back long before the
 * picture is up. The refreshes are numbered; the numbers mean nothing but their order. */
#ifndef KES_VSYNC_H
#define KES_VSYNC_H
#include <stdint.h>
void kes_vsync_start(int hz);       /* once there is a window: a thread that looks now and then; hz: what SDL thinks, or 0 */
int64_t kes_vsync_at(uint64_t us);  /* the last refresh before this time (kes_time_us) */
uint64_t kes_vsync_time(int64_t n); /* when a refresh is */
float kes_vsync_every(void);        /* microseconds from one to the next */
const char *kes_vsync_from(void);   /* what tells it */
#endif