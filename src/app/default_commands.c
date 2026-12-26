/* The commands of Iro itself. */
#include "app/app.h"
#include "app/bring.h"
#include "app/commands.h"
#include "app/files.h"
#include "canvas/assist.h"
#include "canvas/guides.h"
#include "canvas/insight.h"
#include "canvas/ties.h"
#include "canvas/view.h"
#include "core/str.h"
#include "doc/edit.h"
#include "doc/halo.h"
#include "doc/paint.h"
#include "doc/refs.h"
#include "doc/transform.h"
#include "dock/dock.h"
#include "i18n/lang.h"
#include "panels/fx_props.h"
#include "panels/panel.h"
#include "panels/picks.h"
#include "platform/win.h"
#include "tools/color.h"
#include "tools/shade_dialog.h"
#include "tools/tool.h"
#include "window/window.h"

#define ACT(name, what) static void name(void *u) { (void)u; what; }
#define ASK(name, what) static bool name(void *u) { (void)u; return what; }

static void edit(EditKind kind, const char *text)
{
    Edit e = { .kind = kind };
    str_copy(e.text, sizeof e.text, text);
    edit_do(e);
}

static const Layer *layer(void) { return project_canvas() ? canvas_layer(project_canvas()) : NULL; }
static void turn(EditKind kind, bool was) { edit_do((Edit){ .kind = kind, .a = !was }); }
static void flip(bool *v) { *v = !*v; ui_dirty_all(); }

ACT(layer_brush, shade_dialog())
ACT(new_project, project_dialog_new())
ACT(open_project, files_open(NULL))
ACT(save, files_save(false))
ACT(save_as, files_save(true))
ACT(export_, export_dialog(false))
ACT(export_picked, export_dialog(true))
ACT(place, bring_place())
ACT(paste, bring_paste())
ACT(copy, bring_copy())
ACT(cut, bring_copy(); edit(EDIT_LAYER_CLEAR, ""))
ACT(raster, edit(EDIT_LAYER_RASTER, ""))
ACT(settings_of, project_dialog_edit())
ACT(close_project, files_close())
ACT(open_settings, dock_open("settings"))
ACT(quit, window_close())
ACT(undo, paint_undo())
ACT(redo, paint_redo())
ACT(swap, color_swap())

ACT(canvas_add, canvas_dialog_add())
ACT(canvas_copy_, edit(EDIT_CANVAS_COPY, tr("copy.suffix")))
ACT(canvas_size, canvas_dialog_size())
ACT(canvas_delete, edit(EDIT_CANVAS_DELETE, ""))

ACT(layer_add, edit(EDIT_LAYER_ADD, tr("layer")))
ACT(layer_copy, edit(EDIT_LAYER_COPY, tr("copy.suffix")))
ACT(layer_delete, edit(EDIT_LAYER_DELETE, ""))
ACT(layer_merge, edit(EDIT_LAYER_MERGE, ""))
ACT(layer_flatten, edit(EDIT_LAYER_FLATTEN, ""))
ACT(layer_clear, edit(EDIT_LAYER_CLEAR, ""))
/* The kinds of effects, and then the halos asked for most, ready made. */
enum { READY = 100 };
static void add_fx(void *what) { int k = (int)(intptr_t)what; fx_add(k < READY ? fx_usual((FxKind)k) : halo_preset(k - READY)); }
static bool more_fx(void *u) { (void)u; const Effects *e = project_canvas() ? fx_of(project_canvas(), layer()) : NULL; return project_canvas() && (!e || e->n < FX_MOST); }
static const Fx *the_fx(void) { int i = fx_picked(project_canvas()); return i < 0 ? NULL : &fx_of(project_canvas(), layer())->v[i]; }
static bool fx_shown(void *u) { (void)u; return the_fx() && !the_fx()->off; }
ACT(fx_show, if (the_fx()) fx_turn(project_canvas(), layer()->id, fx_picked(project_canvas())))
ACT(fx_delete, if (the_fx()) fx_remove(project_canvas(), layer()->id, fx_picked(project_canvas())))
ACT(layer_bake, edit(EDIT_LAYER_BAKE, ""))
ACT(layer_untouch, edit(EDIT_LAYER_UNTOUCH, ""))
ACT(layer_show, turn(EDIT_LAYER_HIDDEN, layer()->hidden))
ACT(layer_lock, turn(EDIT_LAYER_LOCKED, layer()->locked))
ACT(layer_alpha, turn(EDIT_LAYER_KEEP_ALPHA, layer()->keep_alpha))

