/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The list view: rows in columns under a header. Its other views, of icons, are shown as the
 * same rows without the columns (WO-135). The rows are the control's or, in a virtual one,
 * only counted here: what is in them the owner is asked each time they are drawn. */

#include "comctl32.h"

#define LVM(n) (0x1000u + (n))

#define LVS_TYPE            0x0003u
#define LVS_REPORT          0x0001u
#define LVS_SINGLESEL       0x0004u
#define LVS_SHOWSELALWAYS   0x0008u
#define LVS_SORTASCENDING   0x0010u
#define LVS_SORTDESCENDING  0x0020u
#define LVS_SHAREIMAGELISTS 0x0040u
#define LVS_OWNERDRAWFIXED  0x0400u
#define LVS_OWNERDATA       0x1000u
#define LVS_NOSCROLL        0x2000u
#define LVS_NOCOLUMNHEADER  0x4000u
#define LVS_NOSORTHEADER    0x8000u

#define EX_GRIDLINES     0x01u
#define EX_CHECKBOXES    0x04u
#define EX_FULLROWSELECT 0x20u

#define LVIF_TEXT   0x01u
#define LVIF_IMAGE  0x02u
#define LVIF_PARAM  0x04u
#define LVIF_STATE  0x08u
#define LVIF_INDENT 0x10u
#define FOCUSED  0x0001u
#define SELECTED 0x0002u
#define DROPHILITED 0x0008u
#define OVERLAY  0x0F00u
#define STATEIMAGE 0xF000u

#define LVN_ITEMCHANGING   (-100)
#define LVN_ITEMCHANGED    (-101)
#define LVN_INSERTITEM     (-102)
#define LVN_DELETEITEM     (-103)
#define LVN_DELETEALLITEMS (-104)
#define LVN_COLUMNCLICK    (-108)
#define LVN_BEGINDRAG      (-109)
#define LVN_ODCACHEHINT    (-113)
#define LVN_ITEMACTIVATE   (-114)
#define LVN_KEYDOWN        (-155)
#define LVN_GETDISPINFOW   (-177)
#define NM_RETURN          (-4)
#define NM_CUSTOMDRAW      (-12)

#define ASKED ((wch *)(intptr_t)-1)  /* LPSTR_TEXTCALLBACK */
#define NO_COLOUR 0xFFFFFFFFu
#define MOST_ROWS 100000000
#define PAD 6                        /* before and after the text of a column */
#define HEAD_ID 0

typedef struct {
    uint32_t mask;
    int32_t item, sub;
    uint32_t state, state_mask;
    void *text;
    int32_t cap, image;
    int64_t data;
    int32_t indent, group;
    uint32_t columns;
    uint64_t of_columns, of_formats;
    int32_t in_group;
} lvitem_t;
_Static_assert(sizeof(lvitem_t) == 88 && offsetof(lvitem_t, text) == 24 && offsetof(lvitem_t, data) == 40, "Windows' layout");

typedef struct {
    uint32_t mask;
    int32_t fmt, w;
    void *text;
    int32_t cap, sub, image, order, least, standard, ideal;
} lvcolumn_t;
_Static_assert(sizeof(lvcolumn_t) == 56 && offsetof(lvcolumn_t, cap) == 24, "Windows' layout");

typedef struct {
    nmhdr_t h;
    int32_t item, sub;
    uint32_t now, was, changed;
    upoint_t pt;
    int64_t data;
    uint32_t keys;
} nmlist_t;                          /* NMLISTVIEW, and NMITEMACTIVATE, which has the keys */
_Static_assert(offsetof(nmlist_t, pt) == 44 && offsetof(nmlist_t, data) == 56 && sizeof(nmlist_t) == 72, "Windows' layout");

typedef struct { nmhdr_t h; lvitem_t i; } nmask_t;      /* NMLVDISPINFOW */

typedef struct {
    nmhdr_t h;
    uint32_t stage;
    uint64_t dc;
    urect_t r;
    uint64_t item;
    uint32_t state;
    int64_t data;
    uint32_t text, back;
    int32_t sub;
    uint32_t type, face;
    int32_t effect, phase, part, state_id;
    urect_t text_r;
    uint32_t align;
} nmdraw_t;                          /* NMLVCUSTOMDRAW */
_Static_assert(offsetof(nmdraw_t, item) == 56 && offsetof(nmdraw_t, text) == 80 && offsetof(nmdraw_t, sub) == 88, "Windows' layout");

typedef struct {
    wch **text;                      /* of each column, as far as there is one */
    int64_t data;
    uint32_t state;
    int32_t texts, image, indent;
} row_t;

typedef struct {
    uint64_t wnd, font, head;
    images_t *images[3];             /* large, small, of states */
    row_t *row;
    int32_t n, room, top, left;      /* the first row seen, and how far to the right */
    int32_t at, mark, chosen;        /* the one with the keyboard, where a range begins, how many are chosen */
    int32_t high, head_high;
    uint32_t back, text, text_back, ex, asked;
    int focus, quiet, settling;
    int32_t press_x, press_y, pressed;       /* of a drag that may begin */
} view_t;

static view_t *view_of(uint64_t wnd) { return (view_t *)(intptr_t)GetWindowLongPtrW(wnd, 0); }
static uint32_t style_of(const view_t *v) { return (uint32_t)GetWindowLongPtrW(v->wnd, GWL_STYLE); }
static int report(const view_t *v) { return (style_of(v) & LVS_TYPE) == LVS_REPORT; }
static int is_virtual(const view_t *v) { return (style_of(v) & LVS_OWNERDATA) != 0u; }
static int32_t clamp(int64_t v, int32_t lo, int32_t hi) { return v > hi ? (hi < lo ? lo : hi) : v < lo ? lo : (int32_t)v; }

/* ---- columns: the header has them -------------------------------------------------------------- */

static int32_t columns(const view_t *v) { return report(v) ? (int32_t)SendMessageW(v->head, HDM_GETITEMCOUNT, 0, 0) : 1; }

/* Where a column is, from the left of the client area. */
static urect_t column_rect(const view_t *v, int32_t c) {
    urect_t r = { 0, 0, 0, 0 };

    if (!report(v)) {
        (void)GetClientRect(v->wnd, &r);
    } else if (SendMessageW(v->head, HDM_GETITEMRECT, (uint64_t)c, (int64_t)(intptr_t)&r)) {
        (void)OffsetRect(&r, -v->left, 0);
    }
    return r;
}

static int32_t wide(const view_t *v) {
    int32_t w = 0;

    for (int32_t c = report(v) ? columns(v) : 0; c-- > 0;) {
        const urect_t r = column_rect(v, c);

        w += r.right - r.left;
    }
    return w;
}

/* A column's data is the number of the text that its rows show there. */
static int32_t sub_of(const view_t *v, int32_t c, int32_t *fmt) {
    hditem_t i = { .mask = HDI_LPARAM | HDI_FORMAT };

    if (report(v)) {
        (void)SendMessageW(v->head, HDM_GETITEMW, (uint64_t)c, (int64_t)(intptr_t)&i);
    }
    *fmt = i.fmt & 3;
    return (int32_t)i.data;
}

/* ---- where rows are -------------------------------------------------------------------------------- */

static urect_t rows_room(const view_t *v) {
    urect_t r;

    (void)GetClientRect(v->wnd, &r);
    r.top = v->head_high < r.bottom ? v->head_high : r.bottom;
    return r;
}
static int32_t page(const view_t *v) {
    const urect_t r = rows_room(v);

    return (r.bottom - r.top) / v->high;
}
static int32_t last_top(const view_t *v) {
    const int32_t p = page(v);

    return v->n > (p ? p : 1) ? v->n - (p ? p : 1) : 0;
}
static urect_t row_rect(const view_t *v, int32_t i) {
    urect_t r = rows_room(v);

    if (report(v)) {
        r.left = -v->left;
        r.right = r.left + wide(v);
    }
    r.top += (i - v->top) * v->high;
    r.bottom = r.top + v->high;
    return r;
}

