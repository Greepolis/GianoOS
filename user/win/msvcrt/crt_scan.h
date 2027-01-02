/* SPDX-License-Identifier: GPL-3.0-or-later */
/* sscanf and swscanf, which are one function over two widths of character:
 * crt_core.c includes this twice, with
 *   SCAN_NAME  the function,
 *   SCAN_CH    the unit of the input and of the format,
 *   SCAN_WIDE  1 for the wide one.
 * AT() is the unit at a place, or 0 at the end of the input - which is a NUL, or
 * `end` where the caller gave a length. */

/* %s in a wide function is a wide text as Microsoft always had it, and a narrow one
 * as the standard says: an option of the caller's. */
#define SCAN_TO_WIDE (lcount || wide || (SCAN_WIDE && !hcount && (opt & VC_SCAN_LEGACY_WIDE)))
#define AT(p) ((end && (p) >= end) ? 0u : (unsigned)(p)[0])
#define IN_SET(c) ((c) < 256u && set[c])
/* One unit into the caller's text, of whichever width that is. */
#define PUT(i, c) do { if (to_wide) ((uint16_t *)dst)[i] = (uint16_t)(c); \
                       else ((char *)dst)[i] = (char)((c) < 256u ? (c) : '?'); } while (0)
/* The _s functions pass how much room there is after each text. One that does not
 * fit is made empty, and the scan ends there. */
#define ROOM(need) do { if (dst && (long)(need) > room) { if (room > 0) PUT(0, 0u); goto done; } } while (0)

/* sscanf as msvcrt has it: the return is the number of assignments, or EOF
 * when the input ran out before the first conversion - which is why running
 * out (input_failure) and a mismatch (done) are two exits, not one. */