static void select_kind(void *k) { edit_select((Selection){ .kind = (SelectKind)(intptr_t)k }, 0); }
static void mask(void *a) { edit_do((Edit){ .kind = EDIT_LAYER_MASK, .a = (int)(intptr_t)a }); }
ACT(mask_bake, edit(EDIT_LAYER_MASK_BAKE, ""))
ACT(mask_off, turn(EDIT_LAYER_MASK_OFF, layer()->mask_off))
ACT(mask_on, turn(EDIT_LAYER_ON_MASK, layer()->on_mask))

static void turn_layer(void *t) { edit_do((Edit){ .kind = EDIT_LAYER_TURN, .a = (int)(intptr_t)t }); }
static void turn_canvas(void *t) { edit_do((Edit){ .kind = EDIT_CANVAS_TURN, .a = (int)(intptr_t)t }); }
ACT(transform, transform_dialog())

/* a layer that shows this one: its mirror is in the line that is chosen, if there is one */
static void live(void *mirror)
{
    Edit e = { .kind = EDIT_LAYER_LIVE, .b = 1, .live = { .flip = mirror != NULL, .size = 1 } };
    const Canvas *c = project_canvas();
    int g = mirror && ties.n == 1 && ties.pick[0].kind == END_GUIDE ? canvas_find_guide(c, ties.pick[0].id) : -1;
    if (g >= 0 && c->guide.v[g].shape == GUIDE_LINE) e.live.axis = c->guide.v[g].id;
    str_copy(e.text, sizeof e.text, tr(mirror ? "live.mirror.suffix" : "live.copy.suffix"));
    edit_do(e);
}
/* the references of the layer, or with 1 those of the background */
static void refs(void *u) { const Canvas *c = project_canvas(); edit_do((Edit){ .kind = EDIT_NODE_REFS, .node = u ? 0 : layer()->id, .a = (u ? c->marks : layer()->marks) ? 0 : REFS_ALL }); }
static bool has_refs(void *u) { const Canvas *c = project_canvas(); return c && (u ? c->marks : layer()->marks); }
/* between the two that are chosen; if there are not, they are asked for on the canvas */
static void tie(void *kind)
{
    RelationKind k = (RelationKind)(intptr_t)kind;
    if (ties_can(project_current(), project_canvas(), k)) { ties_add(project_current(), project_canvas(), k); return; }
    if (ties.n == 2) ties.n = 0;
    tool_relate((int)k);
}
ACT(tie_layer, ties_pick((End){ .kind = END_LAYER, .id = layer()->id, .part = 1 + 4 }, false); tool_relate(REL_DISTANCE))
ACT(tie_edit, ties_edit())
ACT(tie_delete, ties_remove())
ACT(letters, dock_open("letters"))

ACT(group_add, picks_group(); dock_open("layers"))
ACT(group_break, picks_ungroup())
static bool is_group(void *u) { (void)u; return picks_group_id(project_canvas()) != 0; }
ACT(nest_delete, picks_delete())
static const Guide *the_guide(void) { int g = guides_chosen(project_canvas()); return g < 0 ? NULL : &project_canvas()->guide.v[g]; }
static const Group *the_group(void) { int g = project_canvas() ? canvas_find_group(project_canvas(), picks_group_id(project_canvas())) : -1; return g < 0 ? NULL : &project_canvas()->group.v[g]; }
/* of the guide or the group that is chosen */
static bool nest_shown(void *u) { (void)u; return the_group() ? !the_group()->hidden : the_guide() && !the_guide()->hidden; }
static bool nest_locked(void *u) { (void)u; return the_group() ? the_group()->locked : the_guide() && the_guide()->locked; }
ACT(nest_show, picks_turn(false, nest_shown(NULL)))
ACT(nest_lock, picks_turn(true, !nest_locked(NULL)))
ACT(guide_props_, dock_open("tool-options"))
/* what is chosen on the canvas goes first */
static void delete_key(void *u)
{
    (void)u;
    if (the_fx()) fx_delete(NULL);
    else if (the_guide()) edit_do((Edit){ .kind = EDIT_NODE_DELETE, .node = the_guide()->id });
    else if (ties.chosen) ties_remove();
    else command_run("layer.clear");
}