static void redraw(const view_t *v) {
    if (!v->quiet) {
        (void)InvalidateRect(v->wnd, 0, 0);
    }
}
static void redraw_rows(const view_t *v, int32_t a, int32_t b) {
    urect_t all = rows_room(v);

    if (!v->quiet && b >= v->top && a <= v->top + page(v)) {
        const int32_t top = all.top;

        all.top = a <= v->top ? top : top + (a - v->top) * v->high;
        all.bottom = b > v->top + page(v) ? all.bottom : top + (b - v->top + 1) * v->high;
        (void)InvalidateRect(v->wnd, &all, 0);
    }
}

/* ---- scrolling ---------------------------------------------------------------------------------------- */

static void place_head(const view_t *v) {
    urect_t all;

    if (v->head) {
        const int32_t w = wide(v);

        (void)GetClientRect(v->wnd, &all);
        (void)SetWindowPos(v->head, 0, -v->left, 0, v->left + (w > all.right ? w : all.right), v->head_high, 0x14u);
    }
}

/* Both bars, the header and the corner seen, after anything changed. A bar that comes or
 * goes changes the room, and comes back here: once more is enough. */
static void settle(view_t *v) {
    uscrollinfo_t s = { 28, 7u, 0, 0, 0, 0, 0 };
    const uint32_t style = style_of(v);

    if (v->quiet || v->settling) {
        return;
    }
    v->settling = 1;
    v->head_high = v->head && report(v) && !(style & LVS_NOCOLUMNHEADER) ? cc_line(v->head, v->font) + 6 : 0;
    for (int again = 0; again < 2; again++) {
        const int32_t w = wide(v);
        urect_t all = rows_room(v);

        v->top = clamp(v->top, 0, last_top(v));
        v->left = clamp(v->left, 0, w - all.right);
        if (style & LVS_NOSCROLL) {
            break;
        }
        s.max = v->n - 1;
        s.page = (uint32_t)page(v);
        s.pos = v->top;
        (void)SetScrollInfo(v->wnd, 1, &s, 1);
        (void)GetClientRect(v->wnd, &all);
        s.max = w - 1;
        s.page = (uint32_t)all.right;
        s.pos = v->left;
        (void)SetScrollInfo(v->wnd, 0, &s, 1);
    }
    place_head(v);
    v->settling = 0;
    redraw(v);
}

static void scroll_to(view_t *v, int64_t top, int64_t left) {
    const int32_t t = v->top, l = v->left;

    v->top = clamp(top, 0, last_top(v));
    v->left = clamp(left, 0, wide(v) - rows_room(v).right);
    if (v->top != t || v->left != l) {
        settle(v);
    }
}

static void reveal(view_t *v, int32_t i) {
    const int32_t p = page(v);

    if (i >= 0 && i < v->n) {
        scroll_to(v, i < v->top ? i : p && i >= v->top + p ? i - p + 1 : v->top, v->left);
    }
}

static void scroll_bar(view_t *v, int vert, uint32_t code) {
    uscrollinfo_t s = { 28, 16u, 0, 0, 0, 0, 0 };
    const int32_t now = vert ? v->top : v->left, line = vert ? 1 : 16, whole = vert ? page(v) : rows_room(v).right;
    int64_t to;

    (void)GetScrollInfo(v->wnd, vert, &s);
    to = code == 0u ? now - line : code == 1u ? now + line : code == 2u ? now - whole : code == 3u ? (int64_t)now + whole :
         code == 4u || code == 5u ? s.track : code == 6u ? 0 : code == 7u ? MOST_ROWS : now;
    scroll_to(v, vert ? to : v->top, vert ? v->left : to);
}

/* ---- what the owner is told ------------------------------------------------------------------------------ */

static int64_t tell(const view_t *v, int32_t code, int32_t i, int32_t sub, uint32_t now, uint32_t was, uint32_t changed) {
    nmlist_t m = { .item = i, .sub = sub, .now = now, .was = was, .changed = changed };

    m.data = i >= 0 && i < v->n && !is_virtual(v) ? v->row[i].data : 0;
    return cc_notify(v->wnd, code, &m);
}

static uint32_t held_keys(void) {    /* LVKF_ALT, CONTROL, SHIFT */
    return (GetKeyState(0x12) < 0 ? 1u : 0u) | (GetKeyState(0x11) < 0 ? 2u : 0u) | (GetKeyState(0x10) < 0 ? 4u : 0u);
}

/* ---- a row's state ------------------------------------------------------------------------------------------ */

/* 0 when the owner would not have it, or the control is gone. */
static int set_state(view_t *v, int32_t i, uint32_t state, uint32_t mask) {
    const uint64_t wnd = v->wnd;
    const uint32_t was = v->row[i].state, now = (was & ~mask) | (state & mask);

    if (now == was) {
        return 1;
    }
    if (!is_virtual(v) && tell(v, LVN_ITEMCHANGING, i, 0, now, was, LVIF_STATE)) {
        return view_of(wnd) == v;
    }
    if (view_of(wnd) != v || i >= v->n) {
        return 0;
    }
    if ((now & FOCUSED) && v->at != i) {         /* one has the keyboard */
        const int32_t before = v->at;

        v->at = i;
        if (before >= 0 && before < v->n && !set_state(v, before, 0, FOCUSED)) {
            return 0;
        }
    } else if (!(now & FOCUSED) && v->at == i) {
        v->at = -1;
    }
    v->chosen += (int32_t)((now & SELECTED) != 0u) - (int32_t)((was & SELECTED) != 0u);
    v->row[i].state = now;
    redraw_rows(v, i, i);
    (void)tell(v, LVN_ITEMCHANGED, i, 0, now, was, LVIF_STATE);
    return view_of(wnd) == v && i < v->n;
}

/* Those from a to b are chosen, and no other unless it may stay. */
static int choose(view_t *v, int32_t a, int32_t b, int keep) {
    const int32_t lo = a < b ? a : b, hi = a < b ? b : a;

    for (int32_t i = 0; i < v->n && !keep && v->chosen > 0; i++) {
        if ((i < lo || i > hi) && !set_state(v, i, 0, SELECTED)) {
            return 0;
        }
    }
    for (int32_t i = lo; i >= 0 && i <= hi && i < v->n; i++) {
        if (!set_state(v, i, SELECTED, SELECTED)) {
            return 0;
        }
    }
    return 1;
}

static int64_t set_state_by(view_t *v, int32_t i, const lvitem_t *s) {
    if (!s || i < -1 || i >= v->n) {
        return 0;
    }
    if (i >= 0 && (style_of(v) & LVS_SINGLESEL) && (s->state & s->state_mask & SELECTED) && !choose(v, i, i, 0)) {
        return 0;
    }
    for (int32_t k = i < 0 ? 0 : i; k < v->n && (i < 0 || k == i); k++) {
        if (!set_state(v, k, s->state, s->state_mask)) {
            return 0;
        }
    }
    return 1;
}

/* ---- rows ------------------------------------------------------------------------------------------------------- */

static void free_text(wch *t) {
    if (t != ASKED) {
        cc_free(t);
    }
}
static void free_row(row_t *r) {
    for (int32_t i = 0; i < r->texts; i++) {
        free_text(r->text[i]);
    }
    cc_free(r->text);
}

static int make_room(view_t *v, int32_t n) {
    row_t *more;

    if (n <= v->room) {
        return 1;
    }
    n = n + n / 2 + 16;
    more = n <= MOST_ROWS * 2 ? cc_alloc(sizeof(*more) * (size_t)n) : 0;
    if (!more) {
        return 0;
    }
    for (int32_t i = 0; i < v->n; i++) {
        more[i] = v->row[i];
    }
    cc_free(v->row);
    v->row = more;
    v->room = n;
    return 1;
}

