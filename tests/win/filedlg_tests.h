/* SPDX-License-Identifier: GPL-3.0-or-later */
/* comdlg32's file dialogs, over the whole user32 of dialog_tests.c and a small disk. Each
 * case is what a user does, one step at a timer's tick, and what the program is given. */

#include "../../user/win/comdlg32/comdlg32.h"

int32_t GetOpenFileNameW(ofn_t *o);
int32_t GetSaveFileNameW(ofn_t *o);

static const struct { const wch *name; uint32_t a; } g_disk[] = {
    {u"C:\\", 0x10}, {u"C:\\docs", 0x10}, {u"C:\\docs\\old", 0x10}, {u"C:\\docs\\b.txt", 0x80}, {u"C:\\docs\\A.TXT", 0x80},
    {u"C:\\docs\\plain", 0x80}, {u"C:\\docs\\x.log", 0x80}, {u"C:\\docs\\secret.txt", 0x82}, {u"C:\\docs\\old\\z.txt", 0x80},
    {u"C:\\top.txt", 0x80},
};
#define DISK (sizeof(g_disk) / sizeof(g_disk[0]))
static wch g_cwd[64] = u"C:\\docs";
static uint32_t g_dlg_why;

static int folded(const wch *a, const wch *b, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) {
        const wch x = a[i] >= 'a' && a[i] <= 'z' ? a[i] - 32 : a[i], y = b[i] >= 'a' && b[i] <= 'z' ? b[i] - 32 : b[i];

        if (x != y) {
            return 0;
        }
    }
    return 1;
}
static uint32_t wl(const wch *s) { uint32_t n = 0; while (s[n]) { n++; } return n; }

void dlg_error(uint32_t why) { g_dlg_why = why; }
uint32_t GetFileAttributesW(const wch *name) {
    uint32_t n = wl(name);

    n -= n > 3 && name[n - 1] == '\\';
    for (uint32_t i = 0; i < DISK; i++) {
        if (wl(g_disk[i].name) == n && folded(g_disk[i].name, name, n)) {
            return g_disk[i].a;
        }
    }
    return 0xFFFFFFFFu;
}
/* "dir\*": "." and "..", then what is in it. */
static wch g_find_dir[64];
ubool_t FindNextFileW(uint64_t h, void *data) {
    uint32_t *const at = (uint32_t *)(uintptr_t)h, d = wl(g_find_dir);
    wch *const out = (wch *)(void *)((uint8_t *)data + 44);

    for (; *at < DISK + 2u; (*at)++) {
        const wch *t = *at == 0 ? u"." : *at == 1 ? u".." : g_disk[*at - 2].name;
        uint32_t n = wl(t), i = 0;

        if (*at >= 2) {
            if (n <= d || !folded(t, g_find_dir, d)) {
                continue;
            }
            t += d;
            for (; t[i] && t[i] != '\\'; i++) {
            }
            if (t[i]) {
                continue;
            }
            n -= d;
        }
        memcpy(out, t, (n + 1) * 2);
        *(uint32_t *)data = *at < 2 ? 0x10u : g_disk[*at - 2].a;
        (*at)++;
        return 1;
    }
    return 0;
}
uint64_t FindFirstFileW(const wch *pattern, void *data) {
    static uint32_t at;

    memset(g_find_dir, 0, sizeof(g_find_dir));
    memcpy(g_find_dir, pattern, (wl(pattern) - 1) * 2);
    at = 0;
    (void)FindNextFileW((uintptr_t)&at, data);
    return (uintptr_t)&at;
}
ubool_t FindClose(uint64_t h) { (void)h; return 1; }
uint32_t GetFullPathNameW(const wch *name, uint32_t cap, wch *out, wch **part) {
    uint32_t n = wl(name);

    (void)part;
    CHECK(n < cap && name[1] == ':', "only whole paths are asked about");
    memcpy(out, name, (n + 1) * 2);
    if (n > 3 && same(out + n - 3, u"\\..")) {      /* a parent */
        for (n -= 3; out[n - 1] != '\\'; n--) {
        }
        n -= n > 3;
        out[n] = 0;
    }
    return n;
}
uint32_t GetCurrentDirectoryW(uint32_t cap, wch *out) { (void)cap; memcpy(out, g_cwd, sizeof(g_cwd)); return wl(g_cwd); }
ubool_t SetCurrentDirectoryW(const wch *name) { memset(g_cwd, 0, sizeof(g_cwd)); memcpy(g_cwd, name, wl(name) * 2); return 1; }
uint32_t GetLogicalDrives(void) { return 1u << 2 | 1u << 3; }
void *GetProcessHeap(void) { return NULL; }
void *HeapAlloc(void *heap, uint32_t flags, size_t n) { (void)heap; (void)flags; return calloc(1, n); }
ubool_t HeapFree(void *heap, uint32_t flags, void *p) { (void)heap; (void)flags; free(p); return 1; }

