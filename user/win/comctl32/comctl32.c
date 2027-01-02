/* SPDX-License-Identifier: GPL-3.0-or-later */
/* comctl32.dll: window subclassing, and what starts its controls. The status bar, the tabs,
 * the header, the list view and the image lists have a file each; a program that makes a
 * toolbar or a tree view is told by CreateWindowEx that there is no such class, and the Ex call, which names the ones
 * it wants, says no (WO-135). */

#include "comctl32.h"

/* ---- for its other files ------------------------------------------------------------------ */

void *cc_alloc(size_t n) { return HeapAlloc(GetProcessHeap(), 0x8u /* HEAP_ZERO_MEMORY */, n); }
void cc_free(void *p) {
    if (p) {
        (void)HeapFree(GetProcessHeap(), 0, p);
    }
}

int32_t cc_length(const wch *s) {
    int32_t n = 0;

    while (s && s[n]) {
        n++;
    }
    return n;
}

wch *cc_text(const void *s, int wide) {
    const uint8_t *const a = s;
    const wch *const w = s;
    size_t n = 0;
    wch *to;

    if (!s) {
        return 0;
    }
    while (wide ? w[n] : a[n]) {
        n++;
    }
    to = cc_alloc((n + 1u) * sizeof(*to));
    for (size_t i = 0; to && i < n; i++) {
        to[i] = wide ? w[i] : vibeos_cp1252(a[i]);
    }
    return to;
}

/* A character that is not in the code page is a question mark, as Windows has it. */
static uint8_t narrow(wch c) {
    for (uint32_t b = c < 0x80u || (c >= 0xA0u && c < 0x100u) ? c : 0x80u; b < 0x100u; b++) {
        if (vibeos_cp1252((uint8_t)b) == c) {
            return (uint8_t)b;
        }
    }
    return '?';
}

int64_t cc_give(const wch *s, void *to, int64_t cap, int wide) {
    int64_t n = 0;

    for (; s && s[n] && n + 1 < cap; n++) {
        if (wide) {
            ((wch *)to)[n] = s[n];
        } else {
            ((uint8_t *)to)[n] = narrow(s[n]);
        }
    }
    if (cap > 0 && wide) {
        ((wch *)to)[n] = 0;
    } else if (cap > 0) {
        ((uint8_t *)to)[n] = 0;
    }
    return n;
}

int64_t cc_notify(uint64_t wnd, int32_t code, void *more) {
    nmhdr_t own, *const h = more ? more : &own;

    h->from = wnd;
    h->id = (uint64_t)(int64_t)GetDlgCtrlID(wnd);
    h->code = code;
    return SendMessageW(GetParent(wnd), WM_NOTIFY, h->id, (int64_t)(intptr_t)h);
}

int32_t cc_line(uint64_t wnd, uint64_t font) {
    const uint64_t dc = GetDC(wnd), was = font ? SelectObject(dc, font) : 0;
    upoint_t z = { 0, 13 };

    (void)GetTextExtentPoint32W(dc, u"Mg", 2, &z);
    if (was) {
        (void)SelectObject(dc, was);
    }
    (void)ReleaseDC(wnd, dc);
    return z.y;
}

int controls_ready(void) {
    static int ready;

    if (!ready) {
        ready = status_start() && tab_start() && header_start() && listview_start();
    }
    return ready;
}

void InitCommonControls(void) { (void)controls_ready(); }

int32_t InitCommonControlsEx(const uint32_t *which) {
    /* ICC_LISTVIEW_CLASSES and ICC_TAB_CLASSES, and ICC_STANDARD_CLASSES: user32's own. */
    return which && which[0] >= 8u && (which[1] & ~0x4009u) == 0 && controls_ready();
}

/* ---- more than one procedure for a window -----------------------------------------------
 *
 * A window has one procedure. These put ours in its place, which asks those a program
 * added, the newest first; each passes on with DefSubclassProc, and the last one reaches
 * the window's own. One may take itself off, or another, while a message is on its way
 * through: the way is a list of places on the stack, and what goes moves them on. */

typedef int64_t (*subclass_fn)(uint64_t, uint32_t, uint64_t, int64_t, uint64_t, uint64_t);

typedef struct entry {
    struct entry *next;
    subclass_fn fn;
    uint64_t id, ref;
} entry_t;

typedef struct way {
    struct way *up;
    entry_t *next;              /* who is asked after the one that runs */
} way_t;

typedef struct {
    int64_t own;                /* the window's own procedure */
    entry_t *first;
    way_t *ways;
    int32_t gone;               /* the window is: ended when the last way is */
} chain_t;

#define GWLP_WNDPROC (-4)

static const uint16_t g_prop[] = u"GianoSubclass";

