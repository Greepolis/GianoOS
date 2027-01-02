/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The tab control: a row of names over a page that is its owner's to fill. Where there are
 * more than fit, the row moves so that the chosen one is seen. */

#include "comctl32.h"

#define TCM(n)               (0x1300u + (n))
#define TCM_GETIMAGELIST     TCM(2u)
#define TCM_SETIMAGELIST     TCM(3u)
#define TCM_GETITEMCOUNT     TCM(4u)
#define TCM_GETITEMA         TCM(5u)
#define TCM_SETITEMA         TCM(6u)
#define TCM_INSERTITEMA      TCM(7u)
#define TCM_DELETEITEM       TCM(8u)
#define TCM_DELETEALLITEMS   TCM(9u)
#define TCM_GETITEMRECT      TCM(10u)
#define TCM_GETCURSEL        TCM(11u)
#define TCM_SETCURSEL        TCM(12u)
#define TCM_HITTEST          TCM(13u)
#define TCM_SETITEMEXTRA     TCM(14u)
#define TCM_ADJUSTRECT       TCM(40u)
#define TCM_SETITEMSIZE      TCM(41u)
#define TCM_SETPADDING       TCM(43u)
#define TCM_GETROWCOUNT      TCM(44u)
#define TCM_GETCURFOCUS      TCM(47u)
#define TCM_SETCURFOCUS      TCM(48u)
#define TCM_SETMINTABWIDTH   TCM(49u)
#define TCM_GETITEMW         TCM(60u)
#define TCM_SETITEMW         TCM(61u)
#define TCM_INSERTITEMW      TCM(62u)
#define TCN_SELCHANGE        (-551)
#define TCN_SELCHANGING      (-552)

#define TCIF_TEXT  0x01u
#define TCIF_IMAGE 0x02u
#define TCIF_PARAM 0x08u

#define TCS_FIXEDWIDTH     0x0400u
#define TCS_OWNERDRAWFIXED 0x2000u
#define TCS_FOCUSNEVER     0x8000u

#define EDGE 2                       /* the row's distance from the corner; the chosen one fills it */
#define PAGE 4                       /* the page's from the frame around it */

typedef struct {
    uint32_t mask, state, state_mask;
    void *text;
    int32_t cap, image;
    int64_t data;                    /* or as many bytes as TCM_SETITEMEXTRA said */
} tcitem_t;
_Static_assert(sizeof(tcitem_t) == 40 && offsetof(tcitem_t, data) == 32, "Windows' layout");

typedef struct {
    wch *text;
    int32_t image, w;
    uint8_t *extra;
} tab_t;

typedef struct {
    uint64_t wnd, font;
    images_t *images;
    tab_t *tab;
    int32_t n, room, sel, extra, from;      /* `from` is the first one seen */
    int32_t pad_x, pad_y, fixed_w, fixed_h, least;
    int focus, quiet;
} tabs_t;

static tabs_t *tabs_of(uint64_t wnd) { return (tabs_t *)(intptr_t)GetWindowLongPtrW(wnd, 0); }
static uint32_t style_of(const tabs_t *t) { return (uint32_t)GetWindowLongPtrW(t->wnd, GWL_STYLE); }

/* ---- where they are -------------------------------------------------------------------------- */

static int32_t high(const tabs_t *t) { return t->fixed_h ? t->fixed_h : cc_line(t->wnd, t->font) + 2 * t->pad_y; }

static int32_t picture_wide(const tabs_t *t, const tab_t *tab) {
    int32_t w = 0, h;

    return tab->image >= 0 && ImageList_GetIconSize(t->images, &w, &h) ? w + 4 : 0;
}

static void measure(const tabs_t *t) {
    const int fixed = (style_of(t) & TCS_FIXEDWIDTH) != 0u;
    const uint64_t dc = GetDC(t->wnd), was = t->font ? SelectObject(dc, t->font) : 0;

    for (int32_t i = 0; i < t->n; i++) {
        tab_t *const tab = &t->tab[i];
        upoint_t z = { 0, 0 };

        if (tab->text) {
            (void)GetTextExtentPoint32W(dc, tab->text, cc_length(tab->text), &z);
        }
        tab->w = z.x + picture_wide(t, tab) + 2 * t->pad_x;
        tab->w = fixed ? (t->fixed_w ? t->fixed_w : 96) : tab->w < t->least ? t->least : tab->w;
    }
    if (was) {
        (void)SelectObject(dc, was);
    }
    (void)ReleaseDC(t->wnd, dc);
}

