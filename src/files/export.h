/* Pictures for the rest of the world. */
#ifndef IRO_FILES_EXPORT_H
#define IRO_FILES_EXPORT_H

#include "doc/document.h"

typedef enum { FORMAT_PNG, FORMAT_JPEG, FORMAT_TIFF, FORMAT_BMP, FORMAT_COUNT } Format;
typedef enum { OUT_SRGB, OUT_P3, OUT_ADOBE, OUT_CMYK_COATED, OUT_CMYK_WEB, OUT_GRAY, OUT_BITMAP, OUT_COUNT } OutColor;

typedef struct {
    Format format;
    OutColor color;
    int quality;                /* 1 to 100, for JPEG */
    bool alpha;                 /* keep what is transparent, where it can be kept */
    bool profile;               /* put the colour profile in */
} ExportOptions;

extern const char *const format_ids[FORMAT_COUNT];      /* also the extension of the file */
extern const char *const out_ids[OUT_COUNT];            /* also "out.<id>" in the texts */
bool export_can(Format f, OutColor c);
bool export_can_alpha(Format f, OutColor c);
OutColor export_best(Format f, ColorMode mode, Print print);    /* what to propose for a project */

/* From a job, and with a frozen project. NULL when all went well; else a key of the texts. */
const char *export_canvas(const Project *p, int canvas, const ExportOptions *o, const char *path);

#endif
