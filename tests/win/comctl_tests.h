/* SPDX-License-Identifier: GPL-3.0-or-later */
/* comctl32's controls, over the whole user32 and gdi32 of dialog_tests.c. */

#include "../../user/win/comctl32/comctl32.h"

int32_t InitCommonControlsEx(const uint32_t *which);
uint64_t CreateStatusWindowW(uint32_t style, const wch *text, uint64_t parent, uint32_t id);
uint64_t GetPropW(uint64_t w, const wch *name);

/* A parent that writes down what it is told, and may refuse. */
static int32_t g_codes[32], g_ncodes;
static nmmouse_t g_bar_mouse;
static udrawitem_t g_part_drawn;
static int64_t g_refuse;
static uint64_t g_bar;
static int64_t owner_proc(uint64_t wnd, uint32_t msg, uint64_t wp, int64_t lp) {
    if (msg == WM_NOTIFY) {
        const nmhdr_t *const h = (const nmhdr_t *)(intptr_t)lp;

        CHECK(h->id == wp, "its number, twice");
        if (g_ncodes < 32) {
            g_codes[g_ncodes++] = h->code;
        }
        if (h->code == NM_CLICK && h->from == g_bar) {
            g_bar_mouse = *(const nmmouse_t *)(const void *)h;
        }
        return h->code == -552 ? g_refuse : 0;
    }
    if (msg == WM_DRAWITEM) {
        g_part_drawn = *(const udrawitem_t *)(intptr_t)lp;
        return 1;
    }
    return DefWindowProcW(wnd, msg, wp, lp);
}
static int owner_told(int32_t a, int32_t b) {
    const int ok = (!a ? g_ncodes == 0 : !b ? g_ncodes == 1 : g_ncodes == 2) && (!a || g_codes[0] == a) && (!b || g_codes[1] == b);

    g_ncodes = 0;
    return ok;
}
static urect_t inside(uint64_t wnd) {
    urect_t r;

    (void)GetWindowRect(wnd, &r);
    (void)MapWindowPoints(0, GetParent(wnd), (upoint_t *)(void *)&r, 2);
    return r;
}
static void click_at(uint64_t wnd, int32_t x, int32_t y) {
    upoint_t p = {x, y};
    const uint64_t top = GetAncestor(wnd, 2);

    (void)MapWindowPoints(wnd, top, &p, 1);
    uh_lock();
    user_pointer(top, p.x, p.y);
    uh_unlock();
    button(1);
    button(0);
    pump(0);
}
static int is(urect_t r, int32_t a, int32_t b, int32_t c, int32_t d) {
    const int ok = r.left == a && r.top == b && r.right == c && r.bottom == d;

    if (!ok) {
        printf("    %d %d %d %d\n", r.left, r.top, r.right, r.bottom);
    }
    return ok;
}
static uint64_t owner(int32_t w, int32_t h) {
    static int once;
    const uclassex_t c = {.size = sizeof(c), .proc = owner_proc, .cls_name = u"CommonOwner"};
    uint64_t o;

    if (!once++) {
        CHECK(RegisterClassExW(&c), "the owner's class");
    }
    o = CreateWindowExW(0, u"CommonOwner", u"", WS_POPUP | WS_VISIBLE, 0, 0, w, h, 0, 0, 0, 0);
    in_front(o);
    return o;
}

