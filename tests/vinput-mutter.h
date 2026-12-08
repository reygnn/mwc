/* vinput's input into Mutter: libei through a RemoteDesktop session (vinput-mutter.c). */
#ifndef VINPUT_MUTTER_H
#define VINPUT_MUTTER_H
#include <stdbool.h>
#include <stdint.h>

/* Whether Mutter's RemoteDesktop is on the session bus. */
bool mutter_offered(void);
/* A session with this keymap, NUL-terminated XKB text; exits on failure. NULL, or the
 * keymap another session has locked, for the caller to check and free. */
char *mutter_start(const char *keymap);
/* Each returns NULL once Mutter has handled the event, or what went wrong. */
const char *mutter_motion(double x, double y);
const char *mutter_button(uint32_t button, bool pressed);
const char *mutter_key(uint32_t code, bool pressed);
const char *mutter_wheel(int steps);
const char *mutter_scroll(double dx, double dy);
const char *mutter_caps(bool on);
const char *mutter_group(uint32_t group);

#endif
