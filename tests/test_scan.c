#include "fixture.h"
#include <aclapi.h>
#include <winioctl.h>
#include <string.h>

typedef struct {
    const wchar_t *remove, *expected;
    bool removed, cancel, saw_metadata, saw_id, same_id;
    BYTE id[16];
    uint64_t serial, visits, terminal;
    DWORD code;
    DsvmReason reason;
    DsvmProgress final;
} Events;

static bool progress(const DsvmProgress *p, const wchar_t *path, void *context)
{
    Events *e = context;
    if (p->state != DSVM_RUNNING) { e->final = *p; ++e->terminal; return true; }
    if (e->remove && !wcscmp(e->remove, path)) e->removed = DeleteFileW(path) != 0;
    return !e->cancel || p->files < 1;
}

static void issue(const wchar_t *path, bool dir, DsvmReason why, DWORD code, void *context)
{
    (void)path; (void)dir;
    Events *e = context;
    e->code = code;
    e->reason = why;
}

static void file(const DsvmFile *p, void *context)
{
    Events *e = context;
    ++e->visits;
    if (e->expected && !wcscmp(p->path, e->expected)) {
        wchar_t *joined = ds_join(p->directory, p->name);
        e->saw_metadata = joined && !wcscmp(joined, p->path) && !wcscmp(p->extension, L"空") &&
                          p->created.dwHighDateTime && p->modified.dwHighDateTime &&
                          p->attributes != INVALID_FILE_ATTRIBUTES && !p->allocated_known;
        free(joined);
    }
    if (p->identity_known) {
        if (e->saw_id)
            e->same_id = p->volume_serial == e->serial && !memcmp(e->id, p->file_id, 16);
        memcpy(e->id, p->file_id, 16);
        e->serial = p->volume_serial;
        e->saw_id = true;
    }
}

static DsvmState run(const wchar_t *path, Events *e, DsvmResult *r)
{
    DsvmOptions o = {0};
    o.context = e; o.progress = progress; o.issue = issue; o.file = file; o.collect_identity = true;
    return dsvm_scan(path, &o, r);
}

static int tree(Fixture *f, const wchar_t *which)
{
    Events e = {0};
    DsvmResult r;
    if (!wcscmp(which, L"empty")) {
        CHECK(run(f->root, &e, &r) == DSVM_COMPLETE);
        CHECK(r.count == 1 && r.rows[0].parent == SIZE_MAX && !r.progress.files && !r.progress.logical_bytes);
    } else if (!wcscmp(which, L"normal")) {
        CHECK(fixture_file(f, f->root, L"one.txt", 11) && fixture_file(f, f->root, L"two.bin", 23));
        CHECK(run(f->root, &e, &r) == DSVM_COMPLETE && r.count == 1 && e.visits == 2);
        CHECK(r.progress.logical_bytes == 34 && r.rows[0].direct_bytes == 34);
    } else if (!wcscmp(which, L"unicode")) {
        wchar_t *a = fixture_dir(f, f->root, L"日文_日本語");
        CHECK(a);
        e.expected = fixture_file(f, a, L"简体_かな_🚀.空", 0);
        CHECK(e.expected && run(a, &e, &r) == DSVM_COMPLETE && e.saw_metadata);
        CHECK(e.visits == 1 && !r.progress.logical_bytes && !wcscmp(r.rows[0].path, a));
    } else if (!wcscmp(which, L"ranking")) {
        wchar_t *small_dir = fixture_dir(f, f->root, L"a");
        wchar_t *big = fixture_dir(f, f->root, L"z");
        wchar_t *tie = fixture_dir(f, f->root, L"b");
        CHECK(small_dir && big && tie);
        CHECK(fixture_file(f, small_dir, L"file", 1) && fixture_file(f, big, L"file", 8) &&
              fixture_file(f, tie, L"file", 1));
        CHECK(run(f->root, &e, &r) == DSVM_COMPLETE && r.count == 4);
        const DsvmDirectory **rank = NULL;
        CHECK(!dsvm_rank(&r, &rank) && rank[0]->tree_bytes == 10 &&
              !wcscmp(rank[1]->path, big) && !wcscmp(rank[2]->path, small_dir) && !wcscmp(rank[3]->path, tie));
        free(rank);
    } else {
        wchar_t *a = fixture_dir(f, f->root, L"日文_日本語");
        CHECK(a);
        wchar_t *b = fixture_dir(f, a, L"第三级");
        CHECK(b);
        e.expected = fixture_file(f, b, L"简体_かな_🚀.空", 0);
        CHECK(e.expected && fixture_file(f, b, L"nested.bin", 13));
        CHECK(fixture_file(f, a, L"direct.bin", 7) && fixture_file(f, f->root, L"root.bin", 4));
        CHECK(run(f->root, &e, &r) == DSVM_COMPLETE);
        CHECK(e.saw_metadata && e.visits == 4 && e.final.files == 4 && e.terminal == 1);
        CHECK(r.progress.logical_bytes == 24 && r.count == 3 && r.progress.directories == 3);
        CHECK(!r.progress.skipped_dirs && !r.progress.skipped_files && !r.progress.errors);
        CHECK(r.rows[0].tree_bytes == 24 && r.rows[0].direct_bytes == 4);
        CHECK(r.rows[1].tree_bytes == 20 && r.rows[1].direct_bytes == 7);
        CHECK(r.rows[2].tree_bytes == 13 && r.rows[2].direct_bytes == 13);
        CHECK(r.rows[2].parent == 1 && r.rows[1].parent == 0);
    }
    dsvm_dispose(&r);
    return 0;
}