static void status_bar(void) {
    const uint64_t o = owner(300, 200), b = g_bar = CreateStatusWindowW(WS_CHILD | WS_VISIBLE, u"Ready", o, 77);
    const int32_t edges[3] = {100, 200, -1};
    int32_t got[4] = {0}, high;
    wch t[32];
    char a[32];
    urect_t r;

    CHECK(b && GetDlgCtrlID(b) == 77, "made");
    r = inside(b);
    high = r.bottom - r.top;
    CHECK(high > 16 && is(r, 0, 200 - high, 300, 200), "at the bottom");
    CHECK(SendMessageW(b, 0x31u, 0, 0) == (int64_t)GetStockObject(17), "in the font Windows has for it");
    (void)SendMessageW(b, 0x30u, (int64_t)GetStockObject(16), 0);
    CHECK(SendMessageW(b, 0x31u, 0, 0) == (int64_t)GetStockObject(16), "or another");
    (void)SendMessageW(b, 0x30u, 0, 0);
    CHECK(SendMessageW(b, 0x31u, 0, 0) == (int64_t)GetStockObject(17), "and its own again");
    CHECK(SendMessageW(b, 0x40Cu, 0, 0) == 5 && SendMessageW(b, 0x40Du, 0, (intptr_t)t) == 5 && same(t, u"Ready"), "its first text");
    CHECK(GetWindowTextW(b, t, 32) == 5 && same(t, u"Ready") && GetWindowTextW(b, t, 3) == 2 && same(t, u"Re"), "which is the window's");
    CHECK(SendMessageW(b, 0x406u, 4, (intptr_t)got) == 1 && got[0] == -1, "one part");
    CHECK(SendMessageW(b, 0x404u, 3, (intptr_t)edges) == 1 && SendMessageW(b, 0x406u, 2, (intptr_t)got) == 3 && got[0] == 100 && got[1] == 200 && got[2] == 0, "three");
    CHECK(SendMessageW(b, 0x40Au, 0, (intptr_t)&r) && is(r, 0, 2, 100, high), "the first's place");
    CHECK(SendMessageW(b, 0x40Au, 2, (intptr_t)&r) && is(r, 202, 2, 300, high) && !SendMessageW(b, 0x40Au, 3, (intptr_t)&r), "the last's");
    CHECK(SendMessageW(b, 0x40Bu, 1 | 0x200, (intptr_t)u"CPU 7%") == 1 && !SendMessageW(b, 0x40Bu, 3, (intptr_t)u"no") &&
          SendMessageW(b, 0x40Cu, 1, 0) == (6 | 0x200 << 16), "a text and how it stands");
    CHECK(SendMessageW(b, 0x401u, 2, (intptr_t) "\x80 5") == 1 && SendMessageW(b, 0x40Du, 2, (intptr_t)t) == 3 && t[0] == 0x20AC &&
          SendMessageW(b, 0x402u, 2, (intptr_t)a) == 3 && !strcmp(a, "\x80 5"), "in the code page, there and back");
    CHECK(SendMessageW(b, 0x404u, 256, (intptr_t)edges) == 0, "too many");
    pump(0);
    CHECK(count(b, 0, 4, 2, 98, high) > 20 && count(b, 0, 104, 2, 198, high) > 20, "both are written");
    CHECK(SendMessageW(b, 0x40Bu, 0, (intptr_t)u"\t\tW") && (pump(0), count(b, 0, 2, 2, 50, high) == 0) && count(b, 0, 80, 2, 98, high) > 5, "to the right");
    CHECK(SendMessageW(b, 0x40Bu, 0, (intptr_t)u"\tW") && (pump(0), count(b, 0, 2, 2, 30, high) == 0) && count(b, 0, 40, 2, 60, high) > 5, "in the middle");

    (void)owner_told(0, 0);
    click_at(b, 150, 10);
    CHECK(owner_told(NM_CLICK, 0) && g_bar_mouse.item == 1 && g_bar_mouse.pt.x == 150, "a click says on which");
    CHECK(SendMessageW(b, 0x40Bu, 1 | 0x1000, 1234) && (pump(0), g_part_drawn.item == 1) && g_part_drawn.data == 1234 && g_part_drawn.id == 77 && g_part_drawn.wnd == b, "drawn by its owner");

    (void)SendMessageW(b, 0x40Bu, 255, (intptr_t)u"Help");
    CHECK(SendMessageW(b, 0x40Eu, 0, 0) == 0 && SendMessageW(b, 0x409u, 1, 0) && SendMessageW(b, 0x40Eu, 0, 0) == 1 && owner_told(-880, 0), "one line in place of the parts");
    CHECK(SendMessageW(b, 0x40Au, 255, (intptr_t)&r) && is(r, 0, 2, 300, high), "which has all of it");
    (void)SendMessageW(b, 0x409u, 0, 0);
    CHECK(SendMessageW(b, 0x40Cu, 2, 0) == 3, "and they are still there");

    (void)SetWindowPos(o, 0, 0, 0, 400, 260, SWP_NOMOVE | SWP_NOZORDER);
    (void)SendMessageW(b, WM_SIZE, 0, 0);
    CHECK(is(inside(b), 0, 260 - high, 400, 260), "it follows its parent");
    (void)SendMessageW(b, 0x408u, 50, 0);
    (void)SendMessageW(b, WM_SIZE, 0, 0);
    CHECK(is(inside(b), 0, 206, 400, 260), "no less than asked");
    (void)DestroyWindow(o);
}

