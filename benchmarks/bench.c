#include "fixture.h"
#include "analysis_internal.h"
#include <psapi.h>
#include <string.h>

typedef struct {
    LARGE_INTEGER freq, last, start, stop_request;
    LONGLONG stage[DSVM_ERROR + 1];
    DsvmPhase phase;
    bool cancel_test;
} Clock;
static bool observe(const DsvmTaskProgress *p, const wchar_t *path, void *ctx)
{
    (void)path;
    Clock *c = ctx;
    if (p->phase != c->phase) {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        c->stage[c->phase] += now.QuadPart - c->last.QuadPart;
        c->last = now;
        c->phase = p->phase;
    }
    if (c->cancel_test && p->phase == DSVM_HASHING && p->hash_read) {
        QueryPerformanceCounter(&c->stop_request);
        return false;
    }
    return true;
}
static int measure(const wchar_t *root, unsigned n, unsigned pass, bool cancel)
{
    Clock c = {0};
    c.cancel_test = cancel;
    QueryPerformanceFrequency(&c.freq);
    QueryPerformanceCounter(&c.start);
    c.last = c.start;
    DsvmTaskOptions o = {0};
    o.deep = o.duplicates = true;
    o.progress = observe;
    o.context = &c;
    DsvmAnalysis r;
    DsvmPhase state = dsvm_analyze(&root, 1, &o, &r);
    LARGE_INTEGER end;
    QueryPerformanceCounter(&end);
    double freq = (double)c.freq.QuadPart, elapsed = (double)(end.QuadPart - c.start.QuadPart) / freq;
    PROCESS_MEMORY_COUNTERS mem = {0};
    mem.cb = sizeof(mem);
    bool memory = GetProcessMemoryInfo(GetCurrentProcess(), &mem, sizeof(mem)) != 0;
    bool ok = memory && (cancel ? state == DSVM_STOPPED && c.stop_request.QuadPart
                                : state == DSVM_DONE && r.count == n && r.group_count == n / 100);
    if (cancel)
        wprintf(L"cancel_return_ms=%.3f confirmed=%llu\n",
                1000.0 * (double)(end.QuadPart - c.stop_request.QuadPart) / freq, (uint64_t)r.group_count);
    else
        wprintf(
            L"n=%u pass=%u bytes=%llu scan_s=%.6f classification_s=%.6f duplicates_s=%.6f total_s=%.6f"
            L" scan_files_s=%.1f total_files_s=%.1f peak_working_set=%llu sample=%llu hash=%llu compare=%llu"
            L" groups=%llu confirmed_objects=%llu errors=%llu skips=%llu\n",
            n, pass, r.progress.logical, (double)c.stage[DSVM_SCANNING] / freq,
            (double)c.stage[DSVM_CLASSIFYING] / freq,
            (double)(c.stage[DSVM_FILTERING] + c.stage[DSVM_HASHING] + c.stage[DSVM_VERIFYING]) / freq,
            elapsed, n * freq / (double)c.stage[DSVM_SCANNING], n / elapsed, (uint64_t)mem.PeakWorkingSetSize,
            r.progress.sample_read, r.progress.hash_read, r.progress.compare_read, (uint64_t)r.group_count,
            (uint64_t)r.group_count * 2, r.progress.errors,
            r.progress.skipped_dirs + r.progress.skipped_files);
    fflush(stdout);
    dsvm_analysis_free(&r);
    return ok ? 0 : 1;
}
static wchar_t *filename(const wchar_t *root, unsigned i)
{
    wchar_t leaf[40];
    swprintf(leaf, 40, L"bench-%08u.bin", i);
    return ds_join(root, leaf);
}
int wmain(int argc, wchar_t **argv)
{
    if (argc != 2)
        return 2;
    unsigned n = !wcscmp(argv[1], L"1000")     ? 1000
                 : !wcscmp(argv[1], L"10000")  ? 10000
                 : !wcscmp(argv[1], L"100000") ? 100000
                                               : 0;
    if (!n)
        return 2;
    Fixture f = {0};
    CHECK(fixture_begin(&f));
    FILE_ID_INFO *ids = calloc(n, sizeof(*ids));
    CHECK(ids);
    unsigned made = 0;
    int status = 0;
    for (unsigned i = 0; i < n && !status; ++i) {
        wchar_t *p = filename(f.root, i);
        HANDLE h = p ? CreateFileW(p, GENERIC_WRITE | FILE_READ_ATTRIBUTES, 0, NULL, CREATE_NEW,
                                   FILE_ATTRIBUTE_NORMAL, NULL)
                     : INVALID_HANDLE_VALUE;
        free(p);
        if (h == INVALID_HANDLE_VALUE) {
            status = 1;
            break;
        }
        unsigned seed = i % 100 == 1 ? i - 1 : i;
        BYTE bytes[16384] = {0};
        memcpy(bytes, &seed, sizeof(seed));
        DWORD size = i % 100 == 2 || i % 100 == 3 ? 16384 : 64, written = 0;
        if (GetFileInformationByHandleEx(h, FileIdInfo, &ids[i], sizeof(ids[i])))
            ++made;
        else
            status = 1;
        if (!WriteFile(h, bytes, size, &written, NULL) || written != size)
            status = 1;
        CloseHandle(h);
    }
    if (!status)
        status = measure(f.root, n, 1, false);
    if (!status && n == 1000)
        status = measure(f.root, n, 2, false);
    if (!status && n == 1000)
        status = measure(f.root, n, 3, true);
    for (unsigned i = 0; i < made; ++i) {
        wchar_t *p = filename(f.root, i);
        DsGuard g = {0};
        FILE_ID_INFO found;
        DWORD e = p ? ds_guard_open(p, DELETE, false, &g) : ERROR_OUTOFMEMORY;
        if (!e && GetFileInformationByHandleEx(g.h, FileIdInfo, &found, sizeof(found)) &&
            !memcmp(&found, &ids[i], sizeof(found))) {
            FILE_DISPOSITION_INFO disposition = {TRUE};
            if (!SetFileInformationByHandle(g.h, FileDispositionInfo, &disposition, sizeof(disposition)))
                status = 1;
        } else
            status = 1;
        ds_guard_close(&g);
        free(p);
    }
    free(ids);
    return fixture_end(&f) ? status : 1;
}
