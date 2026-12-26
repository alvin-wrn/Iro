/* Where the pixels of a layer come from, when they were not painted: a picture or
   some text. They are made again from there each time the layer is scaled or
   turned, so it never loses quality. Nobody changes one that is in a layer. */
#ifndef IRO_DOC_ORIGIN_H
#define IRO_DOC_ORIGIN_H

#include "core/base.h"
#include "doc/form.h"

typedef enum { ORIGIN_IMAGE, ORIGIN_TEXT, ORIGIN_SHAPE } OriginKind;
typedef enum { CAP_FLAT, CAP_ROUND, CAP_SQUARE, CAPS } LineCap;
typedef enum { JOIN_MITER, JOIN_ROUND, JOIN_BEVEL, JOINS } LineJoin;
typedef enum { TEXT_LEFT, TEXT_CENTER, TEXT_RIGHT, TEXT_ALIGNS } TextAlign;
typedef enum { TEXT_TOP, TEXT_MIDDLE, TEXT_BOTTOM, TEXT_SPREAD, TEXT_STANDS } TextStand;       /* spread: from the top to the bottom, with lines further apart */
/* Down: in columns, where letters of the east stand and the others lie; upright: all of them stand. */
typedef enum { FLOW_ACROSS, FLOW_DOWN, FLOW_UPRIGHT, TEXT_FLOWS } TextFlow;
typedef enum { TEXT_FREE, TEXT_ALONG, TEXT_INSIDE, TEXT_PLACES } TextPlace;    /* by itself, along a curve, or inside of an outline */

/* What was painted on a letter. Under it what there is stays by `keep` of 255, and then `paint`
   is added. Its pixels go to the letter in sizes, from where it begins, so it goes wherever
   the letter goes; in another font it takes the place of the letter that is there. */
typedef struct {
    volatile long refs;
    int w, h;
    double m[9];                /* from its pixels to the letter, as in Affine */
    double box[4];              /* where the letter had ink, in sizes too; all 0 when it had none */
    u32 *paint;                 /* premultiplied, w * h; these three are in one piece */
    u8 *keep, *mine;            /* mine: those of this letter; the others are its surroundings */
} Retouch;
Retouch *retouch_new(int w, int h);     /* NULL when there is no memory */
Retouch *retouch_ref(Retouch *r);
void retouch_free(Retouch *r);
/* A letter drawn by hand, and whether all those of the text that are the same letter look so. */
typedef struct { Form *f; bool all; } Variant;
typedef struct { int at; u32 form; } Pick;      /* that letter looks so, whatever the others do; 0: as the font says */
typedef struct { int at; Retouch *r; } Touch;   /* at: the byte of the text where the letter begins */

typedef struct { char res[128], family[96], style[64]; int face; } Spare;      /* another font, for what those before do not have. Without res it is looked for by its name */

typedef struct {
    volatile long refs;
    OriginKind kind;
    char res[128];              /* the resource of the project: the picture, or the font */
    double m[9];                /* from its own pixels to the canvas, as in Affine */
    int w, h;                   /* of the picture */
    /* text; its own pixels begin where the first line stands */
    char *text;                 /* UTF-8, lines ended by \n */
    char family[96], style[64]; /* to look for the font when the file is not there */
    int face;                   /* which one of the file */
    double size;                /* in pixels */
    double leading;             /* from line to line, in sizes; 0: what the font says */
    double tracking;            /* added to each letter, in thousandths of the size */
    double wide;                /* of the box where lines are cut to fit; 0: they are as long as they are */
    double high;                /* of that box; 0: as much as there is. With it the text begins at the corner of the box, and not where its first line stands */
    TextAlign align;
    TextStand stand;            /* in the height of its box */
    TextFlow flow;
    bool rightward;             /* columns go to the right, and not to the left */
    bool fill;                  /* each line is made as big as it takes to fill its box, its outline or its curve */
    TextPlace place;
    Form *rail;                 /* that curve or that outline, in the plane of the text; or NULL */
    double slide, rise;         /* along the curve, and away from it, in pixels */
    Spare *spare;               /* in the order they are asked */
    int spares;
    u32 color;                  /* 0xFFRRGGBB; of a drawing, what fills it, or 0: nothing does */
    /* a drawing: its curves are the only form it has, in its own pixels; its name is in `family` */
    u32 ink;                    /* the colour of its line */
    double line;                /* how wide it is; 0: it has none */
    double round;               /* the radius of its corners between straight sides */
    LineCap cap;
    LineJoin join;
    Touch *touch;               /* in the order they were painted */
    int touches;
    Variant *form;
    int forms;
    Pick *pick;                 /* in the order of the text */
    int picks;
} Origin;

Origin *origin_new(const Origin *like, const char *text);       /* a copy to be changed, with that text or its own when NULL */
void origin_bare(Origin *o);                            /* a copy by value lets go of its text and of all that belongs to its letters, which is of the other */
/* With another text. What was painted, and how each one looks, stays on the letters that are still there. */
Origin *origin_saying(const Origin *o, const char *text);
Origin *origin_ref(Origin *o);                          /* both accept NULL */
void origin_free(Origin *o);
/* The curves that are changed on the canvas: those of a drawing, or that where a text goes. */
static inline const Form *origin_drawn(const Origin *o) { return !o ? NULL : o->kind == ORIGIN_SHAPE && o->forms ? o->form[0].f : o->kind == ORIGIN_TEXT && o->place ? o->rail : NULL; }
static inline const Form *origin_shape(const Origin *o) { return o && o->kind == ORIGIN_SHAPE && o->forms ? o->form[0].f : NULL; }
Origin *origin_railed(const Origin *o, TextPlace place, Form *rail);     /* another one, that goes there; it holds the form */
void origin_name(const Origin *o, char *out, size_t cap);       /* for the layer: the first line, or the file */

/* ---- letters drawn by hand ---- */

const Form *origin_form(const Origin *o, int at, u32 cp);       /* the one the letter in that byte has; NULL: that of the font */
const Form *origin_variant(const Origin *o, u32 id);
u32 origin_usual(const Origin *o, u32 cp);                      /* the one for all those letters, or 0 */
/* Each one gives another origin. */
Origin *origin_with(const Origin *o, Form *f, bool all);        /* it, or in the place of the one with its id */
Origin *origin_renew(const Origin *o);                          /* for a copy: its letters are others too */
Origin *origin_without(const Origin *o, u32 id);
Origin *origin_all(const Origin *o, u32 cp, u32 id);            /* all of them look so, with no exceptions; 0: as in the font */
Origin *origin_pick(const Origin *o, int at, u32 id);           /* only that one; when it is as the others, it is as they are from then on */

#endif
