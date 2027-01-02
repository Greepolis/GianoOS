/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Our ucrtbase.dll: the C runtime of every Windows program built since 2015.
 *
 * It is msvcrt.c and crt_core.c again - the streams, the heap, the strings - and this
 * file, which is what Microsoft changed: a program's start asks for its arguments and
 * environment piece by piece, and all of printf goes through four functions that take
 * options. The two DLLs share the source and nothing else: a program that has both has
 * two sets of streams, as on Windows.
 *
 * What it exports is what Wine's programs import, which are the first real programs
 * tried here. Left out, and so a stub that says its name when called: the files of
 * <io.h> and fread, which want descriptors of a program's own. */

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include "../msvcrt/crt_core.h"
#include "../msvcrt/crt_file.h"
#include "vibeos_ntdll.h"

typedef vc_iobuf FILE;
typedef uint16_t wchar16;

/* msvcrt.c's */
FILE *__iob_func(void);
size_t fwrite(const void *buf, size_t size, size_t count, FILE *f);
void *malloc(size_t n);
__attribute__((noreturn)) void exit(int code);
char **vibeos_crt_environ(void);
wchar16 **vibeos_crt_wenviron(void);
char **vibeos_crt_argv(int *argc);

/* ---- a thread's own errno ------------------------------------------------- */

/* No C runtime supplies _tls_used here, since this is one: see hello/tlsdll.c. */
__attribute__((section(".tls$AAA"))) volatile uint64_t g_errno = 0;
__attribute__((section(".tls$ZZZ"))) uint8_t g_tls_end;
uint32_t _tls_index = 0xFFFFFFFFu;
const struct {
    uint64_t start, end, index, callbacks;
    uint32_t zero, flags;
} _tls_used = {
    (uint64_t)(uintptr_t)&g_errno, (uint64_t)(uintptr_t)&g_tls_end, (uint64_t)(uintptr_t)&_tls_index, 0, 0, 0,
};

/* By its exported name in assembly: mingw's stddef.h declares _errno an import. */
int *crt_errno(void) __asm__("_errno");
int *crt_errno(void) {
    uint64_t *array = (uint64_t *)(uintptr_t)vibeos_nt_rd64(vibeos_nt_teb() + VIBEOS_TEB_TLS_POINTER);

    return (int *)(uintptr_t)(array[_tls_index] + ((uint64_t)(uintptr_t)&g_errno - _tls_used.start));
}

/* ---- the start of a program ------------------------------------------------ */

static int g_argc;
static char **g_argv;
static wchar16 **g_wargv;

int *__p___argc(void) { return &g_argc; }
char ***__p___argv(void) { return &g_argv; }
wchar16 ***__p___wargv(void) { return &g_wargv; }
void _set_app_type(int type) { (void)type; }

/* The mode is no arguments, arguments, or arguments with their wildcards expanded;
 * the last is answered as the second. */
int _configure_narrow_argv(int mode) {
    if (mode && !g_argv) {
        g_argv = vibeos_crt_argv(&g_argc);
    }
    return mode && !g_argv ? 12 : 0;    /* ENOMEM */
}

int _configure_wide_argv(int mode) {
    uint64_t peb = vibeos_nt_rd64(vibeos_nt_teb() + VIBEOS_TEB_PEB);
    uint64_t cl = vibeos_nt_rd64(peb + VIBEOS_PEB_PROCESS_PARAMS) + VIBEOS_RUPP_COMMAND_LINE;
    const wchar16 *text = (const wchar16 *)(uintptr_t)vibeos_nt_rd64(cl + VIBEOS_USTR_BUFFER);
    size_t units = *(const volatile uint16_t *)(uintptr_t)(cl + VIBEOS_USTR_LENGTH) / 2u, need = 0;
    wchar16 **v, *data;
    int n, i;

    if (!mode || g_wargv) {
        return 0;
    }
    n = vc_parse_cmdline_w(text, units, NULL, 0, NULL, 0, &need);
    v = malloc((size_t)(n + 1) * sizeof(*v) + need * sizeof(wchar16));
    if (!v) {
        return 12;
    }
    data = (wchar16 *)(v + n + 1);
    /* The offsets go where the pointers will, as in msvcrt.c. */
    (void)vc_parse_cmdline_w(text, units, data, need, (size_t *)v, n, &need);
    for (i = 0; i < n; i++) {
        v[i] = data + (size_t)v[i];
    }
    v[n] = NULL;
    g_argc = n;
    g_wargv = v;
    return 0;
}

