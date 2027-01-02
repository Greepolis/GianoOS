/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The status bar: a line at the bottom of its parent, in parts, each with its text. It puts
 * itself there whenever it is told of a size, which is how a program says its own changed. */

#include "comctl32.h"

#define SB_SETTEXTA       0x401u
#define SB_GETTEXTA       0x402u
#define SB_GETTEXTLENGTHA 0x403u
#define SB_SETPARTS       0x404u
#define SB_GETPARTS       0x406u
#define SB_GETBORDERS     0x407u
#define SB_SETMINHEIGHT   0x408u
#define SB_SIMPLE         0x409u
#define SB_GETRECT        0x40Au
#define SB_SETTEXTW       0x40Bu
#define SB_GETTEXTLENGTHW 0x40Cu
#define SB_GETTEXTW       0x40Du
#define SB_ISSIMPLE       0x40Eu
#define SB_SETICON        0x40Fu
#define SB_GETICON        0x414u
#define SB_SETBKCOLOR     0x2001u
#define SBN_SIMPLEMODECHANGE (-880)

#define SBT_NOBORDERS 0x0100u
#define SBT_POPOUT    0x0200u
#define SBT_OWNERDRAW 0x1000u

#define CCS_WHERE         0x3u       /* 1 the top, 2 where it is, 3 or none the bottom */
#define CCS_NORESIZE      0x4u
#define CCS_NOPARENTALIGN 0x8u

#define MOST   256                   /* parts: the last number is the simple one's */
#define SIMPLE 255
#define GAP    2                     /* around the parts, and between two */

typedef struct {
    wch *text;
    uint64_t data, icon;             /* an owner-drawn part has a word and no text */
    uint32_t type;
    int32_t edge;                    /* where it ends; -1 is at the window's end */
} part_t;

typedef struct {
    uint64_t wnd, font;
    int32_t n, least;
    uint32_t back;
    int simple, quiet;
    part_t part[MOST];
} status_t;

static status_t *status_of(uint64_t wnd) { return (status_t *)(intptr_t)GetWindowLongPtrW(wnd, 0); }

static int32_t high(const status_t *s) {
    const int32_t line = cc_line(s->wnd, s->font) + 4;

    return (line > s->least ? line : s->least) + 2 * GAP;
}

static urect_t rect_of(const status_t *s, int32_t i) {
    urect_t r;

    (void)GetClientRect(s->wnd, &r);
    r.top += GAP;
    if (i != SIMPLE) {
        r.left = i ? s->part[i - 1].edge + GAP : 0;
        r.right = s->part[i].edge < 0 || s->part[i].edge > r.right ? r.right : s->part[i].edge;
        r.right = r.right < r.left ? r.left : r.right;
    }
    return r;
}

static void redraw(const status_t *s) {
    if (!s->quiet) {
        (void)InvalidateRect(s->wnd, 0, 0);
    }
}

/* ---- the picture ---------------------------------------------------------------------------- */

/* "left", "\tmiddle", "\t\tright": the three may stand in one text. */
static void draw_text(uint64_t dc, const wch *t, const urect_t *in) {
    static const uint32_t side[] = { 0, DT_CENTER, DT_RIGHT };

    for (uint32_t k = 0; k < 3u && t; k++) {
        int32_t n = 0;

        while (t[n] && (t[n] != '\t' || k == 2u)) {
            n++;
        }
        if (n) {
            urect_t r = *in;

            (void)DrawTextW(dc, t, n, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | side[k]);
        }
        t = t[n] ? t + n + 1 : 0;
    }
}

