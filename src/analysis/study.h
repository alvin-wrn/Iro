/* All that is measured of a composition, at once. */
#ifndef IRO_ANALYSIS_STUDY_H
#define IRO_ANALYSIS_STUDY_H

#include "analysis/colors.h"
#include "analysis/lines.h"

typedef struct Study { Weight weight; Lines lines; Colors colors; } Study;

Study *study_new(const Project *p, const Canvas *c);        /* of a project that nobody is changing */
Study *study_of(const Look *l);
void study_free(Study *s);

#endif