int _initialize_narrow_environment(void) { return vibeos_crt_environ() ? 0 : -1; }
int _initialize_wide_environment(void) { return vibeos_crt_wenviron() ? 0 : -1; }
char **_get_initial_narrow_environment(void) { return vibeos_crt_environ(); }
wchar16 **_get_initial_wide_environment(void) { return vibeos_crt_wenviron(); }

wchar16 *_wgetenv(const wchar16 *name) {
    wchar16 **e = vibeos_crt_wenviron();
    size_t n = name ? vc_wcslen(name) : 0;

    for (; n && e && *e; e++) {
        if (vc_wcsnicmp(*e, name, n) == 0 && (*e)[n] == '=') {
            return *e + n + 1;
        }
    }
    return NULL;
}

/* What the runtime does for an abort: the code is 3, and nothing is written. */
__attribute__((noreturn)) void abort(void) { exit(3); }

/* ---- the streams ------------------------------------------------------------ */

FILE *__acrt_iob_func(unsigned i) { return i < 3u ? __iob_func() + i : NULL; }

/* _O_TEXT, which every stream is in and stays in: ours do not turn LF into CR LF
 * whichever a program asks for. */
int _setmode(int fd, int mode) {
    (void)mode;
    if (fd < 0 || fd > 2) {
        *crt_errno() = 9;      /* EBADF */
        return -1;
    }
    return 0x4000;
}

typedef struct {
    vc_sink base;
    FILE *f;
    int failed, wide;
    uint32_t high;      /* the first half of a surrogate pair, waiting */
    size_t len;
    char buf[256];
} file_sink;

static void file_flush(file_sink *o) {
    if (o->len && !o->failed && fwrite(o->buf, 1, o->len, o->f) != o->len) {
        o->failed = 1;
    }
    o->len = 0;
}

static void file_byte(file_sink *o, uint32_t b) {
    o->buf[o->len++] = (char)b;
    if (o->len == sizeof o->buf) {
        file_flush(o);
    }
}

/* A wide stream leaves as UTF-8, which is what the console here reads. */
static void file_put(vc_sink *b, uint16_t u) {
    file_sink *o = (file_sink *)b;
    uint32_t c = u;

    o->base.total++;
    if (!o->wide || c < 0x80u) {
        file_byte(o, c);
        return;
    }
    if (c >= 0xD800u && c < 0xDC00u) {
        o->high = c;
        return;
    }
    if (c >= 0xDC00u && c < 0xE000u) {
        c = o->high ? 0x10000u + ((o->high - 0xD800u) << 10) + (c - 0xDC00u) : 0xFFFDu;
    }
    o->high = 0;
    if (c < 0x800u) {
        file_byte(o, 0xC0u | (c >> 6));
    } else {
        if (c < 0x10000u) {
            file_byte(o, 0xE0u | (c >> 12));
        } else {
            file_byte(o, 0xF0u | (c >> 18));
            file_byte(o, 0x80u | ((c >> 12) & 0x3Fu));
        }
        file_byte(o, 0x80u | ((c >> 6) & 0x3Fu));
    }
    file_byte(o, 0x80u | (c & 0x3Fu));
}

static int file_format(uint64_t opt, FILE *f, const void *fmt, int wide, va_list ap) {
    file_sink o;
    size_t n;

    if (!f || !fmt) {
        *crt_errno() = 22;     /* EINVAL */
        return -1;
    }
    o.base.put = file_put;
    o.base.total = 0;
    o.f = f;
    o.failed = 0;
    o.wide = wide;
    o.high = 0;
    o.len = 0;
    n = vc_stdio_format(&o.base, opt | VC_PRINT_MODERN, fmt, wide, ap);
    file_flush(&o);
    return o.failed ? -1 : (int)n;
}

int __stdio_common_vfprintf(uint64_t opt, FILE *f, const char *fmt, void *locale, va_list ap) {
    (void)locale;
    return file_format(opt, f, fmt, 0, ap);
}

