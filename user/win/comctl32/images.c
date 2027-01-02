/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Image lists: pictures of one size, by number. Each is kept as an icon, which is a picture
 * and what of it is seen through: user32 draws it, and a program may ask for it back. */

#include "comctl32.h"

#define NONE    0xFFFFFFFFu          /* CLR_NONE */
#define DEFAULT 0xFF000000u          /* CLR_DEFAULT */
#define ILD_TRANSPARENT 1u
#define OVERLAYS 15
#define MAGIC 0x4C494D49u

struct images {
    uint32_t magic, back;
    int32_t w, h, n, room;
    uint64_t *icon;
    int32_t over[OVERLAYS + 1];      /* numbers of them, and 0 is for none: one more than each */
};

static int is_one(const images_t *l) { return l && l->magic == MAGIC; }
static int has(const images_t *l, int32_t i) { return is_one(l) && i >= 0 && i < l->n; }

images_t *ImageList_Create(int32_t w, int32_t h, uint32_t flags, int32_t first, int32_t grow) {
    images_t *const l = w > 0 && h > 0 ? cc_alloc(sizeof(*l)) : 0;

    (void)flags, (void)first, (void)grow;    /* each is as deep as the screen; the room is made as it is needed */
    if (l) {
        l->magic = MAGIC;
        l->back = NONE;
        l->w = w;
        l->h = h;
    }
    return l;
}

static void empty(images_t *l) {
    while (l->n) {
        (void)DestroyIcon(l->icon[--l->n]);
    }
}

ubool_t ImageList_Destroy(images_t *l) {
    if (!is_one(l)) {
        return 0;
    }
    empty(l);
    l->magic = 0;
    cc_free(l->icon);
    cc_free(l);
    return 1;
}

int32_t ImageList_GetImageCount(const images_t *l) { return is_one(l) ? l->n : 0; }

/* The icon is the list's from here on, whatever becomes of it. */
static int32_t append(images_t *l, uint64_t icon) {
    if (!icon) {
        return -1;
    }
    if (l->n == l->room) {
        uint64_t *const more = cc_alloc(sizeof(*more) * (size_t)(l->room + 16));

        if (!more) {
            (void)DestroyIcon(icon);
            return -1;
        }
        for (int32_t k = 0; k < l->n; k++) {
            more[k] = l->icon[k];
        }
        cc_free(l->icon);
        l->icon = more;
        l->room += 16;
    }
    l->icon[l->n] = icon;
    return l->n++;
}

int32_t ImageList_ReplaceIcon(images_t *l, int32_t i, uint64_t icon) {
    uint64_t own;

    if (!is_one(l) || i < -1 || i >= l->n) {
        return -1;
    }
    own = CopyImage(icon, 1u, l->w, l->h, 0);
    if (!own || i < 0) {
        return append(l, own);
    }
    (void)DestroyIcon(l->icon[i]);
    l->icon[i] = own;
    return i;
}
int32_t ImageList_AddIcon(images_t *l, uint64_t icon) { return ImageList_ReplaceIcon(l, -1, icon); }

/* The k-th picture of a strip. What is white in `mask` is seen through or, without one,
 * what is of `colour`. */
static uint64_t cut(const images_t *l, int32_t k, uint64_t bitmap, uint64_t mask, uint32_t colour) {
    const uint64_t screen = GetDC(0), from = CreateCompatibleDC(screen), to = CreateCompatibleDC(screen);
    iconinfo_t i = { 1, 0, 0, CreateBitmap(l->w, l->h, 1, 1, 0), CreateCompatibleBitmap(screen, l->w, l->h) };
    const uint64_t was_from = SelectObject(from, bitmap), was_to = SelectObject(to, i.colour);
    const urect_t all = { 0, 0, l->w, l->h };
    uint64_t icon = 0;

    if (from && to && i.mask && i.colour && was_from) {
        (void)BitBlt(to, 0, 0, l->w, l->h, from, k * l->w, 0, 0x00CC0020u);
        (void)SelectObject(to, i.mask);
        (void)FillRect(to, &all, GetStockObject(4));      /* black: seen */
        if (mask) {
            (void)SelectObject(from, mask);
            (void)BitBlt(to, 0, 0, l->w, l->h, from, k * l->w, 0, 0x00CC0020u);
        } else if (colour != NONE) {
            (void)SetBkColor(from, colour);               /* what is of it is white in two colours */
            (void)BitBlt(to, 0, 0, l->w, l->h, from, k * l->w, 0, 0x00CC0020u);
        }
        /* Seen through is black in the picture: an icon turns what is below any other colour. */
        (void)SelectObject(to, i.colour);
        (void)SelectObject(from, i.mask);
        (void)SetBkColor(from, 0xFFFFFFu);
        (void)BitBlt(to, 0, 0, l->w, l->h, from, 0, 0, 0x00220326u);      /* and not */
        (void)SelectObject(from, was_from);
        (void)SelectObject(to, was_to);
        icon = CreateIconIndirect(&i);
    }
    (void)SelectObject(from, was_from);
    (void)DeleteDC(from);
    (void)DeleteDC(to);
    (void)ReleaseDC(0, screen);
    (void)DeleteObject(i.mask);
    (void)DeleteObject(i.colour);
    return icon;
}

static int32_t add(images_t *l, uint64_t bitmap, uint64_t mask, uint32_t colour) {
    struct { int32_t type, w, h, row; uint16_t planes, bpp; uint64_t bits; } b;
    int32_t first = -1;

    if (!is_one(l) || GetObjectW(bitmap, (int32_t)sizeof(b), &b) == 0) {
        return -1;
    }
    for (int32_t k = 0; k < b.w / l->w; k++) {
        const int32_t i = append(l, cut(l, k, bitmap, mask, colour));

        if (i < 0) {
            return -1;
        }
        first = first < 0 ? i : first;
    }
    return first;
}

