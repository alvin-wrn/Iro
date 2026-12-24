/* What a new project can start from: the sizes of presets.c and those of the user.
   Any of them can be a favourite, changed, copied, given another name or put
   away; nothing is really lost, since all that is kept is the difference. */
#ifndef IRO_APP_TEMPLATES_H
#define IRO_APP_TEMPLATES_H

#include "app/presets.h"

#define GROUP_FAVORITES 0
#define GROUP_MINE 1
#define GROUP_FIRST 2                   /* and after it those of presets.c */

typedef struct {
    char id[64], name[64];              /* name: a key of the texts while it is the first one */
    int group;
    double w, h, dpi, aspect;
    Unit unit;
    int mode, print, paper;             /* paper: 0 none, 1 white, 2 black, 3 the colour in use */
    bool ratio;                         /* only the proportion matters */
    bool favorite, changed, hidden;
} Template;

int template_groups(void);
const char *template_group_name(int g);         /* a key of the texts */
int template_count(void);
Template *template_at(int i);
Template *template_find(const char *id);
bool template_in(const Template *t, int group);
bool template_matches(const Template *t, const char *search);   /* its name, size or group */
void template_about(const Template *t, char *out, size_t cap);  /* its size, in words */

Template *template_add(const Template *like);   /* a new one of the user; pointers got before are no longer good */
void template_changed(Template *t);             /* after writing on one */
void template_restore(const char *id);          /* one of Iro, as it was */
int template_hidden_in(int group);
void template_unhide(int group);
void templates_save(void);

#endif