static int put_text(row_t *r, int32_t sub, const void *t, int wide_one) {
    wch *const own = t == ASKED ? ASKED : cc_text(t, wide_one);

    if ((t && !own) || sub < 0 || sub > 0xFFFF) {
        return 0;
    }
    if (sub >= r->texts) {
        wch **const more = cc_alloc(sizeof(*more) * (size_t)(sub + 1));

        if (!more) {
            free_text(own);
            return 0;
        }
        for (int32_t i = 0; i < r->texts; i++) {
            more[i] = r->text[i];
        }
        cc_free(r->text);
        r->text = more;
        r->texts = sub + 1;
    }
    free_text(r->text[sub]);
    r->text[sub] = own;
    return 1;
}

static int compare(const wch *a, const wch *b) {
    return CompareStringW(0x400u, 1u, a ? a : u"", -1, b ? b : u"", -1) - 2;
}

static int64_t insert(view_t *v, const lvitem_t *i, int wide_one) {
    const uint32_t style = style_of(v);
    row_t one = { .image = -1 };
    int32_t at;

    if (!i || i->item < 0 || i->sub || is_virtual(v) || v->n >= MOST_ROWS || !make_room(v, v->n + 1)) {
        return -1;
    }
    if ((i->mask & LVIF_TEXT) && !put_text(&one, 0, i->text, wide_one)) {
        return -1;
    }
    one.image = i->mask & LVIF_IMAGE ? i->image : 0;
    one.data = i->mask & LVIF_PARAM ? i->data : 0;
    one.indent = i->mask & LVIF_INDENT ? i->indent : 0;
    one.state = v->ex & EX_CHECKBOXES ? 0x1000u : 0u;
    at = i->item > v->n ? v->n : i->item;
    if ((style & (LVS_SORTASCENDING | LVS_SORTDESCENDING)) && one.texts && one.text[0] != ASKED) {
        for (at = 0; at < v->n; at++) {
            const row_t *const r = &v->row[at];
            const int c = compare(one.text[0], r->texts && r->text[0] != ASKED ? r->text[0] : 0);

            if (style & LVS_SORTASCENDING ? c < 0 : c > 0) {
                break;
            }
        }
    }
    for (int32_t k = v->n++; k > at; k--) {
        v->row[k] = v->row[k - 1];
    }
    v->row[at] = one;
    v->at += v->at >= at;
    v->mark += v->mark >= at;
    settle(v);
    (void)tell(v, LVN_INSERTITEM, at, 0, 0, 0, 0);
    if (i->mask & LVIF_STATE) {
        const lvitem_t s = { .state = i->state, .state_mask = i->state_mask ? i->state_mask : ~0u };

        (void)set_state_by(v, at, &s);
    }
    return at;
}

static int64_t take_out(view_t *v, int64_t i) {
    const uint64_t wnd = v->wnd;
    row_t gone;

    if (i < 0 || i >= v->n) {
        return 0;
    }
    (void)tell(v, LVN_DELETEITEM, (int32_t)i, 0, 0, 0, 0);
    if (view_of(wnd) != v || i >= v->n) {
        return 0;
    }
    gone = v->row[i];
    v->n--;
    for (int32_t k = (int32_t)i; k < v->n; k++) {
        v->row[k] = v->row[k + 1];
    }
    v->chosen -= (gone.state & SELECTED) != 0u;
    v->at = v->at == i ? -1 : v->at - (v->at > i);
    v->mark = v->mark == i ? -1 : v->mark - (v->mark > i);
    free_row(&gone);
    settle(v);
    return 1;
}

static int64_t empty(view_t *v) {
    const uint64_t wnd = v->wnd;
    const int silent = v->n && tell(v, LVN_DELETEALLITEMS, -1, 0, 0, 0, 0) != 0;     /* not told of each */

    while (view_of(wnd) == v && v->n) {
        if (!silent && !is_virtual(v)) {
            (void)tell(v, LVN_DELETEITEM, v->n - 1, 0, 0, 0, 0);
            if (view_of(wnd) != v || !v->n) {
                break;
            }
        }
        free_row(&v->row[--v->n]);
        v->row[v->n] = (row_t){ 0 };
    }
    if (view_of(wnd) != v) {
        return 0;
    }
    v->at = v->mark = -1;
    v->chosen = v->top = 0;
    settle(v);
    return 1;
}

static int64_t set_count(view_t *v, int64_t n, int64_t how) {
    if (n < 0 || n > MOST_ROWS || !make_room(v, (int32_t)n)) {
        return 0;
    }
    if (!is_virtual(v)) {
        return 1;                    /* only how many there will be */
    }
    for (int32_t i = (int32_t)n; i < v->n; i++) {
        v->chosen -= (v->row[i].state & SELECTED) != 0u;
    }
    for (int32_t i = v->n; i < n; i++) {
        v->row[i] = (row_t){ 0 };
    }
    v->n = (int32_t)n;
    v->at = v->at < n ? v->at : -1;
    v->mark = v->mark < n ? v->mark : -1;
    if (how & 2) {                   /* LVSICF_NOSCROLL */
        redraw(v);
    }
    settle(v);
    return 1;
}

/* ---- what is in a cell -------------------------------------------------------------------------------------------- */

/* The text is written to `to`, which the owner may leave for one of its own. */
typedef struct { const wch *text; int32_t image, indent; int64_t data; uint32_t state; } cell_t;

static cell_t cell_of(const view_t *v, int32_t i, int32_t sub, uint32_t want, wch *to, int32_t cap) {
    const row_t *const r = &v->row[i];
    nmask_t m = { .i = { .item = i, .sub = sub, .text = to, .cap = cap, .data = r->data } };
    cell_t c = { u"", sub ? -1 : r->image, r->indent, r->data, r->state };

    if (is_virtual(v)) {
        m.i.mask = want & (sub ? LVIF_TEXT | LVIF_IMAGE : LVIF_TEXT | LVIF_IMAGE | LVIF_INDENT | LVIF_PARAM);
    } else {
        c.text = sub < r->texts && r->text[sub] ? r->text[sub] : u"";
        m.i.mask = want & ((c.text == ASKED ? LVIF_TEXT : 0u) | (!sub && c.image == -1 ? LVIF_IMAGE : 0u));
    }
    if (v->asked & want & LVIF_STATE) {
        m.i.mask |= LVIF_STATE;
        m.i.state_mask = v->asked;
    }
    if (!m.i.mask) {
        return c;
    }
    to[0] = 0;
    m.i.image = c.image;
    (void)cc_notify(v->wnd, LVN_GETDISPINFOW, &m);
    c.text = m.i.mask & LVIF_TEXT ? (m.i.text && m.i.text != ASKED ? m.i.text : u"") : c.text;
    c.image = m.i.mask & LVIF_IMAGE ? m.i.image : c.image;
    c.indent = m.i.mask & LVIF_INDENT ? m.i.indent : c.indent;
    c.data = m.i.mask & LVIF_PARAM ? m.i.data : c.data;
    return c;
}

static int64_t get_item(const view_t *v, lvitem_t *i, int wide_one) {
    wch own[260];
    cell_t c;

    if (!i || i->item < 0 || i->item >= v->n || i->sub < 0) {
        return 0;
    }
    c = cell_of(v, i->item, i->sub, i->mask, own, 260);
    if ((i->mask & LVIF_TEXT) && i->text && i->cap > 0) {
        (void)cc_give(c.text, i->text, i->cap, wide_one);
    }
    i->image = i->mask & LVIF_IMAGE ? c.image : i->image;
    i->data = i->mask & LVIF_PARAM ? c.data : i->data;
    i->indent = i->mask & LVIF_INDENT ? c.indent : i->indent;
    i->state = i->mask & LVIF_STATE ? c.state & i->state_mask : i->state;
    return 1;
}

static int64_t set_item(view_t *v, const lvitem_t *i, int wide_one) {
    const uint64_t wnd = v->wnd;
    row_t *r;

    if (!i || i->item < 0 || i->item >= v->n || i->sub < 0 || is_virtual(v)) {
        return 0;
    }
    r = &v->row[i->item];
    if ((i->mask & LVIF_TEXT) && !put_text(r, i->sub, i->text, wide_one)) {
        return 0;
    }
    if (!i->sub) {
        r->image = i->mask & LVIF_IMAGE ? i->image : r->image;
        r->data = i->mask & LVIF_PARAM ? i->data : r->data;
        r->indent = i->mask & LVIF_INDENT ? i->indent : r->indent;
    }
    redraw_rows(v, i->item, i->item);
    if (i->mask & ~LVIF_STATE) {
        (void)tell(v, LVN_ITEMCHANGED, i->item, i->sub, 0, 0, i->mask & ~LVIF_STATE);
    }
    return view_of(wnd) == v && (!(i->mask & LVIF_STATE) || set_state_by(v, i->item, i));
}