int32_t ImageList_Add(images_t *l, uint64_t bitmap, uint64_t mask) { return add(l, bitmap, mask, NONE); }

int32_t ImageList_AddMasked(images_t *l, uint64_t bitmap, uint32_t colour) {
    if (colour == DEFAULT) {         /* that of its corner */
        const uint64_t dc = CreateCompatibleDC(0), was = SelectObject(dc, bitmap);

        colour = GetPixel(dc, 0, 0);
        (void)SelectObject(dc, was);
        (void)DeleteDC(dc);
    }
    return add(l, bitmap, 0, colour & 0xFFFFFFu);
}

ubool_t ImageList_Replace(images_t *l, int32_t i, uint64_t bitmap, uint64_t mask) {
    const uint64_t icon = has(l, i) ? cut(l, 0, bitmap, mask, NONE) : 0;

    if (!icon) {
        return 0;
    }
    (void)DestroyIcon(l->icon[i]);
    l->icon[i] = icon;
    return 1;
}

ubool_t ImageList_Remove(images_t *l, int32_t i) {
    if (is_one(l) && i == -1) {
        empty(l);
        return 1;
    }
    if (!has(l, i)) {
        return 0;
    }
    (void)DestroyIcon(l->icon[i]);
    l->n--;
    for (; i < l->n; i++) {
        l->icon[i] = l->icon[i + 1];
    }
    return 1;
}

ubool_t ImageList_DrawEx(images_t *l, int32_t i, uint64_t dc, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t back,
                         uint32_t front, uint32_t style) {
    const uint32_t over = style >> 8 & 15u;

    (void)front;                     /* what a blend is towards; none is blended */
    if (!has(l, i)) {
        return 0;
    }
    w = w ? w : l->w;
    h = h ? h : l->h;
    back = back == DEFAULT ? l->back : back;
    if (back != NONE && !(style & ILD_TRANSPARENT)) {
        const urect_t r = { x, y, x + w, y + h };
        const uint64_t brush = CreateSolidBrush(back);

        (void)FillRect(dc, &r, brush);
        (void)DeleteObject(brush);
    }
    if (!DrawIconEx(dc, x, y, l->icon[i], w, h, 0, 0, 3u)) {
        return 0;
    }
    return !over || !l->over[over] || l->over[over] > l->n || DrawIconEx(dc, x, y, l->icon[l->over[over] - 1], w, h, 0, 0, 3u);
}
ubool_t ImageList_Draw(images_t *l, int32_t i, uint64_t dc, int32_t x, int32_t y, uint32_t style) {
    return ImageList_DrawEx(l, i, dc, x, y, 0, 0, DEFAULT, DEFAULT, style);
}

ubool_t ImageList_GetIconSize(const images_t *l, int32_t *w, int32_t *h) {
    if (!is_one(l) || !w || !h) {
        return 0;
    }
    *w = l->w;
    *h = l->h;
    return 1;
}

ubool_t ImageList_SetIconSize(images_t *l, int32_t w, int32_t h) {
    if (!is_one(l) || w <= 0 || h <= 0) {
        return 0;
    }
    empty(l);                        /* they were of the other size */
    l->w = w;
    l->h = h;
    return 1;
}

uint32_t ImageList_GetBkColor(const images_t *l) { return is_one(l) ? l->back : NONE; }

uint32_t ImageList_SetBkColor(images_t *l, uint32_t colour) {
    const uint32_t was = ImageList_GetBkColor(l);

    if (is_one(l)) {
        l->back = colour;
    }
    return was;
}

ubool_t ImageList_SetOverlayImage(images_t *l, int32_t i, int32_t overlay) {
    if (!has(l, i) || overlay < 1 || overlay > OVERLAYS) {
        return 0;
    }
    l->over[overlay] = i + 1;
    return 1;
}

uint64_t ImageList_GetIcon(const images_t *l, int32_t i, uint32_t style) {
    (void)style;
    return has(l, i) ? CopyIcon(l->icon[i]) : 0;
}

images_t *ImageList_Duplicate(const images_t *l) {
    images_t *const to = is_one(l) ? ImageList_Create(l->w, l->h, 0, 0, 0) : 0;

    for (int32_t i = 0; to && i < l->n; i++) {
        if (append(to, CopyIcon(l->icon[i])) < 0) {
            (void)ImageList_Destroy(to);
            return 0;
        }
    }
    if (to) {
        to->back = l->back;
        for (int32_t i = 0; i <= OVERLAYS; i++) {
            to->over[i] = l->over[i];
        }
    }
    return to;
}

/* A strip in a program's resources or in a file. */
images_t *ImageList_LoadImageW(uint64_t inst, const wch *name, int32_t w, int32_t grow, uint32_t colour, uint32_t type,
                               uint32_t flags) {
    const uint64_t h = LoadImageW(inst, name, type, 0, 0, flags);
    struct { int32_t type, w, h, row; uint16_t planes, bpp; uint64_t bits; } b;
    images_t *l = 0;

    if (!h) {
        return 0;
    }
    if (type == 0u && GetObjectW(h, (int32_t)sizeof(b), &b)) {
        l = ImageList_Create(w ? w : b.h, b.h, 0, 0, grow);
        if (l && (colour == NONE ? ImageList_Add(l, h, 0) : ImageList_AddMasked(l, h, colour)) < 0) {
            (void)ImageList_Destroy(l);
            l = 0;
        }
    }
    (void)DeleteObject(h);
    return l;
}