ACT(zoom_in, view_zoom_center(1.5f))
ACT(zoom_out, view_zoom_center(1 / 1.5f))
ACT(fit, view_fit())
ACT(home, view_home())
ACT(straight, view_straight())
ASK(is_turned, view_now.angle != 0)
ACT(actual, view_actual_size())
ACT(rulers, flip(&assist.rulers))
ACT(guides, flip(&assist.guides))
ACT(snap, flip(&assist.snap))
ACT(guides_lock, flip(&assist.locked))
ACT(grid, flip(&assist.grid))
ACT(aspect, flip(&assist.aspect))
ACT(pixels, flip(&assist.pixels))
ACT(grid_settings, dock_open("guides"))
static void look(void *k) { insight_toggle((InsightKind)(intptr_t)k); if (insight.over) dock_open("analysis"); }
static bool is_looked(void *k) { return insight.over && insight.kind == (int)(intptr_t)k; }
ACT(overlay_turn, assist.overlay_turn = (assist.overlay_turn + 1) % 4; ui_dirty_all())
static void overlay(void *i) { flip(&assist.overlay[(intptr_t)i]); }
static bool has_overlay(void *i) { return assist.overlay[(intptr_t)i]; }
ACT(guides_clear, edit(EDIT_GUIDE_CLEAR, ""))

ACT(reset, dock_default())
ACT(close_tab, dock_close(dock_context()))
ACT(float_tab, dock_float(dock_context()))
static void toggle_panel(void *id) { if (!strcmp(id, "console") && !dock_is_visible(id)) panel_console_opened(); dock_toggle(id); }

ASK(has, project_canvas() != NULL)
ASK(can_paste, project_canvas() && bring_can_paste())
ASK(is_text, layer() && layer()->origin && layer()->origin->kind == ORIGIN_TEXT)
ASK(has_origin, layer() && (layer()->origin || layer()->live.of))
ASK(has_number, ties.chosen != 0)
ASK(has_effects, layer() && layer()->fx)
ASK(has_touches, layer() && layer()->origin && layer()->origin->touches)
ASK(has_mask, layer() && layer()->mask)
ASK(no_mask, layer() && !layer()->mask)
ASK(is_mask_off, layer() && layer()->mask_off)
ASK(is_on_mask, layer() && layer()->on_mask)
ASK(selected, project_canvas() && project_canvas()->selected)
ASK(can_undo, paint_can_undo())
ASK(can_redo, paint_can_redo())
ASK(several, project_current() && project_current()->canvas.n > 1)
ASK(many, project_canvas() && project_canvas()->layer.n > 1)
ASK(above, project_canvas() && project_canvas()->active > 0)
ASK(is_shown, layer() && !layer()->hidden)
ASK(is_locked, layer() && layer()->locked)
ASK(is_alpha, layer() && layer()->keep_alpha)
ASK(has_rulers, assist.rulers)
ASK(has_guides, assist.guides)
ASK(has_snap, assist.snap)
ASK(has_lock, assist.locked)
ASK(has_grid, assist.grid)
ASK(has_aspect, assist.aspect)
ASK(has_pixels, assist.pixels)
ASK(not_square, project_current() && project_current()->aspect != 1)
ASK(can_turn, assist.overlay[OVER_SPIRAL] || assist.overlay[OVER_TRIANGLES])
ASK(any_guide, project_canvas() && project_canvas()->guide.n > 0)
ASK(tab_floats, dock_is_floating(dock_context()))
static bool panel_open(void *id) { return dock_is_open(id); }
static bool panel_can(void *id) { const Panel *p = panel_find(id); return project_current() || (p && !p->works); }

