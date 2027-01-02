/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The Open and Save dialogs (docs/abi/windows.md, "Programs of somebody else's"): folders on
 * the left, files on the right, a name and a type below. Made of user32's own controls, whose
 * numbers are those Microsoft documents, and with a place at the bottom for what a program
 * adds of its own - Notepad's choice of encoding is one.
 *
 * Written on user32's and kernel32's exports, so the host test runs this file as it is. */

#include "comdlg32.h"

#define OFN_READONLY         0x00000001u
#define OFN_OVERWRITEPROMPT  0x00000002u
#define OFN_NOCHANGEDIR      0x00000008u
#define OFN_ENABLEHOOK       0x00000020u
#define OFN_ENABLETEMPLATE   0x00000040u
#define OFN_TEMPLATEHANDLE   0x00000080u
#define OFN_EXTENSIONDIFFERENT 0x00000400u
#define OFN_PATHMUSTEXIST    0x00000800u
#define OFN_FILEMUSTEXIST    0x00001000u
#define OFN_CREATEPROMPT     0x00002000u
#define OFN_EXPLORER         0x00080000u

/* The controls' numbers, which a program's hook may use. */
#define ID_WHERE   0x440
#define ID_FILES   0x460
#define ID_FOLDERS 0x461
#define ID_TYPE    0x470
#define ID_NAME    0x480
#define ID_OK      1
#define ID_CANCEL  2

#define CDN_INITDONE     (-601)
#define CDN_SELCHANGE    (-602)
#define CDN_FOLDERCHANGE (-603)
#define CDN_FILEOK       (-606)
#define CDN_TYPECHANGE   (-607)
#define CDM_GETSPEC      (0x400u + 100u)
#define CDM_GETFILEPATH  (0x400u + 101u)
#define CDM_GETFOLDERPATH (0x400u + 102u)

#define WM_NOTIFY        0x004Eu
#define LB_ADDSTRING     0x0180u
#define LB_RESETCONTENT  0x0184u
#define LB_GETCURSEL     0x0188u
#define LB_GETTEXT       0x0189u
#define LB_GETTEXTLEN    0x018Au
#define CB_ADDSTRING     0x0143u
#define CB_GETCURSEL     0x0147u
#define CB_SETCURSEL     0x014Eu
#define DWLP_MSGRESULT   0
#define DWLP_USER        16
#define SWP_MOVE_ONLY    0x0015u     /* NOSIZE, NOZORDER, NOACTIVATE */
#define SWP_SIZE_ONLY    0x0016u     /* NOMOVE, NOZORDER, NOACTIVATE */

#define MISSING 0xFFFFFFFFu
#define FOLDER  0x10u
#define HIDDEN  0x02u
#define PATH    520u

typedef struct {
    uint64_t from, id;
    int32_t code;
    ofn_t *o;
    wch *file;
} notify_t;                          /* OFNOTIFYW */
_Static_assert(sizeof(notify_t) == 40 && offsetof(notify_t, o) == 24, "Windows' layout");

typedef struct {
    ofn_t *o;
    int save;
    uint32_t why;
    uint64_t child;                  /* what the program added */
    wch dir[PATH], pattern[128], name[PATH], full[PATH];
    uint32_t find[592u / 4u];        /* WIN32_FIND_DATAW: attributes first, the name at 44 */
} state_t;

static uint32_t length(const wch *s) {
    uint32_t n = 0;

    while (s[n]) {
        n++;
    }
    return n;
}

/* `to` is PATH units; 0 when it does not fit. */
static int copy(wch *to, uint32_t at, const wch *s) {
    const uint32_t n = length(s);

    if (at + n + 1u > PATH) {
        return 0;
    }
    for (uint32_t i = 0; i <= n; i++) {
        to[at + i] = s[i];
    }
    return 1;
}

static int join(wch *to, const wch *dir, const wch *name) {
    uint32_t n = length(dir);

    if (!copy(to, 0, dir)) {
        return 0;
    }
    if (n && to[n - 1u] != '\\') {
        if (!copy(to, n++, u"\\")) {
            return 0;
        }
    }
    return copy(to, n, name);
}

