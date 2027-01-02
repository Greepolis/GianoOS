/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The header control: the names over the columns of a list, each as wide as its column. It
 * says when one is clicked, and lets the line between two be dragged. */

#include "comctl32.h"

#define HDM_LAYOUT        0x1205u
#define HDM_HITTEST       0x1206u
#define HDM_SETIMAGELIST  0x1208u
#define HDM_GETIMAGELIST  0x1209u
#define HDM_ORDERTOINDEX  0x120Fu

#define HDS_BUTTONS 0x0002u
#define HDS_HIDDEN  0x0008u

#define SLOP 4                       /* this near to a line is on it */

typedef struct {
    wch *text;
    int64_t data;
    int32_t w, fmt, image;
} col_t;

typedef struct {
    uint64_t wnd, font;
    images_t *images;
    col_t *col;
    int32_t *order;                  /* the column at each place from the left */
    int32_t n, room;
    int32_t down, drag, was, from;   /* the one pressed and the one being made wider, or -1 */
    int inside;
} header_t;

static header_t *header_of(uint64_t wnd) { return (header_t *)(intptr_t)GetWindowLongPtrW(wnd, 0); }
static uint32_t style_of(const header_t *h) { return (uint32_t)GetWindowLongPtrW(h->wnd, GWL_STYLE); }
static int32_t high(const header_t *h) { return cc_line(h->wnd, h->font) + 6; }
static void redraw(const header_t *h) { (void)InvalidateRect(h->wnd, 0, 0); }

static urect_t rect_of(const header_t *h, int32_t i) {
    urect_t r;
    int32_t x = 0, at = 0;

    (void)GetClientRect(h->wnd, &r);
    while (h->order[at] != i) {
        x += h->col[h->order[at++]].w;
    }
    r.left = x;
    r.right = x + h->col[i].w;
    return r;
}

/* The line at a column's right is its own; of one that is not seen, the one just beyond it. */
static int32_t at_point(const header_t *h, int32_t x, int32_t y, uint32_t *flags) {
    urect_t all;

    (void)GetClientRect(h->wnd, &all);
    *flags = 1u;                     /* HHT_NOWHERE */
    if (y < 0 || y >= all.bottom) {
        return -1;
    }
    for (int32_t at = h->n - 1; at >= 0; at--) {
        const int32_t i = h->order[at];
        const urect_t r = rect_of(h, i);

        if (x >= r.right - SLOP && x < r.right + SLOP && (r.right - r.left >= 2 * SLOP || x >= r.right)) {
            *flags = h->col[i].w ? 4u : 8u;          /* HHT_ONDIVIDER, HHT_ONDIVOPEN */
            return i;
        }
    }
    for (int32_t i = 0; i < h->n; i++) {
        const urect_t r = rect_of(h, i);

        if (x >= r.left && x < r.right) {
            *flags = 2u;             /* HHT_ONHEADER */
            return i;
        }
    }
    return -1;
}

static int64_t tell(const header_t *h, int32_t code, int32_t i, hditem_t *item) {
    nmheader_t m = { .item = i, .what = item };

    return cc_notify(h->wnd, code, &m);
}

/* ---- the picture ----------------------------------------------------------------------------- */

static void draw_item(const header_t *h, uint64_t dc, int32_t i) {
    static const uint32_t side[] = { 0, DT_RIGHT, DT_CENTER, 0 };
    const col_t *const c = &h->col[i];
    const int down = h->down == i && h->inside;
    urect_t r = rect_of(h, i);
    const int saved = SaveDC(dc);

    (void)FillRect(dc, &r, GetSysColorBrush(COLOR_FACE));
    (void)DrawEdge(dc, &r, down ? 2u : 5u, 0x100Fu);
    (void)IntersectClipRect(dc, r.left, r.top, r.right, r.bottom);
    if (c->fmt & HDF_OWNERDRAW) {
        const udrawitem_t d = { 100u, (uint32_t)GetDlgCtrlID(h->wnd), (uint32_t)i, 1u, down ? 1u : 0u, h->wnd, dc, r, (uint64_t)c->data };

        (void)SendMessageW(GetParent(h->wnd), WM_DRAWITEM, d.id, (int64_t)(intptr_t)&d);
        (void)RestoreDC(dc, saved);
        return;
    }
    (void)InflateRect(&r, -6, -1);
    (void)OffsetRect(&r, down, down);
    if (c->fmt & (HDF_SORTUP | HDF_SORTDOWN)) {
        const int up = (c->fmt & HDF_SORTUP) != 0;
        const int32_t y = (r.top + r.bottom) / 2 - 2;

        for (int32_t k = 0; k < 4; k++) {
            const int32_t half = up ? k : 3 - k;
            const urect_t line = { r.right - 4 - half, y + k, r.right - 3 + half, y + k + 1 };

            (void)FillRect(dc, &line, GetSysColorBrush(16));
        }
        r.right -= 12;
    }
    if (c->fmt & HDF_IMAGE) {
        int32_t w, hh;

        if (ImageList_GetIconSize(h->images, &w, &hh) && ImageList_Draw(h->images, c->image, dc, r.left, r.top + (r.bottom - r.top - hh) / 2, 1u)) {
            r.left += w + 4;
        }
    }
    if (c->text && r.right > r.left) {
        (void)DrawTextW(dc, c->text, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS | side[c->fmt & 3]);
    }
    (void)RestoreDC(dc, saved);
}