void commands_register(void)
{
    static const Command all[] = {
        { .id = "file.new", .label = "file.new", .icon = "new", .menu = "file", .group = 0, .key = 'N', .ctrl = true, .run = new_project },
        { .id = "file.open", .label = "file.open", .icon = "open", .menu = "file", .group = 0, .key = 'O', .ctrl = true, .run = open_project },
        { .id = "file.save", .label = "file.save", .icon = "save", .menu = "file", .group = 1, .key = 'S', .ctrl = true, .run = save, .enabled = has },
        { .id = "file.saveas", .label = "file.save.as", .icon = "save", .menu = "file", .group = 1, .key = 'S', .ctrl = true, .shift = true, .run = save_as, .enabled = has },
        { .id = "file.export", .label = "file.export", .icon = "export", .menu = "file", .group = 1, .key = 'E', .ctrl = true, .shift = true, .run = export_, .enabled = has },
        { .id = "file.place", .label = "file.place", .icon = "picture", .menu = "file", .group = 2, .key = 'P', .ctrl = true, .shift = true, .run = place, .enabled = has },
        { .id = "file.project", .label = "file.project", .icon = "project", .menu = "file", .group = 2, .run = settings_of, .enabled = has },
        { .id = "file.close", .label = "file.close", .icon = "close", .menu = "file", .group = 2, .key = 'W', .ctrl = true, .run = close_project, .enabled = has },
        { .id = "file.settings", .label = "panel.settings", .icon = "settings", .menu = "file", .group = 3, .key = VK_OEM_COMMA, .ctrl = true, .run = open_settings },
        { .id = "file.quit", .label = "file.quit", .icon = "exit", .menu = "file", .group = 4, .key = 'Q', .ctrl = true, .run = quit },

        { .id = "edit.undo", .label = "edit.undo", .icon = "undo", .menu = "edit canvas", .group = 0, .key = 'Z', .ctrl = true, .run = undo, .enabled = can_undo },
        { .id = "edit.redo", .label = "edit.redo", .icon = "redo", .menu = "edit canvas", .group = 0, .key = 'Z', .ctrl = true, .shift = true, .run = redo, .enabled = can_redo },
        { .id = "edit.cut", .label = "edit.cut", .icon = "cut", .menu = "edit canvas", .group = 1, .key = 'X', .ctrl = true, .run = cut, .enabled = has },
        { .id = "edit.copy", .label = "edit.copy", .icon = "copy", .menu = "edit canvas", .group = 1, .key = 'C', .ctrl = true, .run = copy, .enabled = has },
        { .id = "edit.paste", .label = "edit.paste", .icon = "paste", .menu = "edit canvas", .group = 1, .key = 'V', .ctrl = true, .run = paste, .enabled = can_paste },
        { .id = "edit.transform", .label = "transform", .icon = "transform", .menu = "edit layer canvas", .group = 1, .sub = "transform", .enabled = has },
        { .id = "edit.swap", .label = "color.swap", .icon = "swap", .menu = "edit color", .group = 2, .key = 'X', .run = swap },

        { .id = "image.add", .label = "image.add", .icon = "new", .menu = "image", .group = 0, .run = canvas_add, .enabled = has },
        { .id = "image.copy", .label = "image.copy", .icon = "copy", .menu = "image", .group = 0, .run = canvas_copy_, .enabled = has },
        { .id = "image.size", .label = "image.size", .icon = "resize-canvas", .menu = "image", .group = 1, .run = canvas_size, .enabled = has },
        { .id = "image.turn", .label = "image.turn", .icon = "rotate-right", .menu = "image", .group = 1, .sub = "image.turn", .enabled = has },
        { .id = "image.delete", .label = "image.delete", .icon = "trash", .menu = "image", .group = 2, .run = canvas_delete, .enabled = several },

        { .id = "layer.add", .label = "layer.add", .icon = "plus", .menu = "layer", .group = 0, .key = 'N', .ctrl = true, .shift = true, .run = layer_add, .enabled = has },
        { .id = "layer.copy", .label = "layer.copy", .icon = "copy", .menu = "layer", .group = 0, .key = 'J', .ctrl = true, .run = layer_copy, .enabled = has },
        { .id = "layer.show", .label = "layer.show", .icon = "eye", .menu = "layer", .group = 1, .run = layer_show, .enabled = has, .checked = is_shown },
        { .id = "layer.lock", .label = "layer.lock", .icon = "lock", .menu = "layer", .group = 1, .run = layer_lock, .enabled = has, .checked = is_locked },
        { .id = "layer.alpha", .label = "layer.keep.alpha", .icon = "keep-alpha", .menu = "layer", .group = 1, .run = layer_alpha, .enabled = has, .checked = is_alpha },
        { .id = "fx.add", .label = "fx.add", .icon = "effects", .menu = "layer", .group = 1, .sub = "fx.add", .enabled = more_fx },
        { .id = "fx.halo", .label = "fx.halo", .icon = "fx-halo", .menu = "fx.add", .group = 0, .run = add_fx, .enabled = more_fx, .user = (void *)FX_HALO },
        { .id = "fx.shadow", .label = "halo.shadow", .icon = "fx-halo", .menu = "fx.add", .group = 0, .run = add_fx, .enabled = more_fx, .user = (void *)READY },
        { .id = "fx.glow", .label = "halo.glow", .icon = "fx-halo", .menu = "fx.add", .group = 0, .run = add_fx, .enabled = more_fx, .user = (void *)(READY + 1) },
        { .id = "fx.outline", .label = "halo.outline", .icon = "fx-halo", .menu = "fx.add", .group = 0, .run = add_fx, .enabled = more_fx, .user = (void *)(READY + 3) },
        { .id = "fx.blur", .label = "fx.blur", .icon = "fx-blur", .menu = "fx.add", .group = 1, .run = add_fx, .enabled = more_fx, .user = (void *)FX_BLUR },
        { .id = "fx.color", .label = "fx.color", .icon = "fx-color", .menu = "fx.add", .group = 1, .run = add_fx, .enabled = more_fx, .user = (void *)FX_COLOR },
        { .id = "fx.levels", .label = "fx.levels", .icon = "fx-levels", .menu = "fx.add", .group = 1, .run = add_fx, .enabled = more_fx, .user = (void *)FX_LEVELS },
        { .id = "fx.show", .label = "layer.show", .icon = "eye", .menu = "fx", .group = 0, .run = fx_show, .enabled = has, .checked = fx_shown },
        { .id = "fx.delete", .label = "fx.delete", .icon = "trash", .menu = "fx", .group = 3, .run = fx_delete, .enabled = has },
        { .id = "layer.merge", .label = "layer.merge", .icon = "merge", .menu = "layer", .group = 2, .key = 'E', .ctrl = true, .run = layer_merge, .enabled = above },
        { .id = "layer.flatten", .label = "layer.flatten", .icon = "layers", .menu = "layer", .group = 2, .run = layer_flatten, .enabled = many },
        { .id = "layer.export", .label = "layer.export", .icon = "export", .menu = "layer group", .group = 2, .run = export_picked, .enabled = has },
        { .id = "layer.raster", .label = "layer.raster", .icon = "pixel", .menu = "layer", .group = 2, .run = raster, .enabled = has_origin },
        { .id = "layer.bake", .label = "layer.bake", .icon = "effects", .menu = "layer fx", .group = 2, .run = layer_bake, .enabled = has_effects },
        { .id = "layer.letters", .label = "letters.open", .icon = "letters", .menu = "layer", .group = 1, .run = letters, .enabled = is_text },
        { .id = "layer.untouch", .label = "layer.untouch", .icon = "text", .menu = "layer", .group = 2, .run = layer_untouch, .enabled = has_touches },
        { .id = "layer.clear", .label = "layer.clear", .icon = "clear", .menu = "layer", .group = 3, .run = layer_clear, .enabled = has },
        { .id = "edit.delete", .label = "edit.delete", .icon = "trash", .menu = "edit", .group = 1, .key = VK_DELETE, .run = delete_key, .enabled = has },

        { .id = "group.add", .label = "group.add", .icon = "group-new", .menu = "layer guide group", .group = 1, .key = 'G', .ctrl = true, .run = group_add, .enabled = has },
        { .id = "group.break", .label = "group.break", .icon = "ungroup", .menu = "group", .group = 1, .key = 'G', .ctrl = true, .shift = true, .run = group_break, .enabled = is_group },
        { .id = "nest.show", .label = "layer.show", .icon = "eye", .menu = "guide group", .group = 0, .run = nest_show, .enabled = has, .checked = nest_shown },
        { .id = "nest.lock", .label = "layer.lock", .icon = "lock", .menu = "guide group", .group = 0, .run = nest_lock, .enabled = has, .checked = nest_locked },
        { .id = "guide.props", .label = "panel.options", .icon = "sliders", .menu = "guide", .group = 2, .run = guide_props_, .enabled = has },
        { .id = "guide.relations", .label = "relation.new", .icon = "relations", .menu = "guide", .group = 2, .sub = "relation.new", .enabled = has },
        { .id = "nest.delete", .label = "nest.delete", .icon = "trash", .menu = "guide group", .group = 3, .run = nest_delete, .enabled = has },
        { .id = "layer.delete", .label = "layer.delete", .icon = "trash", .menu = "layer", .group = 3, .run = layer_delete, .enabled = many },

        { .id = "layer.mask", .label = "layer.mask", .icon = "mask", .menu = "layer", .group = 1, .sub = "mask", .enabled = has },
        { .id = "mask.show", .label = "mask.show", .icon = "mask", .menu = "mask", .group = 0, .run = mask, .enabled = no_mask, .user = (void *)1 },
        { .id = "mask.hide", .label = "mask.hide", .icon = "mask", .menu = "mask", .group = 0, .run = mask, .enabled = no_mask, .user = (void *)2 },
        { .id = "mask.paint", .label = "mask.paint", .icon = "brush", .menu = "mask", .group = 1, .run = mask_on, .enabled = has_mask, .checked = is_on_mask },
        { .id = "mask.off", .label = "mask.off", .icon = "eye-off", .menu = "mask", .group = 1, .run = mask_off, .enabled = has_mask, .checked = is_mask_off },
        { .id = "mask.invert", .label = "mask.invert", .icon = "swap", .menu = "mask", .group = 1, .run = mask, .enabled = has_mask, .user = (void *)3 },
        { .id = "mask.bake", .label = "mask.bake", .icon = "pixel", .menu = "mask", .group = 2, .run = mask_bake, .enabled = has_mask },
        { .id = "mask.delete", .label = "mask.delete", .icon = "trash", .menu = "mask", .group = 2, .run = mask, .enabled = has_mask },

        { .id = "layer.live", .label = "live.new.copy", .icon = "link", .menu = "layer", .group = 0, .run = live, .enabled = has },
        { .id = "layer.mirror", .label = "live.new.mirror", .icon = "live", .menu = "layer", .group = 0, .run = live, .enabled = has, .user = (void *)1 },
        { .id = "layer.brush", .label = "layer.brush", .icon = "brush", .menu = "layer", .group = 1, .run = layer_brush, .enabled = has },
        { .id = "relation.layer", .label = "relation.layer", .icon = "relations", .menu = "layer", .group = 1, .run = tie_layer, .enabled = has },
        { .id = "layer.refs", .label = "refs.layer", .icon = "refs", .menu = "layer", .group = 1, .run = refs, .enabled = has, .checked = has_refs },
        { .id = "canvas.refs", .label = "refs.canvas", .icon = "refs", .menu = "view canvas", .group = 2, .run = refs, .enabled = has, .checked = has_refs, .user = (void *)1 },
        { .id = "relation.menu", .label = "relation.new", .icon = "relations", .menu = "canvas", .group = 3, .sub = "relation.new", .enabled = has },
        { .id = "relation.distance", .label = "relation.distance", .icon = "dimension", .menu = "relation.new", .group = 0, .run = tie, .enabled = has, .user = (void *)REL_DISTANCE },
        { .id = "relation.angle", .label = "relation.angle", .icon = "angle", .menu = "relation.new", .group = 0, .run = tie, .enabled = has, .user = (void *)REL_ANGLE },
        { .id = "relation.coincident", .label = "relation.coincident", .icon = "coincident", .menu = "relation.new", .group = 0, .run = tie, .enabled = has, .user = (void *)REL_JOIN },
        { .id = "relation.equal", .label = "relation.equal", .icon = "equal", .menu = "relation.new", .group = 0, .run = tie, .enabled = has, .user = (void *)REL_EQUAL },
        { .id = "relation.parallel", .label = "relation.parallel", .icon = "parallel", .menu = "relation.new", .group = 0, .run = tie, .enabled = has, .user = (void *)REL_PARALLEL },
        { .id = "relation.square", .label = "relation.perpendicular", .icon = "perpendicular", .menu = "relation.new", .group = 0, .run = tie, .enabled = has, .user = (void *)REL_SQUARE },
        { .id = "relation.tangent", .label = "relation.tangent", .icon = "tangent", .menu = "relation.new", .group = 0, .run = tie, .enabled = has, .user = (void *)REL_TANGENT },
        { .id = "relation.props", .label = "panel.options", .icon = "sliders", .menu = "relation", .group = 2, .run = guide_props_, .enabled = has },
        { .id = "relation.edit", .label = "relation.edit", .icon = "edit", .menu = "relation", .group = 0, .run = tie_edit, .enabled = has_number },
        { .id = "relation.delete", .label = "relation.delete", .icon = "trash", .menu = "relation", .group = 0, .run = tie_delete, .enabled = has_number },

        { .id = "select.all", .label = "select.all", .icon = "select-rect", .menu = "select", .group = 0, .key = 'A', .ctrl = true, .run = select_kind, .enabled = has, .user = (void *)SELECT_ALL },
        { .id = "select.none", .label = "select.none", .icon = "clear", .menu = "select canvas", .group = 0, .key = 'D', .ctrl = true, .run = select_kind, .enabled = selected, .user = (void *)SELECT_NONE },
        { .id = "select.invert", .label = "select.invert", .icon = "swap", .menu = "select canvas", .group = 0, .key = 'I', .ctrl = true, .shift = true, .run = select_kind, .enabled = selected, .user = (void *)SELECT_INVERT },
        { .id = "select.layer", .label = "select.layer", .icon = "layers", .menu = "select layer", .group = 1, .run = select_kind, .enabled = has, .user = (void *)SELECT_LAYER },

        { .id = "view.in", .label = "view.in", .icon = "zoom-in", .menu = "view", .group = 0, .key = VK_OEM_PLUS, .ctrl = true, .run = zoom_in, .enabled = has },
        { .id = "view.out", .label = "view.out", .icon = "zoom-out", .menu = "view", .group = 0, .key = VK_OEM_MINUS, .ctrl = true, .run = zoom_out, .enabled = has },
        { .id = "view.fit", .label = "view.fit", .icon = "fit", .menu = "view canvas", .group = 1, .key = '0', .ctrl = true, .run = fit, .enabled = has },
        { .id = "view.home", .label = "view.home", .icon = "view-home", .menu = "view canvas", .group = 1, .run = home, .enabled = has },
        { .id = "view.straight", .label = "view.straight", .icon = "view-straight", .menu = "view canvas", .group = 1, .run = straight, .enabled = is_turned },
        { .id = "view.actual", .label = "view.actual", .icon = "actual", .menu = "view canvas", .group = 1, .key = '1', .ctrl = true, .run = actual, .enabled = has },
        { .id = "view.pixels", .label = "view.pixels", .icon = "view-pixels", .menu = "view canvas", .group = 1, .key = 'Y', .ctrl = true, .shift = true, .run = pixels, .checked = has_pixels },
        { .id = "view.rulers", .label = "view.rulers", .icon = "ruler", .menu = "view canvas", .group = 2, .key = 'R', .ctrl = true, .run = rulers, .checked = has_rulers },
        { .id = "view.guides", .label = "view.guides", .icon = "guide", .menu = "view canvas", .group = 2, .key = 'H', .ctrl = true, .run = guides, .checked = has_guides },
        { .id = "view.snap", .label = "view.snap", .icon = "magnet", .menu = "view canvas", .group = 2, .key = 'M', .ctrl = true, .run = snap, .checked = has_snap },
        { .id = "view.grid", .label = "view.grid", .icon = "grid", .menu = "view canvas", .group = 3, .key = 'R', .ctrl = true, .shift = true, .run = grid, .checked = has_grid },
        { .id = "view.compose", .label = "view.compose", .icon = "compose", .menu = "view canvas", .group = 3, .sub = "compose" },
        { .id = "view.analysis", .label = "view.analysis", .icon = "analysis", .menu = "view canvas", .group = 3, .sub = "analysis" },
        { .id = "view.aspect", .label = "view.aspect", .icon = "pixel", .menu = "view", .group = 3, .run = aspect, .enabled = not_square, .checked = has_aspect },
        { .id = "view.grid.settings", .label = "view.grid.settings", .icon = "sliders", .menu = "view compose", .group = 5, .run = grid_settings, .enabled = has },
        { .id = "compose.turn", .label = "compose.turn", .icon = "rotate-right", .menu = "compose", .group = 1, .run = overlay_turn, .enabled = can_turn },
        { .id = "guides.lock", .label = "guides.lock", .icon = "lock", .menu = "view", .group = 4, .run = guides_lock, .checked = has_lock },
        { .id = "guides.clear", .label = "guides.clear", .icon = "clear", .menu = "view", .group = 4, .run = guides_clear, .enabled = any_guide },

        { .id = "window.reset", .label = "window.reset", .icon = "layout", .menu = "window", .group = 1, .run = reset },
        { .id = "tab.float", .label = "tab.float", .icon = "float", .menu = "tab", .group = 0, .run = float_tab, .checked = tab_floats },
        { .id = "tab.close", .label = "tab.close", .icon = "close", .menu = "tab", .group = 1, .run = close_tab },
    };
    for (int i = 0; i < COUNT(all); i++) command_add(&all[i]);
    static const struct { const char *name, *icon; } turns[TURN_COUNT] = { { "turn.flip.h", "flip-h" }, { "turn.flip.v", "flip-v" }, { "turn.right", "rotate-right" }, { "turn.left", "rotate-left" }, { "turn.half", "rotate-half" } };
    for (int k = 0; k < 2; k++)
        for (int i = 0; i < TURN_COUNT; i++) {
            Command c = { .group = i > 1, .run = k ? turn_canvas : turn_layer, .enabled = has, .user = (void *)(intptr_t)i };
            snprintf(c.id, sizeof c.id, "%s.%s", k ? "image" : "layer", turns[i].name);
            str_copy(c.label, sizeof c.label, turns[i].name);
            str_copy(c.icon, sizeof c.icon, turns[i].icon);
            str_copy(c.menu, sizeof c.menu, k ? "image.turn" : "transform");
            command_add(&c);
        }
    command_add(&(Command){ .id = "layer.transform", .label = "transform.free", .icon = "transform", .menu = "transform", .group = 2, .key = 'T', .ctrl = true, .run = transform, .enabled = has });
    for (int i = 0; i < OVERLAYS; i++) {
        Command c = { .menu = "compose", .run = overlay, .checked = has_overlay, .enabled = has, .user = (void *)(intptr_t)i };
        snprintf(c.id, sizeof c.id, "compose.%s", overlay_ids[i]);
        str_copy(c.label, sizeof c.label, c.id);
        command_add(&c);
    }
    for (int i = 0; i < INSIGHTS; i++) {
        Command c = { .menu = "analysis", .run = look, .checked = is_looked, .enabled = has, .user = (void *)(intptr_t)i };
        snprintf(c.id, sizeof c.id, "view.%s", insight_ids[i]);
        str_copy(c.label, sizeof c.label, c.id);
        command_add(&c);
    }
    command_add(&(Command){ .id = "edit.redo2", .label = "edit.redo", .key = 'Y', .ctrl = true, .run = redo, .enabled = can_redo });
    /* one entry for each window; those of extensions come with theirs */
    for (int i = 0; i < panel_count(); i++) command_add_panel(panel_at(i));
}

void command_add_panel(const Panel *p)
{
    Command c = { .menu = "window", .group = 0, .run = toggle_panel, .checked = panel_open, .enabled = panel_can, .user = (void *)p->id, .owner = p->owner };
    snprintf(c.id, sizeof c.id, "w:%.60s", p->id);
    snprintf(c.label, sizeof c.label, "%s", p->title);
    snprintf(c.icon, sizeof c.icon, "%s", p->icon);
    if (!strcmp(p->id, "console")) c.key = VK_F12;
    command_add(&c);
}
