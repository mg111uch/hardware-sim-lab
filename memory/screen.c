#include "screen.h"
#include "signal.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    char     text[OHL_SCREEN_CAP];
    size_t   len;
    uint32_t chars;
} ScreenData;

static void screen16_destroy(void *data)
{
    free(data);
}

static void screen16_eval(Component *c)
{
    c->out[0] = SIG_1; /* display ready */
}

static void screen16_clock(Component *c)
{
    ScreenData *sd = (ScreenData *)c->data;
    if (!sd || c->in[16] != SIG_1) return;
    uint8_t ch = 0;
    for (int bit = 0; bit < 8; bit++)
        if (c->in[(uint32_t)bit] == SIG_1) ch |= (uint8_t)(1u << bit);
    char s = (char)ch;
    screen16_feed(c, &s, 1);
}

Component *screen16_create(const char *name)
{
    ScreenData *sd = calloc(1, sizeof(*sd));
    if (!sd) abort();
    Component *c = component_create(name, "SCREEN16", 17, 1,
                                    screen16_eval, screen16_clock,
                                    sd, screen16_destroy);
    if (!c) abort();
    c->out[0] = SIG_1;
    return c;
}

void screen16_feed(Component *screen, const char *text, size_t len)
{
    ScreenData *sd = screen && strcmp(screen->kind, "SCREEN16") == 0
                     ? (ScreenData *)screen->data : NULL;
    if (!sd || !text || !len) return;
    for (size_t i = 0; i < len; i++) {
        char ch = text[i];
        if (!ch) continue;
        if (sd->len + 1 >= sizeof(sd->text)) {
            /* Keep the tail of the display when full */
            size_t keep = sizeof(sd->text) / 2;
            memmove(sd->text, sd->text + sd->len - keep, keep);
            sd->len = keep;
        }
        sd->text[sd->len++] = ch;
        sd->text[sd->len] = '\0';
        sd->chars++;
    }
}

int screen16_text(const Component *screen, char *buf, int cap)
{
    ScreenData *sd = screen && strcmp(screen->kind, "SCREEN16") == 0
                     ? (ScreenData *)screen->data : NULL;
    if (!sd || !buf || cap <= 0) return -1;
    int n = (int)sd->len;
    if (n >= cap) n = cap - 1;
    memcpy(buf, sd->text, (size_t)n);
    buf[n] = '\0';
    return n;
}

void screen16_clear(Component *screen)
{
    ScreenData *sd = screen && strcmp(screen->kind, "SCREEN16") == 0
                     ? (ScreenData *)screen->data : NULL;
    if (!sd) return;
    sd->text[0] = '\0';
    sd->len = 0;
    sd->chars = 0;
}

void screen16_backspace(Component *screen)
{
    ScreenData *sd = screen && strcmp(screen->kind, "SCREEN16") == 0
                     ? (ScreenData *)screen->data : NULL;
    if (!sd || !sd->len) return;
    sd->text[--sd->len] = '\0';
    if (sd->chars) sd->chars--;
}

uint32_t screen16_char_count(const Component *screen)
{
    ScreenData *sd = screen && strcmp(screen->kind, "SCREEN16") == 0
                     ? (ScreenData *)screen->data : NULL;
    return sd ? sd->chars : 0;
}