static urect_t rect_of(const tabs_t *t, int32_t i) {
    int32_t x = EDGE;

    for (int32_t k = t->from; k < i; k++) {
        x += t->tab[k].w;
    }
    for (int32_t k = i; k < t->from; k++) {      /* before the first one seen */
        x -= t->tab[k].w;
    }
    return (urect_t){ x, EDGE, x + t->tab[i].w, EDGE + high(t) };
}

static void redraw(const tabs_t *t) {
    if (!t->quiet) {
        (void)InvalidateRect(t->wnd, 0, 0);
    }
}

/* The chosen one is seen, and no room is left empty that one before could have. */
static void reveal(tabs_t *t) {
    urect_t all;
    int32_t w = 0, k;

    (void)GetClientRect(t->wnd, &all);
    for (k = t->n; k > 0 && w + t->tab[k - 1].w <= all.right - 2 * EDGE; k--) {
        w += t->tab[k - 1].w;
    }
    t->from = t->from > k ? k : t->from;
    if (t->sel >= 0) {
        t->from = t->from > t->sel ? t->sel : t->from;
        while (t->from < t->sel && rect_of(t, t->sel).right > all.right - EDGE) {
            t->from++;
        }
    }
}

static void resettle(tabs_t *t) {
    measure(t);
    reveal(t);
    redraw(t);
}

static int32_t at_point(const tabs_t *t, int32_t x, int32_t y, uint32_t *flags) {
    for (int32_t i = t->from; i < t->n; i++) {
        const urect_t r = rect_of(t, i);

        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
            const int32_t left = r.left + t->pad_x, in = x - left;

            *flags = in < 0 || x >= r.right - t->pad_x ? 6u : in < picture_wide(t, &t->tab[i]) ? 2u : 4u;
            return i;
        }
    }
    *flags = 1u;                     /* TCHT_NOWHERE */
    return -1;
}

/* ---- the picture ------------------------------------------------------------------------------ */