static uint32_t upper(wch c) { return (uint32_t)(uintptr_t)CharUpperW((wch *)(uintptr_t)c); }

/* One pattern, which ends at `end`. */
static int fits(const wch *name, const wch *p, const wch *end) {
    const wch *star = 0, *again = 0;

    if (end - p == 3 && p[0] == '*' && p[1] == '.' && p[2] == '*') {
        return 1;                    /* a name without a dot too */
    }
    while (*name) {
        if (p < end && *p == '*') {
            star = ++p;
            again = name;
        } else if (p < end && (*p == '?' || upper(*p) == upper(*name))) {
            p++;
            name++;
        } else if (star) {
            p = star;
            name = ++again;
        } else {
            return 0;
        }
    }
    while (p < end && *p == '*') {
        p++;
    }
    return p == end;
}

/* Any of "*.txt;*.log". */
static int fits_any(const wch *name, const wch *list) {
    while (*list) {
        const wch *end = list;

        while (*end && *end != ';') {
            end++;
        }
        if (fits(name, list, end)) {
            return 1;
        }
        list = *end ? end + 1 : end;
        while (*list == ' ') {
            list++;
        }
    }
    return 0;
}

/* The `which`-th pair of "Text files\0*.txt\0All files\0*.*\0\0", from 1. */
static const wch *filter_at(const wch *f, uint32_t which, const wch **pattern) {
    while (f && *f) {
        const wch *const p = f + length(f) + 1u;

        if (--which == 0) {
            *pattern = p;
            return f;
        }
        f = p + length(p) + 1u;
    }
    return 0;
}

static state_t *state_of(uint64_t dlg) { return (state_t *)(uintptr_t)GetWindowLongPtrW(dlg, DWLP_USER); }

/* What a program's hook is told, and what it answers. */
static int64_t tell(uint64_t dlg, state_t *s, int32_t code) {
    notify_t n = { dlg, 0, code, s->o, s->o->file };

    return s->child ? SendMessageW(s->child, WM_NOTIFY, 0, (int64_t)(intptr_t)&n) : 0;
}

static void use_filter(state_t *s, uint32_t which) {
    const wch *p = u"*.*";
    uint32_t i;

    if (which) {
        (void)filter_at(s->o->filter, which, &p);
    }
    for (i = 0; i < 127u && p[i]; i++) {
        s->pattern[i] = p[i];
    }
    s->pattern[i] = 0;
}

static void fill(uint64_t dlg, state_t *s) {
    const wch *const name = (const wch *)(const void *)((const uint8_t *)s->find + 44);
    wch drive[] = u"[A:]";
    uint64_t h;
    uint32_t drives;

    (void)SendDlgItemMessageW(dlg, ID_FILES, LB_RESETCONTENT, 0, 0);
    (void)SendDlgItemMessageW(dlg, ID_FOLDERS, LB_RESETCONTENT, 0, 0);
    (void)SetDlgItemTextW(dlg, ID_WHERE, s->dir);
    if (join(s->full, s->dir, u"*") && (h = FindFirstFileW(s->full, s->find)) != ~0ull) {
        do {
            if (s->find[0] & HIDDEN || (name[0] == '.' && !name[1])) {
                continue;
            }
            if (s->find[0] & FOLDER) {
                if (name[0] != '.' || name[1] != '.' || name[2] || length(s->dir) > 3u) {
                    (void)SendDlgItemMessageW(dlg, ID_FOLDERS, LB_ADDSTRING, 0, (int64_t)(intptr_t)name);
                }
            } else if (fits_any(name, s->pattern)) {
                (void)SendDlgItemMessageW(dlg, ID_FILES, LB_ADDSTRING, 0, (int64_t)(intptr_t)name);
            }
        } while (FindNextFileW(h, s->find));
        (void)FindClose(h);
    }
    drives = GetLogicalDrives();
    for (uint32_t i = 0; i < 26u; i++) {
        drive[1] = (wch)('A' + i);
        if ((drives >> i & 1u) && upper(s->dir[0]) != drive[1]) {
            (void)SendDlgItemMessageW(dlg, ID_FOLDERS, LB_ADDSTRING, 0, (int64_t)(intptr_t)drive);
        }
    }
}

