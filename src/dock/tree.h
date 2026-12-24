/* How the panels are arranged: a tree of rows and columns whose leaves are
   groups of tabs. This part knows nothing about drawing. */
#ifndef IRO_DOCK_TREE_H
#define IRO_DOCK_TREE_H

#include "core/json.h"

typedef enum { SIDE_CENTER, SIDE_LEFT, SIDE_RIGHT, SIDE_TOP, SIDE_BOTTOM } Side;

typedef struct Node Node;
struct Node {
    u32 id;
    bool leaf;
    bool column;                /* children one above the other */
    float size;                 /* along the parent, in dp */
    Node *parent;
    VEC(Node *) kid;
    VEC(char *) tab;            /* ids of panels */
    int active;
    Rect r;                     /* in pixels, set by tree_layout */
};

typedef struct { Node *leaf; Rect r; } Float;       /* r in dp from the corner of the area */

typedef struct { Node *root; VEC(Float) floats; } Tree;

Node *tree_leaf(const char *panel, float size);
void tree_free(Tree *t);
Node *tree_find(const Tree *t, const char *panel, int *index);
bool tree_is_float(const Tree *t, const Node *leaf);

/* Takes a panel out, and the group, row or column it leaves empty. */
void tree_remove(Tree *t, const char *panel);
/* Puts a leaf at one side of a node; at NULL, of everything. */
void tree_insert(Tree *t, Node *at, Side side, Node *leaf);
void tree_add_tab(Node *leaf, const char *panel, int index);

/* Gives every node its rectangle. The branch with the canvas takes what is left. */
void tree_layout(Tree *t, Rect area, float gap, float scale);
/* Moves the line after child i of a row or column by some pixels. */
void tree_resize(Node *split, int i, float delta, float scale);

void tree_save(const Tree *t, JsonOut *w, const char *key);
bool tree_load(Tree *t, const Json *j);

#endif