static void draw_part(const status_t *s, uint64_t dc, int32_t i) {
    const part_t *const p = &s->part[i];
    urect_t r = rect_of(s, i);
    const int saved = SaveDC(dc);

    if (!(p->type & SBT_NOBORDERS)) {
        (void)DrawEdge(dc, &r, p->type & SBT_POPOUT ? 4u : 2u, 15u);   /* raised or sunken, one line */
    }
    (void)InflateRect(&r, -1, -1);
    (void)IntersectClipRect(dc, r.left, r.top, r.right, r.bottom);
    if (p->type & SBT_OWNERDRAW) {
        const udrawitem_t d = { 0, (uint32_t)GetDlgCtrlID(s->wnd), (uint32_t)i, 0, 0, s->wnd, dc, r, p->data };

        (void)SendMessageW(GetParent(s->wnd), WM_DRAWITEM, d.id, (int64_t)(intptr_t)&d);
    } else {
        r.left += 2;
        r.right -= 2;
        if (p->icon) {
            upoint_t z = { 16, 16 };

            (void)DrawIconEx(dc, r.left, r.top + (r.bottom - r.top - z.y) / 2, p->icon, z.x, z.y, 0, 0, 3);
            r.left += z.x + 2;
        }
        draw_text(dc, p->text, &r);
    }
    (void)RestoreDC(dc, saved);
}

static void paint(const status_t *s, uint64_t dc) {
    const uint64_t wnd = s->wnd, brush = s->back == ~0u ? 0 : CreateSolidBrush(s->back);
    const int saved = SaveDC(dc);
    urect_t all;

    (void)GetClientRect(wnd, &all);
    (void)FillRect(dc, &all, brush ? brush : GetSysColorBrush(COLOR_FACE));
    (void)SelectObject(dc, s->font);
    (void)SetBkMode(dc, 1);
    (void)SetTextColor(dc, GetSysColor(18));
    if (s->simple) {
        draw_part(s, dc, SIMPLE);
    }
    for (int32_t i = 0; !s->simple && i < s->n; i++) {
        draw_part(s, dc, i);
        if (!IsWindow(wnd)) {        /* who draws may take the bar away */
            break;
        }
    }
    (void)RestoreDC(dc, saved);
    if (brush) {
        (void)DeleteObject(brush);
    }
}

/* ---- what it holds -------------------------------------------------------------------------- */

static part_t *part_at(status_t *s, uint64_t i) { return i < (uint64_t)s->n || i == SIMPLE ? &s->part[i] : 0; }

static int64_t set_text(status_t *s, uint64_t wp, const void *t, int wide) {
    part_t *const p = part_at(s, wp & 0xFFu);
    wch *own;

    if (!p) {
        return 0;
    }
    own = wp & SBT_OWNERDRAW ? 0 : cc_text(t, wide);
    if (t && !own && !(wp & SBT_OWNERDRAW)) {
        return 0;                    /* no memory: what it said stays */
    }
    cc_free(p->text);
    p->text = own;
    p->data = wp & SBT_OWNERDRAW ? (uint64_t)(uintptr_t)t : 0;
    p->type = (uint32_t)wp & 0xFF00u;
    redraw(s);
    return 1;
}

static int64_t get_text(status_t *s, uint64_t i, void *to, int wide) {
    const part_t *const p = part_at(s, i & 0xFFu);

    if (!p) {
        return 0;
    }
    if (p->type & SBT_OWNERDRAW) {
        return (int64_t)p->data;
    }
    if (to) {
        (void)cc_give(p->text, to, 0x7FFFFFFF, wide);   /* as large as its length said */
    }
    return cc_length(p->text) | (int64_t)p->type << 16;
}

static int64_t set_parts(status_t *s, uint64_t n, const int32_t *edge) {
    if (!n || n >= MOST || !edge) {
        return 0;
    }
    for (int32_t i = (int32_t)n; i < s->n; i++) {
        cc_free(s->part[i].text);
        s->part[i] = (part_t){ 0 };
    }
    s->n = (int32_t)n;
    for (int32_t i = 0; i < s->n; i++) {
        s->part[i].edge = edge[i];
    }
    redraw(s);
    return 1;
}

