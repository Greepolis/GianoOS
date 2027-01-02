/* SPDX-License-Identifier: GPL-3.0-or-later */
/* What comdlg32's files share: the record a file dialog is asked with, and what they call. */
#ifndef VIBEOS_COMDLG32_H
#define VIBEOS_COMDLG32_H

#include "vibeos_user32.h"

#define CDERR_DIALOGFAILURE   0xFFFFu
#define CDERR_STRUCTSIZE      0x0001u
#define CDERR_MEMALLOCFAILURE 0x0009u
#define PDERR_NODEFAULTPRN    0x1008u
#define FNERR_BUFFERTOOSMALL  0x3003u

typedef struct {
    uint32_t size;
    uint64_t owner, inst;
    const wch *filter;
    wch *custom;
    uint32_t custom_max, filter_index;
    wch *file;
    uint32_t file_max;
    wch *title_out;
    uint32_t title_max;
    const wch *dir, *title;
    uint32_t flags;
    uint16_t name_at, ext_at;
    const wch *ext;
    int64_t data;
    dlgproc_t hook;
    const wch *templ;
    void *reserved;
    uint32_t reserved2, flags_ex;
} ofn_t;                             /* OPENFILENAMEW */
_Static_assert(sizeof(ofn_t) == 152 && offsetof(ofn_t, file) == 48 && offsetof(ofn_t, flags) == 96 &&
               offsetof(ofn_t, hook) == 120, "Windows' layout");

void dlg_error(uint32_t why);        /* what CommDlgExtendedError answers */

/* user32, beyond what vibeos_user32.h has */
wch *CharUpperW(wch *s);
int64_t SendDlgItemMessageW(uint64_t wnd, int32_t id, uint32_t msg, uint64_t wp, int64_t lp);
ubool_t SetDlgItemTextW(uint64_t wnd, int32_t id, const wch *s);
uint32_t GetDlgItemTextW(uint64_t wnd, int32_t id, wch *s, int32_t cap);
ubool_t EndDialog(uint64_t wnd, int64_t result);
ubool_t MapDialogRect(uint64_t wnd, urect_t *r);
uint64_t CreateDialogParamW(uint64_t inst, const wch *t, uint64_t owner, dlgproc_t fn, int64_t lp);
uint64_t CreateDialogIndirectParamW(uint64_t inst, const void *t, uint64_t owner, dlgproc_t fn, int64_t lp);
int64_t DialogBoxIndirectParamW(uint64_t inst, const void *t, uint64_t owner, dlgproc_t fn, int64_t lp);
int32_t MessageBoxW(uint64_t w, const wch *t, const wch *h, uint32_t type);

/* kernel32 */
uint64_t FindFirstFileW(const wch *pattern, void *data);
ubool_t FindNextFileW(uint64_t h, void *data);
ubool_t FindClose(uint64_t h);
uint32_t GetFileAttributesW(const wch *name);
uint32_t GetFullPathNameW(const wch *name, uint32_t cap, wch *out, wch **part);
uint32_t GetCurrentDirectoryW(uint32_t cap, wch *out);
ubool_t SetCurrentDirectoryW(const wch *name);
uint32_t GetLogicalDrives(void);
void *GetProcessHeap(void);
void *HeapAlloc(void *heap, uint32_t flags, size_t n);
ubool_t HeapFree(void *heap, uint32_t flags, void *p);

#endif
