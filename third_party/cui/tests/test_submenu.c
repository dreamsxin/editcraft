/* Submenus inside menus: with the pointer, with the keyboard, nested, and
 * that they go away with the menu that opened them.
 *   cui_test_submenu [directory for PNGs] */
#include <cui/cui.h>
#include <cui/cui_render.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failed;
#define CHECK(condition) do { checks++; if (!(condition)) { failed++; \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

typedef struct {
    int chosen;          /* the item chosen last */
    int menu_builds;     /* frames since the counters were cleared in which the menu was built */
    int sub_builds;      /* ... the submenu */
    int more_builds;     /* ... the submenu inside the submenu */
    bool recent_disabled;
    cui_id trigger;
    cui_rect recent, more;   /* the items the submenus open from, from the last layout */
} sub_ctx;

static void build(cui_ctx *ui, void *user) {
    sub_ctx *m = user;
    cui_column(ui, .pad = 20) {
        cui_menu(ui, "Actions") {
            m->menu_builds++;
            if (cui_menu_item(ui, "Open")) m->chosen = 1;
            cui_submenu(ui, "Recent", .disabled = m->recent_disabled) {
                m->sub_builds++;
                if (cui_menu_item(ui, "a.txt")) m->chosen = 2;
                if (cui_menu_item(ui, "b.txt")) m->chosen = 3;
                cui_submenu(ui, "More") {            /* built only while it is open */
                    m->more_builds++;
                    if (cui_menu_item(ui, "c.txt")) m->chosen = 4;
                }
                m->more = cui_submenu_rect(ui, "More");
            }
            m->recent = cui_submenu_rect(ui, "Recent");   /* the item, open or closed */
            if (cui_menu_item(ui, "Exit")) m->chosen = 5;
        }
        m->trigger = cui_last_id(ui);                /* the menu's button, as after any menu */
    }
}

typedef void (*build_fn)(cui_ctx *ui, void *user);

static void run(cui_ctx *ui, build_fn fn, void *user, int frames) {
    for (int i = 0; i < frames; i++) {
        cui_begin_frame(ui, 1.0f / 60.0f);
        fn(ui, user);
        cui_end_frame(ui);
    }
}

static void clear_builds(sub_ctx *m) { m->menu_builds = m->sub_builds = m->more_builds = 0; }

/* run some frames and tell in how many of them each menu was built */
static void runs(cui_ctx *ui, sub_ctx *m, int frames, int *menu, int *sub, int *more) {
    clear_builds(m);
    run(ui, build, m, frames);
    if (menu) *menu = m->menu_builds;
    if (sub) *sub = m->sub_builds;
    if (more) *more = m->more_builds;
}

/* closed: nothing was built in the next few frames */
static bool all_closed(cui_ctx *ui, sub_ctx *m) {
    int a, b, c;
    runs(ui, m, 3, &a, &b, &c);
    return a == 0 && b == 0 && c == 0;
}

static void click_at(cui_ctx *ui, build_fn fn, void *user, float x, float y) {
    cui_input_mouse_move(ui, x, y);
    run(ui, fn, user, 1);
    cui_input_mouse_button(ui, CUI_MOUSE_LEFT, true);
    run(ui, fn, user, 1);
    cui_input_mouse_button(ui, CUI_MOUSE_LEFT, false);
    run(ui, fn, user, 1);
}

static void key(cui_ctx *ui, build_fn fn, void *user, cui_key k, int mods) {
    cui_input_key(ui, k, true, mods);
    cui_input_key(ui, k, false, mods);
    run(ui, fn, user, 1);
}

/* the pointer rests on a point for a while (15 frames is a quarter of a
 * second); the build counters then say what was built in that time */
static void rest(cui_ctx *ui, build_fn fn, void *user, float x, float y, int frames) {
    clear_builds(user);
    cui_input_mouse_move(ui, x, y);
    run(ui, fn, user, frames);
}

/* an item of a menu whose top left corner is left, top: padding 6, rows of 32 */
static cui_vec2 item_in(float left, float top, int item) {
    cui_vec2 p = { left + 40, top + 6 + 32 * item + 16 };
    return p;
}

/* the menu is open under its trigger, and nothing else is: a click away from
 * everything closes whatever the test before left open */