static int say(uint64_t dlg, state_t *s, const wch *what, uint32_t type) {
    wch text[PATH + 80u], title[80];
    uint32_t n = 0, i;

    for (i = 0; s->full[i]; i++) {
        text[n++] = s->full[i];
    }
    for (i = 0; i <= length(what); i++) {
        text[n++] = what[i];
    }
    (void)GetWindowTextW(dlg, title, 80);
    return MessageBoxW(dlg, text, title, type);
}

/* s->full is where we are, kept without a backslash at its end unless it is a disk. */
static void be_there(state_t *s) {
    const uint32_t n = length(s->full);

    (void)copy(s->dir, 0, s->full);
    if (n > 3u && s->dir[n - 1u] == '\\') {
        s->dir[n - 1u] = 0;
    }
}

/* To the folder s->full names, if it is one. */
static int go(uint64_t dlg, state_t *s) {
    const uint32_t a = GetFileAttributesW(s->full);

    if (a == MISSING || !(a & FOLDER)) {
        (void)say(dlg, s, u"\nThis folder cannot be opened.", 0x30u);
        return 0;
    }
    be_there(s);
    fill(dlg, s);
    (void)tell(dlg, s, CDN_FOLDERCHANGE);
    return 1;
}

static int chosen(uint64_t dlg, int32_t list, wch *to) {
    const int64_t i = SendDlgItemMessageW(dlg, list, LB_GETCURSEL, 0, 0);

    if (i < 0 || SendDlgItemMessageW(dlg, list, LB_GETTEXTLEN, (uint64_t)i, 0) >= (int64_t)PATH) {
        return 0;
    }
    return SendDlgItemMessageW(dlg, list, LB_GETTEXT, (uint64_t)i, (int64_t)(intptr_t)to) > 0;
}

static void enter_folder(uint64_t dlg, state_t *s) {
    if (!chosen(dlg, ID_FOLDERS, s->name)) {
        return;
    }
    if (s->name[0] == '[' && s->name[2] == ':') {
        s->full[0] = s->name[1];
        (void)copy(s->full, 1, u":\\");
    } else if (!join(s->full, s->dir, s->name)) {
        return;
    }
    (void)copy(s->name, 0, s->full);
    if (GetFullPathNameW(s->name, PATH, s->full, 0) - 1u < PATH - 1u) {
        (void)go(dlg, s);
    }
}

/* Where the last part of a path begins. */
static uint32_t last_part(const wch *s) {
    uint32_t at = 0;

    for (uint32_t i = 0; s[i]; i++) {
        at = s[i] == '\\' || s[i] == '/' || s[i] == ':' ? i + 1u : at;
    }
    return at;
}

/* After the last dot of its name, or 0. */
static uint32_t extension(const wch *s) {
    uint32_t at = 0;

    for (uint32_t i = last_part(s); s[i]; i++) {
        at = s[i] == '.' ? i + 1u : at;
    }
    return at;
}

/* What a name without an extension is given: the chosen type's, if that is one, or else the
 * program's. A program that names none wants none. */
static void add_extension(state_t *s) {
    const wch *e = s->o->ext, *p = s->pattern;
    uint32_t n = length(s->full), i;

    if (!e || extension(s->full)) {
        return;
    }
    if (p[0] == '*' && p[1] == '.') {
        for (i = 2; p[i] && p[i] != ';' && p[i] != '*' && p[i] != '?'; i++) {
        }
        if (i > 2u && (!p[i] || p[i] == ';') && n + i < PATH) {
            for (uint32_t k = 1; k < i; k++) {
                s->full[n++] = p[k];
            }
            s->full[n] = 0;
            return;
        }
    }
    if (*e && copy(s->full, n, u".")) {
        (void)copy(s->full, n + 1u, e);
    }
}