static void paint(const header_t *h, uint64_t dc) {
    const uint64_t wnd = h->wnd;
    const int saved = SaveDC(dc);
    urect_t all;

    (void)GetClientRect(wnd, &all);
    (void)FillRect(dc, &all, GetSysColorBrush(COLOR_FACE));
    if (h->font) {
        (void)SelectObject(dc, h->font);
    }
    (void)SetBkMode(dc, 1);
    (void)SetTextColor(dc, GetSysColor(18));
    for (int32_t i = 0; i < h->n; i++) {
        draw_item(h, dc, i);
        if (!IsWindow(wnd)) {
            return;
        }
    }
    all.left = 0;
    for (int32_t i = 0; i < h->n; i++) {
        all.left += h->col[i].w;
    }
    if (all.left < all.right) {      /* past the last one */
        (void)DrawEdge(dc, &all, 5u, 0x100Fu);
    }
    (void)RestoreDC(dc, saved);
}

/* ---- what it holds --------------------------------------------------------------------------- */

static void move_to(header_t *h, int32_t i, int32_t place) {
    int32_t at = 0;

    place = place < 0 ? 0 : place >= h->n ? h->n - 1 : place;
    while (h->order[at] != i) {
        at++;
    }
    for (; at < place; at++) {
        h->order[at] = h->order[at + 1];
    }
    for (; at > place; at--) {
        h->order[at] = h->order[at - 1];
    }
    h->order[place] = i;
}

static int fill(col_t *c, const hditem_t *i, int wide) {
    if (i->mask & HDI_TEXT) {
        wch *const own = cc_text(i->text, wide);

        if (i->text && !own) {
            return 0;
        }
        cc_free(c->text);
        c->text = own;
    }
    c->w = i->mask & HDI_WIDTH ? (i->w < 0 ? 0 : i->w) : c->w;
    c->fmt = i->mask & HDI_FORMAT ? i->fmt : c->fmt;
    c->data = i->mask & HDI_LPARAM ? i->data : c->data;
    c->image = i->mask & HDI_IMAGE ? i->image : c->image;
    return 1;
}

static int64_t insert(header_t *h, int64_t at, const hditem_t *i, int wide) {
    col_t one = { 0 };

    if (at < 0 || !i || !i->mask) {
        return -1;
    }
    if (h->n == h->room) {
        col_t *const more = cc_alloc(sizeof(*more) * (size_t)(h->room + 8));
        int32_t *const order = cc_alloc(sizeof(*order) * (size_t)(h->room + 8));

        if (!more || !order) {
            cc_free(more);
            cc_free(order);
            return -1;
        }
        for (int32_t k = 0; k < h->n; k++) {
            more[k] = h->col[k];
            order[k] = h->order[k];
        }
        cc_free(h->col);
        cc_free(h->order);
        h->col = more;
        h->order = order;
        h->room += 8;
    }
    if (!fill(&one, i, wide)) {
        return -1;
    }
    at = at > h->n ? h->n : at;
    for (int32_t k = h->n; k > at; k--) {
        h->col[k] = h->col[k - 1];
    }
    h->col[at] = one;
    for (int32_t k = 0; k < h->n; k++) {
        h->order[k] += h->order[k] >= at;
    }
    h->order[h->n++] = (int32_t)at;
    move_to(h, (int32_t)at, i->mask & HDI_ORDER ? i->order : (int32_t)at);
    redraw(h);
    return at;
}

static int64_t take_out(header_t *h, uint64_t at) {
    int32_t to = 0;

    if (at >= (uint64_t)h->n) {
        return 0;
    }
    cc_free(h->col[at].text);
    for (int32_t k = (int32_t)at; k + 1 < h->n; k++) {
        h->col[k] = h->col[k + 1];
    }
    for (int32_t k = 0; k < h->n; k++) {
        if (h->order[k] != (int32_t)at) {
            h->order[to++] = h->order[k] - (h->order[k] > (int32_t)at);
        }
    }
    h->n--;
    h->down = h->drag = -1;
    redraw(h);
    return 1;
}