static cui_vec2 open_menu(cui_ctx *ui, sub_ctx *m) {
    cui_rect t = cui_get_rect(ui, m->trigger);
    click_at(ui, build, m, 700, 550);
    click_at(ui, build, m, t.x + 10, t.y + 10);
    return (cui_vec2){ t.x, t.y + t.h + 6 };
}

static void test_pointer(cui_ctx *ui) {
    sub_ctx m;
    int a, b, c;
    cui_vec2 menu, recent, open_item, exit;
    memset(&m, 0, sizeof m);
    run(ui, build, &m, 3);
    CHECK(cui_get_rect(ui, m.trigger).w > 0);
    runs(ui, &m, 3, &a, &b, &c);
    CHECK(a == 0 && b == 0);                             /* nothing is built while closed */

    menu = open_menu(ui, &m);
    recent = item_in(menu.x, menu.y, 1);
    open_item = item_in(menu.x, menu.y, 0);
    exit = item_in(menu.x, menu.y, 2);
    runs(ui, &m, 2, &a, &b, &c);
    CHECK(a > 0 && b == 0);

    /* it opens when the pointer rests on it, not at once */
    rest(ui, build, &m, recent.x, recent.y, 1);
    CHECK(m.sub_builds == 0);
    rest(ui, build, &m, recent.x, recent.y, 12);
    CHECK(m.sub_builds > 0 && m.more_builds == 0);
    CHECK(m.recent.w > 0 && m.recent.h >= 32);

    /* choose from it: everything closes */
    m.chosen = 0;
    {
        cui_vec2 b_txt = item_in(m.recent.x + m.recent.w + 6, m.recent.y, 1);
        click_at(ui, build, &m, b_txt.x, b_txt.y);
    }
    CHECK(m.chosen == 3);
    CHECK(all_closed(ui, &m));

    /* a click on the item opens it at once, and chooses nothing */
    open_menu(ui, &m);
    click_at(ui, build, &m, recent.x, recent.y);
    runs(ui, &m, 2, &a, &b, &c);
    CHECK(b > 0 && m.chosen == 3);

    /* pointing at another item of the menu closes it after a moment; the menu stays */
    rest(ui, build, &m, open_item.x, open_item.y, 1);
    CHECK(m.sub_builds > 0);
    rest(ui, build, &m, open_item.x, open_item.y, 16);
    runs(ui, &m, 3, &a, &b, &c);
    CHECK(a > 0 && b == 0);
    m.chosen = 0;
    click_at(ui, build, &m, exit.x, exit.y);
    CHECK(m.chosen == 5);
    CHECK(all_closed(ui, &m));
}

/* a submenu that was open when its menu closed does not come back with it */
static void test_stale(cui_ctx *ui) {
    sub_ctx m;
    int a, b, c;
    cui_vec2 menu, recent;
    memset(&m, 0, sizeof m);
    run(ui, build, &m, 3);
    menu = open_menu(ui, &m);
    recent = item_in(menu.x, menu.y, 1);
    click_at(ui, build, &m, recent.x, recent.y);
    runs(ui, &m, 2, &a, &b, &c);
    CHECK(b > 0);

    click_at(ui, build, &m, 700, 550);                   /* outside: the menu closes */
    CHECK(all_closed(ui, &m));
    open_menu(ui, &m);                                   /* the menu again: only the menu */
    runs(ui, &m, 3, &a, &b, &c);
    CHECK(a > 0 && b == 0);

    /* the same after a choice closed everything */
    click_at(ui, build, &m, recent.x, recent.y);
    runs(ui, &m, 2, &a, &b, &c);
    CHECK(b > 0);
    m.chosen = 0;
    {
        cui_vec2 a_txt = item_in(m.recent.x + m.recent.w + 6, m.recent.y, 0);
        click_at(ui, build, &m, a_txt.x, a_txt.y);
    }
    CHECK(m.chosen == 2);
    open_menu(ui, &m);
    runs(ui, &m, 3, &a, &b, &c);
    CHECK(a > 0 && b == 0);

    /* and after Escape closed the menu from inside the submenu */
    click_at(ui, build, &m, recent.x, recent.y);
    runs(ui, &m, 2, &a, &b, &c);
    CHECK(b > 0);
    key(ui, build, &m, CUI_KEY_ESCAPE, 0);               /* the submenu alone */
    runs(ui, &m, 3, &a, &b, &c);
    CHECK(a > 0 && b == 0);
    key(ui, build, &m, CUI_KEY_ESCAPE, 0);               /* the menu */
    CHECK(all_closed(ui, &m));
    open_menu(ui, &m);
    runs(ui, &m, 3, &a, &b, &c);
    CHECK(a > 0 && b == 0);
}

