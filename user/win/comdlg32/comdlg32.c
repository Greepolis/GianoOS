/* SPDX-License-Identifier: GPL-3.0-or-later */
/* comdlg32.dll, before its dialogs (WO-134): each says that it could not be made, which
 * a program takes as an answer and goes on, its text still there - where a function that
 * is missing would end it. Of printing it says there is no printer, which is so. */

#include "vibeos_ntdll.h"

#define CDERR_DIALOGFAILURE  0xFFFFu
#define PDERR_NODEFAULTPRN   0x1008u

static uint32_t g_why;      /* of the last dialog */

static int32_t refuse(uint32_t why) {
    g_why = why;
    return 0;
}

uint32_t CommDlgExtendedError(void) { return g_why; }

int32_t ChooseFontW(void *c) { (void)c; return refuse(CDERR_DIALOGFAILURE); }
int32_t GetOpenFileNameW(void *c) { (void)c; return refuse(CDERR_DIALOGFAILURE); }
int32_t GetSaveFileNameW(void *c) { (void)c; return refuse(CDERR_DIALOGFAILURE); }
uint64_t FindTextW(void *c) { (void)c; return (uint64_t)refuse(CDERR_DIALOGFAILURE); }
uint64_t ReplaceTextW(void *c) { (void)c; return (uint64_t)refuse(CDERR_DIALOGFAILURE); }
int32_t PrintDlgW(void *c) { (void)c; return refuse(PDERR_NODEFAULTPRN); }
int32_t PageSetupDlgW(void *c) { (void)c; return refuse(PDERR_NODEFAULTPRN); }

/* The name a title bar shows: 0 when it is in `out`, the units it needs when they do not
 * fit, and -1 for what names no file. */
int16_t GetFileTitleW(const uint16_t *path, uint16_t *out, uint16_t cap) {
    uint32_t i, at = 0, n;

    if (!path) {
        return -1;
    }
    for (i = 0; path[i]; i++) {
        if (path[i] == '*' || path[i] == '[' || path[i] == ']') {
            return -1;
        }
        if (path[i] == '\\' || path[i] == '/' || path[i] == ':') {
            at = i + 1u;
        }
    }
    n = i - at + 1u;            /* with its NUL */
    if (n == 1u) {
        return -1;
    }
    if (!out || n > cap) {
        return (int16_t)n;
    }
    for (i = 0; i < n; i++) {
        out[i] = path[at + i];
    }
    return 0;
}

int vibeos_comdlg32_main(void *module, uint32_t reason, void *reserved) {
    (void)module;
    (void)reason;
    (void)reserved;
    return 1;
}
