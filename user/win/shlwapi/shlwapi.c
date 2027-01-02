/* SPDX-License-Identifier: GPL-3.0-or-later */
/* shlwapi.dll: the string calls Wine's Notepad and its like make (docs/abi/windows.md,
 * "Programs of somebody else's"). The odd answers - an empty text is found nowhere, a
 * path that ends in a backslash keeps its last part - are Windows'. */

#include <stdarg.h>

#include "vibeos_ntdll.h"

typedef vibeos_wchar_t wch;

__declspec(dllimport) int CompareStringW(uint32_t locale, uint32_t flags, const wch *a, int an, const wch *b, int bn);
__declspec(dllimport) int _vsnwprintf(wch *out, size_t cap, const wch *fmt, va_list ap);

static int length(const wch *s, int most) {
    int n = 0;

    while ((most < 0 || n < most) && s[n]) {
        n++;
    }
    return n;
}

static int same(const wch *a, const wch *b, int n, int fold) {
    int i;

    for (i = 0; i < n; i++) {
        if (a[i] != b[i] && (!fold || RtlUpcaseUnicodeChar(a[i]) != RtlUpcaseUnicodeChar(b[i]))) {
            return 0;
        }
    }
    return 1;
}

/* In the order of the user's language, where "abc" is before "Abc". */
static int compare(const wch *a, const wch *b, int n, uint32_t flags) {
    if (!a || !b) {
        return a ? 1 : b ? -1 : 0;
    }
    return CompareStringW(0x0409u, flags, a, length(a, n), b, length(b, n)) - 2;
}

int StrCmpNW(const wch *a, const wch *b, int n) { return compare(a, b, n, 0); }
int StrCmpNIW(const wch *a, const wch *b, int n) { return compare(a, b, n, 1u /* NORM_IGNORECASE */); }

static wch *find(const wch *in, const wch *what, int fold) {
    const int n = what ? length(what, -1) : 0;
    int i, last;

    if (!in || n == 0) {
        return 0;
    }
    last = length(in, -1) - n;
    for (i = 0; i <= last; i++) {
        if (same(in + i, what, n, fold)) {
            return (wch *)in + i;
        }
    }
    return 0;
}

wch *StrStrW(const wch *in, const wch *what) { return find(in, what, 0); }
wch *StrStrIW(const wch *in, const wch *what) { return find(in, what, 1); }

/* The last one that starts before `end`, which it may reach past. */
wch *StrRStrIW(const wch *in, const wch *end, const wch *what) {
    const int n = what ? length(what, -1) : 0;
    int i, last;

    if (!in || n == 0) {
        return 0;
    }
    last = length(in, -1) - n;
    for (i = end ? (int)(end - in) - 1 : last; i >= 0; i--) {
        if (i <= last && same(in + i, what, n, 1)) {
            return (wch *)in + i;
        }
    }
    return 0;
}

wch *PathFindFileNameW(const wch *path) {
    const wch *at = path;

    for (; path && *path; path++) {
        if ((*path == '\\' || *path == '/' || *path == ':') && path[1] && path[1] != '\\' && path[1] != '/') {
            at = path + 1;
        }
    }
    return (wch *)at;
}

/* Always ended, and -1 when it was cut. */
int wnsprintfW(wch *out, int cap, const wch *fmt, ...) {
    va_list ap;
    int n;

    if (cap <= 0) {
        return -1;
    }
    va_start(ap, fmt);
    n = _vsnwprintf(out, (size_t)cap, fmt, ap);
    va_end(ap);
    if (n < 0 || n >= cap) {
        out[cap - 1] = 0;
        return -1;
    }
    return n;
}

int vibeos_shlwapi_main(void *module, uint32_t reason, void *reserved) {
    (void)module;
    (void)reason;
    (void)reserved;
    return 1;
}
