/* SPDX-License-Identifier: GPL-3.0-or-later */
/* comctl32's header and list view, in the same machine as comctl_tests.h. */

int32_t CompareStringW(uint32_t locale, uint32_t flags, const wch *a, int32_t na, const wch *b, int32_t nb) {
    (void)locale, (void)flags;
    for (int32_t i = 0;; i++) {
        const uint32_t x = (na < 0 || i < na) && a[i] ? a[i] | 32u : 0u, y = (nb < 0 || i < nb) && b[i] ? b[i] | 32u : 0u;

        if (x != y || !x) {
            return x < y ? 1 : x > y ? 3 : 2;
        }
    }
}

typedef struct { uint32_t mask; int32_t item, sub; uint32_t state, state_mask; void *text; int32_t cap, image; int64_t data; int32_t indent, rest[9]; } lvi_t;
typedef struct { uint32_t mask; int32_t fmt, w; void *text; int32_t cap, sub, image, order, rest[3]; } lvc_t;
typedef struct { nmhdr_t h; int32_t item, sub; uint32_t now, was, changed; upoint_t pt; int64_t data; uint32_t keys; } lvn_t;
_Static_assert(sizeof(lvi_t) == 88 && sizeof(lvc_t) == 56 && sizeof(lvn_t) == 72, "Windows' layouts");

