/* The project: canvases, their layers, and the pixels of each.

   A Project and its Canvases never change once made: an edit makes new ones that
   share everything else with those before. So the interface can look at one while
   the paint thread makes the next, undoing is going back to the one before, and
   saving or exporting takes a copy that costs nothing.

   Only pixels change in place, in blocks that are copied when somebody else is
   holding them, and only the paint thread does it. */
#ifndef IRO_DOC_DOCUMENT_H
#define IRO_DOC_DOCUMENT_H

#include "color/modes.h"
#include "core/base.h"
#include "doc/blend.h"
#include "doc/cover.h"
#include "doc/effects.h"
#include "doc/guide.h"
#include "doc/origin.h"
#include "doc/relation.h"
#include "doc/nest.h"
#include "doc/rules.h"
#include "doc/units.h"
#include "platform/win.h"

#define TILE 256
#define TILE_LEVELS 9                               /* 256, 128, ... 1 */
#define TILE_PIXELS (TILE * TILE * 4 / 3 + 1)       /* all the levels, one after another */
#define CANVAS_MOST 32768                           /* pixels on a side */

/* ---- pixels ---- */

/* Premultiplied BGRA. */
typedef struct { volatile LONG refs; u32 pad[15]; u32 px[TILE * TILE]; } Block;
Block *block_new(void);                 /* transparent; NULL when there is no memory */
Block *block_copy(const Block *b);
Block *block_ref(Block *b);             /* both accept NULL */
void block_free(Block *b);


/* The pixels of a layer: a grid of blocks, NULL where nothing is painted. It
   always covers the canvas, and more when the layer was moved out of it. */
typedef struct Store {
    volatile LONG refs;
    int x0, y0, w, h;                   /* in tiles, from the corner of the canvas */
    Block **at;
    Thumb thumb;
    /* Only in what the effects make: what goes under it and joins with what is there in its
       own way, as light does. It has another under it when there are more. */
    struct Store *under;
    Blend how;
    struct InkLog *ink;                    /* how it was painted, if all of it is known (ink.h); or NULL. Only the paint thread changes it */
} Store;
Store *store_new(int x0, int y0, int w, int h);
Store *store_copy(const Store *s);      /* shares the blocks */
Store *store_ref(Store *s);
void store_free(Store *s);
static inline int store_index(const Store *s, int tx, int ty)
{
    tx -= s->x0;
    ty -= s->y0;
    return tx < 0 || ty < 0 || tx >= s->w || ty >= s->h ? -1 : ty * s->w + tx;
}
static inline Block *store_get(const Store *s, int tx, int ty)
{
    int i = store_index(s, tx, ty);
    return i < 0 ? NULL : s->at[i];
}
u64 store_bytes(const Store *s);
/* The same picture somewhere else, over a canvas of tw by th tiles. */
Store *store_shift(const Store *s, int dx, int dy, int tw, int th);
Store *store_flat(const Store *s);      /* a copy with what goes under it already in it */
/* The part with something in it, in pixels of the canvas. False when it is empty. */
bool store_bounds(const Store *s, int box[4]);

/* What is seen of a canvas: all of its layers together, in tiles that exist only
   while they are on the screen. The interface tries the lock, and comes back
   later if it is taken. */
typedef struct {
    SRWLOCK lock;
    u32 *px;                            /* with its levels; NULL: only paper */
    volatile LONG rev, made, want;      /* up to date when rev == made */
    /* The first layers already together, so that changing one does not mean doing again the
       hundreds that are under it. Only the paint thread has to do with it. */
    u32 *under;
    int under_n;                        /* how many; 0: none, and `under` says nothing */
    /* And the last ones, as what they multiply and then what they add, for while something under
       them is being dragged. Together they are rounded otherwise, so a tile made with them is rough until it is made whole. */
    u32 *over;
    int over_n;
    bool rough;
} Tile;
typedef struct { volatile LONG refs; int n; Tile *tiles; Thumb thumb; } Surface;
Surface *surface_new(int n);
Surface *surface_ref(Surface *s);
void surface_free(Surface *s);
void tile_make_levels(u32 *px, const int box[4]);       /* only what is under that part */

/* ---- the project ---- */

/* A layer that shows what another one of its canvas has, always: its pixels, its mask and its
   effects are those, seen from here. What is done on it is done on the other. */
typedef struct {
    u32 of;                             /* that layer; 0: it is not one of these */
    u32 axis;                           /* the guide it is reflected in, or 0, and then: */
    bool flip;                          /* seen in a mirror */
    double px, py;                      /* the point that everything else is around, and goes with the other layer */
    double angle, size;                 /* degrees clockwise, and times as big */
    double x, y;                        /* how far from the other one */
    double m[9];                        /* all that together: from there to here (live_place) */
} Live;

