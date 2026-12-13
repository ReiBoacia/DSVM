#include "fixture.h"
#include "analysis_internal.h"
#include <string.h>
#include <winioctl.h>

static bool write_at(const wchar_t *path, const void *data, DWORD n, DWORD at)
{
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER pos;
    pos.QuadPart = at;
    DWORD got = 0;
    bool ok = SetFilePointerEx(h, pos, NULL, FILE_BEGIN) && WriteFile(h, data, n, &got, NULL) && n == got;
    CloseHandle(h);
    return ok;
}
static wchar_t *content(Fixture *f, const wchar_t *dir, const wchar_t *name, const char *data)
{
    wchar_t *p = fixture_file(f, dir, name, 0);
    return p && write_at(p, data, (DWORD)strlen(data), 0) ? p : NULL;
}
static DsvmEntry *find(DsvmAnalysis *r, const wchar_t *path)
{
    for (size_t i = 0; i < r->count; ++i)
        if (!wcscmp(r->entries[i].file.path, path))
            return &r->entries[i];
    return NULL;
}
static DsvmPhase run(const wchar_t *root, bool dup, DsvmAnalysis *r)
{
    DsvmTaskOptions o = {0};
    o.deep = true;
    o.duplicates = dup;
    return dsvm_analyze(&root, 1, &o, r);
}
static int allocation(Fixture *f, const wchar_t *kind)
{
    bool sparse = !wcscmp(kind, L"sparse-allocation"), compressed = !wcscmp(kind, L"compressed"),
         empty = !wcscmp(kind, L"empty-allocation");
    wchar_t *p = fixture_file(f, f->root, L"fixture", 0);
    CHECK(p);
    HANDLE h =
        CreateFileW(p, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    CHECK(h != INVALID_HANDLE_VALUE);
    DWORD got = 0;
    USHORT format = COMPRESSION_FORMAT_DEFAULT;
    if (sparse) {
        BOOL ok = DeviceIoControl(h, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &got, NULL);
        if (!ok) {
            DWORD e = GetLastError();
            CloseHandle(h);
            fprintf(stderr, "feature error %lu\n", e);
            return e == ERROR_NOT_SUPPORTED || e == ERROR_INVALID_FUNCTION ? 77 : 1;
        }
    }
    uint64_t logical = empty                                 ? 0
                       : sparse                              ? (UINT64_C(1) << 32) + 137
                       : compressed                          ? 131072
                       : !wcscmp(kind, L"normal-allocation") ? 5001
                                                             : 13;
    if (sparse) {
        LARGE_INTEGER end;
        end.QuadPart = (LONGLONG)logical;
        CHECK(SetFilePointerEx(h, end, NULL, FILE_BEGIN) && SetEndOfFile(h));
    } else if (!empty) {
        static BYTE data[131072];
        for (size_t i = 0; i < sizeof(data); ++i)
            data[i] = (BYTE)(i % 253);
        CHECK(WriteFile(h, data, (DWORD)logical, &got, NULL) && got == logical);
    }
    if (compressed) {
        CHECK(FlushFileBuffers(h));
        BOOL ok = DeviceIoControl(h, FSCTL_SET_COMPRESSION, &format, sizeof(format), NULL, 0, &got, NULL);
        if (!ok) {
            DWORD e = GetLastError();
            CloseHandle(h);
            return e == ERROR_NOT_SUPPORTED || e == ERROR_INVALID_FUNCTION ? 77 : 1;
        }
        CHECK(FlushFileBuffers(h));
    }
    CloseHandle(h);
    h = CreateFileW(p, FILE_READ_ATTRIBUTES, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(h != INVALID_HANDLE_VALUE);
    FILE_STANDARD_INFO standard;
    CHECK(GetFileInformationByHandleEx(h, FileStandardInfo, &standard, sizeof(standard)));
    uint64_t expected = (uint64_t)standard.AllocationSize.QuadPart;
    if (sparse || compressed) {
        DWORD hi = 0;
        DWORD lo = GetCompressedFileSizeW(p, &hi);
        expected = ((uint64_t)hi << 32) | lo;
        CHECK((GetFileAttributesW(p) & (sparse ? FILE_ATTRIBUTE_SPARSE_FILE : FILE_ATTRIBUTE_COMPRESSED)) !=
              0);
        if (sparse)
            CHECK(expected < logical);
    }
    CloseHandle(h);
    DsvmAnalysis r;
    CHECK(run(f->root, false, &r) == DSVM_DONE);
    CHECK(r.count == 1 && r.entries[0].file.allocated_known && r.entries[0].file.allocated_bytes == expected);
    CHECK(r.unique_allocated == expected && r.unique_logical == logical && !r.unknown_allocation);
    if (sparse) {
        DsvmLargeQuery q = {0};
        q.minimum = UINT64_C(1) << 32;
        const DsvmEntry **rows = NULL;
        size_t n = 0;
        CHECK(!dsvm_large(&r, &q, &rows, &n) && n == 1);
        free(rows);
    }
    wprintf(L"logical=%llu standard=%lld chosen=%llu\n", logical, standard.AllocationSize.QuadPart, expected);
    dsvm_analysis_free(&r);
    return 0;
}
static int hardlinks(Fixture *f, bool outside)
{
    wchar_t *scope = fixture_dir(f, f->root, L"scope");
    CHECK(scope);
    wchar_t *a = fixture_dir(f, scope, L"a"), *z = fixture_dir(f, scope, L"z");
    CHECK(a && z);
    wchar_t *first = content(f, a, L"first", "same"), *second = content(f, z, L"second", "same");
    CHECK(first && second);
    wchar_t *dest = ds_join(outside ? f->root : z, L"link");
    CHECK(dest && CreateHardLinkW(dest, second, NULL));
    f->owned[f->count++] = (OwnedPath){dest, false};
    const wchar_t *roots[] = {z, scope, a, scope};
    DsvmTaskOptions o = {0};
    o.duplicates = true;
    DsvmAnalysis r;
    CHECK(dsvm_analyze(roots, 4, &o, &r) == DSVM_DONE && r.objects == 2 && r.group_count == 1);
    CHECK(r.progress.logical == (outside ? 8u : 12u) && r.unique_logical == 8 && r.dir_count == 3);
    CHECK(r.groups[0].paths == (outside ? 2u : 3u) && r.groups[0].redundant_logical == 4);
    CHECK(r.groups[0].uncertain_objects == (outside ? 1u : 0u));
    DsvmEntry *s = find(&r, second);
    CHECK(s && s->file.links == 2);
    CHECK(r.groups[0].reclaim_known == (outside ? 0 : s->file.allocated_bytes));
    CHECK(r.dirs[0].unique_logical == 8 && r.dirs[0].path_allocated == r.path_allocated);
    CHECK(r.path_allocated == r.unique_allocated + (outside ? 0 : s->file.allocated_bytes));
    dsvm_analysis_free(&r);
    return 0;
}
static int cross_directory(Fixture *f)
{
    wchar_t *a = fixture_dir(f, f->root, L"a"), *b = fixture_dir(f, f->root, L"b");
    CHECK(a && b);
    wchar_t *orig = fixture_file(f, b, L"orig", 7), *alias = ds_join(a, L"link");
    CHECK(orig && alias && CreateHardLinkW(alias, orig, NULL));
    f->owned[f->count++] = (OwnedPath){alias, false};
    DsvmAnalysis r;
    CHECK(run(f->root, true, &r) == DSVM_DONE && r.objects == 1 && !r.group_count);
    CHECK(r.unique_logical == 7 && r.progress.logical == 14 && r.dir_count == 3);
    for (size_t i = 1; i < 3; ++i)
        CHECK(r.dirs[i].unique_logical == (!wcscmp(r.dirs[i].directory.path, a) ? 7u : 0u));
    dsvm_analysis_free(&r);
    return 0;
}
static int unknown(Fixture *f)
{
    CHECK(fixture_file(f, f->root, L"one", 5));
    const wchar_t *root = f->root;
    DsvmAnalysis r;
    CHECK(dsvm_analyze(&root, 1, NULL, &r) == DSVM_DONE);
    CHECK(r.unknown_allocation == 1 && r.unknown_identity == 1 && !r.objects &&
          !r.entries[0].file.allocated_known);
    DsvmLargeQuery q = {0};
    q.allocated = true;
    const DsvmEntry **rows = NULL;
    size_t n;
    CHECK(!dsvm_large(&r, &q, &rows, &n) && !n);
    free(rows);
    dsvm_analysis_free(&r);
    /* A failed metadata call must also keep the validity bit false. */
    DsvmFile file = {0};
    ds_extra(INVALID_HANDLE_VALUE, &file);
    CHECK(!file.allocated_known && !file.change_known);
    DsvmFile id = {0}, other = {0};
    id.identity_known = true;
    id.volume_serial = 11;
    id.file_id[2] = 7;
    other = id;
    CHECK(ds_same_id(&id, &other));
    ++other.volume_serial;
    CHECK(!ds_same_id(&id, &other));
    other = id;
    id.volume_guid = L"volume-one";
    other.volume_guid = L"volume-two";
    CHECK(!ds_same_id(&id, &other));
    other = id;
    other.identity_known = false;
    CHECK(!ds_same_id(&id, &other));
    return 0;
}
static int classifications(Fixture *f)
{
    const wchar_t *names[] = {L"模型.GGuF", L"成本.tar.GZ", L".gitignore", L"README",
                              L"x.oddext",  L"scene.UsDz",  L"model.PTH"};
    const wchar_t *labels[] = {L"ai-model", L"archive",  L"unknown", L"unknown",
                               L"unknown",  L"3d-asset", L"ai-model"};
    wchar_t *paths[7];
    for (size_t i = 0; i < 7; ++i) {
        paths[i] = fixture_file(f, f->root, names[i], 7);
        CHECK(paths[i]);
    }
    DsvmAnalysis r;
    CHECK(run(f->root, false, &r) == DSVM_DONE);
    for (size_t i = 0; i < 7; ++i) {
        DsvmEntry *e = find(&r, paths[i]);
        CHECK(e && !wcscmp(r.format[e->format].name, labels[i]));
    }
    uint64_t bytes = 0, files = 0;
    for (size_t i = 0; i < r.format_count; ++i) {
        bytes += r.format[i].logical;
        files += r.format[i].files;
    }
    CHECK(files == 7 && bytes == 49 && r.usage_count == 1 && r.usage[0].logical == 49);
    DsRules *rules = NULL;
    size_t line = 0;
    BYTE rule_digest[32]={0};CHECK(!ds_rules_load(NULL, &rules, &line,rule_digest));
    DsvmFile dummy = {0};
    dummy.path = L"\\\\?\\Q:\\Fake Windows\\Program Files\\a.dll";
    CHECK(!wcscmp(ds_class(rules, &dummy, true), L"unknown"));
    dummy.path = L"\\\\?\\Q:\\$Recycle.Bin\\s\\a";
    CHECK(!wcscmp(ds_class(rules, &dummy, true), L"recycle-bin"));
    ds_rules_free(rules);
    dsvm_analysis_free(&r);
    return 0;
}
static int rules(Fixture *f, bool bad)
{
    wchar_t *a = fixture_dir(f, f->root, L"目录"), *b = fixture_dir(f, f->root, L"目录X");
    CHECK(a && b);
    wchar_t *p = fixture_file(f, a, L"test.Gz", 1), *q = fixture_file(f, b, L"test.gz", 1);
    CHECK(p && q);
    char bytes[8192], path[4096];
    CHECK(WideCharToMultiByte(CP_UTF8, 0, a + 4, -1, path, sizeof(path), NULL, NULL));
    int n = snprintf(bytes, sizeof(bytes),
                     "on|9|usage|mine|%s\non|3|format|second|gz\non|4|format|first|gz,stuff\n"
                     "on|4|format|loses-tie|gz\noff|9|format|disabled|gz\n%s",
                     path, bad ? "oops\n" : "");
    CHECK(n > 0 && (size_t)n < sizeof(bytes));
    wchar_t *config = content(f, f->root, L"rules", bytes);
    CHECK(config);
    const wchar_t *ranges[] = {a, b};
    DsvmTaskOptions o = {0};
    o.rules_file = config;
    DsvmAnalysis r;
    DsvmPhase state = dsvm_analyze(ranges, 2, &o, &r);
    if (bad)
        CHECK(state == DSVM_ERROR && r.error == ERROR_BAD_FORMAT);
    else {
        CHECK(state == DSVM_DONE);
        DsvmEntry *x = find(&r, p), *y = find(&r, q);
        CHECK(x && y);
        CHECK(!wcscmp(r.usage[x->usage].name, L"mine") && wcscmp(r.usage[y->usage].name, L"mine"));
        CHECK(!wcscmp(r.format[x->format].name, L"first") && x->format == y->format);
    }
    dsvm_analysis_free(&r);
    return 0;
}
static int large(Fixture *f)
{
    uint64_t n = 0;
    const wchar_t *units[] = {L"B", L"KB", L"MB", L"GB", L"TB", L"KiB", L"MiB", L"GiB", L"TiB"};
    for (unsigned i = 0; i < 9; ++i) {
        wchar_t s[16];
        swprintf(s, 16, L"1%ls", units[i]);
        uint64_t want = 1;
        for (unsigned j = 0; j < (i > 4 ? i - 4 : i); ++j)
            want *= i > 4 ? 1024u : 1000u;
        CHECK(dsvm_parse_bytes(s, &n) && n == want);
    }
    CHECK(dsvm_parse_bytes(L"18446744073709551615", &n) && n == UINT64_MAX);
    CHECK(!dsvm_parse_bytes(L"18446744073709551616", &n) &&
          !dsvm_parse_bytes(L"18446744073709551615KiB", &n));
    CHECK(!dsvm_parse_bytes(L"-1", &n) && !dsvm_parse_bytes(L"NaN", &n) && !dsvm_parse_bytes(L"1foo", &n));
    CHECK(fixture_file(f, f->root, L"a.TXT", 0) && fixture_file(f, f->root, L"b.txt", 7) &&
          fixture_file(f, f->root, L"c.txt", 11));
    DsvmAnalysis r;
    CHECK(run(f->root, false, &r) == DSVM_DONE);
    DsvmLargeQuery q = {0};
    q.minimum = 7;
    q.limit = 1;
    q.extension = L".txt";
    q.format = L"document";
    const DsvmEntry **rows = NULL;
    size_t count = 0;
    CHECK(!dsvm_large(&r, &q, &rows, &count) && count == 1 && rows[0]->file.logical_bytes == 11);
    free(rows);
    q.ascending = true;
    CHECK(!dsvm_large(&r, &q, &rows, &count) && count == 1 && rows[0]->file.logical_bytes == 7);
    free(rows);
    q.minimum = 0;
    CHECK(!dsvm_large(&r, &q, &rows, &count) && rows[0]->file.logical_bytes == 0);
    free(rows);
    dsvm_analysis_free(&r);
    return 0;
}
static int reclaim(Fixture *f)
{
    /* Three independent objects with identical bytes, including an unallocated sparse stream. */
    BYTE data[65536] = {0};
    wchar_t *a = fixture_file(f, f->root, L"a", 0), *b = fixture_file(f, f->root, L"b", 0),
            *c = fixture_file(f, f->root, L"c", 0);
    CHECK(a && b && c && write_at(a, data, sizeof(data), 0) && write_at(c, data, sizeof(data), 0));
    HANDLE h = CreateFileW(b, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(h != INVALID_HANDLE_VALUE);
    DWORD got = 0;
    BOOL sparse = DeviceIoControl(h, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &got, NULL);
    LARGE_INTEGER size;
    size.QuadPart = sizeof(data);
    BOOL ok = sparse && SetFilePointerEx(h, size, NULL, FILE_BEGIN) && SetEndOfFile(h);
    CloseHandle(h);
    CHECK(ok);
    DsvmAnalysis r;
    CHECK(run(f->root, true, &r) == DSVM_DONE && r.group_count == 1);
    DsvmGroup *g = &r.groups[0];
    DsvmEntry *x = find(&r, a), *y = find(&r, b), *z = find(&r, c);
    CHECK(x && y && z && g->count == 3 && g->paths == 3 && g->redundant_logical == 2 * sizeof(data));
    CHECK(&r.entries[g->members[0]] == x && y->file.allocated_bytes < x->file.allocated_bytes);
    CHECK(g->reclaim_known == y->file.allocated_bytes + z->file.allocated_bytes && !g->uncertain_objects);
    CHECK(r.progress.compare_read == 4 * sizeof(data));
    dsvm_analysis_free(&r);
    return 0;
}
static void collision(BYTE hash[32])
{
    memset(hash, 0x42, 32);
}
static int duplicate(Fixture *f, const wchar_t *which)
{
    bool empty = !wcscmp(which, L"empty-duplicates"), sample = !wcscmp(which, L"sample-mismatch"),
         collide = !wcscmp(which, L"collision");
    wchar_t *a = fixture_dir(f, f->root, L"a"), *b = fixture_dir(f, f->root, L"b");
    CHECK(a && b);
    wchar_t *x = content(f, a, L"same", empty ? "" : "abc"), *y = content(f, b, L"other", empty ? "" : "abc");
    CHECK(x && y);
    wchar_t *z = content(f, b, L"same", empty ? "extra" : "abd");
    CHECK(z);
    if (sample) {
        CHECK(write_at(x, "x", 1, 32767) && write_at(y, "x", 1, 32767) && write_at(z, "x", 1, 32767));
        /* All three windows agree, but a byte between windows differs. */
        CHECK(write_at(z, "abc", 3, 0) && write_at(z, "z", 1, 6000));
    }
    const wchar_t *root = f->root;
    DsvmTaskOptions o = {0};
    o.deep = true;
    o.duplicates = !collide;
    DsvmAnalysis r;
    CHECK(dsvm_analyze(&root, 1, &o, &r) == DSVM_DONE);
    if (empty) {
        CHECK(r.group_count == 0);
        dsvm_analysis_free(&r);
        o.include_empty = true;
        CHECK(dsvm_analyze(&root, 1, &o, &r) == DSVM_DONE);
    }
    if (collide) {
        DsTask t = {0};
        t.opt = &o;
        t.r = &r;
        CHECK(!ds_duplicates(&t, collision));
    }
    CHECK(r.group_count == 1 && r.groups[0].count == 2 && r.groups[0].paths == 2);
    CHECK(!wcscmp(r.entries[r.groups[0].members[0]].file.path, x) &&
          !wcscmp(r.entries[r.groups[0].members[1]].file.path, y));
    if (sample)
        CHECK(r.progress.sample_read == 3u * 3 * 4096 && r.progress.hash_read == 3u * 32768);
    else if (!empty && !collide) {
        const BYTE sha[] = {0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea, 0x41, 0x41, 0x40,
                            0xde, 0x5d, 0xae, 0x22, 0x23, 0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17,
                            0x7a, 0x9c, 0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad};
        CHECK(!memcmp(sha, r.groups[0].sha256, 32) && r.progress.compare_read == 6);
    }
    dsvm_analysis_free(&r);
    return 0;
}
typedef struct {
    const wchar_t *kind, *victim, *replacement;
    bool done, ok;
    HANDLE lock;
} Change;
static bool change(const DsvmTaskProgress *p, const wchar_t *path, void *ctx)
{
    Change *c = ctx;
    if (!wcscmp(c->kind, L"cancel-hash"))
        return !(p->phase == DSVM_HASHING && p->hash_read > 0);
    if (!wcscmp(c->kind, L"cancel-verify"))
        return !(p->phase == DSVM_VERIFYING && p->compare_read > 0);
    if (c->done || p->phase != DSVM_HASHING || wcscmp(path, c->victim))
        return true;
    c->done = true;
    if (!wcscmp(c->kind, L"vanish"))
        c->ok = DeleteFileW(path) != 0;
    else if (!wcscmp(c->kind, L"replace"))
        c->ok = MoveFileExW(c->replacement, path, MOVEFILE_REPLACE_EXISTING) != 0;
    else if (!wcscmp(c->kind, L"modify")) {
        c->ok = write_at(path, "z", 1, 0);
        HANDLE h = CreateFileW(path, FILE_WRITE_ATTRIBUTES, 0, NULL, OPEN_EXISTING, 0, NULL);
        FILETIME known = {0, 30000000};
        c->ok = c->ok && h != INVALID_HANDLE_VALUE && SetFileTime(h, NULL, NULL, &known);
        if (h != INVALID_HANDLE_VALUE)
            CloseHandle(h);
    } else {
        c->lock = CreateFileW(path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
        c->ok = c->lock != INVALID_HANDLE_VALUE;
    }
    return true;
}
static int unstable(Fixture *f, const wchar_t *kind)
{
    wchar_t *d = fixture_dir(f, f->root, L"scan");
    CHECK(d);
    wchar_t *p = content(f, d, L"a", "abc"), *q = content(f, d, L"b", "abc"),
            *extra = content(f, f->root, L"replacement", "abc");
    CHECK(p && q && extra);
    Change c = {kind, q, extra, false, false, INVALID_HANDLE_VALUE};
    DsvmTaskOptions o = {0};
    o.duplicates = true;
    o.context = &c;
    o.progress = change;
    const wchar_t *root = d;
    DsvmAnalysis r;
    DsvmPhase state = dsvm_analyze(&root, 1, &o, &r);
    if (c.lock != INVALID_HANDLE_VALUE)
        CloseHandle(c.lock);
    if (!wcsncmp(kind, L"cancel-", 7))
        CHECK(state == DSVM_STOPPED && !r.progress.complete);
    else
        CHECK(c.ok && state == DSVM_INCOMPLETE && r.progress.errors > 0);
    CHECK(r.group_count == 0);
    dsvm_analysis_free(&r);
    return 0;
}
int wmain(int argc, wchar_t **argv)
{
    if (argc != 2)
        return 2;
    Fixture f = {0};
    CHECK(fixture_begin(&f));
    const wchar_t *k = argv[1];
    int e;
    if (wcsstr(k, L"allocation") || !wcscmp(k, L"compressed"))
        e = allocation(&f, k);
    else if (!wcscmp(k, L"hardlinks") || !wcscmp(k, L"outside"))
        e = hardlinks(&f, !wcscmp(k, L"outside"));
    else if (!wcscmp(k, L"cross-directory"))
        e = cross_directory(&f);
    else if (!wcscmp(k, L"unknown"))
        e = unknown(&f);
    else if (!wcscmp(k, L"formats"))
        e = classifications(&f);
    else if (!wcscmp(k, L"rules") || !wcscmp(k, L"bad-rules"))
        e = rules(&f, !wcscmp(k, L"bad-rules"));
    else if (!wcscmp(k, L"reclaim-three"))
        e = reclaim(&f);
    else if (!wcscmp(k, L"large"))
        e = large(&f);
    else if (!wcscmp(k, L"sha256") || !wcscmp(k, L"empty-duplicates") || !wcscmp(k, L"collision") ||
             !wcscmp(k, L"sample-mismatch"))
        e = duplicate(&f, k);
    else
        e = unstable(&f, k);
    return fixture_end(&f) ? e : 1;
}