/* The edit's text as a whole path in s->full. 0 when it is none. */
static int whole_name(uint64_t dlg, state_t *s) {
    wch *t = s->name;
    uint32_t n;

    (void)GetDlgItemTextW(dlg, ID_NAME, s->name, (int32_t)PATH);
    while (*t == ' ' || *t == '"') {
        t++;
    }
    n = length(t);
    while (n && (t[n - 1u] == ' ' || t[n - 1u] == '"')) {
        t[--n] = 0;
    }
    if (!n) {
        return 0;
    }
    if (t[1] == ':' || (t[0] == '\\' && t[1] == '\\')) {
        (void)copy(s->full, 0, t);
    } else if (t[0] == '\\' || t[0] == '/') {
        s->full[0] = s->dir[0];
        s->full[1] = ':';
        if (!copy(s->full, 2, t)) {
            return 0;
        }
    } else if (!join(s->full, s->dir, t)) {
        return 0;
    }
    (void)copy(s->name, 0, s->full);
    return GetFullPathNameW(s->name, PATH, s->full, 0) - 1u < PATH - 1u;
}

static int there(state_t *s) { return GetFileAttributesW(s->full) != MISSING; }

/* The folder it would be in. */
static int place_there(state_t *s) {
    const uint32_t at = last_part(s->full);
    const wch was = s->full[at];
    uint32_t a;

    s->full[at] = 0;
    a = GetFileAttributesW(s->full);
    s->full[at] = was;
    return a != MISSING && (a & FOLDER);
}

static void answer(uint64_t dlg, state_t *s) {
    ofn_t *const o = s->o;
    const uint32_t n = length(s->full) + 1u, at = last_part(s->full), ext = extension(s->full);
    uint32_t i;

    if (!o->file || o->file_max < n) {
        if (o->file && o->file_max) {
            o->file[0] = (wch)n;     /* how much it takes */
        }
        s->why = FNERR_BUFFERTOOSMALL;
        (void)EndDialog(dlg, 0);
        return;
    }
    for (i = 0; i < n; i++) {
        o->file[i] = s->full[i];
    }
    o->name_at = (uint16_t)at;
    o->ext_at = (uint16_t)ext;
    o->flags &= ~(OFN_READONLY | OFN_EXTENSIONDIFFERENT);
    if (o->ext && ext) {
        for (i = 0; s->full[ext + i] && upper(s->full[ext + i]) == upper(o->ext[i]); i++) {
        }
        o->flags |= s->full[ext + i] || o->ext[i] ? OFN_EXTENSIONDIFFERENT : 0u;
    }
    if (tell(dlg, s, CDN_FILEOK)) {
        return;                      /* the program will not have it, and has said so */
    }
    if (o->title_out && o->title_max) {
        for (i = 0; i + 1u < o->title_max && s->full[at + i]; i++) {
            o->title_out[i] = s->full[at + i];
        }
        o->title_out[i] = 0;
    }
    if (!(o->flags & OFN_NOCHANGEDIR)) {
        s->full[at] = 0;
        (void)SetCurrentDirectoryW(s->full);
    }
    (void)EndDialog(dlg, 1);
}