static void place(const status_t *s) {
    const uint32_t style = (uint32_t)GetWindowLongPtrW(s->wnd, GWL_STYLE), where = style & CCS_WHERE;
    const uint64_t parent = GetParent(s->wnd);
    const int32_t h = high(s);
    urect_t in, r;

    if ((style & CCS_NORESIZE) || !parent) {
        return;
    }
    (void)GetClientRect(parent, &in);
    (void)GetWindowRect(s->wnd, &r);
    (void)MapWindowPoints(0, parent, (upoint_t *)(void *)&r, 2);
    if (!(style & CCS_NOPARENTALIGN)) {
        r.left = 0;
        r.right = in.right;
        r.top = where == 1u ? 0 : where == 2u ? r.top : in.bottom - h;
    }
    (void)SetWindowPos(s->wnd, 0, r.left, r.top, r.right - r.left, h, 0x14u);   /* NOZORDER, NOACTIVATE */
}

static int64_t simple(status_t *s, int on) {
    if (s->simple != on) {
        s->simple = on;
        redraw(s);
        (void)cc_notify(s->wnd, SBN_SIMPLEMODECHANGE, 0);
    }
    return 1;
}

static void clicked(const status_t *s, int32_t code, int64_t lp) {
    nmmouse_t m = { .item = ~0ull, .pt = { (int16_t)lp, (int16_t)(lp >> 16) } };

    for (int32_t i = 0; i < s->n && !s->simple; i++) {
        const urect_t r = rect_of(s, i);

        m.item = m.pt.x >= r.left && m.pt.x < r.right ? (uint64_t)i : m.item;
    }
    (void)cc_notify(s->wnd, code, &m);
}

static int64_t create(uint64_t wnd) {
    status_t *const s = cc_alloc(sizeof(*s));

    if (!s) {
        return 0;
    }
    s->wnd = wnd;
    s->font = GetStockObject(17);   /* DEFAULT_GUI_FONT, until it is given another */
    s->n = 1;
    s->back = ~0u;
    s->part[0].edge = -1;
    s->part[SIMPLE].type = SBT_NOBORDERS;
    (void)SetWindowLongPtrW(wnd, 0, (int64_t)(intptr_t)s);
    return 1;
}

static int64_t status_message(status_t *s, uint32_t msg, uint64_t wp, int64_t lp) {
    void *const p = (void *)(intptr_t)lp;
    part_t *part;

    switch (msg) {
    case SB_SETTEXTA:
    case SB_SETTEXTW:
        return set_text(s, wp, p, msg == SB_SETTEXTW);
    case SB_GETTEXTA:
    case SB_GETTEXTW:
        return get_text(s, wp, p, msg == SB_GETTEXTW);
    case SB_GETTEXTLENGTHA:
    case SB_GETTEXTLENGTHW:
        return get_text(s, wp, 0, 1);
    case SB_SETPARTS:
        return set_parts(s, wp, p);
    case SB_GETPARTS:
        for (int32_t i = 0; p && i < s->n && (uint64_t)i < wp; i++) {
            ((int32_t *)p)[i] = s->part[i].edge;
        }
        return s->n;
    case SB_GETBORDERS:
        if (p) {
            ((int32_t *)p)[0] = 0;
            ((int32_t *)p)[1] = ((int32_t *)p)[2] = GAP;
        }
        return p != 0;
    case SB_SETMINHEIGHT:
        s->least = (int32_t)wp;
        return 0;
    case SB_SIMPLE:
        return simple(s, wp != 0);
    case SB_ISSIMPLE:
        return s->simple;
    case SB_GETRECT:
        if (!p || !part_at(s, wp)) {
            return 0;
        }
        *(urect_t *)p = rect_of(s, (int32_t)wp);
        return 1;
    case SB_SETICON:
    case SB_GETICON:
        part = part_at(s, wp == ~0ull || wp == 0xFFFFFFFFu ? SIMPLE : wp);
        if (!part || msg == SB_GETICON) {
            return part ? (int64_t)part->icon : 0;
        }
        part->icon = (uint64_t)lp;
        redraw(s);
        return 1;
    case SB_SETBKCOLOR: {
        const uint32_t was = s->back;

        s->back = lp == 0xFF000000 ? ~0u : (uint32_t)lp;
        redraw(s);
        return was == ~0u ? 0xFF000000 : was;
    }
    case CCM_SETUNICODEFORMAT:
    case CCM_GETUNICODEFORMAT:
        return 1;
    default:
        return DefWindowProcW(s->wnd, msg, wp, lp);
    }
}

