/* The size of a page: its unit, its two sides, and a drawing of it that can be
   pulled by its edges. */
#ifndef IRO_APP_PROJECT_PAGE_H
#define IRO_APP_PROJECT_PAGE_H

#include "doc/document.h"
#include "ui/ui.h"

typedef struct {
    double w, h;                /* in unit */
    Unit unit;
    double dpi, aspect;         /* aspect: of its pixels */
    bool keep;                  /* the proportion, which is ratio */
    double ratio;
} Page;

/* Each takes its rows from *c and says whether something changed. */
bool page_unit(Rect *c, Page *p, float label);
bool page_size(Rect *c, Page *p);
bool page_shape(Rect r, Page *p, u32 paper);

#endif
