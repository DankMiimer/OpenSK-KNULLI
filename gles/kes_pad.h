/* The buttons (screen.py puts these into the engine): as Skyrim has them on an Xbox, or as on a PlayStation, where this port keeps to
 * the Vita's. What the engine calls cross is A, its L is LT, and so on. */
#ifndef KES_PAD_H
#define KES_PAD_H
int kes_xbox(void); /* Journal > System > Settings > Gameplay, kept in data/buttons.txt */
void kes_xbox_set(int on);
int kes_swapped(void); /* the same place: A and B, X and Y are the other way round than the system says */
void kes_swapped_set(int on);
unsigned kes_pad_frame(void); /* counts the looks at the buttons */
unsigned kes_pad_pressed(unsigned pressed); /* in a menu, where LB is LT as well: which one it was */
int kes_pad_has(unsigned button);
void kes_binds_xbox(unsigned *binds);        /* the actions' buttons (OskControlAction), from the Vita's */
void kes_binds_fit(unsigned *binds, const unsigned *vita); /* those of the other layout become this one's; what the player chose himself stays */
unsigned kes_bind(unsigned button); /* as it is kept in them */
void kes_play(unsigned *buttons, unsigned *pressed, const unsigned *mine, const unsigned *vita); /* what the engine is told in play */
void kes_pad_back(int shown); /* "Back" stands on the screen in play: B is that then */
const char *kes_button_picture(unsigned button); /* in the menus' files */
const char *kes_button_word(unsigned button);
const char *kes_control_word(const char *name, unsigned n); /* of the controls that cannot be moved; NULL: another */
#define KES_PICS(find, xbox, other) (kes_xbox() && find("btn_360_" xbox) ? "btn_360_" xbox : "btn_PS3_" other)
#define KES_PIC(find, name) KES_PICS(find, name, name)
#endif