/* ---- tabs ------------------------------------------------------------------------------------- */

typedef struct { uint32_t mask, state, state_mask; void *text; int32_t cap, image; int64_t data; } tie_t;
static int64_t put_tab(uint64_t c, int32_t at, const wch *s, int64_t data) {
    tie_t i = {.mask = 1 | 8, .text = (void *)(uintptr_t)s, .data = data};

    return SendMessageW(c, 0x133Eu, (uint64_t)at, (intptr_t)&i);
}
static int tab_is(uint64_t c, int32_t at, const wch *s, int64_t data) {
    wch t[32] = {0};
    tie_t i = {.mask = 1 | 8, .text = t, .cap = 32};

    return SendMessageW(c, 0x133Cu, (uint64_t)at, (intptr_t)&i) && same(t, s) && i.data == data;
}
static int64_t sel(uint64_t c) { return SendMessageW(c, 0x130Bu, 0, 0); }

/* A page beside the tabs in the tree and over them on the screen, as Task Manager's are. */
static void page_over_tabs(void) {
    const uint64_t o = owner(400, 300), c = CreateWindowExW(0, u"SysTabControl32", u"", WS_CHILD | WS_VISIBLE, 10, 10, 200, 150, o, 5, 0, 0);
    const uint64_t page = CreateWindowExW(0, u"Static", u"HHHH", WS_CHILD | WS_VISIBLE, 30, 60, 100, 40, o, 6, 0, 0);
    uint32_t before;

    (void)put_tab(c, 0, u"One", 1);
    (void)SetWindowPos(page, 0, 0, 0, 0, 0, 3u);
    pump(0);
    before = count(page, 0, 0, 0, 100, 40);
    (void)InvalidateRect(c, 0, 0);
    pump(0);
    CHECK(before > 10 && count(page, 0, 0, 0, 100, 40) == before, "a page over the tabs is not drawn over: %u", before);
    (void)DestroyWindow(o);
}