static int missing(Fixture *f)
{
    wchar_t *p = ds_join(f->root, L"missing");
    Events e = {0}; DsvmResult r;
    CHECK(p && run(p, &e, &r) == DSVM_FAILED && e.terminal == 1);
    CHECK(r.fatal_error == ERROR_FILE_NOT_FOUND || r.fatal_error == ERROR_PATH_NOT_FOUND);
    CHECK(r.progress.errors == 1 && !r.progress.files);
    free(p); dsvm_dispose(&r);
    return 0;
}

static int invalid(Fixture *f)
{
    const wchar_t *inputs[] = {NULL, L"", L"\\\\invalid-host\\share", L"//invalid-host/share",
        L"\\\\.\\PhysicalDrive0", L"\\\\?\\GLOBALROOT\\Device", L"*", L"a:b:c",
        fixture_file(f, f->root, L"regular-file", 1)};
    CHECK(inputs[8]);
    for (size_t i = 0; i < sizeof(inputs) / sizeof(*inputs); ++i) {
        DsvmResult r;
        CHECK(dsvm_scan(inputs[i], NULL, &r) == DSVM_FAILED && r.fatal_error);
        dsvm_dispose(&r);
    }
    CHECK(dsvm_scan(f->root, NULL, NULL) == DSVM_FAILED);
    CHECK(dsvm_rank(NULL, NULL) == ERROR_INVALID_PARAMETER);
    return 0;
}

