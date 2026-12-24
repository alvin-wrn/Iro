/* Languages, themes and extensions: what there is, what is installed, and
   installing it from the repository of Iro.

   The list grows as answers arrive: first what is inside the program, then what
   is on the disk, and then the catalog. Interface thread only. */
#ifndef IRO_ADDONS_ADDONS_H
#define IRO_ADDONS_ADDONS_H

#include "core/base.h"

typedef enum { ADDON_LANGUAGE, ADDON_THEME, ADDON_EXTENSION, ADDON_TYPES } AddonType;

typedef struct { char path[96], url[300], sha256[65]; u32 size; } AddonFile;

typedef struct {
    AddonType type;
    char id[48], name[64], author[64], version[16], entry[64], locale[16], icon[256];
    char about[2][200];                 /* in English and in Spanish */
    u32 preview[5];                     /* themes */
    VEC(AddonFile) files;               /* from the catalog */
    bool builtin, listed;               /* inside the program; in the catalog */
    char installed[16];                 /* version on the disk, or "" */
    bool enabled, busy;
    const char *error;                  /* key of a text, or NULL */
} Addon;

typedef enum { CATALOG_WAITING, CATALOG_READY, CATALOG_FAILED } CatalogState;

/* changed() is called when the list or something in it is different. */
void addons_start(void (*changed)(void));
void addons_set_folder(const char *folder);     /* before reading anything */
int addons_count(void);
Addon *addons_at(int i);
Addon *addons_find(AddonType type, const char *id);
CatalogState addons_catalog(void);
bool addons_scanned(void);              /* the disk has been read */
void addons_refresh(void);              /* asks for the catalog again */
const char *addon_about(const Addon *a);
bool addon_has_update(const Addon *a);
bool addon_usable(const Addon *a);      /* installed or built in */

void addons_install(Addon *a);          /* also updates */
void addons_remove(Addon *a);
void addons_enable(Addon *a, bool on);  /* extensions */
/* The text of a language or theme; free with mem_free. */
char *addon_read(const Addon *a, size_t *n);

/* Shared with the job that downloads (install.c). */
typedef struct Install Install;
struct Install {
    AddonType type;
    char id[48], folder[600];
    VEC(AddonFile) files;
    char **data;
    const char *error;
    void (*fetched)(Install *);         /* on the interface thread, everything checked */
    void (*written)(Install *);
};
void install_fetch(Install *in_);
void install_write(Install *in_);
void install_free(Install *in_);
char *addon_fetch(const char *url, size_t most, size_t *n);     /* HTTPS, or a folder while testing */
const char *addon_type_folder(AddonType t);
bool addon_parse(const char *json, size_t n, Addon *out);
void addon_from(const void *json_object, Addon *out);

#endif
