/* SPDX-License-Identifier: GPL-3.0-or-later */
/* comctl32's window subclassing on the host (docs/abi/windows.md, "Programs of somebody
 * else's"): the DLL's own file, over a user32 of one window. What is freed is filled with a
 * letter first, and verify-window.sh builds this with the address sanitizer: a chain that
 * still looks at it is caught. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../user/win/comctl32/comctl32.h"

typedef int64_t (*subclass_fn)(uint64_t, uint32_t, uint64_t, int64_t, uint64_t, uint64_t);
int64_t DefSubclassProc(uint64_t w, uint32_t m, uint64_t wp, int64_t lp);
int32_t GetWindowSubclass(uint64_t w, subclass_fn fn, uint64_t id, uint64_t *ref);
int32_t SetWindowSubclass(uint64_t w, subclass_fn fn, uint64_t id, uint64_t ref);
int32_t RemoveWindowSubclass(uint64_t w, subclass_fn fn, uint64_t id);

static int g_fail, g_checks, g_live;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL %s:%d: ", __func__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- one window ---------------------------------------------------------------------------- */

typedef int64_t (*proc_t)(uint64_t, uint32_t, uint64_t, int64_t);
#define W 0x10010u
static uint64_t g_value;
static int64_t g_proc;
static char g_order[64];

static void note(char c) {
    const size_t n = strlen(g_order);

    if (n + 1 < sizeof(g_order)) {
        g_order[n] = c;
    }
}
static int said(const char *want) {
    const int ok = !strcmp(g_order, want);

    if (!ok) {
        printf("    order \"%s\", wanted \"%s\"\n", g_order, want);
    }
    memset(g_order, 0, sizeof(g_order));
    return ok;
}

uint64_t GetPropW(uint64_t w, const uint16_t *name) { (void)name; return w == W ? g_value : 0; }
int32_t SetPropW(uint64_t w, const uint16_t *name, uint64_t v) { (void)name; g_value = v; return w == W; }
uint64_t RemovePropW(uint64_t w, const uint16_t *name) { (void)w; (void)name; g_value = 0; return 0; }
int64_t GetWindowLongPtrW(uint64_t w, int32_t which) { return w == W && which == -4 ? g_proc : 0; }
int64_t SetWindowLongPtrW(uint64_t w, int32_t which, int64_t v) {
    const int64_t was = g_proc;

    CHECK(w == W && which == -4, "another word was written");
    g_proc = v;
    return was;
}
int64_t CallWindowProcW(int64_t p, uint64_t w, uint32_t m, uint64_t wp, int64_t lp) {
    return ((proc_t)(uintptr_t)p)(w, m, wp, lp);
}
void *GetProcessHeap(void) { return &g_live; }
/* What only its controls call. */
int status_start(void) { return 1; }
int tab_start(void) { return 1; }
int header_start(void) { return 1; }
int listview_start(void) { return 1; }
int32_t GetDlgCtrlID(uint64_t w) { (void)w; return 0; }
uint64_t GetParent(uint64_t w) { (void)w; return 0; }
int64_t SendMessageW(uint64_t w, uint32_t m, uint64_t wp, int64_t lp) { (void)w; (void)m; (void)wp; (void)lp; return 0; }
uint64_t GetDC(uint64_t w) { return w; }
int32_t ReleaseDC(uint64_t w, uint64_t dc) { (void)w; (void)dc; return 1; }
uint64_t SelectObject(uint64_t dc, uint64_t o) { (void)dc; return o; }
int32_t GetTextExtentPoint32W(uint64_t dc, const wch *s, int32_t n, upoint_t *z) { (void)dc; (void)s; (void)n; (void)z; return 0; }
void *HeapAlloc(void *heap, uint32_t flags, size_t n) {
    size_t *p = malloc(n + 16);

    (void)heap;
    p[0] = n;
    memset(p + 2, flags & 8u ? 0 : 0xA5, n);
    g_live++;
    return p + 2;
}
int32_t HeapFree(void *heap, uint32_t flags, void *p) {
    (void)heap;
    (void)flags;
    if (p) {
        memset(p, 0xE7, ((size_t *)p)[-2]);
        free((size_t *)p - 2);
        g_live--;
    }
    return 1;
}

/* ---- who is asked ------------------------------------------------------------------------- */

