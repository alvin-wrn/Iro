#include "ui/theme.h"
#include "core/json.h"

#define IRO_DARK {                                                                          \
    .window = 0xFF161616, .surface = 0xFF212121, .raised = 0xFF2D2D2D, .hover = 0xFF383838, \
    .press = 0xFF454545, .text = 0xFFDCDCDC, .muted = 0xFF949494, .accent = 0xFFD9C6B0,     \
    .on_accent = 0xFF1A1A1A, .popup = 0xFF292929, .pasteboard = 0xFF1A1A1A,                 \
    .checker_a = 0xFF3C3C3C, .checker_b = 0xFF303030, .danger = 0xFFDC6E62, .shadow = 0x99000000 }

Theme theme = IRO_DARK;

bool theme_load(const char *json, size_t n)
{
    static const struct { const char *name; size_t at; } names[] = {
        { "window", offsetof(Theme, window) }, { "surface", offsetof(Theme, surface) },
        { "raised", offsetof(Theme, raised) }, { "hover", offsetof(Theme, hover) },
        { "press", offsetof(Theme, press) }, { "text", offsetof(Theme, text) },
        { "muted", offsetof(Theme, muted) }, { "accent", offsetof(Theme, accent) },
        { "onAccent", offsetof(Theme, on_accent) }, { "popup", offsetof(Theme, popup) },
        { "pasteboard", offsetof(Theme, pasteboard) }, { "checkerA", offsetof(Theme, checker_a) },
        { "checkerB", offsetof(Theme, checker_b) }, { "danger", offsetof(Theme, danger) },
        { "shadow", offsetof(Theme, shadow) },
    };
    JsonDoc d;
    if (!json_parse(&d, json, n)) return false;
    Theme t = IRO_DARK;
    for (int i = 0; i < COUNT(names); i++) {
        const char *s = json_str(d.root, names[i].name, NULL);
        u32 c;
        if (s && parse_hex_color(s, &c)) memcpy((u8 *)&t + names[i].at, &c, sizeof c);
    }
    json_free(&d);
    theme = t;
    return true;
}

u32 color_mix(u32 a, u32 b, float t)
{
    u32 out = 0;
    for (int sh = 0; sh < 32; sh += 8) {
        float x = (float)(a >> sh & 255), y = (float)(b >> sh & 255);
        out |= (u32)(x + (y - x) * t + .5f) << sh;
    }
    return out;
}

u32 color_alpha(u32 c, float a) { return (c & 0xFFFFFF) | (u32)((float)(c >> 24) * a + .5f) << 24; }