static int64_t get_text(const view_t *v, int64_t at, lvitem_t *i, int wide_one) {
    wch own[260];

    if (!i || at < 0 || at >= v->n || i->sub < 0 || !i->text || i->cap <= 0) {
        return 0;
    }
    return cc_give(cell_of(v, (int32_t)at, i->sub, LVIF_TEXT, own, 260).text, i->text, i->cap, wide_one);
}

/* ---- the picture ----------------------------------------------------------------------------------------------------- */

static int32_t image_wide(const view_t *v, int which) {
    int32_t w = 0, h;

    return ImageList_GetIconSize(v->images[which], &w, &h) ? w : 0;
}

static void draw_image(const view_t *v, uint64_t dc, int which, int32_t i, uint32_t over, const urect_t *r) {
    int32_t w, h;

    if (ImageList_GetIconSize(v->images[which], &w, &h)) {
        (void)ImageList_Draw(v->images[which], i, dc, r->left, r->top + (r->bottom - r->top - h) / 2, 1u | over);
    }
}

static void draw_box(uint64_t dc, const urect_t *r, int on) {       /* of EX_CHECKBOXES, where there are no pictures of them */
    const int32_t y = (r->top + r->bottom) / 2 - 6;
    const urect_t box = { r->left + 1, y, r->left + 13, y + 12 }, in = { box.left + 3, y + 3, box.right - 3, y + 9 };

    (void)FrameRect(dc, &box, GetSysColorBrush(8));
    if (on) {
        (void)FillRect(dc, &in, GetSysColorBrush(8));
    }
}

/* The columns of a row, with what the owner said of its colours. */
static void draw_row(const view_t *v, uint64_t dc, int32_t i, nmdraw_t *m, int each) {
    const uint64_t wnd = v->wnd;
    const uint32_t style = style_of(v), state = v->row[i].state;
    const int lit = (state & DROPHILITED) || ((state & SELECTED) && (v->focus || (style & LVS_SHOWSELALWAYS)));
    const int active = v->focus || (state & DROPHILITED), across = (v->ex & EX_FULLROWSELECT) != 0u;
    const int32_t n = columns(v);
    urect_t whole = row_rect(v, i);
    wch own[260];

    for (int32_t c = 0; c < n; c++) {
        static const uint32_t side[] = { 0, DT_RIGHT, DT_CENTER, 0 };
        int32_t fmt;
        const int32_t sub = sub_of(v, c, &fmt);
        const cell_t cell = cell_of(v, i, sub, LVIF_TEXT | LVIF_IMAGE | LVIF_INDENT, own, 260);
        const urect_t col = column_rect(v, c);
        urect_t r = { col.left, whole.top, col.right, whole.bottom };
        uint32_t back = m->back, text = m->text;
        int saved;

        if (!IsWindow(wnd)) {
            return;
        }
        if (each) {
            nmdraw_t of = *m;

            of.stage = 0x30001u;     /* CDDS_SUBITEM | CDDS_ITEMPREPAINT */
            of.sub = sub;
            of.r = r;
            if (cc_notify(wnd, NM_CUSTOMDRAW, &of) & 4) {
                continue;
            }
            back = of.back;
            text = of.text;
        }
        saved = SaveDC(dc);
        (void)IntersectClipRect(dc, r.left, r.top, r.right, r.bottom);
        if (lit && (across || !sub)) {
            back = GetSysColor(active ? 13 : COLOR_FACE);
            text = GetSysColor(active ? 14 : 8);
        }
        r.left += sub ? 0 : 2 + cell.indent * image_wide(v, 1);
        if (!sub && (v->images[2] || (v->ex & EX_CHECKBOXES))) {
            const int32_t k = (int32_t)(state >> 12 & 15u);

            if (v->images[2]) {
                draw_image(v, dc, 2, k - 1, 0, &r);
                r.left += image_wide(v, 2) + 2;
            } else {
                if (k) {
                    draw_box(dc, &r, k == 2);
                }
                r.left += 16;
            }
        }
        if (v->images[1] && !sub) {
            draw_image(v, dc, 1, cell.image, state & OVERLAY, &r);
            r.left += image_wide(v, 1) + 2;
        }
        if (back != NO_COLOUR) {
            const uint64_t brush = CreateSolidBrush(back);

            (void)FillRect(dc, &r, brush);
            (void)DeleteObject(brush);
        }
        (void)SetTextColor(dc, text);
        r.left += sub ? PAD : 2;
        r.right -= PAD;
        if (r.right > r.left) {
            (void)DrawTextW(dc, cell.text, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS | side[fmt]);
        }
        (void)RestoreDC(dc, saved);
    }
    if ((state & FOCUSED) && v->focus) {
        if (!across && n) {
            whole.right = column_rect(v, 0).right;
        }
        (void)DrawFocusRect(dc, &whole);
    }
}

static void paint(view_t *v, uint64_t dc) {
    const uint64_t wnd = v->wnd, brush = CreateSolidBrush(v->back == NO_COLOUR ? GetSysColor(5) : v->back);
    const int saved = SaveDC(dc);
    const int32_t last = v->top + page(v) + 1;
    nmdraw_t m = { .stage = 1u, .dc = dc };
    urect_t all = rows_room(v);
    int64_t each;

    (void)FillRect(dc, &all, brush);
    (void)DeleteObject(brush);
    (void)IntersectClipRect(dc, all.left, all.top, all.right, all.bottom);
    if (v->font) {
        (void)SelectObject(dc, v->font);
    }
    (void)SetBkMode(dc, 1);
    m.r = all;
    if (is_virtual(v) && v->n) {     /* NMLVCACHEHINT */
        struct { nmhdr_t h; int32_t from, to; } hint = { .from = v->top, .to = last < v->n ? last : v->n - 1 };

        (void)cc_notify(wnd, LVN_ODCACHEHINT, &hint);
    }
    each = cc_notify(wnd, NM_CUSTOMDRAW, &m);
    for (int32_t i = v->top; view_of(wnd) == v && !(each & 4) && i < v->n && i <= last; i++) {
        int64_t said = 0;

        if (style_of(v) & LVS_OWNERDRAWFIXED) {
            const uint32_t s = v->row[i].state;
            const udrawitem_t d = { 102u, (uint32_t)GetDlgCtrlID(wnd), (uint32_t)i, 1u, (s & SELECTED ? 1u : 0u) | (s & FOCUSED ? 0x10u : 0u),
                                    wnd, dc, row_rect(v, i), (uint64_t)v->row[i].data };

            (void)SendMessageW(GetParent(wnd), WM_DRAWITEM, d.id, (int64_t)(intptr_t)&d);
            continue;
        }
        m.stage = 0x10001u;          /* CDDS_ITEMPREPAINT */
        m.item = (uint64_t)i;
        m.data = v->row[i].data;
        m.state = (v->row[i].state & SELECTED ? 1u : 0u) | (v->row[i].state & FOCUSED ? 0x10u : 0u);
        m.r = row_rect(v, i);
        m.sub = 0;
        m.text = v->text;
        m.back = v->text_back;
        if (each & 0x20) {
            said = cc_notify(wnd, NM_CUSTOMDRAW, &m);
        }
        if (view_of(wnd) != v || i >= v->n) {
            break;
        }
        if (!(said & 4)) {
            draw_row(v, dc, i, &m, (said & 0x20) != 0);
        }
        if ((said & 0x10) && view_of(wnd) == v) {
            m.stage = 0x10002u;
            (void)cc_notify(wnd, NM_CUSTOMDRAW, &m);
        }
    }
    if (view_of(wnd) != v) {
        return;
    }
    if ((v->ex & EX_GRIDLINES) && report(v)) {
        const int32_t n = columns(v);

        for (int32_t y = all.top + v->high - 1; y < all.bottom; y += v->high) {
            const urect_t line = { 0, y, all.right, y + 1 };

            (void)FillRect(dc, &line, GetSysColorBrush(COLOR_FACE));
        }
        for (int32_t c = 0; c < n; c++) {
            const int32_t x = column_rect(v, c).right - 1;
            const urect_t line = { x, all.top, x + 1, all.bottom };

            (void)FillRect(dc, &line, GetSysColorBrush(COLOR_FACE));
        }
    }
    (void)RestoreDC(dc, saved);
    if (each & 0x10) {
        m.stage = 2u;
        (void)cc_notify(wnd, NM_CUSTOMDRAW, &m);
    }
}