/* ---- a user ---------------------------------------------------------------------------------- */

typedef struct { char what; const wch *text; } act_t;
static const act_t *g_act;
static uint64_t g_fd;
static uint32_t g_hooked[8], g_hook_init;
static int g_hook_no;

static uint32_t rows(int32_t list) { return (uint32_t)SendDlgItemMessageW(g_fd, list, 0x18Bu, 0, 0); }
static int has(int32_t list, uint32_t i, const wch *want) {
    wch t[64] = {0};

    (void)SendDlgItemMessageW(g_fd, list, 0x189u, i, (intptr_t)t);
    return same(t, want);
}

/* t: type a name. e: press the button. f, d: click a file, go into a folder. y, n: answer a
 * box. s: a box is there and says this. c: close. k: choose a type. N, 0: how many files. */
static void user(uint64_t wnd, uint32_t msg, uint64_t id, uint32_t time) {
    const act_t a = *g_act;
    const uint64_t top = g_last ? g_last->wnd : 0;
    wch t[200] = {0};

    (void)wnd, (void)msg, (void)id, (void)time;
    if (!g_fd) {
        g_fd = top;
        in_front(top);
        return;
    }
    if (!a.what) {
        CHECK(0, "it should have ended");
        (void)EndDialog(g_fd, 0);
        return;
    }
    g_act++;
    switch (a.what) {
    case 't': (void)SetDlgItemTextW(g_fd, 0x480, a.text); break;
    case 'e': (void)SetFocus(GetDlgItem(g_fd, 0x480)); (void)PostMessageW(g_fd, WM_COMMAND, 1, 0); break;
    case 'c': (void)PostMessageW(g_fd, WM_COMMAND, 2, 0); break;
    case 'y': case 'n': (void)EndDialog(top, a.what == 'y' ? 6 : 7); break;
    case 's':
        CHECK(top != g_fd, "a box");
        (void)GetDlgItemTextW(top, 0xFFFF, t, 200);
        for (uint32_t i = 0, k = 0; ; i++) {
            if (!a.text[k]) {
                break;
            }
            if (!t[i]) {
                CHECK(0, "the box says something else");
                break;
            }
            k = t[i] == a.text[k] ? k + 1 : 0;
        }
        if (a.text[0] != ' ') {
            (void)EndDialog(top, 1);
        }
        break;
    case 'f': case 'd': {
        const int32_t list = a.what == 'f' ? 0x460 : 0x461;
        uint32_t i = 0;

        while (i < rows(list) && !has(list, i, a.text)) {
            i++;
        }
        CHECK(i < rows(list), "it is in the list");
        (void)SendDlgItemMessageW(g_fd, list, 0x186u, i, 0);
        (void)PostMessageW(g_fd, WM_COMMAND, (uint32_t)list | (a.what == 'f' ? 1u : 2u) << 16, 0);
        break;
    }
    case 'k':
        (void)SendDlgItemMessageW(g_fd, 0x470, 0x14Eu, (uint64_t)(a.text[0] - '1'), 0);
        (void)PostMessageW(g_fd, WM_COMMAND, 0x470u | 1u << 16, 0);
        break;
    case 'N': CHECK(rows(0x460) == (uint32_t)(a.text[0] - '0'), "%u files", rows(0x460)); break;
    case 'F': CHECK(rows(0x461) == (uint32_t)(a.text[0] - '0'), "%u folders", rows(0x461)); break;
    case '1': CHECK(has(0x460, 0, a.text), "the first file"); break;
    case '=': (void)GetDlgItemTextW(g_fd, 0x480, t, 200); CHECK(same(t, a.text), "the name"); break;
    case '@': (void)GetDlgItemTextW(g_fd, 0x440, t, 200); CHECK(same(t, a.text), "the folder"); break;
    default: CHECK(0, "no such act");
    }
}

