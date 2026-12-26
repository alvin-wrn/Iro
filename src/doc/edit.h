/* Changes to the project other than its pixels: canvases, layers and guides.
   Each can be undone, except choosing. */
#ifndef IRO_DOC_EDIT_H
#define IRO_DOC_EDIT_H

#include "doc/select.h"

typedef enum {
    /* the project */
    EDIT_PROJECT,           /* text: name; a: mode; b: print; c: unit; v: dpi; d: Media + 1; m[0]: aspect of the pixel; 0 = as it was */
    EDIT_RESOURCE_ADD,      /* path */
    EDIT_RESOURCE_DELETE,   /* a: which one; the file stays where it is */
    /* the canvases; `canvas` says which, 0 = the active one */
    EDIT_CANVAS_ADD,        /* made: the canvas, which it takes */
    EDIT_CANVAS_DELETE,
    EDIT_CANVAS_COPY,       /* text: what to add to the name */
    EDIT_CANVAS_CHOOSE,
    EDIT_CANVAS_NAME,       /* text */
    EDIT_CANVAS_ORDER,      /* a: its new place */
    EDIT_CANVAS_SIZE,       /* a, b: size; c, d: where the old corner goes */
    EDIT_CANVAS_PAPER,      /* a: 0xFFRRGGBB, or 0 */
    EDIT_CANVAS_TURN,       /* a: one of Turn, with everything on it */
    EDIT_SELECT,            /* select; with a gesture, from what was selected when it began */
    /* the layers of that canvas; `layer` says which, 0 = the active one */
    EDIT_LAYER_ADD,         /* text: name, to which a number is added */
    EDIT_LAYER_DELETE,
    EDIT_LAYER_COPY,        /* text: what to add to the name */
    EDIT_LAYER_CHOOSE,
    EDIT_LAYER_NAME,        /* text */
    EDIT_LAYER_ORDER,       /* a: its new place, from the bottom */
    EDIT_LAYER_OPACITY,     /* a: 0 to 100 */
    EDIT_LAYER_BLEND,       /* a */
    EDIT_LAYER_HIDDEN, EDIT_LAYER_LOCKED, EDIT_LAYER_KEEP_ALPHA,    /* a: yes or no */
    EDIT_LAYER_MERGE,       /* with the one below */
    EDIT_LAYER_FLATTEN,     /* all that are seen, into one */
    EDIT_LAYER_CLEAR,
    EDIT_LAYER_SHIFT,       /* a, b: from where it was when the gesture began */
    EDIT_LAYER_TURN,        /* a: one of Turn, around the middle of what it has */
    EDIT_LAYER_SCALE,       /* m: degrees, how many times wider and higher, around the middle, and how far it goes then; or with c, all of it as in Affine; b: smooth; as SHIFT, from the beginning of the gesture */
    EDIT_LAYER_ORIGIN,      /* origin; path: its file, when the project may not have it yet; store: its pixels, if they
                               are made. `layer`: the one that changes, or the id of a new one. a: with the
                               retouches it brings; otherwise those that are there stay */
    EDIT_LAYER_RASTER,      /* it becomes a painted one; with `store`, a new layer with those pixels, called text */
    EDIT_LAYER_EFFECTS,     /* fx: all it has now, or NULL */
    EDIT_LAYER_BAKE,        /* its effects become its pixels */
    EDIT_LAYER_WHITE,       /* a, b: the place that has to be white or grey, and c how far around to look; c: 0, it is guessed.
                               Goes to its colour effect, which is added when it has none */
    EDIT_LAYER_FOLLOW,      /* a: the id of the layer it moves with, or 0 */
    EDIT_LAYER_TWIN,        /* a: the id of the text that says the same, in any canvas, or 0 */
    EDIT_LAYER_LIVE,        /* a: 0, a new one that shows this one, called text and with the kind, angle, size and distance of `live`
                               (b: beside it); 1, how this one is seen from now on */
    EDIT_LAYER_UNTOUCH,     /* nothing is painted on its letters any more */
    /* the letters drawn by hand of a text; node: the id of which one, or 0, that of the font */
    EDIT_LETTER_NEW,        /* another one for the letter a, with that id; up: like that one, or 0, as the font has it; ids: the bytes where it
                               goes, and b: everywhere; 2, everywhere if there was none for that letter */
    EDIT_LETTER_PUT,        /* form: how the one with its id is now */
    EDIT_LETTER_DELETE,
    EDIT_LETTER_ALL,        /* all the letters a are that one */
    EDIT_LETTER_PICK,       /* ids: only those, by the byte where each one begins */
    /* With a selection, CLEAR, SHIFT, TURN and SCALE only touch that part of a painted layer,
       and COPY only takes that part */
    EDIT_LAYER_MASK,        /* a: 0, it goes; 1, what is selected is seen; 2, it is hidden; 3, the other way round */
    EDIT_LAYER_MASK_BAKE,   /* what it hides is gone, and so is the mask */
    EDIT_LAYER_MASK_OFF,    /* a: yes or no */
    EDIT_LAYER_ON_MASK,     /* a: yes or no; choosing, not a change */
    /* the guides of that canvas; a: which one */
    EDIT_GUIDE_ADD,         /* b: is it vertical; v: where */
    EDIT_GUIDE_MOVE,        /* v: where; only of a vertical or a horizontal one */
    EDIT_GUIDE_PUT,         /* guide: how it is now; a: -1, a new one, with its id if it has it already; b: which key place of a line with ends was dragged, or 0 */
    EDIT_GUIDE_DELETE, EDIT_GUIDE_CLEAR,
    EDIT_GUIDE_LAYER,       /* b: the id of the layer it goes with, or 0 */
    /* what ties guides, layers and the origin; those that cannot be true with the others are refused */
    EDIT_RELATION_ADD,      /* relation, with its id if it has it already; b, c: for the ends that are layers, which spot of what they have (0 to 8 by rows, 4 the middle), when they do not say it */
    EDIT_RELATION_VALUE,    /* a: its id; v: how much from now on; less than 0, on the other side */
    EDIT_RELATION_DELETE,   /* a: its id, or 0 for all */
    EDIT_RELATION_PLACE,    /* a: its id; v: its `away`, where its number is seen */
    /* how layers, guides and groups are arranged; node: the id of which one, or ids: of several */
    EDIT_NODE_MOVE,         /* up: the group it goes in, the layer a guide goes with, or 0; before: which one it goes over, or 0, under all */
    EDIT_NODE_NAME,         /* text */
    EDIT_NODE_HIDDEN, EDIT_NODE_LOCKED,     /* a: yes or no */
    EDIT_NODE_DELETE,       /* a group, with all that is in it */
    EDIT_GROUP_ADD,         /* text: name; what goes in it, or nothing */
    EDIT_GROUP_BREAK,       /* what was in it stays */
    EDIT_GROUP_FOLD,        /* a: yes or no; only how the list is seen */
    EDIT_NODE_REFS          /* a: which references are seen, of a layer or, without node, of the canvas (refs.h) */
} EditKind;

