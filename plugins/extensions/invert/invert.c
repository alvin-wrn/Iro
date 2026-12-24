/* Invert: the smallest filter there can be. */
#include "iro.h"
#include <string.h>

static const IroHost *iro;

/* Premultiplied, so the opposite of a channel is the alpha minus it. */
static void invert(uint32_t *px, int stride, int x, int y, int w, int h, void *user)
{
    (void)x; (void)y; (void)user;
    for (int j = 0; j < h; j++, px += stride)
        for (int i = 0; i < w; i++) {
            uint32_t a = px[i] >> 24;
            px[i] = a << 24 | (a * 0x010101u - (px[i] & 0xFFFFFF));
        }
}

static void run(void *user) { (void)user; iro->filter(invert, NULL); }
static int enabled(void *user) { (void)user; return iro->picture_size(NULL, NULL); }

IRO_EXPORT int iro_extension(const IroHost *host, IroExtension *self)
{
    if (host->api != IRO_API) return 0;
    iro = host;
    return iro->add_command(self, &(IroCommand){
        .id = "invert", .label = strncmp(iro->language(), "es", 2) ? "Invert colors" : "Invertir colores",
        .icon = "M12 4a8 8 0 1 0 0 16zM12 4a8 8 0 0 1 0 16", .menus = "edit canvas", .key = 'I', .run = run, .enabled = enabled });
}