/* What the owner is told, a letter each: what of it is in g_last_told. */
static char g_list_told[200];
static lvn_t g_last_told;
static int64_t g_no;                 /* what it says to -100 and to a header's -326 */
static uint32_t g_row_colour, g_asks;
static int64_t list_owner(uint64_t wnd, uint32_t msg, uint64_t wp, int64_t lp) {
    static const struct { int32_t code; char c; } names[] = {{-100, 'g'}, {-101, 'c'}, {-102, 'i'}, {-103, 'd'}, {-104, 'D'}, {-108, 'h'}, {-109, 'b'},
        {-114, 'A'}, {-155, 'k'}, {-2, 'C'}, {-3, 'T'}, {-5, 'R'}, {-322, 'H'}, {-326, 'w'}, {-327, 'W'}};
    nmhdr_t *const h = (nmhdr_t *)(intptr_t)lp;

    if (msg != WM_NOTIFY) {
        return DefWindowProcW(wnd, msg, wp, lp);
    }
    for (uint32_t k = 0; k < sizeof(names) / sizeof(names[0]); k++) {
        const size_t n = strlen(g_list_told);

        if (names[k].code == h->code && n + 1 < sizeof(g_list_told)) {
            g_list_told[n] = names[k].c;
            g_list_told[n + 1] = 0;
            if (h->code > -200) {
                memcpy(&g_last_told, h, h->code == -155 ? 30 : h->code == -2 || h->code == -3 || h->code == -5 || h->code == -114 ? 72 : 64);
            }
        }
    }
    if (h->code == -177) {           /* a virtual row, or a text that is asked for */
        struct { nmhdr_t h; lvi_t i; } *const d = (void *)h;
        wch *const t = d->i.text;

        g_asks++;
        if (d->i.mask & 1u) {
            t[0] = (wch)('a' + d->i.sub);
            t[1] = (wch)('0' + d->i.item % 10);
            t[2] = 0;
        }
        d->i.image = d->i.mask & 2u ? d->i.item : d->i.image;
        return 0;
    }
    if (h->code == -12) {            /* custom draw: each row in one colour */
        const uint32_t stage = *(const uint32_t *)(const void *)(h + 1);

        if (g_row_colour && stage == 0x10001u) {
            ((uint32_t *)(void *)h)[20] = g_row_colour;      /* clrText */
        }
        return stage == 1u ? 0x20 : 2;
    }
    return h->code == -100 || h->code == -326 ? g_no : 0;
}
static int heard_of(const char *want) {
    const int ok = !strcmp(g_list_told, want);

    if (!ok) {
        printf("    told \"%s\", wanted \"%s\"\n", g_list_told, want);
    }
    g_list_told[0] = 0;
    return ok;
}
#define LV(m, w, l) SendMessageW(v, 0x1000u + (m), (uint64_t)(int64_t)(w), (int64_t)(intptr_t)(l))
static int64_t add_row(uint64_t v, int32_t at, const wch *s, int64_t data) {
    const lvi_t i = {.mask = 1 | 4, .item = at, .text = (void *)(uintptr_t)s, .data = data};

    return LV(77, 0, &i);
}
static int text_is(uint64_t v, int32_t i, int32_t sub, const wch *want) {
    wch t[40] = {0};
    lvi_t g = {.sub = sub, .text = t, .cap = 40};

    (void)LV(115, i, &g);
    return same(t, want);
}
static int64_t row_data(uint64_t v, int32_t i) {
    lvi_t g = {.mask = 4, .item = i};

    return LV(75, 0, &g) ? g.data : -1;
}
/* The states of all rows: s for chosen, f for the keyboard's, B for both. */
static int states(uint64_t v, const char *want) {
    char got[40] = {0};

    for (int32_t i = 0; i < LV(4, 0, 0) && i < 39; i++) {
        got[i] = "-fsB"[LV(44, i, 3)];
    }
    if (strcmp(got, want)) {
        printf("    states \"%s\", wanted \"%s\"\n", got, want);
    }
    return !strcmp(got, want);
}
static void set_row(uint64_t v, int32_t i, uint32_t state, uint32_t mask) {
    const lvi_t s = {.state = state, .state_mask = mask};

    (void)LV(43, i, &s);
}
static int32_t by_data(int64_t a, int64_t b, int64_t with) { return (int32_t)((a - b) * with); }
static int32_t by_tens(int64_t a, int64_t b, int64_t with) { (void)with; return (int32_t)(a / 10 - b / 10); }
static uint64_t list_in(uint64_t o, uint32_t style) {
    return CreateWindowExW(0, u"SysListView32", u"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, 0, 0, 300, 200, o, 9, 0, 0);
}
static uint64_t list_owner_window(void) {
    static int once;
    const uclassex_t c = {.size = sizeof(c), .proc = list_owner, .cls_name = u"ListOwner"};
    uint64_t o;

    if (!once++) {
        CHECK(RegisterClassExW(&c), "its class");
    }
    o = CreateWindowExW(0, u"ListOwner", u"", WS_POPUP | WS_VISIBLE, 0, 0, 400, 300, 0, 0, 0, 0);
    in_front(o);
    return o;
}
static void press_from_to(uint64_t wnd, int32_t x, int32_t y, int32_t to_x, int32_t to_y) {
    const uint64_t top = GetAncestor(wnd, 2);
    upoint_t p[2] = {{x, y}, {to_x, to_y}};

    (void)MapWindowPoints(wnd, top, p, 2);
    uh_lock();
    user_pointer(top, p[0].x, p[0].y);
    uh_unlock();
    button(1);
    pump(0);
    uh_lock();
    user_pointer(top, p[1].x, p[1].y);
    uh_unlock();
    pump(0);
    button(0);
    pump(0);
}

static void header(void) {
    const uint64_t o = list_owner_window(), c = CreateWindowExW(0, u"SysHeader32", u"", WS_CHILD | WS_VISIBLE | 2u, 0, 0, 400, 22, o, 3, 0, 0);
    static const wch *const name[] = {u"First", u"Second", u"Third"};
    hditem_t i = {.mask = HDI_TEXT | HDI_WIDTH | HDI_FORMAT | HDI_LPARAM, .w = 100};
    struct { upoint_t p; uint32_t flags; int32_t item; } hit_at = {{50, 5}, 0, 0};
    int32_t order[3] = {2, 0, 1}, twice_one[3] = {1, 1, 0}, got[3] = {0};
    wch t[20] = {0};
    urect_t r;

    for (int32_t k = 0; k < 3; k++) {
        i.text = (void *)(uintptr_t)name[k];
        i.data = k * 11;
        CHECK(SendMessageW(c, HDM_INSERTITEMW, 99, (intptr_t)&i) == k, "one more");
    }
    i.text = t;
    i.cap = 20;
    CHECK(SendMessageW(c, HDM_GETITEMCOUNT, 0, 0) == 3 && SendMessageW(c, HDM_GETITEMW, 1, (intptr_t)&i) && same(t, u"Second") && i.data == 11 && !SendMessageW(c, HDM_GETITEMW, 3, (intptr_t)&i), "three");
    CHECK(SendMessageW(c, HDM_GETITEMRECT, 1, (intptr_t)&r) && r.left == 100 && r.right == 200, "side by side");
    CHECK(SendMessageW(c, 0x1206u, 0, (intptr_t)&hit_at) == 0 && hit_at.flags == 2 && hit_at.item == 0, "on the first");
    hit_at.p.x = 198;
    CHECK(SendMessageW(c, 0x1206u, 0, (intptr_t)&hit_at) == 1 && hit_at.flags == 4, "on the line after the second");
    g_list_told[0] = 0;
    press_from_to(c, 150, 8, 150, 8);
    CHECK(heard_of("H"), "a click");
    press_from_to(c, 50, 8, 150, 8);           /* not where the last was: that is a double click */
    CHECK(heard_of(""), "let go elsewhere is none");
    press_from_to(c, 199, 8, 239, 8);
    CHECK(heard_of("wW") && SendMessageW(c, HDM_GETITEMRECT, 1, (intptr_t)&r) && r.right == 240, "the line is dragged");
    g_no = 1;
    press_from_to(c, 239, 8, 299, 8);
    g_no = 0;
    CHECK(heard_of("w") && SendMessageW(c, HDM_GETITEMRECT, 1, (intptr_t)&r) && r.right == 240, "or may not be");
    CHECK(SendMessageW(c, HDM_SETORDERARRAY, 3, (intptr_t)order) && SendMessageW(c, HDM_GETORDERARRAY, 3, (intptr_t)got) && !memcmp(order, got, 12) &&
          SendMessageW(c, HDM_GETITEMRECT, 2, (intptr_t)&r) && r.left == 0 && SendMessageW(c, 0x120Fu, 0, 0) == 2, "in another order");
    CHECK(!SendMessageW(c, HDM_SETORDERARRAY, 3, (intptr_t)twice_one), "each of them once");
    CHECK(SendMessageW(c, HDM_DELETEITEM, 0, 0) && SendMessageW(c, HDM_GETORDERARRAY, 2, (intptr_t)got) && got[0] == 1 && got[1] == 0, "one goes, the order stays");
    (void)DestroyWindow(o);
}

static void list_view(void) {
    const uint64_t o = list_owner_window(), v = list_in(o, 1u | 8u), head = (uint64_t)LV(31, 0, 0);
    lvc_t c = {.mask = 1 | 2 | 4 | 8, .w = 120, .text = (void *)(uintptr_t)u"Name"};
    lvi_t i = {.sub = 1, .text = (void *)(uintptr_t)u"12 kB"};
    struct { upoint_t p; uint32_t flags; int32_t item, sub, group; } h = {{20, 0}, 0, 0, 0, 0};
    struct { uint32_t flags; const void *text; int64_t data; upoint_t pt; uint32_t vk; } f = {8, u"th", 30, {0, 0}, 0};
    urect_t r = {0, 0, 0, 0}, one = {0, 0, 0, 0};     /* which one is asked for is in its left: all of it */
    uint32_t seen;

    CHECK(v && head && LV(4, 0, 0) == 0 && LV(12, -1, 2) == -1, "made, and empty");
    CHECK(LV(97, 0, &c) == 0 && (c.text = (void *)(uintptr_t)u"Memory", c.fmt = 1, c.sub = 1, c.w = 80, LV(97, 1, &c)) == 1 && LV(29, 1, 0) == 80, "two columns");
    g_list_told[0] = 0;
    CHECK(add_row(v, 0, u"two", 20) == 0 && add_row(v, 9, u"three", 30) == 1 && add_row(v, 0, u"one", 10) == 0 && LV(4, 0, 0) == 3 && heard_of("iii"), "three rows");
    CHECK(text_is(v, 0, 0, u"one") && text_is(v, 1, 0, u"two") && text_is(v, 2, 0, u"three") && row_data(v, 2) == 30 && add_row(v, -1, u"no", 0) == -1, "in their places");
    CHECK(LV(116, 1, &i) == 1 && text_is(v, 1, 1, u"12 kB") && text_is(v, 0, 1, u"") && heard_of("c") && g_last_told.sub == 1, "a text in the second column");
    pump(0);
    (void)LV(14, 1, &r);
    CHECK(r.left == 0 && r.right == 200 && count(v, 0, 122, r.top, 198, r.bottom) > 10 && count(v, 0, 122, r.top, 150, r.bottom) == 0, "is written, to the right");
    i.text = (void *)(uintptr_t)u"A text that is far too long for it";
    (void)LV(116, 0, &i);
    pump(0);
    (void)LV(14, 0, &one);
    CHECK(count(v, 0, 200, one.top, 260, one.bottom) == 0 && count(v, 0, 122, one.top, 200, one.bottom) > 20, "and cut at its column");

    /* the mouse: one, a range, one more, none */
    g_list_told[0] = 0;
    press_from_to(v, 20, r.top + 5, 20, r.top + 5);
    CHECK(states(v, "-B-") && LV(50, 0, 0) == 1 && GetFocus() == v && g_last_told.item == 1 && g_last_told.h.code == -2, "a click chooses");
    (void)heard_of("gcgcC");
    down(42, 1);
    press_from_to(v, 20, one.top + 5, 20, one.top + 5);
    down(42, 0);
    CHECK(states(v, "Bs-") && LV(50, 0, 0) == 2, "with shift from there to here");
    down(29, 1);
    press_from_to(v, 20, r.top + 5, 20, r.top + 5);
    down(29, 0);
    CHECK(states(v, "Bf-") || states(v, "sf-"), "with control one is turned");
    press_from_to(v, 20, 180, 20, 180);
    CHECK(states(v, "-f-") && LV(12, -1, 2) == -1 && LV(12, -1, 1) == 1, "beside them all: none");
    h.p.y = r.top + 2;
    CHECK(LV(18, 0, &h) == 1 && h.flags == 4 && (h.p.x = 150, LV(18, 0, &h)) == -1 && LV(57, 0, &h) == 1 && h.sub == 1, "what is under a point");
    (void)LV(54, 0x20, 0x20);
    CHECK(LV(18, 0, &h) == 1 && LV(55, 0, 0) == 0x20, "all of a row, where it is asked for");

    /* the keys */
    key(108);                        /* down */
    pump(0);
    CHECK(states(v, "--B"), "down");
    key(108);
    pump(0);
    CHECK(states(v, "--B"), "and no further");
    down(42, 1);
    key(103);                        /* up */
    key(103);
    pump(0);
    down(42, 0);
    CHECK(states(v, "Bss"), "with shift, a range");
    key(107);
    pump(0);
    CHECK(states(v, "--B"), "the end");
    g_list_told[0] = 0;
    key(28);
    pump(0);
    CHECK(heard_of("kA") && g_last_told.item == 2, "return is for the row");

    g_no = 1;
    set_row(v, 0, 2, 2);
    g_no = 0;
    CHECK(states(v, "--B"), "the owner may say no");
    set_row(v, -1, 2, 2);
    CHECK(states(v, "ssB") && LV(50, 0, 0) == 3 && LV(12, 0, 2) == 1 && LV(12, 2, 2) == -1, "all at once, and one after another");

    /* sorted, and found */
    set_row(v, -1, 0, 2);
    set_row(v, 2, 2, 2);
    CHECK(LV(48, -1, by_data) && row_data(v, 0) == 30 && row_data(v, 2) == 10 && states(v, "B--") && LV(12, -1, 1) == 0 && text_is(v, 1, 1, u"12 kB"), "sorted, each with all that is its");
    CHECK(LV(83, -1, &f) == 0 && LV(83, 0, &f) == -1 && (f.flags = 0x28, LV(83, 0, &f)) == 0 && (f.flags = 1, f.data = 10, LV(83, -1, &f)) == 2, "found by text and by data");
    for (int32_t k = 0; k < 40; k++) {
        (void)add_row(v, 99, u"x", (k * 7) % 40);
    }
    (void)LV(48, 1, by_tens);
    seen = 0;
    for (int32_t k = 1; k < 43; k++) {
        const int64_t a = row_data(v, k - 1), b = row_data(v, k);

        seen += a / 10 > b / 10;
    }
    CHECK(seen == 0 && row_data(v, 0) == 0 && row_data(v, 1) == 7, "many, and equals stay as they were");

    /* more than fit */
    CHECK(LV(39, 0, 0) == 0 && LV(40, 0, 0) > 4 && LV(40, 0, 0) < 15, "a page");
    (void)LV(19, 42, 0);
    CHECK(LV(39, 0, 0) == 43 - LV(40, 0, 0), "the last is brought to be seen");
    {
        uscrollinfo_t s = {28, 7, 0, 0, 0, 0, 0};

        CHECK(GetScrollInfo(v, 1, &s) && s.max == 42 && s.pos == LV(39, 0, 0) && (int64_t)s.page == LV(40, 0, 0), "and the bar says so");
    }
    (void)LV(30, 1, 400);
    CHECK(SendMessageW(v, 0x114u, 7, 0) == 0 && LV(14, 42, &r) && r.left < -100, "wider than it is: to the right");
    (void)GetWindowRect(head, &one);
    (void)MapWindowPoints(0, v, (upoint_t *)(void *)&one, 2);
    CHECK(one.left == r.left, "with its header");
    (void)LV(30, 1, 80);
    CHECK(LV(14, 42, &r) && r.left == 0, "and back when there is no need");

    g_list_told[0] = 0;
    press_from_to(head, 30, 8, 30, 8);
    CHECK(heard_of("Hh") && g_last_told.sub == 0 && g_last_told.item == -1, "a column's name");
    CHECK(LV(30, 0, -1) && LV(29, 0, 0) > 20 && LV(29, 0, 0) < 80, "as wide as what is in it");

    g_list_told[0] = 0;
    set_row(v, 1, 3, 3);
    g_list_told[0] = 0;
    CHECK(LV(8, 0, 0) && heard_of("d") && LV(12, -1, 1) == 0 && LV(50, 0, 0) >= 1 && !LV(8, 42, 0), "one goes");
    CHECK(LV(9, 0, 0) && LV(4, 0, 0) == 0 && g_list_told[0] == 'D' && strlen(g_list_told) == 43 && LV(50, 0, 0) == 0, "all go");

    /* drawn in the owner's colour */
    (void)add_row(v, 0, u"HHHH", 1);
    g_row_colour = 0xFF;
    (void)InvalidateRect(v, 0, 0);
    pump(0);
    (void)LV(14, 0, &r);
    CHECK(count(v, 0xFF0000, 0, r.top, 100, r.bottom) > 10, "a row in its owner's colour");
    g_row_colour = 0;
    (void)add_row(v, 0, (const wch *)(intptr_t)-1, 5);
    CHECK(text_is(v, 0, 0, u"a0"), "a text the owner is asked for");

    /* boxes */
    (void)LV(54, 4, 4);
    CHECK(LV(44, 0, 0xF000) == 0x1000, "a box, not ticked");
    press_from_to(v, 8, r.top + 5, 8, r.top + 5);
    CHECK(LV(44, 0, 0xF000) == 0x2000, "ticked");
    (void)DestroyWindow(o);
}

static void virtual_list(void) {
    const uint64_t o = list_owner_window(), v = list_in(o, 1u | 4u | 0x1000u);
    lvc_t c = {.mask = 2 | 4 | 8, .w = 100, .text = (void *)(uintptr_t)u"A"};
    lvi_t i = {.mask = 1};

    (void)LV(97, 0, &c);
    c.sub = 1;
    (void)LV(97, 1, &c);
    g_list_told[0] = 0;
    CHECK(LV(47, 1000, 0) && LV(4, 0, 0) == 1000 && LV(77, 0, &i) == -1, "a thousand, only counted");
    g_asks = 0;
    (void)InvalidateRect(v, 0, 0);
    pump(0);
    CHECK(g_asks >= 2u * (uint32_t)LV(40, 0, 0) && g_asks < 60, "asked for what is seen: %u", g_asks);
    CHECK(text_is(v, 7, 1, u"b7"), "and for one");
    set_row(v, 3, 3, 3);
    set_row(v, 5, 2, 2);
    CHECK(LV(50, 0, 0) == 1 && LV(12, -1, 2) == 5, "one at a time, in a list for one");
    CHECK(LV(47, 4, 0) && LV(50, 0, 0) == 0 && LV(12, -1, 1) == 3, "fewer, and one chosen is gone");
    (void)heard_of("");
    (void)DestroyWindow(o);
}

static void cut_texts(void) {
    const uint64_t screen = GetDC(0), dc = CreateCompatibleDC(screen), on = CreateCompatibleBitmap(screen, 200, 40), was = SelectObject(dc, on);
    const urect_t all = {0, 0, 200, 40};
    urect_t r = {0, 0, 60, 20}, big = {0, 0, 200, 20}, got = {0, 0, 60, 20};
    uint32_t right = 0;

    (void)FillRect(dc, &all, GetStockObject(0));
    (void)DrawTextW(dc, u"HHHHHHHHHHHHHHHH", -1, &r, DT_SINGLELINE | DT_END_ELLIPSIS);
    for (int32_t x = 40; x < 60; x++) {
        for (int32_t y = 0; y < 8; y++) {
            right += GetPixel(dc, x, y) == 0;
        }
    }
    CHECK(right == 0, "a text too long ends in dots, which are low: %u", right);
    (void)DrawTextW(dc, u"HHHHHHHHHHHHHHHH", -1, &got, DT_SINGLELINE | DT_END_ELLIPSIS | DT_CALCRECT);
    CHECK(got.right <= 60 && got.right > 40, "and is measured so");
    (void)DrawTextW(dc, u"HHH", -1, &big, DT_SINGLELINE | DT_END_ELLIPSIS | DT_CALCRECT);
    (void)DrawTextW(dc, u"HHH", -1, &r, DT_SINGLELINE | DT_CALCRECT);
    CHECK(big.right == r.right, "one that fits is left as it is");
    (void)SelectObject(dc, was);
    (void)DeleteDC(dc);
    (void)DeleteObject(on);
    (void)ReleaseDC(0, screen);
}

uint16_t CascadeWindows(uint64_t parent, uint32_t how, const urect_t *area, uint32_t n, const uint64_t *kids);
uint16_t TileWindows(uint64_t parent, uint32_t how, const urect_t *area, uint32_t n, const uint64_t *kids);

static void in_order(void) {
    const uint64_t o = list_owner_window();
    const urect_t area = {100, 50, 400, 350}, high = {100, 50, 400, 1550};      /* the machine's measures here are large */
    uint64_t kid[4];
    urect_t r[4];

    for (int32_t i = 0; i < 4; i++) {
        kid[i] = CreateWindowExW(0, u"ListOwner", u"", WS_POPUP | WS_VISIBLE, 0, 0, 50, 50, 0, 0, 0, 0);
    }
    CHECK(TileWindows(0, 1, &area, 3, kid) == 3 && GetWindowRect(kid[0], &r[0]) && GetWindowRect(kid[2], &r[2]), "three, one above the other");
    CHECK(r[0].left == 100 && r[0].right == 400 && r[0].top == 50 && r[0].bottom == 150 && r[2].top == 250 && r[2].bottom == 350, "each across it all");
    (void)TileWindows(0, 0, &area, 4, kid);
    for (int32_t i = 0; i < 4; i++) {
        (void)GetWindowRect(kid[i], &r[i]);
    }
    CHECK(r[0].left == 100 && r[0].right == 250 && r[1].left == 250 && r[1].top == 50 && r[3].left == 250 && r[3].top == 200 && r[3].bottom == 350, "four, two by two");
    (void)ShowWindow(kid[1], 0);
    CHECK(CascadeWindows(0, 0, &high, 3, kid) == 2 && GetWindowRect(kid[0], &r[0]) && GetWindowRect(kid[2], &r[2]) && r[0].left == 100 && r[0].right == 300 &&
          r[2].left > 110 && r[2].left - r[0].left == r[2].top - r[0].top, "one behind the other, and not the hidden one: %d %d %d %d", r[0].left, r[0].right, r[2].left, r[2].top);
    for (int32_t i = 0; i < 4; i++) {
        (void)DestroyWindow(kid[i]);
    }
    (void)DestroyWindow(o);
}