uint64_t GetPropW(uint64_t w, const uint16_t *name);
int32_t SetPropW(uint64_t w, const uint16_t *name, uint64_t value);
uint64_t RemovePropW(uint64_t w, const uint16_t *name);
int64_t CallWindowProcW(int64_t proc, uint64_t w, uint32_t m, uint64_t wp, int64_t lp);

static chain_t *chain_of(uint64_t w) { return (chain_t *)(uintptr_t)GetPropW(w, g_prop); }

static int64_t ask(chain_t *c, entry_t *e, uint64_t w, uint32_t m, uint64_t wp, int64_t lp) {
    way_t *const way = c->ways;

    if (!e) {
        return CallWindowProcW(c->own, w, m, wp, lp);
    }
    way->next = e->next;
    return e->fn(w, m, wp, lp, e->id, e->ref);
}

int64_t DefSubclassProc(uint64_t w, uint32_t m, uint64_t wp, int64_t lp) {
    chain_t *const c = chain_of(w);
    way_t way;
    int64_t r;

    if (!c || !c->ways) {
        return 0;
    }
    way.up = c->ways;           /* a place of its own: asked twice, it passes on twice */
    way.next = way.up->next;
    c->ways = &way;
    r = ask(c, way.next, w, m, wp, lp);
    c->ways = way.up;
    return r;
}

static int64_t chain_proc(uint64_t w, uint32_t m, uint64_t wp, int64_t lp);

/* Once nothing is on its way and nobody is left to ask. A window somebody else has since
 * given a procedure keeps the chain, as that one passes on to it. */
static void end_chain(uint64_t w, chain_t *c) {
    if (c->ways || (!c->gone && c->first)) {
        return;
    }
    if (!c->gone) {
        if (GetWindowLongPtrW(w, GWLP_WNDPROC) != (int64_t)(uintptr_t)chain_proc) {
            return;
        }
        (void)SetWindowLongPtrW(w, GWLP_WNDPROC, c->own);
    }
    (void)RemovePropW(w, g_prop);
    while (c->first) {
        entry_t *const e = c->first;

        c->first = e->next;
        cc_free(e);
    }
    cc_free(c);
}

static int64_t chain_proc(uint64_t w, uint32_t m, uint64_t wp, int64_t lp) {
    chain_t *const c = chain_of(w);
    way_t way;
    int64_t r;

    if (!c) {
        return 0;
    }
    way.up = c->ways;
    way.next = 0;
    c->ways = &way;
    r = ask(c, c->first, w, m, wp, lp);
    c->ways = way.up;
    c->gone |= m == WM_NCDESTROY;
    end_chain(w, c);
    return r;
}

static entry_t *entry_of(const chain_t *c, subclass_fn fn, uint64_t id) {
    entry_t *e = c ? c->first : 0;

    while (e && (e->fn != fn || e->id != id)) {
        e = e->next;
    }
    return e;
}

int32_t GetWindowSubclass(uint64_t w, subclass_fn fn, uint64_t id, uint64_t *ref) {
    const entry_t *const e = entry_of(chain_of(w), fn, id);

    if (ref) {
        *ref = e ? e->ref : 0;
    }
    return e != 0;
}

/* The same procedure with the same number only has its word changed. */
int32_t SetWindowSubclass(uint64_t w, subclass_fn fn, uint64_t id, uint64_t ref) {
    chain_t *c = chain_of(w);
    entry_t *e = entry_of(c, fn, id);

    if (e) {
        e->ref = ref;
        return 1;
    }
    e = fn ? cc_alloc(sizeof(*e)) : 0;
    if (!e) {
        return 0;
    }
    if (!c) {
        c = cc_alloc(sizeof(*c));
        if (!c || !SetPropW(w, g_prop, (uint64_t)(uintptr_t)c)) {
            cc_free(c);
            cc_free(e);
            return 0;
        }
        c->own = SetWindowLongPtrW(w, GWLP_WNDPROC, (int64_t)(uintptr_t)chain_proc);
    }
    e->fn = fn;
    e->id = id;
    e->ref = ref;
    e->next = c->first;
    c->first = e;
    return 1;
}

int32_t RemoveWindowSubclass(uint64_t w, subclass_fn fn, uint64_t id) {
    chain_t *const c = chain_of(w);
    entry_t *const e = entry_of(c, fn, id);
    entry_t **at;
    way_t *way;

    if (!c || !e) {
        return 0;
    }
    for (at = &c->first; *at != e; at = &(*at)->next) {
    }
    *at = e->next;
    for (way = c->ways; way; way = way->up) {
        if (way->next == e) {
            way->next = e->next;
        }
    }
    cc_free(e);
    end_chain(w, c);
    return 1;
}

int vibeos_comctl32_main(void *module, uint32_t reason, void *reserved) {
    (void)module;
    (void)reserved;
    if (reason == 1u) {              /* a program may make one and never say InitCommonControls */
        (void)controls_ready();
    }
    return 1;
}