static void draw_tab(const tabs_t *t, uint64_t dc, int32_t i) {
    const tab_t *const tab = &t->tab[i];
    const int chosen = i == t->sel;
    urect_t r = rect_of(t, i);

    if (chosen) {                    /* larger than its neighbours, and one with the page */
        (void)InflateRect(&r, EDGE, EDGE);
    }
    (void)FillRect(dc, &r, GetSysColorBrush(COLOR_FACE));
    (void)DrawEdge(dc, &r, 5u, 0x1007u);     /* raised and soft; left, top and right */
    if (style_of(t) & TCS_OWNERDRAWFIXED) {
        const urect_t in = { r.left + 2, r.top + 2, r.right - 2, r.bottom };
        const udrawitem_t d = { 101u, (uint32_t)GetDlgCtrlID(t->wnd), (uint32_t)i, 1u, chosen ? 1u : 0u, t->wnd, dc, in,
                                *(const uint64_t *)(const void *)tab->extra };

        (void)SendMessageW(GetParent(t->wnd), WM_DRAWITEM, d.id, (int64_t)(intptr_t)&d);
        return;
    }
    r = rect_of(t, i);
    r.top -= chosen;
    r.bottom -= chosen;
    if (picture_wide(t, tab)) {
        int32_t w, h;

        (void)ImageList_GetIconSize(t->images, &w, &h);
        (void)ImageList_Draw(t->images, tab->image, dc, r.left + t->pad_x, r.top + (r.bottom - r.top - h) / 2, 1u);
        r.left += w + 4;
    }
    if (tab->text) {
        (void)DrawTextW(dc, tab->text, -1, &r, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
    }
    if (chosen && t->focus) {
        r = rect_of(t, i);
        (void)InflateRect(&r, -2, -2);
        (void)DrawFocusRect(dc, &r);
    }
}

static void paint(const tabs_t *t, uint64_t dc) {
    const uint64_t wnd = t->wnd;
    const int saved = SaveDC(dc);
    urect_t all, page;

    (void)GetClientRect(wnd, &all);
    (void)FillRect(dc, &all, GetSysColorBrush(COLOR_FACE));
    if (t->font) {
        (void)SelectObject(dc, t->font);
    }
    (void)SetBkMode(dc, 1);
    (void)SetTextColor(dc, GetSysColor((style_of(t) & WS_DISABLED) ? 17 : 18));
    page = all;
    page.top = EDGE + high(t);
    (void)DrawEdge(dc, &page, 5u, 0x100Fu);
    for (int32_t i = t->from; i < t->n; i++) {
        if (i != t->sel) {
            draw_tab(t, dc, i);
            if (!IsWindow(wnd)) {
                return;
            }
        }
    }
    if (t->sel >= t->from && t->n) {         /* over them all */
        draw_tab(t, dc, t->sel);
    }
    (void)RestoreDC(dc, saved);
}

/* ---- what it holds --------------------------------------------------------------------------- */

static void free_tab(tab_t *tab) {
    cc_free(tab->text);
    cc_free(tab->extra);
}

/* What `mask` names of it. 0 when there is no memory, and then nothing has changed. */
static int fill(const tabs_t *t, tab_t *tab, const tcitem_t *i, int wide) {
    if (i->mask & TCIF_TEXT) {
        wch *const own = cc_text(i->text, wide);

        if (i->text && !own) {
            return 0;
        }
        cc_free(tab->text);
        tab->text = own;
    }
    if (i->mask & TCIF_IMAGE) {
        tab->image = i->image;
    }
    if (i->mask & TCIF_PARAM) {
        for (int32_t k = 0; k < t->extra; k++) {
            tab->extra[k] = ((const uint8_t *)i)[offsetof(tcitem_t, data) + (size_t)k];
        }
    }
    return 1;
}

static int64_t insert(tabs_t *t, int64_t at, const tcitem_t *i, int wide) {
    tab_t one = { .image = -1 };

    if (at < 0 || !i) {
        return -1;
    }
    if (t->n == t->room) {
        tab_t *const more = cc_alloc(sizeof(*more) * (size_t)(t->room + 8));

        if (!more) {
            return -1;
        }
        for (int32_t k = 0; k < t->n; k++) {
            more[k] = t->tab[k];
        }
        cc_free(t->tab);
        t->tab = more;
        t->room += 8;
    }
    one.extra = cc_alloc((size_t)(t->extra < 8 ? 8 : t->extra));
    if (!one.extra || !fill(t, &one, i, wide)) {
        free_tab(&one);
        return -1;
    }
    at = at > t->n ? t->n : at;
    for (int32_t k = t->n++; k > at; k--) {
        t->tab[k] = t->tab[k - 1];
    }
    t->tab[at] = one;
    t->sel = t->n == 1 ? 0 : t->sel >= at ? t->sel + 1 : t->sel;
    resettle(t);
    return at;
}

static int64_t take_out(tabs_t *t, uint64_t at) {
    if (at >= (uint64_t)t->n) {
        return 0;
    }
    free_tab(&t->tab[at]);
    t->n--;
    for (int32_t k = (int32_t)at; k < t->n; k++) {
        t->tab[k] = t->tab[k + 1];
    }
    t->sel = t->sel == (int32_t)at ? -1 : t->sel > (int32_t)at ? t->sel - 1 : t->sel;
    resettle(t);
    return 1;
}

static int64_t empty(tabs_t *t) {
    while (t->n) {
        free_tab(&t->tab[--t->n]);
    }
    t->sel = -1;
    t->from = 0;
    redraw(t);
    return 1;
}

static int64_t get(const tabs_t *t, uint64_t at, tcitem_t *i, int wide) {
    const tab_t *const tab = at < (uint64_t)t->n ? &t->tab[at] : 0;

    if (!tab || !i) {
        return 0;
    }
    if ((i->mask & TCIF_TEXT) && i->text && i->cap > 0) {
        (void)cc_give(tab->text, i->text, i->cap, wide);
    }
    if (i->mask & TCIF_IMAGE) {
        i->image = tab->image;
    }
    for (int32_t k = 0; (i->mask & TCIF_PARAM) && k < t->extra; k++) {
        ((uint8_t *)i)[offsetof(tcitem_t, data) + (size_t)k] = tab->extra[k];
    }
    return 1;
}

/* ---- which one ------------------------------------------------------------------------------- */

/* By the program: nobody is told. */
static int64_t set_sel(tabs_t *t, int64_t i) {
    const int32_t was = t->sel;

    if (i < -1 || i >= t->n) {
        return -1;
    }
    t->sel = (int32_t)i;
    reveal(t);
    redraw(t);
    return was;
}

/* By the user: the owner may say no, and is told when it is done. */
static void choose(tabs_t *t, int32_t i) {
    const uint64_t wnd = t->wnd;

    if (i < 0 || i >= t->n || i == t->sel || cc_notify(wnd, TCN_SELCHANGING, 0)) {
        return;
    }
    if (tabs_of(wnd) == t && i < t->n) {     /* and may have changed them, or ended us */
        (void)set_sel(t, i);
        (void)cc_notify(wnd, TCN_SELCHANGE, 0);
    }
}

static void press(tabs_t *t, int32_t x, int32_t y) {
    const uint64_t wnd = t->wnd;
    uint32_t flags;
    const int32_t i = at_point(t, x, y, &flags);

    if (i < 0) {
        return;
    }
    if (i == t->sel && !(style_of(t) & TCS_FOCUSNEVER)) {
        (void)SetFocus(wnd);         /* the second press on it: the keyboard is its */
    }
    choose(t, i);
}

static int press_key(tabs_t *t, uint32_t vk) {
    switch (vk) {
    case 0x25:
        choose(t, t->sel - 1);
        return 1;
    case 0x27:
        choose(t, t->sel + 1);
        return 1;
    case 0x24:
        choose(t, 0);
        return 1;
    case 0x23:
        choose(t, t->n - 1);
        return 1;
    default:
        return 0;
    }
}

/* Between the whole control and its page. */
static void adjust(const tabs_t *t, int larger, urect_t *r) {
    const int32_t s = larger ? -1 : 1;

    r->left += s * PAGE;
    r->top += s * (EDGE + high(t) + PAGE);
    r->right -= s * PAGE;
    r->bottom -= s * PAGE;
}

static int64_t create(uint64_t wnd) {
    tabs_t *const t = cc_alloc(sizeof(*t));

    if (!t) {
        return 0;
    }
    t->wnd = wnd;
    t->sel = -1;
    t->extra = 8;
    t->pad_x = 6;
    t->pad_y = 3;
    (void)SetWindowLongPtrW(wnd, 0, (int64_t)(intptr_t)t);
    /* A program puts its pages over the tabs, beside them in the tree: not drawn over. */
    (void)SetWindowLongPtrW(wnd, GWL_STYLE, GetWindowLongPtrW(wnd, GWL_STYLE) | (int64_t)WS_CLIPSIBLINGS);
    return 1;
}

static int64_t tab_message(tabs_t *t, uint32_t msg, uint64_t wp, int64_t lp) {
    void *const p = (void *)(intptr_t)lp;
    int64_t was;

    switch (msg) {
    case TCM_GETIMAGELIST:
        return (int64_t)(intptr_t)t->images;
    case TCM_SETIMAGELIST:
        was = (int64_t)(intptr_t)t->images;
        t->images = p;
        resettle(t);
        return was;
    case TCM_GETITEMCOUNT:
        return t->n;
    case TCM_INSERTITEMA:
    case TCM_INSERTITEMW:
        return insert(t, (int32_t)wp, p, msg == TCM_INSERTITEMW);
    case TCM_GETITEMA:
    case TCM_GETITEMW:
        return get(t, wp, p, msg == TCM_GETITEMW);
    case TCM_SETITEMA:
    case TCM_SETITEMW:
        if (!p || wp >= (uint64_t)t->n || !fill(t, &t->tab[wp], p, msg == TCM_SETITEMW)) {
            return 0;
        }
        resettle(t);
        return 1;
    case TCM_DELETEITEM:
        return take_out(t, wp);
    case TCM_DELETEALLITEMS:
        return empty(t);
    case TCM_GETITEMRECT:
        if (!p || wp >= (uint64_t)t->n) {
            return 0;
        }
        *(urect_t *)p = rect_of(t, (int32_t)wp);
        return 1;
    case TCM_GETCURSEL:
    case TCM_GETCURFOCUS:
        return t->sel;
    case TCM_SETCURSEL:
        return set_sel(t, (int32_t)wp);
    case TCM_SETCURFOCUS:
        choose(t, (int32_t)wp);
        return 0;
    case TCM_HITTEST:
        return p ? at_point(t, ((int32_t *)p)[0], ((int32_t *)p)[1], &((uint32_t *)p)[2]) : -1;
    case TCM_SETITEMEXTRA:
        if (t->n || (int32_t)wp < 0 || wp > 0x10000u) {
            return 0;
        }
        t->extra = (int32_t)wp;
        return 1;
    case TCM_ADJUSTRECT:
        if (p) {
            adjust(t, wp != 0, p);
        }
        return 0;
    case TCM_SETITEMSIZE:
        was = (t->fixed_w & 0xFFFF) | (int64_t)high(t) << 16;
        t->fixed_w = (int32_t)(lp & 0xFFFF);
        t->fixed_h = (int32_t)(lp >> 16 & 0xFFFF);
        resettle(t);
        return was;
    case TCM_SETPADDING:
        t->pad_x = (int32_t)(lp & 0xFFFF);
        t->pad_y = (int32_t)(lp >> 16 & 0xFFFF);
        resettle(t);
        return 0;
    case TCM_SETMINTABWIDTH:
        was = t->least;
        t->least = (int32_t)lp < 0 ? 0 : (int32_t)lp;
        resettle(t);
        return was;
    case TCM_GETROWCOUNT:
        return t->n ? 1 : 0;
    case CCM_SETUNICODEFORMAT:
    case CCM_GETUNICODEFORMAT:
        return 1;
    default:
        return DefWindowProcW(t->wnd, msg, wp, lp);
    }
}

static int64_t tab_proc(uint64_t wnd, uint32_t msg, uint64_t wp, int64_t lp) {
    tabs_t *const t = tabs_of(wnd);
    upaint_t ps;

    if (msg == WM_NCCREATE) {
        return create(wnd);
    }
    if (!t) {
        return DefWindowProcW(wnd, msg, wp, lp);
    }
    switch (msg) {
    case WM_NCDESTROY:
        (void)SetWindowLongPtrW(wnd, 0, 0);
        while (t->n) {
            free_tab(&t->tab[--t->n]);
        }
        cc_free(t->tab);
        cc_free(t);
        return 0;
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_SIZE:
        reveal(t);
        redraw(t);
        return 0;
    case WM_SETFONT:
        t->font = wp;
        resettle(t);
        return 0;
    case WM_GETFONT:
        return (int64_t)t->font;
    case WM_SETREDRAW:
        t->quiet = !wp;
        redraw(t);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        if (wp) {
            paint(t, wp);
        } else {
            (void)BeginPaint(wnd, &ps);
            paint(t, ps.dc);
            (void)EndPaint(wnd, &ps);
        }
        return 0;
    case WM_ENABLE:
        redraw(t);
        return 0;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        t->focus = msg == WM_SETFOCUS;
        redraw(t);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        press(t, (int16_t)lp, (int16_t)(lp >> 16));
        return 0;
    case WM_LBUTTONUP:
        (void)cc_notify(wnd, NM_CLICK, 0);
        return 0;
    case WM_RBUTTONUP:
        (void)cc_notify(wnd, NM_RCLICK, 0);
        return 0;
    case WM_KEYDOWN:
        return press_key(t, (uint32_t)wp) ? 0 : DefWindowProcW(wnd, msg, wp, lp);
    default:
        return tab_message(t, msg, wp, lp);
    }
}

int tab_start(void) {
    const uclassex_t c = { .size = sizeof(c), .style = CLASS_ANYWHERE | CS_DBLCLKS, .proc = tab_proc, .wnd_extra = 8,
                           .cursor = 0x10000u + 32512u, .cls_name = u"SysTabControl32" };

    return RegisterClassExW(&c) != 0u;
}
