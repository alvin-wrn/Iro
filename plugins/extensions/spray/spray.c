/* Spray: a tool that scatters small drops around the pointer. */
#include "iro.h"
#include <math.h>
#include <string.h>

#define ICON "M9 10.500h6a1.500 1.500 0 0 1 1.500 1.500v7a1.500 1.500 0 0 1-1.500 1.500H9A1.500 1.500 0 0 1 7.500 19v-7A1.500 1.500 0 0 1 9 10.500zM10 10.500V7.500h4v3M12 7.500V5.500M6 4v.1M3.500 6v.1M6.500 7v.1M4 9v.1"

static const IroHost *iro;
static double size = 120, drop = 4, amount = 24;
static uint32_t seed = 0x9E3779B9;

static float chance(void)       /* from 0 to 1 */
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return (float)(seed >> 8) / 16777216.f;
}

static void puff(IroPointer p)
{
    for (int i = 0; i < (int)amount; i++) {
        float a = chance() * 6.2831853f, d = sqrtf(chance()) * (float)size / 2, s = (float)drop * (.4f + chance());
        iro->stroke_dab(p.x + cosf(a) * d, p.y + sinf(a) * d, s, .35f + .65f * chance());
    }
}

static void down(IroPointer p, void *user)
{
    (void)user;
    iro->stroke_begin(&(IroBrush){ .color = iro->color(), .size = (float)drop, .hardness = .8f, .opacity = 1, .flow = 1, .spacing = 1 });
    puff(p);
}

static void move(IroPointer p, void *user) { (void)user; puff(p); }
static void up(IroPointer p, void *user) { (void)p; (void)user; iro->stroke_end(); }
static float diameter(void *user) { (void)user; return (float)size; }

static float options(IroRect r, void *user)
{
    int es = !strncmp(iro->language(), "es", 2);
    (void)user;
    iro->slider("size", (IroRect){ r.x, r.y, r.w, 40 }, es ? "Tamaño" : "Size", &size, 5, 800, " px");
    iro->slider("drop", (IroRect){ r.x, r.y + 46, r.w, 40 }, es ? "Gota" : "Drop", &drop, 1, 40, " px");
    iro->slider("amount", (IroRect){ r.x, r.y + 92, r.w, 40 }, es ? "Cantidad" : "Amount", &amount, 1, 200, "");
    return 132;
}

IRO_EXPORT int iro_extension(const IroHost *host, IroExtension *self)
{
    if (host->api != IRO_API) return 0;
    iro = host;
    return iro->add_tool(self, &(IroTool){
        .id = "spray", .name = strncmp(iro->language(), "es", 2) ? "Spray" : "Aerosol", .icon = ICON,
        .down = down, .move = move, .up = up, .options = options, .size = diameter });
}