static void accept(uint64_t dlg, state_t *s) {
    const uint32_t f = s->o->flags;
    uint32_t a, i;

    (void)GetDlgItemTextW(dlg, ID_NAME, s->name, (int32_t)PATH);
    for (i = 0; s->name[i]; i++) {
        if (s->name[i] == '*' || s->name[i] == '?') {     /* a pattern: what to show */
            for (a = 0; a < 127u && s->name[a]; a++) {
                s->pattern[a] = s->name[a];
            }
            s->pattern[a] = 0;
            fill(dlg, s);
            return;
        }
    }
    if (!whole_name(dlg, s)) {
        return;
    }
    a = GetFileAttributesW(s->full);
    if (a != MISSING && (a & FOLDER)) {
        if (go(dlg, s)) {
            (void)SetDlgItemTextW(dlg, ID_NAME, u"");
        }
        return;
    }
    if (!s->full[last_part(s->full)]) {
        (void)say(dlg, s, u"\nThis folder cannot be opened.", 0x30u);
        return;
    }
    if (s->save || a == MISSING) {
        add_extension(s);
    }
    if ((f & (OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST)) && !place_there(s)) {
        (void)say(dlg, s, u"\nThe folder does not exist.", 0x30u);
        return;
    }
    if (!there(s)) {
        if (!s->save && (f & OFN_FILEMUSTEXIST)) {
            (void)say(dlg, s, u"\nThe file was not found.", 0x30u);
            return;
        }
        if (!s->save && (f & OFN_CREATEPROMPT) &&
            say(dlg, s, u"\nThis file does not exist. Create it?", 0x24u) != 6) {
            return;
        }
    } else if (s->save && (f & OFN_OVERWRITEPROMPT) &&
               say(dlg, s, u" already exists.\nDo you want to replace it?", 0x134u) != 6) {
        return;
    }
    answer(dlg, s);
}

/* ---- the window ----------------------------------------------------------------------------- */

static uint64_t put(uint64_t dlg, const wch *cls, const wch *text, int32_t id, uint32_t style, uint32_t ex, int32_t x,
                    int32_t y, int32_t w, int32_t h) {
    urect_t r = { x, y, x + w, y + h };
    uint64_t c;

    (void)MapDialogRect(dlg, &r);
    c = CreateWindowExW(ex, cls, text, 0x50000000u | style, r.left, r.top, r.right - r.left, r.bottom - r.top, dlg,
                        (uint64_t)(uint32_t)id, 0, 0);
    (void)SendMessageW(c, WM_SETFONT, (uint64_t)SendMessageW(dlg, WM_GETFONT, 0, 0), 0);
    return c;
}

static int64_t nothing(uint64_t wnd, uint32_t msg, uint64_t wp, int64_t lp) {
    (void)wnd, (void)msg, (void)wp, (void)lp;
    return 0;
}

/* The program's own part, as a dialog within this one and below all of it. */
static void add_child(uint64_t dlg, state_t *s) {
    static const uint16_t empty[] = { 0x0404, 0x4000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };   /* WS_CHILD, DS_CONTROL */
    ofn_t *const o = s->o;
    const dlgproc_t fn = (o->flags & OFN_ENABLEHOOK) && o->hook ? o->hook : nothing;
    const int64_t lp = (int64_t)(intptr_t)o;
    urect_t mine, its, outer;

    if (!(o->flags & OFN_EXPLORER)) {
        return;                      /* a hook from before 1995 is another thing */
    }
    if (o->flags & OFN_ENABLETEMPLATE) {
        s->child = CreateDialogParamW(o->inst, o->templ, dlg, fn, lp);
    } else if (o->flags & OFN_TEMPLATEHANDLE) {
        s->child = CreateDialogIndirectParamW(0, (const void *)(uintptr_t)o->inst, dlg, fn, lp);
    } else if (fn != nothing) {
        s->child = CreateDialogIndirectParamW(0, empty, dlg, fn, lp);
    }
    if (!s->child) {
        return;
    }
    (void)GetClientRect(dlg, &mine);
    (void)GetWindowRect(dlg, &outer);
    (void)GetWindowRect(s->child, &its);
    (void)SetWindowPos(s->child, 0, 0, mine.bottom, 0, 0, SWP_MOVE_ONLY);
    (void)SetWindowPos(dlg, 0, 0, 0, outer.right - outer.left, outer.bottom - outer.top + its.bottom - its.top,
                       SWP_SIZE_ONLY);
    (void)ShowWindow(s->child, 5);
}

