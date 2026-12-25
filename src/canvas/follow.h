/* A stroke that goes along the guides. One that begins near a guide is on it, exactly, whatever
   the hand does, until the hand goes well away; one that comes from somewhere else is taken only
   when it goes the same way as the guide, so that crossing one does not bend it. It never jumps:
   what there is between where it was and where it goes is made up little by little. */
#ifndef IRO_CANVAS_FOLLOW_H
#define IRO_CANVAS_FOLLOW_H

#include "doc/document.h"

typedef void (*FollowPut)(float x, float y, float pressure);

void follow_begin(void);
/* The hand goes there, in pixels of the picture; the stroke goes through what is put. reach: how near
   a guide takes it; step: at most between two that are put; free: no guide holds it. */
void follow_to(const Canvas *c, double aspect, double reach, double step, float x, float y, float pressure, bool free, FollowPut put);
int follow_guide(void);                 /* the one that holds it, by its place in the canvas as it was the last time, or -1 */
/* Where a stroke that began there would begin. False when it is that very place. */
bool follow_near(const Canvas *c, double aspect, double reach, double x, double y, double *px, double *py);

#endif