static int denied(Fixture *f)
{
    wchar_t *child = fixture_dir(f, f->root, L"denied");
    CHECK(child && fixture_file(f, child, L"unseen", 5) && fixture_file(f, f->root, L"visible", 3));
    HANDLE h = CreateFileW(child, READ_CONTROL | WRITE_DAC, FILE_SHARE_READ | FILE_SHARE_WRITE |
                           FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    CHECK(h != INVALID_HANDLE_VALUE);
    PACL old = NULL; PSECURITY_DESCRIPTOR sd = NULL;
    DWORD code = GetSecurityInfo(h, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &old, NULL, &sd);
    ACL empty;
    if (!code && !InitializeAcl(&empty, sizeof(empty), ACL_REVISION)) code = GetLastError();
    /* Use a protected DACL on this new fixture only. Keep the restoration handle open. */
    if (!code) code = SetSecurityInfo(h, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION |
                                      PROTECTED_DACL_SECURITY_INFORMATION, NULL, NULL, &empty, NULL);
    Events e = {0}; DsvmResult r = {0};
    DsvmState state = DSVM_FAILED;
    if (!code) {
        state = run(f->root, &e, &r);
        code = SetSecurityInfo(h, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION |
                               UNPROTECTED_DACL_SECURITY_INFORMATION, NULL, NULL, old, NULL);
    }
    if (sd) LocalFree(sd);
    CloseHandle(h);
    CHECK(!code && state == DSVM_PARTIAL && e.code == ERROR_ACCESS_DENIED);
    CHECK(r.progress.skipped_dirs == 1 && r.progress.errors == 1 && r.progress.logical_bytes == 3);
    dsvm_dispose(&r); return 0;
}

static int interrupted_scan(Fixture *f, bool cancel)
{
    Events e = {0}; DsvmResult r;
    wchar_t *p = fixture_file(f, f->root, L"first", 9);
    CHECK(p && fixture_file(f, f->root, L"second", 3));
    e.cancel = cancel;
    if (!cancel) e.remove = p;
    DsvmState state = run(f->root, &e, &r);
    CHECK(state == (cancel ? DSVM_CANCELLED : DSVM_PARTIAL));
    CHECK(e.terminal == 1 && r.progress.files == 1 && e.final.state == state);
    CHECK(r.rows[0].tree_bytes == r.progress.logical_bytes);
    if (!cancel) CHECK(e.removed && e.code == ERROR_FILE_NOT_FOUND && r.progress.skipped_files == 1 &&
                       r.progress.errors == 1 && r.progress.logical_bytes == 3);
    dsvm_dispose(&r); return 0;
}

static int feature_error(const char *feature, DWORD error)
{
    fprintf(stderr, "%s: Win32 error %lu\n", feature, error);
    return error == ERROR_NOT_SUPPORTED || error == ERROR_INVALID_FUNCTION ||
           error == ERROR_PRIVILEGE_NOT_HELD ? 77 : 1;
}

static int junction(Fixture *f)
{
    wchar_t *a = fixture_dir(f, f->root, L"loop");
    CHECK(a && fixture_file(f, f->root, L"marker", 4));
    if (!fixture_junction(a, f->root)) return feature_error("junction", GetLastError());
    Events e = {0}; DsvmResult r;
    CHECK(run(f->root, &e, &r) == DSVM_COMPLETE && r.count == 1 && r.progress.files == 1);
    CHECK(r.progress.skipped_dirs == 1 && e.reason == DSVM_REPARSE);
    dsvm_dispose(&r);
    CHECK(run(a, &e, &r) == DSVM_FAILED && !r.progress.files);
    dsvm_dispose(&r);
    wchar_t *inside = ds_join(a, L"loop");
    CHECK(inside && run(inside, &e, &r) == DSVM_FAILED && e.reason == DSVM_REPARSE);
    free(inside); dsvm_dispose(&r); return 0;
}

static int long_path(Fixture *f)
{
    wchar_t *leaf = f->root;
    for (int i = 0; i < 50; ++i) {
        leaf = fixture_dir(f, leaf, L"目录_0123456789");
        CHECK(leaf);
    }
    CHECK(wcslen(leaf) > MAX_PATH && fixture_file(f, leaf, L"leaf", 8));
    Events e = {0}; DsvmResult r;
    CHECK(run(f->root, &e, &r) == DSVM_COMPLETE && r.count == 51 && r.rows[0].tree_bytes == 8);
    dsvm_dispose(&r);
    CHECK(run(leaf + 4, &e, &r) == DSVM_COMPLETE && r.count == 1 && r.progress.logical_bytes == 8);
    dsvm_dispose(&r); return 0;
}

static int arithmetic(void)
{
    uint64_t x = 11;
    CHECK(!ds_add(UINT64_MAX, 1, &x) && x == 11);
    CHECK(ds_add(UINT64_MAX - 1, 1, &x) && x == UINT64_MAX);
    CHECK(!ds_mul(UINT64_MAX, 2, &x) && x == UINT64_MAX);
    CHECK(ds_mul(0, UINT64_MAX, &x) && x == 0);
    size_t cap = SIZE_MAX;
    CHECK(!ds_grow(NULL, cap, &cap, 4));
    DsvmDirectory rows[] = {{.parent=SIZE_MAX,.direct_bytes=UINT64_MAX}, {.parent=0,.direct_bytes=1}};
    DsvmResult r = {0};
    r.rows = rows; r.count = 2;
    CHECK(ds_analyze(&r) == ERROR_ARITHMETIC_OVERFLOW);
    return 0;
}

static int hardlink(Fixture *f)
{
    wchar_t *p = fixture_file(f, f->root, L"original", 17);
    CHECK(p);
    if (!fixture_link(f, p)) return feature_error("hard link", GetLastError());
    Events e = {0}; DsvmResult r;
    CHECK(run(f->root, &e, &r) == DSVM_COMPLETE && r.progress.files == 2 && r.progress.logical_bytes == 34);
    CHECK(e.saw_id && e.same_id);
    dsvm_dispose(&r); return 0;
}

static int sparse(Fixture *f)
{
    wchar_t *p = fixture_file(f, f->root, L"sparse", 0);
    CHECK(p);
    HANDLE h = CreateFileW(p, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    CHECK(h != INVALID_HANDLE_VALUE);
    DWORD n;
    if (!DeviceIoControl(h, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &n, NULL)) {
        DWORD error = GetLastError(); CloseHandle(h); return feature_error("sparse", error);
    }
    LARGE_INTEGER size;
    size.QuadPart = ((LONGLONG)1 << 32) + 137;
    BOOL ok = SetFilePointerEx(h, size, NULL, FILE_BEGIN) && SetEndOfFile(h);
    CloseHandle(h); CHECK(ok);
    DWORD hi = 0;
    DWORD lo = GetCompressedFileSizeW(p, &hi);
    CHECK(hi == 0 && lo < 1024 * 1024);
    Events e = {0}; DsvmResult r;
    CHECK(run(f->root, &e, &r) == DSVM_COMPLETE && r.progress.logical_bytes == (uint64_t)size.QuadPart);
    CHECK(r.rows[0].tree_bytes == (uint64_t)size.QuadPart);
    dsvm_dispose(&r); return 0;
}

static int placeholder(Fixture *f)
{
    wchar_t *p = fixture_file(f, f->root, L"offline-flag", 5);
    CHECK(p && SetFileAttributesW(p, FILE_ATTRIBUTE_OFFLINE));
    Events e = {0}; DsvmResult r;
    DsvmState state = run(f->root, &e, &r);
    CHECK(SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL));
    CHECK(state == DSVM_COMPLETE && !r.progress.files && r.progress.skipped_files == 1 &&
          e.reason == DSVM_PLACEHOLDER);
    CHECK(ds_policy(0x00400000u) == DSVM_PLACEHOLDER && ds_policy(0x00040000u) == DSVM_PLACEHOLDER);
    dsvm_dispose(&r); return 0;
}

typedef struct { unsigned count; bool valid, capacity; } Volumes;
static void volume(const DsvmVolume *v, void *context)
{
    Volumes *vs = context;
    ++vs->count;
    if (wcslen(v->root) != 3 || v->root[1] != L':' || v->type == DRIVE_REMOTE) vs->valid = false;
    if (v->volume_space_known) {
        vs->capacity = true;
        if (v->free > v->total || v->used > v->total) vs->valid = false;
    }
}

static int volumes(void)
{
    Volumes v = {0, true, false};
    CHECK(!dsvm_volumes(volume, &v) && v.count && v.valid && v.capacity);
    CHECK(dsvm_volumes(NULL, NULL) == ERROR_INVALID_PARAMETER);
    return 0;
}

int wmain(int argc, wchar_t **argv)
{
    if (argc == 3 && !wcscmp(argv[1], L"console_cancel")) {
        Fixture console = {0};
        CHECK(fixture_begin(&console));
        int status = fixture_console_cancel(&console, argv[2]);
        return fixture_end(&console) ? status : 1;
    }
    if (argc != 2) return 2;
    const wchar_t *c = argv[1];
    if (!wcscmp(c, L"arithmetic")) return arithmetic();
    if (!wcscmp(c, L"volumes")) return volumes();
    Fixture f = {0};
    CHECK(fixture_begin(&f));
    int code;
    if (!wcscmp(c, L"missing")) code = missing(&f);
    else if (!wcscmp(c, L"invalid")) code = invalid(&f);
    else if (!wcscmp(c, L"denied")) code = denied(&f);
    else if (!wcscmp(c, L"cancel") || !wcscmp(c, L"vanished")) code = interrupted_scan(&f, !wcscmp(c, L"cancel"));
    else if (!wcscmp(c, L"junction")) code = junction(&f);
    else if (!wcscmp(c, L"long_path")) code = long_path(&f);
    else if (!wcscmp(c, L"hardlink")) code = hardlink(&f);
    else if (!wcscmp(c, L"sparse_large")) code = sparse(&f);
    else if (!wcscmp(c, L"placeholder")) code = placeholder(&f);
    else code = tree(&f, c);
    if (!fixture_end(&f)) return 1;
    return code;
}