static void test_keyboard(cui_ctx *ui) {
    sub_ctx m;
    int a, b, c;
    memset(&m, 0, sizeof m);
    run(ui, build, &m, 3);
    open_menu(ui, &m);
    cui_input_mouse_move(ui, 700, 550);
    run(ui, build, &m, 1);
    key(ui, build, &m, CUI_KEY_DOWN, 0);                 /* Open */
    key(ui, build, &m, CUI_KEY_DOWN, 0);                 /* Recent */
    runs(ui, &m, 1, &a, &b, &c);
    CHECK(b == 0);
    key(ui, build, &m, CUI_KEY_RIGHT, 0);                /* opens it */
    runs(ui, &m, 3, &a, &b, &c);
    CHECK(b > 0 && a > 0);
    m.chosen = 0;
    key(ui, build, &m, CUI_KEY_ENTER, 0);                /* its first item is highlighted: a.txt */
    CHECK(m.chosen == 2);
    CHECK(all_closed(ui, &m));

    /* Left closes the submenu alone and leaves its item highlighted; Enter opens it again */
    open_menu(ui, &m);
    cui_input_mouse_move(ui, 700, 550);
    run(ui, build, &m, 1);
    key(ui, build, &m, CUI_KEY_DOWN, 0);
    key(ui, build, &m, CUI_KEY_DOWN, 0);
    key(ui, build, &m, CUI_KEY_RIGHT, 0);
    key(ui, build, &m, CUI_KEY_DOWN, 0);                 /* b.txt */
    key(ui, build, &m, CUI_KEY_LEFT, 0);
    runs(ui, &m, 3, &a, &b, &c);
    CHECK(b == 0 && a > 0);
    key(ui, build, &m, CUI_KEY_ENTER, 0);                /* Recent is still highlighted */
    runs(ui, &m, 3, &a, &b, &c);
    CHECK(b > 0);
    key(ui, build, &m, CUI_KEY_DOWN, 0);                 /* its first item was highlighted: now b.txt */
    m.chosen = 0;
    key(ui, build, &m, CUI_KEY_ENTER, 0);
    CHECK(m.chosen == 3);

    /* after Left, Down goes on to the item below in the menu */
    open_menu(ui, &m);
    cui_input_mouse_move(ui, 700, 550);
    run(ui, build, &m, 1);
    key(ui, build, &m, CUI_KEY_DOWN, 0);
    key(ui, build, &m, CUI_KEY_DOWN, 0);
    key(ui, build, &m, CUI_KEY_RIGHT, 0);
    key(ui, build, &m, CUI_KEY_LEFT, 0);
    key(ui, build, &m, CUI_KEY_DOWN, 0);                 /* Exit */
    m.chosen = 0;
    key(ui, build, &m, CUI_KEY_ENTER, 0);
    CHECK(m.chosen == 5);
}

static void test_nested(cui_ctx *ui) {
    sub_ctx m;
    int a, b, c;
    cui_vec2 menu, recent, more;
    memset(&m, 0, sizeof m);
    run(ui, build, &m, 3);
    menu = open_menu(ui, &m);
    recent = item_in(menu.x, menu.y, 1);
    click_at(ui, build, &m, recent.x, recent.y);
    runs(ui, &m, 2, &a, &b, &c);
    more = item_in(m.recent.x + m.recent.w + 6, m.recent.y, 2);
    rest(ui, build, &m, more.x, more.y, 14);
    CHECK(m.sub_builds > 0 && m.more_builds > 0);
    m.chosen = 0;
    {
        cui_vec2 c_txt = item_in(m.more.x + m.more.w + 6, m.more.y, 0);
        click_at(ui, build, &m, c_txt.x, c_txt.y);
    }
    CHECK(m.chosen == 4);
    CHECK(all_closed(ui, &m));

    /* with the keyboard, all the way down and back out */
    menu = open_menu(ui, &m);
    cui_input_mouse_move(ui, 700, 550);
    run(ui, build, &m, 1);
    key(ui, build, &m, CUI_KEY_DOWN, 0);                 /* Open */
    key(ui, build, &m, CUI_KEY_DOWN, 0);                 /* Recent */
    key(ui, build, &m, CUI_KEY_RIGHT, 0);                /* opens it */
    key(ui, build, &m, CUI_KEY_DOWN, 0);                 /* b.txt */
    key(ui, build, &m, CUI_KEY_DOWN, 0);                 /* More */
    key(ui, build, &m, CUI_KEY_RIGHT, 0);                /* opens that */
    runs(ui, &m, 3, &a, &b, &c);
    CHECK(b > 0 && c > 0);
    key(ui, build, &m, CUI_KEY_LEFT, 0);
    runs(ui, &m, 3, &a, &b, &c);
    CHECK(c == 0 && b > 0);
    m.chosen = 0;
    key(ui, build, &m, CUI_KEY_ENTER, 0);                /* More again */
    runs(ui, &m, 3, &a, &b, &c);
    CHECK(c > 0);
    key(ui, build, &m, CUI_KEY_ENTER, 0);                /* c.txt */
    CHECK(m.chosen == 4);
    CHECK(all_closed(ui, &m));
}