static int64_t get(const header_t *h, uint64_t at, hditem_t *i, int wide) {
    const col_t *const c = at < (uint64_t)h->n ? &h->col[at] : 0;

    if (!c || !i) {
        return 0;
    }
    i->w = i->mask & HDI_WIDTH ? c->w : i->w;
    i->fmt = i->mask & HDI_FORMAT ? c->fmt : i->fmt;
    i->data = i->mask & HDI_LPARAM ? c->data : i->data;
    i->image = i->mask & HDI_IMAGE ? c->image : i->image;
    for (int32_t k = 0; (i->mask & HDI_ORDER) && k < h->n; k++) {
        i->order = h->order[k] == (int32_t)at ? k : i->order;
    }
    if ((i->mask & HDI_TEXT) && i->text && i->cap > 0) {
        (void)cc_give(c->text, i->text, i->cap, wide);
    }
    return 1;
}

/* The owner may refuse, and is told when it is done. */
static int64_t set(header_t *h, uint64_t at, hditem_t *i, int wide) {
    const uint64_t wnd = h->wnd;

    if (at >= (uint64_t)h->n || !i || tell(h, HDN_ITEMCHANGINGW, (int32_t)at, i)) {
        return 0;
    }
    if (header_of(wnd) != h || at >= (uint64_t)h->n || !fill(&h->col[at], i, wide)) {
        return 0;
    }
    if (i->mask & HDI_ORDER) {
        move_to(h, (int32_t)at, i->order);
    }
    redraw(h);
    (void)tell(h, HDN_ITEMCHANGEDW, (int32_t)at, i);
    return 1;
}

/* Each column once, or it is refused. */
static int64_t set_order(header_t *h, uint64_t n, const int32_t *order) {
    if (n != (uint64_t)h->n || !order) {
        return 0;
    }
    for (int32_t i = 0; i < h->n; i++) {
        int32_t k = 0;

        while (k < h->n && order[k] != i) {
            k++;
        }
        if (k == h->n) {
            return 0;
        }
    }
    for (int32_t i = 0; i < h->n; i++) {
        h->order[i] = order[i];
    }
    redraw(h);
    return 1;
}

/* ---- the mouse ------------------------------------------------------------------------------- */

static void widen(header_t *h, int32_t w) {
    hditem_t i = { .mask = HDI_WIDTH, .w = w < 0 ? 0 : w };

    if (h->col[h->drag].w != i.w) {
        (void)set(h, (uint64_t)h->drag, &i, 1);
    }
}

static void press(header_t *h, int32_t x, int32_t y) {
    const uint64_t wnd = h->wnd;
    uint32_t flags;
    const int32_t i = at_point(h, x, y, &flags);
    hditem_t about = { .mask = HDI_WIDTH };

    if (i < 0) {
        return;
    }
    if (flags == 2u) {
        if (style_of(h) & HDS_BUTTONS) {
            h->down = i;
            h->inside = 1;
            (void)SetCapture(wnd);
            redraw(h);
        }
        return;
    }
    about.w = h->col[i].w;
    if (!tell(h, HDN_BEGINTRACKW, i, &about) && header_of(wnd) == h && i < h->n) {
        h->drag = i;
        h->was = h->col[i].w;
        h->from = x;
        (void)SetCapture(wnd);
    }
}

static void moved(header_t *h, int32_t x, int32_t y) {
    uint32_t flags;

    if (h->drag >= 0) {
        widen(h, h->was + x - h->from);
    } else if (h->down >= 0) {
        const int in = at_point(h, x, y, &flags) == h->down;

        if (in != h->inside) {
            h->inside = in;
            redraw(h);
        }
    }
}

static void released(header_t *h, int clicked) {
    const int32_t drag = h->drag, down = h->down;
    const int in = h->inside;
    hditem_t about = { .mask = HDI_WIDTH };

    h->drag = h->down = -1;
    h->inside = 0;
    if (drag < 0 && down < 0) {
        return;
    }
    redraw(h);
    if (GetCapture() == h->wnd) {
        (void)ReleaseCapture();
    }
    if (drag >= 0 && drag < h->n) {
        about.w = h->col[drag].w;
        (void)tell(h, HDN_ENDTRACKW, drag, &about);
    } else if (clicked && in) {
        (void)tell(h, HDN_ITEMCLICKW, down, 0);
    }
}

static void twice(header_t *h, int32_t x, int32_t y) {
    uint32_t flags;
    const int32_t i = at_point(h, x, y, &flags);

    if (i >= 0) {
        (void)tell(h, flags == 2u ? HDN_ITEMDBLCLICKW : HDN_DIVIDERDBLCLICKW, i, 0);
    }
}