static void tabs(void) {
    const uint64_t o = owner(400, 300), c = CreateWindowExW(0, u"SysTabControl32", u"", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 10, 10, 200, 150, o, 5, 0, 0);
    struct { upoint_t p; uint32_t flags; } hit;
    urect_t a, b, r;
    wch t[4];
    tie_t i = {.mask = 1, .text = t, .cap = 4};

    CHECK(c && sel(c) == -1 && SendMessageW(c, 0x1304u, 0, 0) == 0, "made, and empty");
    CHECK(put_tab(c, 0, u"Two", 2) == 0 && sel(c) == 0, "the first is chosen");
    CHECK(put_tab(c, 9, u"Three", 3) == 1 && put_tab(c, 0, u"One", 1) == 0 && put_tab(c, -1, u"No", 0) == -1 &&
          SendMessageW(c, 0x1304u, 0, 0) == 3, "at the end, and before");
    CHECK(sel(c) == 1 && tab_is(c, 0, u"One", 1) && tab_is(c, 1, u"Two", 2) && tab_is(c, 2, u"Three", 3) && !tab_is(c, 3, u"", 0), "the chosen one stays so");
    CHECK(SendMessageW(c, 0x133Cu, 2, (intptr_t)&i) && same(t, u"Thr"), "a text is cut to its room");
    CHECK(SendMessageW(c, 0x130Au, 0, (intptr_t)&a) && SendMessageW(c, 0x130Au, 1, (intptr_t)&b) && a.left == 2 && a.top == 2 && b.left == a.right && b.bottom == a.bottom, "one beside the other");
    hit.p = (upoint_t){(b.left + b.right) / 2, 8};
    CHECK(SendMessageW(c, 0x130Du, 0, (intptr_t)&hit) == 1 && hit.flags == 4, "on its text");
    hit.p = (upoint_t){b.left + 1, 8};
    CHECK(SendMessageW(c, 0x130Du, 0, (intptr_t)&hit) == 1 && hit.flags == 6, "beside it");
    hit.p.y = 100;
    CHECK(SendMessageW(c, 0x130Du, 0, (intptr_t)&hit) == -1 && hit.flags == 1, "on none");
    r = (urect_t){0, 0, 200, 150};
    (void)SendMessageW(c, 0x1328u, 0, (intptr_t)&r);
    CHECK(r.left == 4 && r.top > b.bottom && r.right == 196 && r.bottom == 146, "the page within it");
    (void)SendMessageW(c, 0x1328u, 1, (intptr_t)&r);
    CHECK(is(r, 0, 0, 200, 150), "and back");
    pump(0);
    CHECK(count(c, 0, a.left + 2, 4, a.right - 2, a.bottom) > 10, "it is written");

    (void)owner_told(0, 0);
    click_at(c, a.left + 8, 8);
    CHECK(sel(c) == 0 && g_ncodes == 3 && g_codes[0] == -552 && g_codes[1] == -551, "a click chooses, and the owner is told before and after");
    g_ncodes = 0;
    g_refuse = 1;
    click_at(c, b.left + 8, 8);
    CHECK(sel(c) == 0 && owner_told(-552, NM_CLICK), "and may say no");
    g_refuse = 0;
    CHECK(SendMessageW(c, 0x130Cu, 2, 0) == 0 && sel(c) == 2 && owner_told(0, 0), "by the program: nobody is told");
    CHECK(SendMessageW(c, 0x130Cu, 3, 0) == -1 && sel(c) == 2, "one there is not");
    (void)SetFocus(c);
    key(105);                                      /* left */
    pump(0);
    CHECK(sel(c) == 1 && owner_told(-552, -551), "by the keys");
    key(107);                                      /* end */
    pump(0);
    key(106);                                      /* right, at the end */
    pump(0);
    CHECK(sel(c) == 2 && owner_told(-552, -551), "to the last and no further");

    CHECK(SendMessageW(c, 0x1308u, 0, 0) == 1 && sel(c) == 1 && tab_is(c, 1, u"Three", 3), "one before it goes");
    CHECK(SendMessageW(c, 0x1308u, 1, 0) == 1 && sel(c) == -1 && SendMessageW(c, 0x1308u, 1, 0) == 0, "it goes itself");
    CHECK(SendMessageW(c, 0x1309u, 0, 0) == 1 && SendMessageW(c, 0x1304u, 0, 0) == 0, "all go");

    for (int32_t k = 0; k < 12; k++) {             /* more than fit */
        (void)put_tab(c, k, u"Something", k);
    }
    (void)SendMessageW(c, 0x130Cu, 11, 0);
    (void)SendMessageW(c, 0x130Au, 11, (intptr_t)&r);
    CHECK(r.left > 0 && r.right <= 200, "the chosen one is seen");
    hit.p = (upoint_t){r.left + 9, 8};
    CHECK(SendMessageW(c, 0x130Du, 0, (intptr_t)&hit) == 11, "and found where it is");
    (void)SendMessageW(c, 0x130Cu, 0, 0);
    (void)SendMessageW(c, 0x130Au, 0, (intptr_t)&r);
    CHECK(r.left == 2, "and the first again");
    (void)SendMessageW(c, 0x1309u, 0, 0);
    CHECK(SendMessageW(c, 0x130Eu, 16, 0) == 1, "more bytes each");
    {
        struct { tie_t i; int64_t more; } two = {{.mask = 8, .data = 7}, 8}, back = {{.mask = 8}, 0};

        (void)SendMessageW(c, 0x133Eu, 0, (intptr_t)&two);
        CHECK(SendMessageW(c, 0x133Cu, 0, (intptr_t)&back) && back.i.data == 7 && back.more == 8, "all are kept");
        CHECK(SendMessageW(c, 0x130Eu, 4, 0) == 0, "but not once there is one");
    }
    (void)DestroyWindow(o);
}

/* ---- image lists --------------------------------------------------------------------------------- */

