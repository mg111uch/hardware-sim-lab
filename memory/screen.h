#ifndef OHL_SCREEN_H
#define OHL_SCREEN_H

#include "component.h"
#include <stddef.h>

/* SCREEN16 character display (memory/I/O peripheral):
 *   in[0..15] = char data word (low byte = ASCII character)
 *   in[16]    = strobe / write enable (character latched on clock edge)
 *   out[0]    = ready (SIG_1)
 *
 * Text can also be streamed into the display with screen16_feed() (used when
 * attached to a CPU16 console), and read back with screen16_text(). */
#define OHL_SCREEN_CAP 8192

Component *screen16_create(const char *name);
void       screen16_feed(Component *screen, const char *text, size_t len);
int        screen16_text(const Component *screen, char *buf, int cap);
void       screen16_clear(Component *screen);
void       screen16_backspace(Component *screen);
uint32_t   screen16_char_count(const Component *screen);

#endif