static int64_t create(uint64_t wnd) {
    header_t *const h = cc_alloc(sizeof(*h));

    if (!h) {
        return 0;
    }
    h->wnd = wnd;
    h->down = h->drag = -1;
    (void)SetWindowLongPtrW(wnd, 0, (int64_t)(intptr_t)h);
    return 1;
}

static int64_t header_message(header_t *h, uint32_t msg, uint64_t wp, int64_t lp) {
    void *const p = (void *)(intptr_t)lp;
    int64_t was;

    switch (msg) {
    case HDM_GETITEMCOUNT:
        return h->n;
    case HDM_INSERTITEMA:
    case HDM_INSERTITEMW:
        return insert(h, (int32_t)wp, p, msg == HDM_INSERTITEMW);
    case HDM_DELETEITEM:
        return take_out(h, wp);
    case HDM_GETITEMA:
    case HDM_GETITEMW:
        return get(h, wp, p, msg == HDM_GETITEMW);
    case HDM_SETITEMA:
    case HDM_SETITEMW:
        return set(h, wp, p, msg == HDM_SETITEMW);
    case HDM_LAYOUT: {               /* where it goes in a rectangle, which loses that much */
        struct { urect_t *r; uwinpos_t *pos; } *const l = p;
        const int32_t tall = style_of(h) & HDS_HIDDEN ? 0 : high(h);

        if (!l || !l->r || !l->pos) {
            return 0;
        }
        *l->pos = (uwinpos_t){ h->wnd, 0, l->r->left, l->r->top, l->r->right - l->r->left, tall, 0x14u };
        l->r->top += tall;
        return 1;
    }
    case HDM_HITTEST:
        return p ? (((int32_t *)p)[3] = at_point(h, ((int32_t *)p)[0], ((int32_t *)p)[1], &((uint32_t *)p)[2])) : -1;
    case HDM_GETITEMRECT:
        if (!p || wp >= (uint64_t)h->n) {
            return 0;
        }
        *(urect_t *)p = rect_of(h, (int32_t)wp);
        return 1;
    case HDM_GETIMAGELIST:
        return (int64_t)(intptr_t)h->images;
    case HDM_SETIMAGELIST:
        was = (int64_t)(intptr_t)h->images;
        h->images = p;
        redraw(h);
        return was;
    case HDM_ORDERTOINDEX:
        return wp < (uint64_t)h->n ? h->order[wp] : (int64_t)wp;
    case HDM_GETORDERARRAY:
        if (!p || wp < (uint64_t)h->n) {
            return 0;
        }
        for (int32_t i = 0; i < h->n; i++) {
            ((int32_t *)p)[i] = h->order[i];
        }
        return 1;
    case HDM_SETORDERARRAY:
        return set_order(h, wp, p);
    case CCM_SETUNICODEFORMAT:
    case CCM_GETUNICODEFORMAT:
        return 1;
    default:
        return DefWindowProcW(h->wnd, msg, wp, lp);
    }
}

static int64_t header_proc(uint64_t wnd, uint32_t msg, uint64_t wp, int64_t lp) {
    header_t *const h = header_of(wnd);
    const int32_t x = (int16_t)lp, y = (int16_t)(lp >> 16);
    upaint_t ps;

    if (msg == WM_NCCREATE) {
        return create(wnd);
    }
    if (!h) {
        return DefWindowProcW(wnd, msg, wp, lp);
    }
    switch (msg) {
    case WM_NCDESTROY:
        (void)SetWindowLongPtrW(wnd, 0, 0);
        for (int32_t i = 0; i < h->n; i++) {
            cc_free(h->col[i].text);
        }
        cc_free(h->col);
        cc_free(h->order);
        cc_free(h);
        return 0;
    case WM_SETFONT:
        h->font = wp;
        redraw(h);
        return 0;
    case WM_GETFONT:
        return (int64_t)h->font;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        if (wp) {
            paint(h, wp);
        } else {
            (void)BeginPaint(wnd, &ps);
            paint(h, ps.dc);
            (void)EndPaint(wnd, &ps);
        }
        return 0;
    case WM_LBUTTONDOWN:
        press(h, x, y);
        return 0;
    case WM_LBUTTONDBLCLK:
        twice(h, x, y);
        return 0;
    case WM_MOUSEMOVE:
        moved(h, x, y);
        return 0;
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
        released(h, msg == WM_LBUTTONUP);
        return 0;
    case WM_RBUTTONUP:
        (void)cc_notify(wnd, NM_RCLICK, 0);
        return 0;
    default:
        return header_message(h, msg, wp, lp);
    }
}

int header_start(void) {
    const uclassex_t c = { .size = sizeof(c), .style = CLASS_ANYWHERE | CS_DBLCLKS, .proc = header_proc, .wnd_extra = 8,
                           .cursor = 0x10000u + 32512u, .cls_name = u"SysHeader32" };

    return RegisterClassExW(&c) != 0u;
}
