/* mkicon in.svg out.ico: the icon of the program, drawn from the logo at each size. */
#include "gfx/svg.h"
#include "platform/fs.h"

static void le(StrBuf *b, u32 v, int bytes)
{
    for (int i = 0; i < bytes; i++) { char c = (char)(v >> (8 * i)); sb_add(b, &c, 1); }
}

int main(int argc, char **argv)
{
    static const int sizes[] = { 16, 20, 24, 32, 40, 48, 64, 128, 256 };
    size_t n;
    char *svg = argc == 3 ? fs_read(argv[1], &n) : NULL;
    if (!svg) { fprintf(stderr, "mkicon in.svg out.ico\n"); return 1; }
    StrBuf head = { 0 }, body = { 0 };
    le(&head, 0, 2); le(&head, 1, 2); le(&head, COUNT(sizes), 2);
    for (int i = 0; i < COUNT(sizes); i++) {
        int s = sizes[i], and_row = (s + 31) / 32 * 4;
        u8 *px = mem_alloc((size_t)(s * s));
        u32 color;
        if (!svg_mask(svg, n, (Mask){ px, s, s, s }, &color)) { fprintf(stderr, "mkicon: not a drawing\n"); return 1; }
        u32 size = 40 + (u32)(s * s * 4 + and_row * s);
        le(&head, (u32)s & 255, 1); le(&head, (u32)s & 255, 1); le(&head, 0, 2);
        le(&head, 1, 2); le(&head, 32, 2); le(&head, size, 4);
        le(&head, 6 + 16 * COUNT(sizes) + (u32)body.n, 4);
        le(&body, 40, 4); le(&body, (u32)s, 4); le(&body, (u32)s * 2, 4); le(&body, 1, 2); le(&body, 32, 2);
        for (int k = 0; k < 6; k++) le(&body, 0, 4);
        for (int y = s - 1; y >= 0; y--) for (int x = 0; x < s; x++) le(&body, (color & 0xFFFFFF) | (u32)px[y * s + x] << 24, 4);
        for (int k = 0; k < and_row * s; k++) le(&body, 0, 1);
        mem_free(px);
    }
    sb_add(&head, body.s, body.n);
    return fs_write(argv[2], head.s, head.n) ? 0 : 1;
}
