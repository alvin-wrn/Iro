/* Four inks on paper.

   A model and not a measured profile: the sixteen solid overprints of a printing
   condition, mixed by the area each covers (Neugebauer) after the dots have
   grown on the paper. The way back is solved from the way there, so what is
   shown, what is exported and the profile that goes with it all agree. */
#ifndef IRO_COLOR_PRINT_H
#define IRO_COLOR_PRINT_H

#include "core/base.h"

/* Coated paper on a sheet press, as in Europe (like FOGRA39); and on a web
   press, as in America (like SWOP). */
typedef enum { PRINT_COATED, PRINT_WEB, PRINT_COUNT } Print;

extern const char *const print_ids[PRINT_COUNT];        /* also "print.<id>" in the texts */

/* The first use of each condition works out its table (some tens of
   milliseconds of all the processors): do it from a job or the paint thread. */
void print_prepare(Print p);
bool print_ready(Print p);

u32 print_to_rgb(Print p, const float cmyk[4]);         /* 0 to 1; needs no table */
void print_to_linear(Print p, const float cmyk[4], float rgb[3]);
void print_from_rgb(Print p, u32 rgb, u8 cmyk[4]);      /* 0 to 255 */
u32 print_proof(Print p, u32 rgb);                      /* there and back */
float print_most_ink(Print p);                          /* the sum of the four, at most */

#endif