static int SCAN_NAME(const SCAN_CH *s, const SCAN_CH *end, const SCAN_CH *f, unsigned opt, va_list ap) {
    const SCAN_CH *start = s;
    int assigned = 0, nconv = 0;

    while (*f) {
        int suppress = 0, hcount = 0, lcount = 0, big = 0, wide = 0, ptr = 0;
        long width = 0;
        int conv;

        /* White space in the format matches any amount of it, none included. */
        if (is_space(*f)) {
            while (is_space(*f)) f++;
            while (is_space((int)AT(s))) s++;
            continue;
        }
        if (*f != '%') {
            if (AT(s) == 0) goto input_failure;
            if (AT(s) != *f) goto done;
            s++;
            f++;
            continue;
        }
        /* A directive: assignment suppression, width, then msvcrt's size
         * prefixes - I64 and I32 included - and the conversion. */
        f++;
        if (*f == '*') {
            suppress = 1;
            f++;
        }
        while (is_digit(*f)) {
            width = width * 10 + (*f - '0');
            f++;
        }
        for (;; f++) {
            if (*f == 'h') hcount++;
            else if (*f == 'l') lcount++;
            else if (*f == 'w') wide = 1;
            else if (*f == 'L') big = 1;
            else if (*f == 'I') {
                if (f[1] == '6' && f[2] == '4') { big = 1; f += 2; }
                else if (f[1] == '3' && f[2] == '2') { f += 2; }
                else ptr = 1;
            } else break;
        }
        conv = (int)*f;
        if (!conv) goto done;
        f++;

        switch (conv) {
        case '%':
            while (is_space((int)AT(s))) s++;
            if (AT(s) == 0) goto input_failure;
            if (AT(s) != '%') goto done;
            s++;
            break;
        case 'n':
            /* Characters consumed so far; not counted as an assignment. */
            if (!suppress) {
                *va_arg(ap, int *) = (int)(s - start);
            }
            break;
        case 'd': case 'i': case 'u': case 'o': case 'x': case 'X': {
            int base = conv == 'o' ? 8 : ((conv == 'x' || conv == 'X') ? 16 : (conv == 'i' ? 0 : 10));
            int neg = 0, any = 0;
            uint64_t v = 0;
            long left = width ? width : 0x7FFFFFFF;

            while (is_space((int)AT(s))) s++;
            if (AT(s) == 0) goto input_failure;
            if ((AT(s) == '-' || AT(s) == '+') && left > 0) {
                neg = (AT(s) == '-');
                s++;
                left--;
            }
            /* "0x" is a prefix only if a hex digit follows it and the width
             * leaves room; otherwise the 0 is the number. */
            if ((base == 0 || base == 16) && AT(s + 0) == '0' && (AT(s + 1) == 'x' || AT(s + 1) == 'X') && left > 2 &&
                digit_value((int)AT(s + 2)) < 16) {
                s += 2;
                left -= 2;
                base = 16;
            } else if (base == 0) {
                base = (AT(s + 0) == '0') ? 8 : 10;
            }
            while (left > 0 && digit_value((int)AT(s)) < base) {
                v = v * (uint64_t)base + (uint64_t)digit_value((int)AT(s));
                s++;
                left--;
                any = 1;
            }
            if (!any) goto done;
            if (neg) v = 0u - v;
            if (!suppress) {
                if (big || ptr || lcount >= 2) *va_arg(ap, uint64_t *) = v;
                else if (hcount >= 2) *va_arg(ap, uint8_t *) = (uint8_t)v;
                else if (hcount == 1) *va_arg(ap, uint16_t *) = (uint16_t)v;
                else *va_arg(ap, uint32_t *) = (uint32_t)v;
                assigned++;
            }
            break;
        }
        case 'e': case 'E': case 'f': case 'g': case 'G': {
            int neg = 0, any = 0, e10 = 0;
            uint64_t m = 0;
            double r;
            long left = width ? width : 0x7FFFFFFF;

            while (is_space((int)AT(s))) s++;
            if (AT(s) == 0) goto input_failure;
            if ((AT(s) == '-' || AT(s) == '+') && left > 0) {
                neg = (AT(s) == '-');
                s++;
                left--;
            }
            /* Digits past the nineteenth cannot change a double's nearest
             * neighbour by more than the rounding below already does; they
             * only move the point. This is not a correctly rounded strtod. */
            while (left > 0 && is_digit((int)AT(s))) {
                if (m < 1000000000000000000ull) m = m * 10u + (uint64_t)(AT(s) - '0');
                else e10++;
                s++; left--; any = 1;
            }
            if (left > 0 && AT(s) == '.') {
                s++; left--;
                while (left > 0 && is_digit((int)AT(s))) {
                    if (m < 1000000000000000000ull) { m = m * 10u + (uint64_t)(AT(s) - '0'); e10--; }
                    s++; left--; any = 1;
                }
            }
            if (!any) goto done;
            if (left > 1 && (AT(s) == 'e' || AT(s) == 'E')) {
                const SCAN_CH *p = s + 1;
                long l2 = left - 1;
                int eneg = 0, ev = 0, eany = 0;
                if ((AT(p) == '-' || AT(p) == '+') && l2 > 1) { eneg = (AT(p) == '-'); p++; l2--; }
                while (l2 > 0 && is_digit((int)AT(p))) {
                    if (ev < 10000) ev = ev * 10 + (int)(AT(p) - '0');
                    p++; l2--; eany = 1;
                }
                if (eany) {
                    e10 += eneg ? -ev : ev;
                    s = p;
                }
            }
            r = (double)m;
            if (e10 > 0 && e10 < 700) r *= pow10_int(e10);
            else if (e10 < 0 && e10 > -700) r /= pow10_int(-e10);
            else if (e10 >= 700) r *= pow10_int(300) * pow10_int(e10 - 300);
            if (neg) r = -r;
            if (!suppress) {
                if (lcount || big) *va_arg(ap, double *) = r;
                else *va_arg(ap, float *) = (float)r;
                assigned++;
            }
            break;
        }
        case 's': {
            long left = width ? width : 0x7FFFFFFF;
            void *dst = suppress ? NULL : va_arg(ap, void *);
            const int to_wide = SCAN_TO_WIDE;
            const long room = dst && (opt & VC_SCAN_SECURE) ? (long)va_arg(ap, unsigned) : 0x7FFFFFFF;
            long n = 0;

            while (is_space((int)AT(s))) s++;
            if (AT(s) == 0) goto input_failure;
            while (left > 0 && AT(s) && !is_space((int)AT(s))) {
                ROOM(n + 2);
                if (dst) PUT(n, AT(s));
                n++; s++; left--;
            }
            if (dst) {
                PUT(n, 0u);
                assigned++;
            }
            break;
        }
        case 'c': {
            long want = width ? width : 1, n;
            void *dst = suppress ? NULL : va_arg(ap, void *);
            const int to_wide = SCAN_TO_WIDE;
            const long room = dst && (opt & VC_SCAN_SECURE) ? (long)va_arg(ap, unsigned) : 0x7FFFFFFF;

            ROOM(want);
            for (n = 0; n < want; n++) {
                if (AT(s + n) == 0) {
                    if (n == 0) goto input_failure;
                    goto done;
                }
            }
            for (n = 0; n < want; n++) {
                if (dst) PUT(n, AT(s + n));
            }
            s += want;
            if (dst) assigned++;
            break;
        }
        case '[': {
            uint8_t set[256];
            int negate = 0, k;
            long left = width ? width : 0x7FFFFFFF, n = 0;
            void *dst;
            const int to_wide = SCAN_TO_WIDE;
            long room = 0x7FFFFFFF;

            for (k = 0; k < 256; k++) set[k] = 0;
            if (*f == '^') { negate = 1; f++; }
            if (*f == ']') { set[(uint8_t)']'] = 1; f++; }
            while (*f && *f != ']') {
                if (f[1] == '-' && f[2] && f[2] != ']') {
                    const int b = f[2] < 255 ? (int)f[2] : 255;
                    for (k = (int)f[0]; k <= b; k++) set[k] = 1;
                    f += 3;
                } else {
                    k = (int)*f;
                    if (k == (k & 0xFF)) set[k] = 1;
                    f++;
                }
            }
            if (*f == ']') f++;
            dst = suppress ? NULL : va_arg(ap, void *);
            if (dst && (opt & VC_SCAN_SECURE)) room = (long)va_arg(ap, unsigned);
            if (AT(s) == 0) goto input_failure;
            while (left > 0 && AT(s) && IN_SET(AT(s)) != negate) {
                ROOM(n + 2);
                if (dst) PUT(n, AT(s));
                n++; s++; left--;
            }
            if (n == 0) goto done;
            if (dst) {
                PUT(n, 0u);
                assigned++;
            }
            break;
        }
        default:
            goto done;
        }
        if (conv != 'n') nconv++;
    }
done:
    return assigned;
input_failure:
    return nconv == 0 ? -1 : assigned;
}

#undef AT
#undef SCAN_TO_WIDE
#undef IN_SET
#undef PUT
#undef ROOM
#undef SCAN_NAME
#undef SCAN_CH
#undef SCAN_WIDE
