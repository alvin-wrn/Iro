/* Palette: a tab with the colours you keep, and an entry in the context menu of
   the colour panel and of the canvas to keep the one in use. Left click takes a
   colour; right click lets it go. */
#include "iro.h"
#include <stdio.h>
#include <string.h>

#define MOST 96
#define ICON "M4.500 5.500h15v13h-15zM4.500 12h15M9.500 5.500v13M14.500 5.500v13"

static const IroHost *iro;
static IroExtension *me;
static uint32_t colors[MOST] = {
    0xFFD9C6B0, 0xFF1C1712, 0xFFF6F1EA, 0xFFB5523B, 0xFFE0A458, 0xFF6B8F71, 0xFF3E6B89, 0xFF5B4B8A
};
static int count = 8;

static int spanish(void) { return !strncmp(iro->language(), "es", 2); }

static FILE *file(const wchar_t *mode)
{
    /* the folder is UTF-8; the C library wants UTF-16 to open it */
    wchar_t path[700];
    char s[700];
    size_t n = 0;
    snprintf(s, sizeof s, "%s\\colors.txt", me->folder);
    for (const unsigned char *p = (const unsigned char *)s; *p && n < 699;) {
        unsigned c = *p++;
        int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (more) c &= 0x3Fu >> more;
        while (more-- && *p) c = c << 6 | (*p++ & 0x3F);
        if (c > 0xFFFF) { path[n++] = (wchar_t)(0xD800 + ((c - 0x10000) >> 10)); c = 0xDC00 + ((c - 0x10000) & 0x3FF); }
        path[n++] = (wchar_t)c;
    }
    path[n] = 0;
    return _wfopen(path, mode);
}

static void load(void)
{
    FILE *f = file(L"r");
    unsigned c;
    if (!f) return;
    for (count = 0; count < MOST && fscanf(f, "%x", &c) == 1; count++) colors[count] = 0xFF000000u | c;
    fclose(f);
}

static void save(void)
{
    FILE *f = file(L"w");
    if (!f) return;
    for (int i = 0; i < count; i++) fprintf(f, "%06X\n", (unsigned)colors[i] & 0xFFFFFF);
    fclose(f);
}

static void keep(void *user)
{
    uint32_t c = iro->color();
    (void)user;
    for (int i = 0; i < count; i++) if (colors[i] == c) return;
    if (count == MOST) return;
    colors[count++] = c;
    save();
    iro->redraw();
    iro->open_panel(me, "palette");
}

static void draw(IroRect r, void *user)
{
    (void)user;
    float x = r.x + 12, y = r.y + 8, s = 30, gap = 6, right = r.x + r.w - 12;
    int gone = -1;
    for (int i = 0; i < count; i++) {
        char id[16], tip[16];
        snprintf(id, sizeof id, "c%d", i);
        snprintf(tip, sizeof tip, "#%06X", (unsigned)colors[i] & 0xFFFFFF);
        if (x + s > right && x > r.x + 12) { x = r.x + 12; y += s + gap; }
        IroRect b = { x, y, s, s };
        int what = iro->area(id, b, tip);
        if (what & 1) iro->fill((IroRect){ x - 2, y - 2, s + 4, s + 4 }, 9, iro->theme_color(IRO_COLOR_HOVER));
        iro->fill(b, 7, colors[i]);
        if (what & 4) iro->set_color(colors[i]);
        if (what & 8) gone = i;
        x += s + gap;
    }
    if (gone >= 0) {
        memmove(colors + gone, colors + gone + 1, (size_t)(count - gone - 1) * sizeof *colors);
        count--;
        save();
        iro->redraw();
    }
    const char *add = spanish() ? "Guardar el color actual" : "Keep the current color";
    if (iro->button("add", (IroRect){ r.x + 12, y + s + 12, iro->text_width(1, 13, add) + 28, 32 }, add, 0)) keep(NULL);
}

IRO_EXPORT int iro_extension(const IroHost *host, IroExtension *self)
{
    if (host->api != IRO_API) return 0;
    iro = host;
    me = self;
    load();
    iro->add_panel(self, &(IroPanel){ .id = "palette", .title = spanish() ? "Paleta" : "Palette", .icon = ICON, .side = IRO_SIDE_RIGHT, .size = 280, .draw = draw });
    iro->add_command(self, &(IroCommand){ .id = "keep", .label = spanish() ? "Guardar color en la paleta" : "Keep color in the palette", .icon = ICON, .menus = "color canvas edit", .run = keep });
    return 1;
}
