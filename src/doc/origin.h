/* Where the pixels of a layer come from, when they were not painted: a picture or
   some text. They are made again from there each time the layer is scaled or
   turned, so it never loses quality. Nobody changes one that is in a layer. */
#ifndef IRO_DOC_ORIGIN_H
#define IRO_DOC_ORIGIN_H

#include "core/base.h"

typedef enum { ORIGIN_IMAGE, ORIGIN_TEXT } OriginKind;
typedef enum { TEXT_LEFT, TEXT_CENTER, TEXT_RIGHT, TEXT_ALIGNS } TextAlign;

typedef struct {
    volatile long refs;
    OriginKind kind;
    char res[128];              /* the resource of the project: the picture, or the font */
    double m[6];                /* from its own pixels to the canvas, as in Affine */
    int w, h;                   /* of the picture */
    /* text; its own pixels begin where the first line stands */
    char *text;                 /* UTF-8, lines ended by \n */
    char family[96], style[64]; /* to look for the font when the file is not there */
    int face;                   /* which one of the file */
    double size;                /* in pixels */
    double leading;             /* from line to line, in sizes; 0: what the font says */
    double tracking;            /* added to each letter, in thousandths of the size */
    double wide;                /* of the box where lines are cut to fit; 0: they are as long as they are */
    TextAlign align;
    u32 color;                  /* 0xFFRRGGBB */
} Origin;

Origin *origin_new(const Origin *like, const char *text);       /* a copy to be changed, with that text or its own when NULL */
Origin *origin_ref(Origin *o);                          /* both accept NULL */
void origin_free(Origin *o);
void origin_name(const Origin *o, char *out, size_t cap);       /* for the layer: the first line, or the file */

#endif
