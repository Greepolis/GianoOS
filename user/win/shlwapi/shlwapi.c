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

/* ---- sizes ----------------------------------------------------------------------------- */

static wch *put(wch *out, uint32_t cap, const wch *digits, int n, const wch *unit) {
    uint32_t at = 0;
    int i;

    if (!out || !cap) {
        return out;
    }
    for (i = 0; i < n && at + 1u < cap; i++) {
        out[at++] = digits[i];
    }
    for (i = 0; unit[i] && at + 1u < cap; i++) {
        out[at++] = unit[i];
    }
    out[at] = 0;
    return out;
}

/* A number into the end of `to`, and where it begins; by threes when `point` says so. */
static int number(wch to[32], uint64_t v, int by_threes) {
    int at = 32, n = 0;

    do {
        if (by_threes && n && n % 3 == 0) {
            to[--at] = ',';
        }
        to[--at] = (wch)('0' + v % 10u);
        v /= 10u;
        n++;
    } while (v);
    return at;
}

/* In kilobytes, a part of one being one: "2,344 KB". */
wch *StrFormatKBSizeW(int64_t size, wch *out, uint32_t cap) {
    const uint64_t v = size < 0 ? 0u : (uint64_t)size;
    wch d[32];
    const int at = number(d, v / 1024u + (v % 1024u != 0u), 1);

    return put(out, cap, d + at, 32 - at, u" KB");
}

/* Three digits in the unit that needs no more, the rest cut and not rounded: "1023 bytes",
 * "1.30 KB", "22.9 KB", and from a thousand of a unit on the next one, "0.99 MB". */
wch *StrFormatByteSizeW(int64_t size, wch *out, uint32_t cap) {
    static const wch *const unit[] = { u" bytes", u" KB", u" MB", u" GB", u" TB", u" PB", u" EB" };
    uint64_t v = size < 0 ? 0u : (uint64_t)size, part = 0;
    wch d[36];
    int k = 0, at, n, places;

    for (; v >= (k ? 1000u : 1024u); k++) {
        part = v % 1024u;
        v /= 1024u;
    }
    at = number(d, v, 0);
    n = 32 - at;
    places = k ? 3 - n : 0;
    for (int i = 0; i < n; i++) {
        d[i] = d[at + i];
    }
    if (places > 0) {
        d[n++] = '.';
        for (; places > 0; places--) {
            part *= 10u;
            d[n++] = (wch)('0' + part / 1024u);
            part %= 1024u;
        }
    }
    return put(out, cap, d, n, unit[k]);
}