/* ---- the mouse and the keys --------------------------------------------------------------------------------------------- */

/* LVHITTESTINFO: where, what is there, which row, which column. */
typedef struct { upoint_t pt; uint32_t flags; int32_t item, sub, group; } lvhit_t;

static int32_t hit(const view_t *v, lvhit_t *h, int by_column) {
    const urect_t all = rows_room(v);
    int32_t fmt, i;

    h->item = -1;
    h->flags = (h->pt.x < 0 ? 0x40u : h->pt.x >= all.right ? 0x20u : 0u) | (h->pt.y < 0 ? 8u : h->pt.y >= all.bottom ? 0x10u : 0u);
    if (h->flags || h->pt.y < all.top) {
        return -1;
    }
    h->flags = 1u;                   /* LVHT_NOWHERE */
    i = v->top + (h->pt.y - all.top) / v->high;
    if (i >= v->n) {
        return -1;
    }
    for (int32_t c = 0; c < columns(v); c++) {
        const urect_t r = column_rect(v, c);
        const int32_t sub = sub_of(v, c, &fmt), boxes = v->images[2] ? image_wide(v, 2) + 2 : v->ex & EX_CHECKBOXES ? 16 : 0;

        if (h->pt.x < r.left || h->pt.x >= r.right) {
            continue;
        }
        if (sub && !by_column && !(v->ex & EX_FULLROWSELECT)) {
            return -1;               /* beside the first column is beside the row */
        }
        if (by_column) {
            h->sub = sub;
        }
        h->flags = sub || h->pt.x >= r.left + 2 + boxes + (v->images[1] ? image_wide(v, 1) + 2 : 0) ? 4u :
                   h->pt.x < r.left + 2 + boxes ? 8u : 2u;      /* on the text, the box, the picture */
        return h->item = i;
    }
    return -1;
}

static int64_t clicked(const view_t *v, int32_t code, int32_t x, int32_t y) {
    lvhit_t h = { .pt = { x, y } };
    nmlist_t m = { .pt = { x, y }, .keys = held_keys() };

    m.item = hit(v, &h, 1);
    m.sub = h.sub;
    m.data = m.item >= 0 && !is_virtual(v) ? v->row[m.item].data : 0;
    return cc_notify(v->wnd, code, &m);
}

static void tick(view_t *v, int32_t i) {      /* the box before it, which has two states */
    const uint32_t k = v->row[i].state >> 12 & 15u;

    if (k) {
        (void)set_state(v, i, k == 1u ? 0x2000u : 0x1000u, STATEIMAGE);
    }
}

static void press(view_t *v, int32_t x, int32_t y, uint32_t keys, int right) {
    const uint64_t wnd = v->wnd;
    const int one = (style_of(v) & LVS_SINGLESEL) != 0u;
    lvhit_t h = { .pt = { x, y } };
    const int32_t i = hit(v, &h, 0);

    if (GetFocus() != wnd) {
        (void)SetFocus(wnd);
        if (view_of(wnd) != v) {
            return;
        }
    }
    if (i < 0) {
        if (!(keys & 12u)) {
            (void)choose(v, -1, -2, 0);
        }
        return;
    }
    if (h.flags == 8u && (v->ex & EX_CHECKBOXES) && !right) {
        tick(v, i);
        return;
    }
    if (!set_state(v, i, FOCUSED, FOCUSED)) {
        return;
    }
    if ((keys & 4u) && !one && v->mark >= 0 && !right) {         /* shift: from where it began */
        (void)choose(v, v->mark, i, (keys & 8u) != 0u);
    } else if ((keys & 8u) && !right) {
        v->mark = i;
        if (!one || choose(v, i, i, 0)) {
            (void)set_state(v, i, one ? SELECTED : ~v->row[i].state, SELECTED);
        }
    } else {
        v->mark = i;
        (void)choose(v, i, i, (v->row[i].state & SELECTED) != 0u && v->chosen > 1);      /* several may be dragged */
    }
    if (view_of(wnd) == v && !right) {
        v->pressed = i + 1;
        v->press_x = x;
        v->press_y = y;
    }
}

static void released(view_t *v, int32_t x, int32_t y, uint32_t keys) {
    const uint64_t wnd = v->wnd;
    const int32_t i = v->pressed - 1;

    v->pressed = 0;
    if (i >= 0 && i < v->n && !(keys & 12u) && v->chosen > 1 && !choose(v, i, i, 0)) {
        return;                      /* they were not dragged: one is left */
    }
    if (view_of(wnd) == v) {
        (void)clicked(v, NM_CLICK, x, y);
    }
}

static void move_by_key(view_t *v, int32_t to, uint32_t keys) {
    const int one = (style_of(v) & LVS_SINGLESEL) != 0u;

    to = clamp(to, 0, v->n - 1);
    if (!v->n || !set_state(v, to, FOCUSED, FOCUSED)) {
        return;
    }
    if (!(keys & 2u) || one) {
        if (!(keys & 4u) || one || v->mark < 0) {
            v->mark = to;
        }
        if (!choose(v, v->mark, to, 0)) {
            return;
        }
    }
    reveal(v, to);
}

static int press_key(view_t *v, uint32_t vk) {
    const uint64_t wnd = v->wnd;
    const uint32_t keys = held_keys();
    const int32_t p = page(v) > 1 ? page(v) - 1 : 1;
    struct __attribute__((packed)) { nmhdr_t h; uint16_t vk; uint32_t flags; } m = { .vk = (uint16_t)vk };

    _Static_assert(sizeof(m) == 30, "Windows' layout");
    (void)cc_notify(wnd, LVN_KEYDOWN, &m);
    if (view_of(wnd) != v) {
        return 1;
    }
    switch (vk) {
    case 0x26: move_by_key(v, v->at < 0 ? 0 : v->at - 1, keys); return 1;
    case 0x28: move_by_key(v, v->at + 1, keys); return 1;
    case 0x21: move_by_key(v, v->at > v->top ? v->top : v->at - p, keys); return 1;
    case 0x22: move_by_key(v, v->at < v->top + p ? v->top + p : v->at + p, keys); return 1;
    case 0x24: move_by_key(v, 0, keys); return 1;
    case 0x23: move_by_key(v, v->n - 1, keys); return 1;
    case 0x25: scroll_to(v, v->top, v->left - 16); return 1;
    case 0x27: scroll_to(v, v->top, v->left + 16); return 1;
    case 0x0D: {
        nmlist_t a = { .item = v->at, .keys = keys };

        if (!cc_notify(wnd, NM_RETURN, 0) && view_of(wnd) == v && v->at >= 0) {
            (void)cc_notify(wnd, LVN_ITEMACTIVATE, &a);
        }
        return 1;
    }
    case 0x20:
        if (v->at >= 0 && (v->ex & EX_CHECKBOXES)) {
            tick(v, v->at);
        } else if (v->at >= 0) {
            (void)set_state(v, v->at, keys & 2u ? ~v->row[v->at].state : SELECTED, SELECTED);
        }
        return 1;
    default:
        return 0;
    }
}

/* ---- sorting ---------------------------------------------------------------------------------------------------------- */

typedef int32_t (*order_t)(int64_t a, int64_t b, int64_t with);