int __stdio_common_vfwprintf(uint64_t opt, FILE *f, const wchar16 *fmt, void *locale, va_list ap) {
    (void)locale;
    return file_format(opt, f, fmt, 1, ap);
}

int __stdio_common_vsprintf(uint64_t opt, char *buf, size_t n, const char *fmt, void *locale, va_list ap) {
    (void)locale;
    return vc_stdio_vsprintf(opt | VC_PRINT_MODERN, buf, n, fmt, ap);
}

int __stdio_common_vswprintf(uint64_t opt, wchar16 *buf, size_t n, const wchar16 *fmt, void *locale, va_list ap) {
    (void)locale;
    return vc_stdio_vswprintf(opt | VC_PRINT_MODERN, buf, n, fmt, ap);
}

int __stdio_common_vsscanf(uint64_t opt, const char *s, size_t n, const char *fmt, void *locale, va_list ap) {
    (void)locale;
    return vc_stdio_vsscanf((unsigned)opt, s, n, fmt, ap);
}

int __stdio_common_vswscanf(uint64_t opt, const wchar16 *s, size_t n, const wchar16 *fmt, void *locale,
                            va_list ap) {
    (void)locale;
    return vc_stdio_vswscanf((unsigned)opt, s, n, fmt, ap);
}

int fputs(const char *s, FILE *f) {
    size_t n = vc_strlen(s);

    return n == 0 || fwrite(s, 1, n, f) == n ? 0 : -1;
}

int fputc(int c, FILE *f) {
    char ch = (char)c;

    return fwrite(&ch, 1, 1, f) == 1 ? (int)(uint8_t)ch : -1;
}

/* ---- text and numbers ------------------------------------------------------- */

wchar16 *_wcsdup(const wchar16 *s) {
    size_t n;
    wchar16 *d;

    if (!s) {
        return NULL;
    }
    n = (vc_wcslen(s) + 1u) * sizeof(*d);
    d = malloc(n);
    return d ? vc_memcpy(d, s, n) : NULL;
}

wchar16 *wcstok_s(wchar16 *s, const wchar16 *delim, wchar16 **state) { return vc_wcstok(s, delim, state); }
char *strpbrk(const char *s, const char *accept) { return vc_strpbrk(s, accept); }
void *bsearch(const void *key, const void *base, size_t n, size_t size, int (*cmp)(const void *, const void *)) {
    return vc_bsearch(key, base, n, size, cmp);
}

int iswspace(wchar16 c) { return vc_isw(c, 0x08u); }
int iswdigit(wchar16 c) { return vc_isw(c, 0x04u); }
int iswxdigit(wchar16 c) { return vc_isw(c, 0x80u); }
int iswalnum(wchar16 c) { return vc_isw(c, 0x104u); }
/* A tab is _BLANK and is not printed. */
int iswprint(wchar16 c) { return c != 9u && vc_isw(c, 0x154u); }
int isspace(int c) { return c >= 0 && c < 0x80 && vc_iswctype((uint16_t)c, 0x08u); }
int isprint(int c) { return c >= 0 && c < 0x80 && c != 9 && vc_iswctype((uint16_t)c, 0x154u); }

int _wtoi(const wchar16 *s) { return vc_wcstol(s, NULL, 10); }
int32_t _wtol(const wchar16 *s) { return vc_wcstol(s, NULL, 10); }
double wcstod(const wchar16 *s, wchar16 **end) { return vc_wcstod(s, end); }
uint64_t _wcstoui64(const wchar16 *s, wchar16 **end, int base) { return vc_wcstoui64(s, end, base); }
wchar16 *_ui64tow(uint64_t v, wchar16 *out, int base) { return vc_ui64tow(v, out, base); }

double sin(double x) { return vc_sin(x); }
double cos(double x) { return vc_cos(x); }
float sinf(float x) { return (float)vc_sin((double)x); }
float cosf(float x) { return (float)vc_cos((double)x); }
double log10(double x) { return vc_log10(x); }

char *strerror(int e) { return (char *)(uintptr_t)vc_strerror(e); }

/* There is the C locale and no other. "" asks for the user's, which is it. */
char *setlocale(int category, const char *name) {
    static char c[] = "C";

    (void)category;
    return !name || !*name || (name[0] == 'C' && !name[1]) ? c : NULL;
}
