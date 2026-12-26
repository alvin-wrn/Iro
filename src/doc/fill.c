#include "doc/fill.h"

const char *const fill_shape_ids[FILL_SHAPES] = { "solid", "linear", "radial", "conic" };
const char *const fill_frame_ids[FILL_FRAMES] = { "content", "document" };

void fill_tidy(Fx *f)
{
    for (int k = FILL_SHAPE; k <= FILL_BLEND; k++) f->v[k] = floorf(f->v[k]);
    if (!f->points) f->point[f->points++] = (HaloPoint){ 0, 0, 0xFF000000u, 0 };
    for (int i = 0; i < f->points; i++) {
        HaloPoint p = f->point[i];
        p.x = p.x > 0 ? fmin2(p.x, 1) : 0;
        p.y = 0;
        p.mix = 0;
        int k = i;
        for (; k > 0 && f->point[k - 1].x > p.x; k--) f->point[k] = f->point[k - 1];
        f->point[k] = p;
    }
}

int fill_add(Fx *f, HaloPoint p)
{
    int k = f->points;
    if (k == HALO_POINTS) return -1;
    for (; k > 0 && f->point[k - 1].x > p.x; k--) f->point[k] = f->point[k - 1];
    f->point[k] = p;
    f->points++;
    return k;
}

void fill_at(const Fx *f, float t, float out[4])
{
    int i = 0;
    if ((FillShape)f->v[FILL_SHAPE] == FILL_SOLID) t = 0;
    while (i < f->points && f->point[i].x <= t) i++;
    const HaloPoint *a = &f->point[imax(0, i - 1)], *b = &f->point[imin(i, f->points - 1)];
    if ((FillShape)f->v[FILL_SHAPE] == FILL_SOLID) a = b = f->point;
    float k = b->x > a->x ? fclamp((t - a->x) / (b->x - a->x), 0, 1) : 0;
    for (int c = 0; c < 4; c++) { float p = (float)(a->color >> 8 * c & 255) / 255, q = (float)(b->color >> 8 * c & 255) / 255; out[c] = p + (q - p) * k; }
}

void fill_place(const Fx *f, const double box[4], double m[6])
{
    double w = fmax(1e-6, box[2] - box[0]), h = fmax(1e-6, box[3] - box[1]), scale = fmax(.01, f->v[FILL_SCALE] / 100.);
    double cx = (box[0] + box[2]) / 2 + w * f->v[FILL_X] / 100, cy = (box[1] + box[3]) / 2 - h * f->v[FILL_Y] / 100;
    double a = f->v[FILL_ANGLE] * IRO_PI / 180, c = cos(a), s = sin(a);
    memset(m, 0, 6 * sizeof *m);
    switch ((FillShape)f->v[FILL_SHAPE]) {
    case FILL_LINEAR: {                 /* its ends are the lines that touch the corners */
        double length = (fabs(w * c) + fabs(h * s)) * scale;
        m[0] = c / length; m[1] = s / length;
        m[3] = -s / length; m[4] = c / length;
        break;
    }
    case FILL_RADIAL: m[0] = 2 / (w * scale); m[4] = 2 / (h * scale); break;
    default: m[0] = c; m[1] = s; m[3] = -s; m[4] = c; break;
    }
    m[2] = -(m[0] * cx + m[1] * cy) + ((FillShape)f->v[FILL_SHAPE] == FILL_LINEAR ? .5 : 0);
    m[5] = -(m[3] * cx + m[4] * cy);
}