/* A merge: equal rows stay in the order they were in. By number, or by the rows' own data. */
static int64_t sort(view_t *v, order_t fn, int64_t with, int by_number) {
    int32_t *a, *b;
    row_t *to;

    if (!fn || is_virtual(v)) {
        return 0;
    }
    a = cc_alloc(sizeof(*a) * (size_t)(v->n + 1));
    b = cc_alloc(sizeof(*b) * (size_t)(v->n + 1));
    to = cc_alloc(sizeof(*to) * (size_t)(v->room + 1));
    if (!a || !b || !to) {
        cc_free(a);
        cc_free(b);
        cc_free(to);
        return 0;
    }
    for (int32_t i = 0; i < v->n; i++) {
        a[i] = i;
    }
    for (int32_t run = 1; run < v->n; run *= 2) {
        int32_t *const was = a;

        for (int32_t lo = 0; lo < v->n; lo += 2 * run) {
            const int32_t mid = lo + run < v->n ? lo + run : v->n, hi = mid + run < v->n ? mid + run : v->n;
            int32_t x = lo, y = mid;

            for (int32_t k = lo; k < hi; k++) {
                const int second = x >= mid || (y < hi && fn(by_number ? a[x] : v->row[a[x]].data, by_number ? a[y] : v->row[a[y]].data, with) > 0);

                b[k] = second ? a[y++] : a[x++];
            }
        }
        a = b;
        b = was;
    }
    for (int32_t i = 0, at = v->at, mark = v->mark; i < v->n; i++) {
        to[i] = v->row[a[i]];
        v->at = a[i] == at ? i : v->at;
        v->mark = a[i] == mark ? i : v->mark;
    }
    cc_free(v->row);
    v->row = to;
    cc_free(a);
    cc_free(b);
    redraw(v);
    return 1;
}

/* ---- columns, by the program ------------------------------------------------------------------------------------------- */

static hditem_t of_column(const lvcolumn_t *c) {
    hditem_t h = { .mask = (c->mask & 1u ? HDI_FORMAT : 0u) | (c->mask & 2u ? HDI_WIDTH : 0u) | (c->mask & 4u ? HDI_TEXT : 0u) |
                           (c->mask & 8u ? HDI_LPARAM : 0u) | (c->mask & 0x10u ? HDI_IMAGE : 0u) | (c->mask & 0x20u ? HDI_ORDER : 0u) };

    h.fmt = (c->fmt & 3) | (c->mask & 0x10u ? HDF_IMAGE : 0);
    h.w = c->w;
    h.text = c->text;
    h.data = c->sub;
    h.image = c->image;
    h.order = c->order;
    return h;
}

static int64_t insert_column(view_t *v, int64_t at, const lvcolumn_t *c, int wide_one) {
    hditem_t h;
    int64_t got;

    if (!c || at < 0) {
        return -1;
    }
    h = of_column(c);
    if (!(c->mask & 8u)) {           /* as many as there are before it */
        const int64_t n = SendMessageW(v->head, HDM_GETITEMCOUNT, 0, 0);

        h.data = at < n ? at : n;
        h.mask |= HDI_LPARAM;
    }
    h.mask |= HDI_FORMAT;
    h.fmt = at ? h.fmt : h.fmt & ~3; /* the first is always to the left */
    got = SendMessageW(v->head, wide_one ? HDM_INSERTITEMW : HDM_INSERTITEMA, (uint64_t)at, (int64_t)(intptr_t)&h);
    settle(v);
    return got;
}

static int64_t get_column(const view_t *v, uint64_t at, lvcolumn_t *c, int wide_one) {
    hditem_t h;

    if (!c) {
        return 0;
    }
    h = of_column(c);
    h.cap = c->cap;
    if (!SendMessageW(v->head, wide_one ? HDM_GETITEMW : HDM_GETITEMA, at, (int64_t)(intptr_t)&h)) {
        return 0;
    }
    c->fmt = c->mask & 1u ? h.fmt & 3 : c->fmt;
    c->w = c->mask & 2u ? h.w : c->w;
    c->sub = c->mask & 8u ? (int32_t)h.data : c->sub;
    c->image = c->mask & 0x10u ? h.image : c->image;
    c->order = c->mask & 0x20u ? h.order : c->order;
    return 1;
}

static int32_t text_wide(const view_t *v, const wch *s) {
    const uint64_t dc = GetDC(v->wnd), was = v->font ? SelectObject(dc, v->font) : 0;
    upoint_t z = { 0, 0 };

    (void)GetTextExtentPoint32W(dc, s, cc_length(s), &z);
    if (was) {
        (void)SelectObject(dc, was);
    }
    (void)ReleaseDC(v->wnd, dc);
    return z.x;
}

/* -1 is as wide as the widest text, -2 as the name over it too. */
static int64_t set_width(view_t *v, int32_t c, int32_t w) {
    hditem_t h = { .mask = HDI_WIDTH, .w = w };
    int32_t fmt;

    if (w < 0) {
        const int32_t sub = sub_of(v, c, &fmt), before = sub ? 2 * PAD : PAD + 6 + (v->images[1] ? image_wide(v, 1) + 2 : 0) + (v->ex & EX_CHECKBOXES ? 16 : 0);
        wch own[260];

        h.w = 0;
        for (int32_t i = is_virtual(v) ? v->top : 0; i < v->n && !(is_virtual(v) && i > v->top + page(v)); i++) {
            const int32_t k = text_wide(v, cell_of(v, i, sub, LVIF_TEXT, own, 260).text) + before;

            h.w = k > h.w ? k : h.w;
        }
        if (w == -2) {
            hditem_t name = { .mask = HDI_TEXT, .text = own, .cap = 260 };
            int32_t k;

            own[0] = 0;
            (void)SendMessageW(v->head, HDM_GETITEMW, (uint64_t)c, (int64_t)(intptr_t)&name);
            k = text_wide(v, own) + 2 * PAD + 12;
            h.w = k > h.w ? k : h.w;
        }
    }
    return SendMessageW(v->head, HDM_SETITEMW, (uint64_t)c, (int64_t)(intptr_t)&h);
}

/* ---- finding ------------------------------------------------------------------------------------------------------------- */

/* LVNI_: a row with all of these states; above, below; the next at all. */
static int64_t next(const view_t *v, int64_t from, uint32_t how) {
    const uint32_t want = (how & 1u ? FOCUSED : 0u) | (how & 2u ? SELECTED : 0u) | (how & 8u ? DROPHILITED : 0u);
    const int32_t step = (how & 0x100u) || (how & 0x20u) ? -1 : 1;

    if ((how & 3u) == 1u && !(how & 0x320u)) {
        return v->at > from ? v->at : -1;
    }
    for (int64_t i = from < 0 && step < 0 ? -1 : from + step; i >= 0 && i < v->n; i += step) {
        if ((v->row[i].state & want) == want) {
            return i;
        }
    }
    return -1;
}

typedef struct { uint32_t flags; const void *text; int64_t data; upoint_t pt; uint32_t vk; } lvfind_t;

static int64_t find(const view_t *v, int64_t from, const lvfind_t *f, int wide_one) {
    wch *const want = f && (f->flags & 10u) ? cc_text(f->text, wide_one) : 0;
    const int32_t n = cc_length(want);
    int64_t got = -1;

    for (int64_t k = 0; f && !is_virtual(v) && k < v->n && got < 0; k++) {
        const int64_t i = from + 1 + k;
        wch own[260];

        if (i >= v->n && !(f->flags & 0x20u)) {          /* LVFI_WRAP */
            break;
        }
        if (f->flags & 1u) {
            got = v->row[i % v->n].data == f->data ? i % v->n : -1;
        } else if (want) {
            const wch *const t = cell_of(v, (int32_t)(i % v->n), 0, LVIF_TEXT, own, 260).text;

            if (cc_length(t) >= n && ((f->flags & 8u) || cc_length(t) == n) && CompareStringW(0x400u, 1u, t, n, want, n) == 2) {
                got = i % v->n;
            }
        }
    }
    cc_free(want);
    return got;
}