static wch g_fd_name[64], g_title_of[16];
static ofn_t ask_for(uint32_t flags) {
    static const wch filter[] = u"Text files\0*.txt\0All files\0*.*\0Logs\0*.err;*.log\0";
    ofn_t o = {.size = sizeof(o), .filter = filter, .filter_index = 1, .file = g_fd_name, .file_max = 64, .title_out = g_title_of,
               .title_max = 16, .flags = flags};

    memset(g_fd_name, 0, sizeof(g_fd_name));
    return o;
}
static int32_t used(ofn_t *o, int save, const act_t *acts) {
    const uint64_t timer = SetTimer(0, 0, 10, user);
    int32_t r;

    g_act = acts;
    g_fd = 0;
    memset(g_cwd, 0, sizeof(g_cwd));
    memcpy(g_cwd, u"C:\\docs", 14);
    r = save ? GetSaveFileNameW(o) : GetOpenFileNameW(o);
    (void)KillTimer(0, timer);
    CHECK(!g_act->what, "every step was taken, '%c' was not", g_act->what ? g_act->what : ' ');
    return r;
}
#define DO(...) ((const act_t[]){__VA_ARGS__, {0, 0}})

static int64_t hook(uint64_t wnd, uint32_t msg, uint64_t wp, int64_t lp) {
    (void)wp;
    if (msg == WM_INITDIALOG) {
        g_hook_init++;
        CHECK(((const ofn_t *)(intptr_t)lp)->size == 152, "it is given the program's record");
    } else if (msg == 0x4Eu) {
        const int32_t code = *(const int32_t *)(intptr_t)(lp + 16);
        wch t[64];

        g_hooked[-601 - code]++;
        if (code == -602) {
            CHECK(SendMessageW(GetParent(wnd), 0x464u, 64, (intptr_t)t) == 6 && same(t, u"b.txt"), "the name, asked of the dialog");
            CHECK(SendMessageW(GetParent(wnd), 0x465u, 64, (intptr_t)t) == 14 && same(t, u"C:\\docs\\b.txt"), "and the whole of it");
        }
        if (code == -606 && g_hook_no) {
            g_hook_no = 0;
            (void)SetWindowLongPtrW(wnd, 0, 1);
            return 1;
        }
    }
    return 0;
}

