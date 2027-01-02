/* SPDX-License-Identifier: GPL-3.0-or-later */
/* What comctl32's files share. Its controls are written as a program's would be, on user32's
 * and gdi32's exports, so the host test runs each file as it is. */
#ifndef VIBEOS_COMCTL32_H
#define VIBEOS_COMCTL32_H

#include "vibeos_cp1252.h"
#include "vibeos_user32.h"

typedef struct { uint64_t from, id; int32_t code; } nmhdr_t;
typedef struct { nmhdr_t h; uint64_t item, data; upoint_t pt; int64_t hit; } nmmouse_t;
_Static_assert(sizeof(nmhdr_t) == 24 && sizeof(nmmouse_t) == 56, "Windows' layouts");

#define WM_NOTIFY        0x004Eu
#define WM_SETREDRAW     0x000Bu
#define WM_RBUTTONDBLCLK 0x0206u
#define NM_CLICK    (-2)
#define NM_DBLCLK   (-3)
#define NM_RCLICK   (-5)
#define NM_RDBLCLK  (-6)
#define NM_SETFOCUS (-7)
#define NM_KILLFOCUS (-8)
#define CCM_SETUNICODEFORMAT 0x2005u
#define CCM_GETUNICODEFORMAT 0x2006u
#define COLOR_FACE 15
#define CLASS_ANYWHERE 0x4000u       /* CS_GLOBALCLASS: for every module of the program */

/* comctl32.c */
int controls_ready(void);            /* the classes are registered; nothing the second time */
void *cc_alloc(size_t n);            /* zeroed */
void cc_free(void *p);
wch *cc_text(const void *s, int wide);   /* a copy, the caller's to cc_free; null for null */
int32_t cc_length(const wch *s);     /* of null, 0 */
int64_t cc_give(const wch *s, void *to, int64_t cap, int wide);   /* cut at `cap`; the characters given */
int64_t cc_notify(uint64_t wnd, int32_t code, void *more);   /* `more` begins with an nmhdr_t, or is null */
int32_t cc_line(uint64_t wnd, uint64_t font);   /* how high a line of it is */

/* a class each, 0 when it could not be registered */
int status_start(void);
int tab_start(void);

/* images.c */
typedef struct images images_t;
images_t *ImageList_Create(int32_t w, int32_t h, uint32_t flags, int32_t first, int32_t grow);
ubool_t ImageList_Destroy(images_t *l);
int32_t ImageList_GetImageCount(const images_t *l);
int32_t ImageList_Add(images_t *l, uint64_t bitmap, uint64_t mask);
int32_t ImageList_AddMasked(images_t *l, uint64_t bitmap, uint32_t colour);
int32_t ImageList_ReplaceIcon(images_t *l, int32_t i, uint64_t icon);
int32_t ImageList_AddIcon(images_t *l, uint64_t icon);
ubool_t ImageList_Replace(images_t *l, int32_t i, uint64_t bitmap, uint64_t mask);
ubool_t ImageList_Remove(images_t *l, int32_t i);
ubool_t ImageList_Draw(images_t *l, int32_t i, uint64_t dc, int32_t x, int32_t y, uint32_t style);
ubool_t ImageList_DrawEx(images_t *l, int32_t i, uint64_t dc, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t back,
                         uint32_t front, uint32_t style);
ubool_t ImageList_GetIconSize(const images_t *l, int32_t *w, int32_t *h);
ubool_t ImageList_SetIconSize(images_t *l, int32_t w, int32_t h);
uint32_t ImageList_GetBkColor(const images_t *l);
uint32_t ImageList_SetBkColor(images_t *l, uint32_t colour);
ubool_t ImageList_SetOverlayImage(images_t *l, int32_t i, int32_t overlay);
uint64_t ImageList_GetIcon(const images_t *l, int32_t i, uint32_t style);
images_t *ImageList_Duplicate(const images_t *l);
images_t *ImageList_LoadImageW(uint64_t inst, const wch *name, int32_t w, int32_t grow, uint32_t colour, uint32_t type,
                               uint32_t flags);

/* user32, gdi32 and kernel32, beyond what vibeos_user32.h has */
ubool_t DrawEdge(uint64_t dc, urect_t *r, uint32_t edge, uint32_t flags);
uint64_t CopyIcon(uint64_t icon);
uint64_t CopyImage(uint64_t h, uint32_t type, int32_t w, int32_t hh, uint32_t flags);
ubool_t DestroyIcon(uint64_t icon);
uint64_t CreateIconIndirect(const iconinfo_t *i);
uint64_t CreateBitmap(int32_t w, int32_t h, uint32_t planes, uint32_t bpp, const void *bits);
uint64_t CreateCompatibleBitmap(uint64_t dc, int32_t w, int32_t h);
uint32_t GetPixel(uint64_t dc, int32_t x, int32_t y);
int32_t IntersectClipRect(uint64_t dc, int32_t l, int32_t t, int32_t r, int32_t b);
void *GetProcessHeap(void);
void *HeapAlloc(void *heap, uint32_t flags, size_t n);
ubool_t HeapFree(void *heap, uint32_t flags, void *p);

#endif