/* ---- its messages ----------------------------------------------------------------------------------------------------------- */

static int64_t rect_by(const view_t *v, int32_t i, int32_t sub, urect_t *r) {
    const int32_t what = r ? r->left : 0;
    urect_t whole;
    int32_t before;

    if (!r || i < 0 || i >= v->n) {
        return 0;
    }
    whole = row_rect(v, i);
    *r = whole;
    for (int32_t c = 0, fmt; c < columns(v); c++) {
        if (sub_of(v, c, &fmt) == sub && (sub || what != 0)) {
            r->left = column_rect(v, c).left;
            r->right = column_rect(v, c).right;
        }
    }
    before = 2 + (v->images[2] ? image_wide(v, 2) + 2 : v->ex & EX_CHECKBOXES ? 16 : 0);
    if (what == 1) {                 /* LVIR_ICON */
        r->left += sub ? 0 : before;
        r->right = r->left + (sub ? 0 : image_wide(v, 1));
    } else if (what == 2 && !sub) {  /* LVIR_LABEL */
        r->left += before + (v->images[1] ? image_wide(v, 1) + 2 : 0);
    }
    return 1;
}

static int64_t colour(const view_t *v, uint32_t *c, uint32_t to) {
    *c = to;
    redraw(v);
    return 1;
}

static void measure(view_t *v) {
    int32_t w, h = 0;

    v->high = cc_line(v->wnd, v->font) + 2;
    if (ImageList_GetIconSize(v->images[1], &w, &h) && h + 1 > v->high) {
        v->high = h + 1;
    }
    settle(v);
}

static int64_t set_images(view_t *v, uint64_t which, images_t *l) {
    images_t *was;

    if (which > 2u) {
        return 0;
    }
    was = v->images[which];
    v->images[which] = l;
    measure(v);
    return (int64_t)(intptr_t)was;
}

static int64_t item_message(view_t *v, uint32_t msg, uint64_t wp, int64_t lp) {
    void *const p = (void *)(intptr_t)lp;
    const int32_t i = (int32_t)wp;

    switch (msg) {
    case LVM(4):
        return v->n;
    case LVM(5):
    case LVM(75):
        return get_item(v, p, msg == LVM(75));
    case LVM(6):
    case LVM(76):
        return set_item(v, p, msg == LVM(76));
    case LVM(7):
    case LVM(77):
        return insert(v, p, msg == LVM(77));
    case LVM(8):
        return take_out(v, i);
    case LVM(9):
        return empty(v);
    case LVM(12):
        return next(v, i, (uint32_t)lp & 0xFFFFu);
    case LVM(13):
    case LVM(83):
        return find(v, i, p, msg == LVM(83));
    case LVM(14):
        return rect_by(v, i, 0, p);
    case LVM(16):                    /* LVM_GETITEMPOSITION */
        if (!p || i < 0 || i >= v->n) {
            return 0;
        }
        *(upoint_t *)p = (upoint_t){ row_rect(v, i).left + 2, row_rect(v, i).top };
        return 1;
    case LVM(17):
    case LVM(87): {
        wch *const own = cc_text(p, msg == LVM(87));
        const int32_t w = own ? text_wide(v, own) : 0;

        cc_free(own);
        return w;
    }
    case LVM(18):
        return p ? hit(v, p, 0) : -1;
    case LVM(57):
        ((lvhit_t *)p)->sub = 0;
        return hit(v, p, 1);
    case LVM(19):
        reveal(v, i);
        return i >= 0 && i < v->n;
    case LVM(20):                    /* in pixels */
        scroll_to(v, v->top + (int32_t)lp / v->high, v->left + (int64_t)i);
        return 1;
    case LVM(21):
        redraw_rows(v, i, (int32_t)lp);
        return 1;
    case LVM(42):
        redraw_rows(v, i, i);
        return 1;
    case LVM(43):
        return set_state_by(v, i, p);
    case LVM(44):
        return i >= 0 && i < v->n ? (int64_t)(v->row[i].state & (uint32_t)lp) : 0;
    case LVM(45):
    case LVM(115):
        return get_text(v, i, p, msg == LVM(115));
    case LVM(46):
    case LVM(116): {
        lvitem_t one = p ? *(const lvitem_t *)p : (lvitem_t){ 0 };

        one.mask = LVIF_TEXT;
        one.item = i;
        return p ? set_item(v, &one, msg == LVM(116)) : 0;
    }
    case LVM(47):
        return set_count(v, i, lp);
    case LVM(48):
    case LVM(81):
        return sort(v, (order_t)(intptr_t)lp, (int64_t)wp, msg == LVM(81));
    case LVM(50):
        return v->chosen;
    case LVM(56): {
        urect_t *const r = p;
        const int32_t sub = r ? r->top : 0;

        return rect_by(v, i, sub, r);
    }
    case LVM(66):
        return v->mark;
    case LVM(67): {
        const int32_t was = v->mark;

        v->mark = (int32_t)lp >= -1 && lp < v->n ? (int32_t)lp : v->mark;
        return was;
    }
    case LVM(180):                   /* a row's number is its name too: nothing here outlives a change */
    case LVM(181):
        return i;
    case LVM(182):
        return i >= v->top && i < v->top + page(v) && i < v->n;
    default:
        return DefWindowProcW(v->wnd, msg, wp, lp);
    }
}

static int64_t view_message(view_t *v, uint32_t msg, uint64_t wp, int64_t lp) {
    void *const p = (void *)(intptr_t)lp;
    const uint32_t was = v->ex;
    int64_t got;

    switch (msg) {
    case LVM(0):
        return v->back;
    case LVM(1):
        return colour(v, &v->back, (uint32_t)lp);
    case LVM(35):
        return v->text;
    case LVM(36):
        return colour(v, &v->text, (uint32_t)lp);
    case LVM(37):
        return v->text_back;
    case LVM(38):
        return colour(v, &v->text_back, (uint32_t)lp);
    case LVM(2):
        return wp < 3u ? (int64_t)(intptr_t)v->images[wp] : 0;
    case LVM(3):
        return set_images(v, wp, p);
    case LVM(10):
        return v->asked;
    case LVM(11):
        v->asked = (uint32_t)wp;
        return 1;
    case LVM(25):
    case LVM(95):
        return get_column(v, wp, p, msg == LVM(95));
    case LVM(26):
    case LVM(96): {
        hditem_t h;

        if (!p) {
            return 0;
        }
        h = of_column(p);
        return SendMessageW(v->head, msg == LVM(96) ? HDM_SETITEMW : HDM_SETITEMA, wp, (int64_t)(intptr_t)&h);
    }
    case LVM(27):
    case LVM(97):
        return insert_column(v, (int32_t)wp, p, msg == LVM(97));
    case LVM(28):
        got = SendMessageW(v->head, HDM_DELETEITEM, wp, 0);
        settle(v);
        return got;
    case LVM(29): {
        hditem_t h = { .mask = HDI_WIDTH };

        (void)SendMessageW(v->head, HDM_GETITEMW, wp, (int64_t)(intptr_t)&h);
        return h.w;
    }
    case LVM(30):
        return report(v) ? set_width(v, (int32_t)wp, (int16_t)lp) : 0;
    case LVM(31):
        return (int64_t)v->head;
    case LVM(39):
        return v->top;
    case LVM(40):
        return page(v);
    case LVM(41):
        if (p) {
            *(upoint_t *)p = (upoint_t){ v->left, v->top * v->high };
        }
        return p != 0 && !report(v);
    case LVM(54):
        v->ex = wp ? (v->ex & ~(uint32_t)wp) | ((uint32_t)lp & (uint32_t)wp) : (uint32_t)lp;
        for (int32_t i = 0; (v->ex & ~was & EX_CHECKBOXES) && i < v->n; i++) {
            v->row[i].state |= v->row[i].state & STATEIMAGE ? 0u : 0x1000u;
        }
        redraw(v);
        return was;
    case LVM(55):
        return v->ex;
    case LVM(58):
        got = SendMessageW(v->head, HDM_SETORDERARRAY, wp, lp);
        redraw(v);
        return got;
    case LVM(59):
        return SendMessageW(v->head, HDM_GETORDERARRAY, wp, lp);
    case LVM(142):                   /* LVM_SETVIEW: 1 is details */
        (void)SetWindowLongPtrW(v->wnd, GWL_STYLE, (int64_t)((style_of(v) & ~LVS_TYPE) | ((uint32_t)wp & 3u)));
        return 1;
    case LVM(143):
        return style_of(v) & LVS_TYPE;
    case CCM_SETUNICODEFORMAT:
    case CCM_GETUNICODEFORMAT:
        return 1;
    default:
        return item_message(v, msg, wp, lp);
    }
}