static void file_dialogs(void) {
    static uint32_t part[] = {0x40000000u, 0, 0, 200u << 16, 40u, 0, 0};    /* a child without controls, 200 by 40 */
    ofn_t o = ask_for(0x1800);


    CHECK(used(&o, 0, DO({'@', u"C:\\docs"}, {'N', u"2"}, {'F', u"3"}, {'1', u"A.TXT"}, {'f', u"b.txt"}, {'=', u"b.txt"}, {'e', 0})) == 1 &&
          same(g_fd_name, u"C:\\docs\\b.txt") && same(g_title_of, u"b.txt") && o.name_at == 8 && o.ext_at == 10 && same(g_cwd, u"C:\\docs\\"),
          "a file is picked");
    o = ask_for(0x1808);
    CHECK(used(&o, 0, DO({'d', u"old"}, {'@', u"C:\\docs\\old"}, {'N', u"1"}, {'d', u".."}, {'d', u".."}, {'@', u"C:\\"}, {'F', u"2"},
          {'f', u"top.txt"}, {'e', 0})) == 1 && same(g_fd_name, u"C:\\top.txt") && same(g_cwd, u"C:\\docs"), "folders, in and out, and the program's stays");
    o = ask_for(0x1800);
    CHECK(used(&o, 0, DO({'k', u"2"}, {'N', u"4"}, {'k', u"3"}, {'N', u"1"}, {'t', u"p*n"}, {'e', 0}, {'N', u"1"}, {'t', u"old"}, {'e', 0},
          {'=', u""}, {'@', u"C:\\docs\\old"}, {'c', 0})) == 0 && g_dlg_why == 0 && o.filter_index == 3, "types, a pattern, a folder's name, and given up");
    o = ask_for(0x1800);
    o.ext = u"doc";
    CHECK(used(&o, 0, DO({'t', u"none"}, {'e', 0}, {'s', u"none.txt\nThe file was not"}, {'t', u"no\\where"}, {'e', 0}, {'s', u"folder does not"},
          {'t', u" \"plain\" "}, {'e', 0})) == 1 && same(g_fd_name, u"C:\\docs\\plain") && o.ext_at == 0, "what is not there is said, and asked again");
    o = ask_for(0x1800);
    o.ext = u"txt";
    CHECK(used(&o, 0, DO({'t', u"\\top"}, {'e', 0})) == 1 && same(g_fd_name, u"C:\\top.txt") && !(o.flags & 0x400), "from the disk's root, the type added");

    o = ask_for(2);
    o.ext = u"doc";
    CHECK(used(&o, 1, DO({'t', u"a"}, {'e', 0}, {'s', u" already exists."}, {'n', 0}, {'e', 0}, {'y', 0})) == 1 &&
          same(g_fd_name, u"C:\\docs\\a.txt") && (o.flags & 0x400), "written over only when told so");
    o = ask_for(2);
    o.filter_index = 2;
    o.ext = u"doc";
    CHECK(used(&o, 1, DO({'t', u"new"}, {'e', 0})) == 1 && same(g_fd_name, u"C:\\docs\\new.doc"), "the program's extension");
    o = ask_for(2);
    CHECK(used(&o, 1, DO({'t', u"new"}, {'e', 0})) == 1 && same(g_fd_name, u"C:\\docs\\new"), "or none");

    o = ask_for(0);
    memcpy(g_fd_name, u"C:\\docs\\old\\q.txt", 36);
    o.dir = u"C:\\";
    CHECK(used(&o, 0, DO({'=', u"q.txt"}, {'@', u"C:\\docs\\old"}, {'c', 0})) == 0, "it begins where the name says");
    o = ask_for(0);
    o.dir = u"C:\\docs\\old\\";
    CHECK(used(&o, 0, DO({'@', u"C:\\docs\\old"}, {'c', 0})) == 0, "or the folder");
    o = ask_for(0);
    o.file_max = 5;
    CHECK(used(&o, 0, DO({'t', u"b.txt"}, {'e', 0})) == 0 && g_dlg_why == 0x3003 && g_fd_name[0] == 14, "no room: how much it takes");
    o.size = 12;
    CHECK(GetOpenFileNameW(&o) == 0 && g_dlg_why == 1, "another size");

    o = ask_for(0x800A0);                          /* EXPLORER, ENABLETEMPLATEHANDLE, ENABLEHOOK */
    o.inst = (uintptr_t)part;
    o.hook = hook;
    g_hook_no = 1;
    CHECK(used(&o, 0, DO({'f', u"b.txt"}, {'e', 0}, {'k', u"2"}, {'d', u"old"}, {'t', u"z.txt"}, {'e', 0})) == 1, "with a part of the program's");
    CHECK(g_hook_init == 1 && g_hooked[0] == 1 && g_hooked[1] == 1 && g_hooked[2] == 1 && g_hooked[5] == 2 && g_hooked[6] == 1,
          "told of all of it, and heard when it says no: %u %u %u %u %u", g_hooked[0], g_hooked[1], g_hooked[2], g_hooked[5], g_hooked[6]);

}