static void test_disabled(cui_ctx *ui) {
    sub_ctx m;
    int a, b, c;
    cui_vec2 menu, recent;
    memset(&m, 0, sizeof m);
    m.recent_disabled = true;
    run(ui, build, &m, 3);
    menu = open_menu(ui, &m);
    recent = item_in(menu.x, menu.y, 1);
    rest(ui, build, &m, recent.x, recent.y, 20);
    runs(ui, &m, 3, &a, &b, &c);
    CHECK(a > 0 && b == 0);
    key(ui, build, &m, CUI_KEY_DOWN, 0);
    key(ui, build, &m, CUI_KEY_DOWN, 0);
    key(ui, build, &m, CUI_KEY_RIGHT, 0);
    runs(ui, &m, 3, &a, &b, &c);
    CHECK(b == 0);
}

/* outside a menu there is nothing to open a submenu from */
static void build_loose(cui_ctx *ui, void *user) {
    bool *opened = user;
    *opened = false;
    cui_submenu(ui, "Nowhere") { *opened = true; cui_menu_item(ui, "x"); }
}

static void test_outside_menu(cui_ctx *ui) {
    bool opened = true;
    run(ui, build_loose, &opened, 3);
    CHECK(!opened);
}

/* a picture of a menu with its submenu and the one inside that */
static void picture(const char *dir) {
    cui_sw_renderer *sw = cui_sw_create();
    cui_ctx *ui = cui_create(&(cui_ctx_desc){ .renderer = cui_sw_iface(sw) });
    sub_ctx m;
    char path[1024];
    const cui_draw_data *dd;
    unsigned char *px;
    int w, h;
    memset(&m, 0, sizeof m);
    cui_set_viewport(ui, 800, 600, 2);
    cui_input_mouse_leave(ui);
    run(ui, build, &m, 3);
    {
        cui_vec2 menu = open_menu(ui, &m);
        cui_vec2 p = item_in(menu.x, menu.y, 1);
        click_at(ui, build, &m, p.x, p.y);
        run(ui, build, &m, 20);
        p = item_in(m.recent.x + m.recent.w + 6, m.recent.y, 2);
        rest(ui, build, &m, p.x, p.y, 20);
    }
    dd = cui_get_draw_data(ui);
    w = dd->width_px; h = dd->height_px;
    px = (unsigned char *)malloc((size_t)w * h * 4);
    if (px) {
        cui_sw_render(sw, dd, px, w, h, w * 4, CUI_SW_RGBA);
        snprintf(path, sizeof path, "%s/submenu.png", dir);
        if (!cui_write_png(path, px, w, h, w * 4)) fprintf(stderr, "could not write %s\n", path);
        free(px);
    }
    cui_destroy(ui);
    cui_sw_destroy(sw);
}

int main(int argc, char **argv) {
    cui_sw_renderer *sw = cui_sw_create();
    cui_ctx *ui = cui_create(&(cui_ctx_desc){ .renderer = cui_sw_iface(sw) });
    cui_set_viewport(ui, 800, 600, 1);
    cui_set_reduced_motion(ui, true);   /* deterministic: animations snap */
    test_pointer(ui);
    test_stale(ui);
    test_keyboard(ui);
    test_nested(ui);
    test_disabled(ui);
    test_outside_menu(ui);
    cui_destroy(ui);
    cui_sw_destroy(sw);
    if (argc > 1) picture(argv[1]);
    printf("%d submenu checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