/* ---- the window ------------------------------------------------------------------------------------------------------------- */

static int64_t create(uint64_t wnd) {
    view_t *const v = cc_alloc(sizeof(*v));

    if (!v) {
        return 0;
    }
    v->wnd = wnd;
    v->at = v->mark = -1;
    v->high = 16;
    v->back = GetSysColor(5);
    v->text_back = NO_COLOUR;        /* what is behind the row */
    v->text = GetSysColor(8);
    (void)SetWindowLongPtrW(wnd, 0, (int64_t)(intptr_t)v);
    return 1;
}

static void begin(view_t *v) {
    const uint32_t style = style_of(v);

    v->head = CreateWindowExW(0, u"SysHeader32", u"", WS_CHILD | (style & LVS_NOSORTHEADER ? 0u : 2u), 0, 0, 0, 0, v->wnd, HEAD_ID, 0, 0);
    measure(v);
    if (report(v) && !(style & LVS_NOCOLUMNHEADER)) {
        (void)ShowWindow(v->head, 8);
    }
}

static void end(view_t *v) {
    const uint32_t style = style_of(v);

    (void)SetWindowLongPtrW(v->wnd, 0, 0);
    for (int32_t i = 0; i < v->n; i++) {
        free_row(&v->row[i]);
    }
    for (int k = 0; k < 3 && !(style & LVS_SHAREIMAGELISTS); k++) {
        if (v->images[k] && (!k || v->images[k] != v->images[k - 1])) {
            (void)ImageList_Destroy(v->images[k]);
        }
    }
    cc_free(v->row);
    cc_free(v);
}

/* The header speaks to us, and the owner hears it too. */
static int64_t from_head(view_t *v, nmheader_t *m) {
    const uint64_t wnd = v->wnd;
    const int64_t said = SendMessageW(GetParent(wnd), WM_NOTIFY, m->h.id, (int64_t)(intptr_t)m);
    int32_t fmt;

    if (view_of(wnd) != v) {
        return said;
    }
    if (m->h.code == HDN_ITEMCLICKW) {
        (void)tell(v, LVN_COLUMNCLICK, -1, sub_of(v, m->item, &fmt), 0, 0, 0);
    } else if (m->h.code == HDN_DIVIDERDBLCLICKW) {
        (void)set_width(v, m->item, -1);
    } else if (m->h.code == HDN_ITEMCHANGEDW) {
        settle(v);
    }
    return said;
}

/* The window's procedure: what Windows itself sends. The messages of a list's own
 * (LVM_) are view_message's. A view that is told something may be destroyed by
 * the one it tells, so whatever goes on after that asks view_of again. */
static int64_t view_proc(uint64_t wnd, uint32_t msg, uint64_t wp, int64_t lp) {
    view_t *const v = view_of(wnd);
    const int32_t x = (int16_t)lp, y = (int16_t)(lp >> 16);
    upaint_t ps;

    if (msg == WM_NCCREATE) {
        return create(wnd);
    }
    if (!v) {
        return DefWindowProcW(wnd, msg, wp, lp);
    }
    switch (msg) {
    case WM_CREATE:
        begin(v);
        return v->head ? 0 : -1;     /* without its header there is no list */
    case WM_DESTROY:                 /* while there is still a parent to tell of each */
        (void)empty(v);
        return 0;
    case WM_NCDESTROY:
        end(v);
        return 0;
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_SIZE:
        settle(v);
        return 0;
    case WM_STYLECHANGED:
        (void)ShowWindow(v->head, report(v) && !(style_of(v) & LVS_NOCOLUMNHEADER) ? 8 : 0);
        settle(v);
        return 0;
    case WM_SETFONT:
        v->font = wp;
        (void)SendMessageW(v->head, WM_SETFONT, wp, 0);
        measure(v);
        return 0;
    case WM_GETFONT:
        return (int64_t)v->font;
    case WM_SETREDRAW:
        v->quiet = !wp;
        settle(v);
        return 0;
    case WM_ERASEBKGND:
        return 1;                    /* paint covers all of it, once, without a flicker */
    case WM_PAINT:
        if (wp) {                    /* a program's own DC to draw into */
            paint(v, wp);
        } else {
            (void)BeginPaint(wnd, &ps);
            paint(v, ps.dc);
            (void)EndPaint(wnd, &ps);
        }
        return 0;
    case WM_ENABLE:
        redraw(v);
        return 0;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        v->focus = msg == WM_SETFOCUS;
        redraw(v);
        (void)cc_notify(wnd, v->focus ? NM_SETFOCUS : NM_KILLFOCUS, 0);
        return 0;
    case WM_KEYDOWN:
        return press_key(v, (uint32_t)wp) ? 0 : DefWindowProcW(wnd, msg, wp, lp);
    case WM_LBUTTONDOWN:
        press(v, x, y, (uint32_t)wp, 0);
        return 0;
    case WM_MOUSEMOVE:
        /* Held down and moved by more than a shaking hand does: a drag. */
        if (v->pressed && (wp & 1u) && (x - v->press_x > 4 || v->press_x - x > 4 || y - v->press_y > 4 || v->press_y - y > 4)) {
            nmlist_t m = { .item = v->pressed - 1, .pt = { v->press_x, v->press_y } };

            v->pressed = 0;
            (void)cc_notify(wnd, LVN_BEGINDRAG, &m);
        }
        return 0;
    case WM_LBUTTONUP:
        released(v, x, y, (uint32_t)wp);
        return 0;
    case WM_LBUTTONDBLCLK:
        /* The second press chooses as the first did; the row is then opened. */
        press(v, x, y, (uint32_t)wp, 0);
        if (view_of(wnd) == v) {
            v->pressed = 0;
            (void)clicked(v, NM_DBLCLK, x, y);
        }
        if (view_of(wnd) == v) {
            lvhit_t h = { .pt = { x, y } };

            if (hit(v, &h, 0) >= 0) {
                (void)clicked(v, LVN_ITEMACTIVATE, x, y);
            }
        }
        return 0;
    case WM_RBUTTONDOWN:
        press(v, x, y, (uint32_t)wp, 1);
        return 0;
    case WM_RBUTTONUP:
        return clicked(v, NM_RCLICK, x, y) ? 0 : DefWindowProcW(wnd, msg, wp, lp);
    case WM_MOUSEWHEEL:
        scroll_to(v, v->top - (int16_t)(wp >> 16) * 3 / 120, v->left);   /* three rows a notch */
        return 0;
    case WM_HSCROLL:
    case WM_VSCROLL:
        scroll_bar(v, msg == WM_VSCROLL, (uint32_t)wp & 0xFFFFu);
        return 0;
    case WM_NOTIFY:                  /* the header's: a column dragged wider, or clicked */
        return lp && ((const nmhdr_t *)(intptr_t)lp)->from == v->head ? from_head(v, (nmheader_t *)(intptr_t)lp) : DefWindowProcW(wnd, msg, wp, lp);
    default:
        return view_message(v, msg, wp, lp);
    }
}

int listview_start(void) {
    const uclassex_t c = { .size = sizeof(c), .style = CLASS_ANYWHERE | CS_DBLCLKS, .proc = view_proc, .wnd_extra = 8,
                           .cursor = 0x10000u + 32512u, .cls_name = u"SysListView32" };

    return RegisterClassExW(&c) != 0u;
}
