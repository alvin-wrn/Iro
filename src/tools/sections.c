#include "tools/sections.h"
#include "canvas/assist.h"
#include "i18n/lang.h"



bool section_magnet(Rect *c)
{
    if (!section(c, "magnet")) return false;
    toggle(ui_id("magnet on", 0), cut_top(c, dp(20)), tr("magnet.on"), &assist.snap);
    cut_top(c, dp(ROW_GAP));
    Values f = values(c, 2);
    value_next(&f, ui_id("magnet range", 0), tr("magnet.range"), &assist.range, 1, 60, false, " px");
    value_next(&f, ui_id("magnet force", 0), tr("magnet.force"), &assist.force, 0, 100, false, " %");
    return true;
}

void section_follow(Rect *c)
{
    if (!section(c, "magnet")) return;
    /* the guides have to be seen, and the magnet on: that is what is turned on with it */
    bool on = assist.snap && assist.strokes && assist.guides;
    if (toggle(ui_id("magnet follow", 0), cut_top(c, dp(20)), tr("magnet.follow"), &on)) {
        assist.strokes = on;
        if (on) assist.snap = assist.guides = true;
    }
    cut_top(c, dp(ROW_GAP));
    Values f = values(c, 2);
    value_next(&f, ui_id("magnet range", 0), tr("magnet.range"), &assist.range, 1, 60, false, " px");
}

void section_help(Rect *c, const char *key)
{
    if (section(c, "tools.help")) cut_top(c, draw_paragraph(*c, TEXT_SMALL, theme.muted, tr(key), true));
}
