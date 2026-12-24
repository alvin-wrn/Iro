/* Spaces of three colours, and the numbers behind their profiles. */
#ifndef IRO_COLOR_SPACE_H
#define IRO_COLOR_SPACE_H

#include "core/base.h"

typedef enum { RGB_SRGB, RGB_P3, RGB_ADOBE, RGB_COUNT } RgbSpace;

float srgb_to_linear(u8 v);
u8 linear_to_srgb(float v);

/* Row vectors of XYZ (D50) for red, green and blue. */
extern const double rgb_to_xyz[RGB_COUNT][3][3];
double rgb_curve(RgbSpace s, double v);         /* to light */
double rgb_uncurve(RgbSpace s, double v);

/* From sRGB to another space, pixel by pixel; alpha untouched, not premultiplied. */
void rgb_convert(u32 *px, int n, RgbSpace to);

void xyz_to_lab(const double xyz[3], double lab[3]);    /* white D50 */
void lab_to_xyz(const double lab[3], double xyz[3]);
void linear_srgb_to_xyz(const double rgb[3], double xyz[3]);
void xyz_to_linear_srgb(const double xyz[3], double rgb[3]);

#endif
