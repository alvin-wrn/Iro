/* Fields as they are used: with the keys and the mouse that everybody knows. */
#include "core/str.h"
#include "jobs/jobs.h"
#include "platform/clipboard.h"
#include "platform/win.h"
#include "test.h"
#include "ui/textarea.h"
#include "ui/values.h"

static void nothing(void) { }

static double x = 1920, y = 1080, red = 10;
static char name[64] = "one two one";
static TextArea area;
static Scroll scroll;
static int accepted;

static void form(Rect r, void *user)
{
    (void)user;
    Rect c = scroll_begin(ui_id("scroll", 0), r, &scroll);
    float top = c.y0;
    number_field(ui_id("x", 0), cut_top(&c, 30), &x, 1, 5000, 2, "px");
    number_field(ui_id("y", 0), cut_top(&c, 30), &y, 1, 5000, 2, "px");
    value_field(ui_id("red", 0), cut_top(&c, 30), "Red", &red, 0, 255, false, "");
    accepted += text_field(ui_id("name", 0), cut_top(&c, 30), name, sizeof name, ALIGN_LEFT);
    scroll_end(ui_id("scroll", 0), r, &scroll, c.y0 - top);
}

static void notes(Rect r, void *user) { (void)user; text_area(77, r, &area, ""); }

static float high = 200;
static void layout(void)
{
    ui_view(1, rect(0, 0, 300, high), form, NULL);
    ui_view(2, rect(0, 300, 300, 200), notes, NULL);
}

static void settle(void) { for (int i = 0; i < 3; i++) ui_frame(false); }
static void key(int vk, bool shift, bool ctrl) { ui_mods(shift, ctrl, false); ui_key(vk); settle(); ui_mods(false, false, false); }
static void type(const char *s) { while (*s) ui_char(utf8_next(&s)); settle(); }
static void press(float px, float py, int clicks) { ui_mouse_move(px, py); ui_mouse_button(MOUSE_LEFT, true, clicks); settle(); }
static void release(void) { ui_mouse_button(MOUSE_LEFT, false, 1); settle(); }
static void click(float px, float py, int clicks) { for (int i = 1; i <= clicks; i++) { press(px, py, i); release(); } }

/* What is chosen, by way of the clipboard. */
static bool chosen(const char *want)
{
    clipboard_set("-");
    key('C', false, true);
    char *s = clipboard_get();
    bool ok = s && !strcmp(s, want);
    if (!ok) printf("chosen: %s, not %s\n", s ? s : "(null)", want);
    mem_free(s);
    return ok;
}

int main(void)
{
    clipboard_private();
    jobs_start(nothing);
    ui_init(layout, 1);
    ui_set_size(300, 500);
    text_area_set(&area, "alfa beta\ngamma alfa");
    settle();

    /* a click chooses it all; the end, and back by words */
    click(20, 15, 1);
    CHECK(chosen("1920 px"));
    key(VK_END, false, false);
    key(VK_LEFT, true, true);
    CHECK(chosen("px"));
    key(VK_LEFT, true, true);
    CHECK(chosen("1920 px"));
    key(VK_HOME, false, false);
    key(VK_RIGHT, false, false);
    key(VK_RIGHT, false, false);
    key(VK_RIGHT, false, false);
    key(VK_RIGHT, false, false);
    key(VK_LEFT, true, true);
    CHECK(chosen("1920"));                          /* and not only its zero */
    type("640");
    key(VK_RETURN, false, false);
    CHECK(x == 640 && !ui_typing());

    /* two clicks a word, three all; Ctrl+D the word and then its equals */
    click(20, 105, 1);
    CHECK(chosen("one two one"));
    click(12, 105, 2);
    CHECK(chosen("one"));
    click(12, 105, 3);
    CHECK(chosen("one two one"));
    key(VK_HOME, false, false);
    key('D', false, true);
    CHECK(chosen("one"));
    key('D', false, true);
    type("1");
    key(VK_RETURN, false, false);
    CHECK(!strcmp(name, "1 two 1") && accepted == 1);

    /* Ctrl with the keys that erase, undo, and Escape leaves it as it was */
    click(20, 105, 1);
    key(VK_END, false, false);
    key(VK_BACK, false, true);
    key(VK_BACK, false, true);
    key('A', false, true);
    CHECK(chosen("1 "));
    key('Z', false, true);
    key('Z', false, true);
    key('A', false, true);
    CHECK(chosen("1 two 1"));
    key('Y', false, true);
    key(VK_HOME, false, false);
    key(VK_DELETE, false, true);
    key('A', false, true);
    CHECK(chosen("two "));
    key(VK_ESCAPE, false, false);
    CHECK(!ui_typing() && !strcmp(name, "1 two 1"));

    /* pasted in one line */
    click(20, 105, 1);
    clipboard_set("a\r\nb\r\n");
    key('V', false, true);
    key(VK_RETURN, false, false);
    CHECK(!strcmp(name, "a  b") || !strcmp(name, "a b"));

    /* Tab goes on with all of it chosen, also into what is only a bar; and it goes around */
    click(20, 15, 1);
    type("800");
    key(VK_TAB, false, false);
    CHECK(x == 800 && chosen("1080 px"));
    type("600");
    key(VK_TAB, false, false);
    CHECK(y == 600 && chosen("10"));
    type("20");
    key(VK_TAB, false, false);
    CHECK(red == 20 && ui_typing());
    key(VK_TAB, false, false);
    CHECK(chosen("800 px"));
    key(VK_TAB, true, false);
    CHECK(ui_typing() && !strncmp(name, "a", 1));
    key(VK_TAB, true, false);
    CHECK(chosen("20"));
    key(VK_ESCAPE, false, false);
    CHECK(!ui_typing());

    /* the arrows move a number, and it stays open */
    click(20, 45, 1);
    key(VK_UP, false, false);
    CHECK(y == 601 && ui_typing());
    key(VK_DOWN, true, false);
    CHECK(y == 591 && chosen("591 px"));
    /* another one is pressed without accepting it: neither way is it lost */
    type("700");
    click(20, 15, 1);
    CHECK(y == 700 && x == 800);
    type("900");
    click(20, 45, 1);
    CHECK(x == 900 && y == 700);
    key(VK_ESCAPE, false, false);

    /* dragged from outside of it, it chooses only a part */
    str_copy(name, sizeof name, "one two one");
    settle();
    press(8, 105, 1);
    ui_mouse_move(250, 105);
    settle();
    release();
    CHECK(chosen("one two one"));
    click(12, 105, 1);
    press(12, 105, 2);                              /* by words, if it began with one */
    ui_mouse_move(36, 105);
    settle();
    release();
    CHECK(chosen("one two"));
    key(VK_ESCAPE, false, false);

    /* what Tab comes to is brought to where it is seen */
    high = 70;
    ui_dirty_all();
    settle();
    click(20, 15, 1);
    for (int i = 0; i < 3; i++) key(VK_TAB, false, false);
    CHECK(ui_typing() && scroll.y >= 50);
    key(VK_ESCAPE, false, false);

    /* and the same in several lines */
    click(3, 305, 1);
    key('D', false, true);
    CHECK(chosen("alfa"));
    key('D', false, true);
    type("x");
    CHECK(!strcmp(area.e.s, "x beta\ngamma x"));
    key(VK_LEFT, true, true);
    key(VK_DELETE, false, false);
    CHECK(!strcmp(area.e.s, " beta\ngamma "));
    click(3, 305, 3);
    CHECK(chosen(" beta"));

    jobs_stop();
    return REPORT("field");
}