static void image_lists(void) {
    images_t *const l = ImageList_Create(8, 8, 0x21, 4, 4);
    const uint64_t screen = GetDC(0), strip = CreateCompatibleBitmap(screen, 24, 8), dc = CreateCompatibleDC(screen), on = CreateCompatibleBitmap(screen, 16, 16);
    const urect_t all = {0, 0, 24, 8}, one = {8, 0, 16, 8}, corner = {16, 0, 20, 8}, page = {0, 0, 16, 16};
    const uint64_t red = CreateSolidBrush(0xFF), blue = CreateSolidBrush(0xFF0000), pink = CreateSolidBrush(0xFF00FF), green = CreateSolidBrush(0xFF00);
    const uint64_t was = SelectObject(dc, strip);
    uint64_t icon;
    images_t *copy;
    int32_t w, h;

    (void)FillRect(dc, &all, red);
    (void)FillRect(dc, &one, blue);
    (void)FillRect(dc, &corner, pink);
    (void)SelectObject(dc, was);
    CHECK(l && ImageList_GetImageCount(l) == 0 && ImageList_GetIconSize(l, &w, &h) && w == 8 && h == 8 && ImageList_GetBkColor(l) == 0xFFFFFFFFu, "made, and empty");
    CHECK(ImageList_AddMasked(l, strip, 0xFF00FF) == 0 && ImageList_GetImageCount(l) == 3, "three from a strip");
    (void)SelectObject(dc, on);
#define SHOW(i, style) ((void)FillRect(dc, &page, green), ImageList_Draw(l, i, dc, 4, 4, style))
    CHECK(SHOW(1, 1) && GetPixel(dc, 4, 4) == 0xFF0000 && GetPixel(dc, 11, 11) == 0xFF0000 && GetPixel(dc, 3, 4) == 0xFF00 && GetPixel(dc, 12, 4) == 0xFF00, "the second, where it is asked for");
    CHECK(SHOW(2, 0) && GetPixel(dc, 5, 5) == 0xFF00 && GetPixel(dc, 9, 5) == 0xFF, "the third is seen through");
    CHECK(ImageList_SetBkColor(l, 0x123456) == 0xFFFFFFFFu && SHOW(2, 0) && GetPixel(dc, 5, 5) == 0x123456 && SHOW(2, 1) && GetPixel(dc, 5, 5) == 0xFF00, "or its ground is there");
    CHECK(!SHOW(3, 0) && !SHOW(-1, 0), "there is no fourth");
    icon = ImageList_GetIcon(l, 1, 0);
    CHECK(icon && ImageList_ReplaceIcon(l, 7, icon) == -1 && ImageList_ReplaceIcon(l, 0, icon) == 0 && ImageList_ReplaceIcon(l, -1, icon) == 3 && ImageList_ReplaceIcon(l, -1, 0) == -1, "as icons");
    CHECK(DestroyIcon(icon) && SHOW(0, 1) && GetPixel(dc, 4, 4) == 0xFF0000 && SHOW(3, 1) && GetPixel(dc, 4, 4) == 0xFF0000, "its own copies");
    CHECK(ImageList_SetOverlayImage(l, 2, 1) && !ImageList_SetOverlayImage(l, 2, 16) && SHOW(1, 0x101) && GetPixel(dc, 4, 4) == 0xFF0000 && GetPixel(dc, 9, 4) == 0xFF, "one over another");
    copy = ImageList_Duplicate(l);
    CHECK(!ImageList_Remove(l, 9) && ImageList_Remove(l, 0) && ImageList_GetImageCount(l) == 3 && SHOW(1, 1) && GetPixel(dc, 9, 5) == 0xFF, "taken out, and the rest move");
    CHECK(ImageList_Remove(l, -1) && ImageList_GetImageCount(l) == 0 && ImageList_GetImageCount(copy) == 4, "all of them, and not another's");
    CHECK(ImageList_Destroy(copy) && ImageList_Destroy(l) && !ImageList_Destroy(0), "ended");
#undef SHOW
    (void)SelectObject(dc, was);
    (void)DeleteDC(dc);
    (void)ReleaseDC(0, screen);
    (void)DeleteObject(strip), (void)DeleteObject(on), (void)DeleteObject(red), (void)DeleteObject(blue), (void)DeleteObject(pink), (void)DeleteObject(green);
}

#include "listview_tests.h"

static void common_controls(void) {
    const uint32_t tab[2] = {8, 8}, trees[2] = {8, 2};

    CHECK(InitCommonControlsEx(tab) && !InitCommonControlsEx(trees), "what there is, and what there is not");
    status_bar();
    tabs();
    page_over_tabs();
    image_lists();
    cut_texts();
    header();
    list_view();
    virtual_list();
    in_order();
}
