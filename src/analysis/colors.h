/* The colours of a composition: which there are, how much of each and how much each one pulls, the
   harmony they are nearest to, and what each one does in it. The hues are placed in three wheels,
   as they do not agree: that of OKLab, that of CIELAB and that of HSV. One that is out of the harmony
   is not wrong for it: what matters is how much there is and how much it pulls. */
#ifndef IRO_ANALYSIS_COLORS_H
#define IRO_ANALYSIS_COLORS_H

#include "analysis/weight.h"
#include "color/harmony.h"

typedef enum { WHEEL_OKLAB, WHEEL_LAB, WHEEL_HSV, WHEELS } Wheel;

typedef enum {
    ROLE_NEUTRAL,       /* it goes with any */
    ROLE_FITS,
    ROLE_ACCENT,        /* it fits, there is little of it and it pulls a lot */
    ROLE_CONTRAST,      /* it is out, but so far from the others and so little that it works as an accent */
    ROLE_FAINT,         /* it is out, and is hardly noticed */
    ROLE_STRAY,         /* it is out, and pulls more than its size */
    ROLE_RIVAL,         /* it is out and there is much of it: there are two palettes */
    ROLES
} Role;
extern const char *const role_ids[ROLES];

typedef struct {
    u32 rgb;                    /* 0xFFRRGGBB */
    float lab[3];               /* OKLab */
    double area, pull;          /* the part of the picture, and of its weight */
    double hue[WHEELS];         /* in turns */
    int fits;                   /* in how many wheels */
    int twin;                   /* another one that is nearly the same, or -1 */
    Role role;
    u32 better;                 /* the nearest one that would fit */
} Tone;

#define TONES 8

typedef struct {
    Tone tone[TONES];           /* the one there is most of first */
    int n;
    u8 *of;                     /* the tone of each place; TONES: empty */
    int w, h;
    bool hues;                  /* false: only greys, and no harmony */
    Harmony harmony;
    double turn[WHEELS];        /* where its first hue is */
    double fit;                 /* 0 to 1: how near all of them are to it */
    double inside;              /* the part of the colour that is in it */
    double dark, light;         /* the lightness of nearly the darkest and nearly the lightest, 0 to 1 */
    double warm;                /* the part of the colour that is warm */
} Colors;

void colors_make(Colors *o, const Look *l, const Weight *w);
void colors_free(Colors *o);

#endif