static int64_t own(uint64_t w, uint32_t m, uint64_t wp, int64_t lp) {
    (void)w;
    (void)m;
    note('o');
    return (int64_t)wp + lp;
}
static int64_t passes(uint64_t w, uint32_t m, uint64_t wp, int64_t lp, uint64_t id, uint64_t ref) {
    (void)ref;
    note((char)id);
    return DefSubclassProc(w, m, wp, lp) + 100;
}
static int64_t twice(uint64_t w, uint32_t m, uint64_t wp, int64_t lp, uint64_t id, uint64_t ref) {
    (void)ref;
    note((char)id);
    (void)DefSubclassProc(w, m, wp, lp);
    return DefSubclassProc(w, m, wp, lp);
}
static int64_t stops(uint64_t w, uint32_t m, uint64_t wp, int64_t lp, uint64_t id, uint64_t ref) {
    (void)w; (void)m; (void)wp; (void)lp;
    note((char)id);
    return (int64_t)ref;
}
/* Takes off the one whose number it was given, then passes on. */
static int64_t removes(uint64_t w, uint32_t m, uint64_t wp, int64_t lp, uint64_t id, uint64_t ref) {
    note((char)id);
    (void)RemoveWindowSubclass(w, ref == id ? removes : passes, ref);
    return DefSubclassProc(w, m, wp, lp);
}
static int64_t send(uint32_t m, uint64_t wp, int64_t lp) { return CallWindowProcW(g_proc, W, m, wp, lp); }

int main(void) {
    const int64_t mine = (int64_t)(uintptr_t)own;
    uint64_t ref = 9;

    g_proc = mine;
    CHECK(SetWindowSubclass(W, passes, 'a', 1) && SetWindowSubclass(W, passes, 'b', 2), "two are added");
    CHECK(send(1, 3, 4) == 207 && said("bao"), "the newest first, then the window's own");
    CHECK(GetWindowSubclass(W, passes, 'a', &ref) && ref == 1, "its word");
    CHECK(SetWindowSubclass(W, passes, 'a', 7) && GetWindowSubclass(W, passes, 'a', &ref) && ref == 7, "changed");
    CHECK(send(1, 0, 0) == 200 && said("bao"), "and it is not there twice");
    CHECK(!GetWindowSubclass(W, passes, 'z', &ref) && ref == 0 && !RemoveWindowSubclass(W, passes, 'z'), "one not there");
    CHECK(SetWindowSubclass(W, twice, 't', 0), "one that passes on twice");
    (void)send(1, 0, 0);
    CHECK(said("tbaobao"), "the rest is asked twice");
    CHECK(SetWindowSubclass(W, stops, 's', 5) && send(1, 0, 0) == 5 && said("s"), "one that stops it");
    CHECK(RemoveWindowSubclass(W, stops, 's') && RemoveWindowSubclass(W, twice, 't'), "taken off");
    CHECK(SetWindowSubclass(W, removes, 'r', 'b'), "one that takes off the next");
    (void)send(1, 0, 0);
    CHECK(said("rao"), "which is not asked any more");
    CHECK(RemoveWindowSubclass(W, removes, 'r') && SetWindowSubclass(W, removes, 'r', 'r'), "one that takes off itself");
    (void)send(1, 0, 0);
    CHECK(said("rao"), "the rest is asked all the same");
    (void)send(1, 0, 0);
    CHECK(said("ao"), "and it is gone");
    CHECK(RemoveWindowSubclass(W, passes, 'a') && g_proc == mine && g_live == 0 && g_value == 0, "the last puts it back");
    CHECK(SetWindowSubclass(W, removes, 'r', 'r') && send(1, 2, 3) == 5 && said("ro"), "alone, and off itself");
    CHECK(g_proc == mine && g_live == 0, "put back after its message, %d left", g_live);

    /* Somebody who came after passes on to ours: that place is not ours to empty. */
    CHECK(SetWindowSubclass(W, passes, 'a', 0), "added again");
    {
        const int64_t ours = g_proc;

        g_proc = mine + 1;
        CHECK(RemoveWindowSubclass(W, passes, 'a') && g_proc == mine + 1, "a later procedure stays");
        g_proc = ours;
        CHECK(send(1, 1, 1) == 2 && said("o") && g_proc == mine && g_live == 0, "and ours still answers");
    }
    CHECK(SetWindowSubclass(W, passes, 'a', 0) && SetWindowSubclass(W, passes, 'b', 0), "two at its end");
    (void)send(WM_NCDESTROY, 0, 0);
    CHECK(said("bao") && g_live == 0 && g_value == 0, "a window that ends takes them along, %d left", g_live);
    printf("vibeos_subclass_tests: checks=%d failed=%d\n", g_checks, g_fail);
    return g_fail != 0;
}
