/* What the parts of the JPEG XL decoder share: the picture, one of its frames, and
   the planes of numbers they work on. */
#ifndef IRO_FILES_JXL_FRAME_H
#define IRO_FILES_JXL_FRAME_H

#include "core/str.h"
#include "files/jxl/modular.h"

/* ---- the picture ---- */

typedef struct { int bits, power; bool real; } Depth;           /* real: written with a point, power: bits of its exponent */
enum { EXTRA_ALPHA, EXTRA_DEPTH, EXTRA_SPOT, EXTRA_MASK, EXTRA_BLACK };
typedef struct { int kind, shift; Depth depth; bool premultiplied; float spot[4]; } Extra;

typedef struct {
    int w, h, turn, extras;
    Depth depth;
    Extra *extra;
    bool xyb, grey, icc, moves, timecodes, preview;
    int pw, ph;                         /* of the preview */
    int white, primaries, curve;        /* as they are numbered in the standard; curve 0: gamma */
    double gamma, wxy[2], pxy[6];
    float nits, opsin[9], bias[3], quant[4], up2[15], up4[55], up8[210];
} Head;

bool head_read(Bits *b, Head *h);
bool head_icc(Bits *b, StrBuf *out);
void head_free(Head *h);
float half_read(Bits *b);
u64 long_read(Bits *b);
void more_skip(Bits *b);                /* what later versions may add */

/* ---- planes: with a margin, for what looks around ---- */

#define MARGIN 8
typedef struct { float *mem, *p; int stride, w, h; } Plane;
bool plane_new(Plane *p, int w, int h);
void plane_free(Plane *p);
void plane_margin(Plane *p, int w, int h);                      /* the margin repeats what is inside, mirrored */

/* ---- a frame ---- */

enum { FRAME_SHOWN, FRAME_LF, FRAME_KEPT, FRAME_SKIPPED };
enum { FLAG_NOISE = 1, FLAG_PATCHES = 2, FLAG_SPLINES = 16, FLAG_LF_FRAME = 32, FLAG_ROUGH_LF = 128 };
enum { MIX_REPLACE, MIX_ADD, MIX_OVER, MIX_ADD_ALPHA, MIX_TIMES };

typedef struct { int how, alpha, source; bool clamp; } Mix;
typedef struct { size_t at, n; } Part;

typedef struct VarDct VarDct;
typedef struct Patches Patches;
typedef struct { Plane *p; int w, h; bool before; } Kept;       /* a frame for later: colour and then the extra ones; before: not yet in its colours */

typedef struct {
    const Head *im;
    int type, group_side, passes, shift[12], downs, down[4], down_last[4], level, save, xq, bq;
    bool exact, ycc, crop, last, before, partial;
    u64 flags;
    u32 duration;
    int hs[3], vs[3], up, *extra_up;
    int x0, y0, w, h, pw, ph;           /* as it says, and before being made bigger */
    Mix mix, *extra_mix;
    bool soft;                          /* gaborish */
    float soft_w[3][2];
    int edges;                          /* EPF: how many times */
    float sharp[8], edge_scale[3], edge_quant, edge_first, edge_last, edge_border, edge_exact;

    int gdim, gx, gy, groups, lgx, lgy, lgroups;
    const u8 *data;
    size_t size;
    Part *part;
    bool one;                           /* all of it in one part, one thing after another */
    Bits all;

    float lf_step[3];
    Tree tree;
    Planes px;
    int colors;                         /* how many of px are of colour */
    VarDct *v;
    Plane color[3], *extra;
    float *sigma;                       /* 1 / how much noise, by blocks of 8 */
    int sw;
    Patches *patches;
    const Plane *lf;                    /* of an earlier frame, or NULL */
    volatile long bad;
} Frame;

/* Its header and where each part is; afterwards, all of its pixels, pw x ph. */
bool frame_open(Frame *f, const Head *im, Bits *b, int w, int h);
bool frame_pixels(Frame *f);
void frame_free(Frame *f);

/* ---- the half with loss ---- */

bool vardct_open(Frame *f, Bits *b);
bool vardct_lf(Frame *f, Bits *b, int g);
bool vardct_blocks(Frame *f, Bits *b, int g);
bool vardct_lf_done(Frame *f);
bool vardct_hf(Frame *f, Bits *b);
void *vardct_group(void);
bool vardct_coefs(Frame *f, Bits *b, int g, int pass, void *group);
void vardct_pixels(Frame *f, int g, void *group);
void vardct_free(Frame *f);

/* Blocks of numbers into pixels: r by c, and what is left in `t`, of the same size. */
void dct_start(void);
void dct_back(const float *in, int r, int c, float *out, int stride, float *t);
/* The other way, for a few: out[v * c + u]. */
void dct_small(const float *in, int stride, int r, int c, float *out);

/* ---- patches and layers ---- */

Patches *patches_read(const Frame *f, Bits *b);
void patches_free(Patches *p);
bool patches_put(Frame *f, const Kept *kept);
void frame_mix(const Frame *f, Plane *canvas);

/* ---- afterwards ---- */

bool filter_chroma(Frame *f);
bool filter_soft(Frame *f);
bool filter_edges(Frame *f);
bool filter_bigger(const Head *im, Plane *p, int w, int h, int times);      /* to w x h */

void color_from_xyb(const Head *im, Plane *p);      /* to sRGB as it is seen */
void color_from_ycc(Plane *p);
void color_to_srgb(const Head *im, Plane *p);       /* from the space the picture says */

#endif