static void begin_at(state_t *s) {
    ofn_t *const o = s->o;
    const uint32_t at = o->file ? last_part(o->file) : 0;
    const wch *where = o->dir && *o->dir ? o->dir : 0;
    uint32_t a;

    if (at && at < PATH) {           /* the name it begins with says where */
        (void)copy(s->name, 0, u"");
        for (uint32_t i = 0; i < at; i++) {
            s->name[i] = o->file[i];
        }
        s->name[at] = 0;
        where = s->name;
    }
    if (where && GetFullPathNameW(where, PATH, s->full, 0) - 1u < PATH - 1u) {
        a = GetFileAttributesW(s->full);
        if (a != MISSING && (a & FOLDER)) {
            be_there(s);
            return;
        }
    }
    if (GetCurrentDirectoryW(PATH, s->dir) - 1u >= PATH - 1u) {
        (void)copy(s->dir, 0, u"C:\\");
    }
}

static void begin(uint64_t dlg, state_t *s) {
    ofn_t *const o = s->o;
    const wch *p, *name;
    uint64_t edit;

    (void)SetWindowTextW(dlg, o->title ? o->title : s->save ? u"Save As" : u"Open");
    (void)put(dlg, u"STATIC", u"", ID_WHERE, 0x80u /* SS_NOPREFIX */, 0, 6, 6, 268, 10);
    (void)put(dlg, u"STATIC", u"&Name:", 0x442, 0, 0, 6, 121, 50, 10);
    edit = put(dlg, u"EDIT", u"", ID_NAME, WS_TABSTOP | 0x80u, 0x200u, 58, 119, 150, 13);
    (void)put(dlg, u"STATIC", u"&Type:", 0x441, 0, 0, 6, 139, 50, 10);
    (void)put(dlg, u"COMBOBOX", u"", ID_TYPE, WS_TABSTOP | 0x200003u /* CBS_DROPDOWNLIST */, 0, 58, 137, 150, 80);
    (void)put(dlg, u"BUTTON", s->save ? u"&Save" : u"&Open", ID_OK, WS_TABSTOP | 1u, 0, 218, 119, 56, 14);
    (void)put(dlg, u"BUTTON", u"Cancel", ID_CANCEL, WS_TABSTOP, 0, 218, 137, 56, 14);
    (void)put(dlg, u"LISTBOX", u"", ID_FOLDERS, WS_TABSTOP | 0x200103u, 0x200u, 6, 18, 100, 96);
    (void)put(dlg, u"LISTBOX", u"", ID_FILES, WS_TABSTOP | 0x200103u, 0x200u, 112, 18, 162, 96);

    for (uint32_t i = 1; (name = filter_at(o->filter, i, &p)) != 0; i++) {
        (void)SendDlgItemMessageW(dlg, ID_TYPE, CB_ADDSTRING, 0, (int64_t)(intptr_t)name);
    }
    if (!filter_at(o->filter, o->filter_index, &p)) {
        o->filter_index = filter_at(o->filter, 1, &p) ? 1u : 0u;
    }
    (void)SendDlgItemMessageW(dlg, ID_TYPE, CB_SETCURSEL, (uint64_t)(int64_t)((int32_t)o->filter_index - 1), 0);
    use_filter(s, o->filter_index);
    begin_at(s);
    (void)SetDlgItemTextW(dlg, ID_NAME, o->file ? o->file + last_part(o->file) : u"");
    add_child(dlg, s);
    fill(dlg, s);
    (void)tell(dlg, s, CDN_INITDONE);
    (void)SetFocus(edit);
    (void)SendMessageW(edit, EM_SETSEL, 0, -1);
}

/* What a hook asks its parent: the length with its NUL, and the text if there is room. */
static int64_t ask(uint64_t dlg, state_t *s, uint32_t msg, uint64_t cap, wch *to) {
    const wch *t = s->name;
    uint32_t n;

    if (msg == CDM_GETFOLDERPATH) {
        t = s->dir;
    } else if (msg == CDM_GETSPEC) {
        (void)GetDlgItemTextW(dlg, ID_NAME, s->name, (int32_t)PATH);
    } else if (whole_name(dlg, s)) {
        t = s->full;
    } else {
        return -1;
    }
    n = length(t) + 1u;
    if (to && n <= cap) {
        for (uint32_t i = 0; i < n; i++) {
            to[i] = t[i];
        }
    }
    return n;
}