static int64_t status_proc(uint64_t wnd, uint32_t msg, uint64_t wp, int64_t lp) {
    status_t *const s = status_of(wnd);
    upaint_t ps;

    if (msg == WM_NCCREATE) {
        return create(wnd);
    }
    if (!s) {
        return DefWindowProcW(wnd, msg, wp, lp);
    }
    switch (msg) {
    case WM_CREATE:
        (void)set_text(s, 0, ((const ucreate_t *)(intptr_t)lp)->name, 1);
        place(s);
        return 0;
    case WM_NCDESTROY:
        (void)SetWindowLongPtrW(wnd, 0, 0);
        for (int32_t i = 0; i < MOST; i++) {
            cc_free(s->part[i].text);
        }
        cc_free(s);
        return 0;
    case WM_SIZE:
        place(s);
        redraw(s);
        return 0;
    case WM_SETFONT:
        s->font = wp ? wp : GetStockObject(17);
        place(s);
        redraw(s);
        return 0;
    case WM_GETFONT:
        return (int64_t)s->font;
    case WM_SETREDRAW:
        s->quiet = !wp;
        redraw(s);
        return 0;
    case WM_SETTEXT:
        return set_text(s, 0, (const void *)(intptr_t)lp, 1);
    case WM_GETTEXT:
        return lp && wp ? cc_give(s->part[0].text, (void *)(intptr_t)lp, (int64_t)wp, 1) : 0;
    case WM_GETTEXTLENGTH:
        return cc_length(s->part[0].text);
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        if (wp) {
            paint(s, wp);
        } else {
            (void)BeginPaint(wnd, &ps);
            paint(s, ps.dc);
            (void)EndPaint(wnd, &ps);
        }
        return 0;
    case WM_LBUTTONUP:
        clicked(s, NM_CLICK, lp);
        return 0;
    case WM_LBUTTONDBLCLK:
        clicked(s, NM_DBLCLK, lp);
        return 0;
    case WM_RBUTTONUP:
        clicked(s, NM_RCLICK, lp);
        return 0;
    default:
        return status_message(s, msg, wp, lp);
    }
}

int status_start(void) {
    const uclassex_t c = { .size = sizeof(c), .style = CLASS_ANYWHERE | CS_DBLCLKS, .proc = status_proc, .wnd_extra = 8,
                           .cursor = 0x10000u + 32512u, .cls_name = u"msctls_statusbar32" };

    return RegisterClassExW(&c) != 0u;
}

uint64_t CreateStatusWindowW(uint32_t style, const wch *text, uint64_t parent, uint32_t id) {
    return CreateWindowExW(0, u"msctls_statusbar32", text, style, 0, 0, 0, 0, parent, id, 0, 0);
}
uint64_t CreateStatusWindowA(uint32_t style, const char *text, uint64_t parent, uint32_t id) {
    return CreateWindowExA(0, "msctls_statusbar32", text, style, 0, 0, 0, 0, parent, id, 0, 0);
}

/* A part as the bar would draw it, in a program's own window. */
void DrawStatusTextW(uint64_t dc, const urect_t *r, const wch *text, uint32_t type) {
    urect_t in = *r;

    (void)FillRect(dc, &in, GetSysColorBrush(COLOR_FACE));
    if (!(type & SBT_NOBORDERS)) {
        (void)DrawEdge(dc, &in, type & SBT_POPOUT ? 4u : 2u, 15u);
    }
    (void)InflateRect(&in, -3, -1);
    (void)SetBkMode(dc, 1);
    draw_text(dc, text, &in);
}
void DrawStatusTextA(uint64_t dc, const urect_t *r, const char *text, uint32_t type) {
    wch *const own = cc_text(text, 0);

    DrawStatusTextW(dc, r, own, type);
    cc_free(own);
}