typedef struct Edit {
    EditKind kind;
    u32 canvas, layer;
    int a, b, c, d;
    double v, m[9];
    char text[96], path[520];
    Canvas *made;           /* these six are taken, and so are the curve of guide and ids */
    Selection *select;
    Origin *origin;
    Form *form;
    Store *store;
    Effects *fx;
    Guide guide;            /* what is given holds its curve: guide_hold */
    Relation relation;
    Live live;
    u32 node, up, before, *ids;
    int nids;
    u32 gesture;            /* those with the same one, not 0, are undone together */
} Edit;

void edit_do(Edit e);       /* returns at once, like all of paint.h */
extern u32 (*edit_gesture)(void);      /* the gesture of those that do not say it, while something is being dragged; or NULL */

void edit_select(Selection s, u32 gesture);     /* takes its points */

/* For the paint thread: the project after it, or NULL when nothing changes. */
Project *edit_apply(const Project *now, const Edit *e, const Project *base, bool *undoable, const char **refused);

void edit_free(Edit *e);

/* The pixels of that canvas changed: what is tied to the references of its layers goes with them.
   False when there was nothing to do. moved: other layers went somewhere else too. For the paint thread. */
bool edit_refit(Project *p, int i, bool *moved);

/* While it is on, what effects make is left for later: whoever turned it on dresses the canvases
   before anybody sees them. For many edits one after another, on the paint thread. */
void edit_undressed(bool on);

/* The relations that did not let the last refused edit be done, for showing them. Returns
   how many; *when changes each time. From any thread. */
#define BLAMED_MOST 8
int edit_blamed(u32 id[BLAMED_MOST], u32 *when);

#endif