typedef struct {
    u32 id;                             /* never repeated */
    char name[64];
    Store *store;
    Blend blend;
    int opacity;                        /* 0 to 100 */
    bool veiled, barred;                /* hidden, or locked, because of a group it is in */
    bool hidden, locked, keep_alpha;    /* keep_alpha: painting does not change what is transparent */
    Origin *origin;                     /* NULL: it is painted. With one, it cannot be painted on */
    Effects *fx;                        /* NULL: none */
    Store *shown;                       /* what they make of `store`; NULL when there is nothing to do, or nobody sees it */
    u32 follow;                         /* the layer it moves with, or 0. It does not move, nor is touched, by itself */
    u32 twins;                          /* texts with the same number, not 0, say the same */
    Cover *mask;                        /* how much of it is seen; NULL: all */
    bool mask_off, on_mask;             /* it is there but does nothing; the brush paints on it and not on the pixels */
    double angle;                       /* of a painted one: how much what is on it was turned (refs_angle) */
    u8 marks;                           /* which of its references are seen: REFS_CORNERS... */
    double rest[2];                     /* what is missing to where it should be: pixels only move whole ones */
    Live live;
    struct { Store *store; Cover *mask; double m[9]; } made;    /* what its pixels were made from, if it shows another */
} Layer;

typedef struct Canvas {
    volatile LONG refs;
    u32 id;
    char name[64];
    int w, h, tw, th;                   /* pixels and tiles */
    u32 paper;                          /* 0xFFRRGGBB under all the layers; 0 = none */
    VEC(Layer) layer;                   /* from the bottom up; never empty */
    int active;
    VEC(Guide) guide;
    VEC(Group) group;
    VEC(Nested) tree;                     /* nest_arrange keeps it right */
    VEC(Relation) relation;             /* always true, all of them */
    u8 marks;                           /* which of its own references are seen */
    Cover *selected;                    /* what can be touched; NULL: everything */
    Surface *surface;
} Canvas;

/* A file the project uses and that is not a drawing: a font, a photograph. Where
   its copy goes is decided when the project is saved. */
typedef enum { RES_FONT, RES_IMAGE, RES_FILE, RES_KINDS } ResourceKind;
extern const char *const resource_folders[RES_KINDS];           /* "fonts", "images", "files" */
/* How a project keeps its resources: linked where they are, copied beside it in its
   folder, or inside the file. */
typedef enum { MEDIA_LINK, MEDIA_FOLDER, MEDIA_PACK, MEDIA_COUNT } Media;
extern const char *const media_ids[MEDIA_COUNT];
/* by_itself: it came with a layer, and goes when no layer uses it. */
typedef struct { ResourceKind kind; char name[128], path[520]; bool by_itself; } Resource;     /* the name is unique in the project */
ResourceKind resource_kind(const char *name);

typedef struct {
    volatile LONG refs;
    u32 id;
    char name[96];
    ColorMode mode;
    Print print;                        /* for CMYK */
    double dpi;
    double aspect;                      /* width of a pixel for a height of 1: not square in some video */
    Unit unit;                          /* for rulers and measures */
    Media media;
    VEC(Resource) res;
    VEC(Canvas *) canvas;               /* never empty */
    int active;
    Rules *rules;                       /* formulas; NULL: none */
    u32 changes;                        /* of a frozen one: paint_changes() when it was taken */
} Project;

u32 doc_new_id(void);
Project *project_new(const char *name, ColorMode mode, Print print, double dpi, Unit unit);
Project *project_ref(Project *p);
void project_free(Project *p);
Project *project_copy(const Project *p);        /* shares the canvases */
Canvas *canvas_make(const char *name, int w, int h, u32 paper, const char *layer);
Canvas *canvas_ref(Canvas *c);
void canvas_free(Canvas *c);
Canvas *canvas_copy(const Canvas *c);           /* shares the pixels */
void project_add(Project *p, Canvas *c, int at);        /* takes it */
void project_add_resource(Project *p, const char *path, const char *name);      /* name: NULL, that of the file */
/* For changing a canvas of a project nobody else has yet: puts a copy in its place. */
Canvas *project_edit(Project *p, int i);
int project_find(const Project *p, u32 canvas);         /* -1 when it is not there */
int canvas_find_layer(const Canvas *c, u32 layer);
void canvas_remove_layer(Canvas *c, int i);
int canvas_find_guide(const Canvas *c, u32 guide);
void canvas_remove_guide(Canvas *c, int i);             /* and what tied it to others */
static inline Layer *canvas_layer(const Canvas *c) { return &c->layer.v[c->active]; }
static inline Store *layer_seen(const Layer *l) { return l->shown ? l->shown : l->store; }
static inline bool layer_unseen(const Layer *l) { return l->hidden || l->veiled; }
static inline bool layer_still(const Layer *l) { return l->locked || l->barred; }
static inline const Cover *layer_mask(const Layer *l) { return l->mask_off ? NULL : l->mask; }
/* Layers share what they hold: one more that holds it, and one less. */
void layer_hold(const Layer *l);
void layer_leave(Layer *l);
/* Does that layer move with the other one, itself or through others? One that shows another does. */
bool canvas_follows(const Canvas *c, u32 layer, u32 other);
/* With pixels of its own, that painting will not change. From the paint thread. */
Project *project_freeze(const Project *p);

/* The one on the screen. Interface thread only; NULL when there is none. */
const Project *project_current(void);
void project_set_current(Project *p);           /* takes it */
const Canvas *project_canvas(void);             /* its active one, or NULL */

#endif
