/* The opacity of a brush, held by a few points of its silhouette. They come out of the shape
   on their own; and what each one changes is added to the matrix there was, shared out between
   them, so that until one is moved nothing changes, and what was already fine stays fine. */
#ifndef IRO_DOC_PEAKS_H
#define IRO_DOC_PEAKS_H

#include "doc/nib.h"

#define PEAKS_MOST 32

typedef struct { float x, y, by; } Peak;                /* its place, in points of the matrix, and how much it adds, of 1 */
typedef struct { Nib *base; int n; Peak at[PEAKS_MOST]; } Peaks;

void peaks_find(Peaks *p, Nib *n);      /* the deepest place of each piece, and its ends */
void peaks_free(Peaks *p);
/* The same points over another matrix; false, and nothing is done, when its silhouette is another one. */
bool peaks_move(Peaks *p, Nib *n);
float peaks_value(const Peaks *p, int i);               /* from 0 to 1 */
void peaks_set(Peaks *p, int i, float value);
int peaks_add(Peaks *p, float x, float y);              /* it is worth what there is there; -1 when it is not in the silhouette, or no more fit */
void peaks_drop(Peaks *p, int i);
Nib *peaks_nib(const Peaks *p);         /* with the same silhouette: what paints never stops painting */

/* Only the silhouette is drawn: what is new paints all it can, and what was already there stays as it was. */
void nib_sketch(Nib *n, NibFigure f, int x0, int y0, int x1, int y1, bool paint, bool full, int mirror);

#endif