static void command(uint64_t dlg, state_t *s, uint32_t id, uint32_t code) {
    if (id == ID_OK) {
        if (GetFocus() == GetDlgItem(dlg, ID_FOLDERS)) {
            enter_folder(dlg, s);
        } else {
            accept(dlg, s);
        }
    } else if (id == ID_CANCEL) {
        (void)EndDialog(dlg, 0);
    } else if (id == ID_FOLDERS && code == 2u) {
        enter_folder(dlg, s);
    } else if (id == ID_FILES && code == 1u) {
        if (chosen(dlg, ID_FILES, s->name)) {
            (void)SetDlgItemTextW(dlg, ID_NAME, s->name);
            (void)tell(dlg, s, CDN_SELCHANGE);
        }
    } else if (id == ID_FILES && code == 2u) {
        accept(dlg, s);
    } else if (id == ID_TYPE && code == 1u) {
        s->o->filter_index = (uint32_t)SendDlgItemMessageW(dlg, ID_TYPE, CB_GETCURSEL, 0, 0) + 1u;
        use_filter(s, s->o->filter_index);
        fill(dlg, s);
        (void)tell(dlg, s, CDN_TYPECHANGE);
    }
}

static int64_t file_proc(uint64_t dlg, uint32_t msg, uint64_t wp, int64_t lp) {
    state_t *const s = msg == WM_INITDIALOG ? (state_t *)(intptr_t)lp : state_of(dlg);

    if (!s) {
        return 0;
    }
    switch (msg) {
    case WM_INITDIALOG:
        (void)SetWindowLongPtrW(dlg, DWLP_USER, lp);
        begin(dlg, s);
        return 0;                    /* the keyboard has its place */
    case WM_COMMAND:
        command(dlg, s, (uint32_t)wp & 0xFFFFu, (uint32_t)wp >> 16);
        return 1;
    case CDM_GETSPEC:
    case CDM_GETFILEPATH:
    case CDM_GETFOLDERPATH:
        (void)SetWindowLongPtrW(dlg, DWLP_MSGRESULT, ask(dlg, s, msg, wp, (wch *)(intptr_t)lp));
        return 1;
    default:
        return 0;
    }
}

static int32_t file_dialog(ofn_t *o, int save) {
    /* DLGTEMPLATE: a caption, a close box, a frame, in the middle; 280 by 158; the font. */
    static const uint16_t shape[] = { 0x08C0, 0x80C8, 0, 0, 0, 0, 0, 280, 158, 0, 0, 0, 8,
                                      'M', 'S', ' ', 'S', 'h', 'e', 'l', 'l', ' ', 'D', 'l', 'g', 0 };
    state_t *s;
    int64_t r;

    dlg_error(0);
    if (!o || (o->size != sizeof(*o) && o->size != 136u /* before Windows 2000 */)) {
        dlg_error(CDERR_STRUCTSIZE);
        return 0;
    }
    s = HeapAlloc(GetProcessHeap(), 8u /* HEAP_ZERO_MEMORY */, sizeof(*s));
    if (!s) {
        dlg_error(CDERR_MEMALLOCFAILURE);
        return 0;
    }
    s->o = o;
    s->save = save;
    r = DialogBoxIndirectParamW(0, shape, o->owner, file_proc, (int64_t)(intptr_t)s);
    dlg_error(r < 0 ? CDERR_DIALOGFAILURE : s->why);
    (void)HeapFree(GetProcessHeap(), 0, s);
    return r > 0;
}

int32_t GetOpenFileNameW(ofn_t *o) { return file_dialog(o, 0); }
int32_t GetSaveFileNameW(ofn_t *o) { return file_dialog(o, 1); }
