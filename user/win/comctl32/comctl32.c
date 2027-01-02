/* SPDX-License-Identifier: GPL-3.0-or-later */
/* comctl32.dll, as far as programs need it to start: InitCommonControls, which most
 * call and then use none of what it registers. Window subclassing is here, and none
 * of the classes yet, so a
 * program that makes a toolbar or a list view is told by CreateWindowEx that there is
 * no such class, and the Ex call, which names the ones it wants, says no. */

#include "vibeos_ntdll.h"

void InitCommonControls(void) {}

int32_t InitCommonControlsEx(const uint32_t *which) {
    /* ICC_STANDARD_CLASSES is user32's own: a button, an edit control, a list. */
    return which && which[0] >= 8u && (which[1] & ~0x4000u) == 0;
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
#define WM_NCDESTROY 0x0082u

static const uint16_t g_prop[] = u"GianoSubclass";

__declspec(dllimport) uint64_t GetPropW(uint64_t w, const uint16_t *name);
__declspec(dllimport) int32_t SetPropW(uint64_t w, const uint16_t *name, uint64_t value);
__declspec(dllimport) uint64_t RemovePropW(uint64_t w, const uint16_t *name);
__declspec(dllimport) int64_t SetWindowLongPtrW(uint64_t w, int32_t which, int64_t value);
__declspec(dllimport) int64_t CallWindowProcW(int64_t proc, uint64_t w, uint32_t m, uint64_t wp, int64_t lp);

__declspec(dllimport) int64_t GetWindowLongPtrW(uint64_t w, int32_t which);
__declspec(dllimport) void *GetProcessHeap(void);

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
        (void)RtlFreeHeap(GetProcessHeap(), 0, e);
    }
    (void)RtlFreeHeap(GetProcessHeap(), 0, c);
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
    e = fn ? RtlAllocateHeap(GetProcessHeap(), 0, sizeof(*e)) : 0;
    if (!e) {
        return 0;
    }
    if (!c) {
        c = RtlAllocateHeap(GetProcessHeap(), 0x8u /* HEAP_ZERO_MEMORY */, sizeof(*c));
        if (!c || !SetPropW(w, g_prop, (uint64_t)(uintptr_t)c)) {
            (void)RtlFreeHeap(GetProcessHeap(), 0, c);
            (void)RtlFreeHeap(GetProcessHeap(), 0, e);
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

    if (!e) {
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
    (void)RtlFreeHeap(GetProcessHeap(), 0, e);
    end_chain(w, c);
    return 1;
}

int vibeos_comctl32_main(void *module, uint32_t reason, void *reserved) {
    (void)module;
    (void)reason;
    (void)reserved;
    return 1;
}
