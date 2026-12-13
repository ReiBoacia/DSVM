#include "console.h"
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

typedef enum { SPACE, CLASSIFY, LARGE, DUPLICATES } Command;
typedef struct {
    Command command;
    const wchar_t **roots;
    size_t count;
    DsvmTaskOptions options;
    DsvmLargeQuery query;
    bool usage, links;
} Args;
static const wchar_t *const phases[] = {L"idle",      L"scanning", L"classifying", L"filtering", L"hashing",
                                        L"verifying", L"complete", L"partial",     L"cancelled", L"failed"};
static bool observer(const DsvmTaskProgress *p, const wchar_t *path, void *ctx)
{
    (void)path;
    ULONGLONG *last = ctx, now = GetTickCount64();
    DWORD mode;
    if (now - *last >= 1000 && GetConsoleMode(GetStdHandle(STD_ERROR_HANDLE), &mode)) {
        print(STD_ERROR_HANDLE,
              L"phase=%ls files=%llu logical=%llu allocation_known=%llu candidates=%llu groups=%llu\n",
              phases[p->phase], p->files, p->logical, p->allocation_known, p->candidates, p->groups);
        *last = now;
    }
    return !cli_stopped();
}
static void issue(const wchar_t *p, const wchar_t *op, DWORD e, void *ctx)
{
    (void)ctx;
    if (e)
        diagnostic(p, op, e);
    else
        print(STD_ERROR_HANDLE, L"skip=%ls\t%ls\n", op, p);
}
static bool parse(Args *a, int argc, wchar_t **argv)
{
    a->command = !wcscmp(argv[1], L"scan")       ? SPACE
                 : !wcscmp(argv[1], L"classify") ? CLASSIFY
                 : !wcscmp(argv[1], L"large")    ? LARGE
                                                 : DUPLICATES;
    a->options.duplicates = a->command == DUPLICATES;
    a->options.deep = a->command == DUPLICATES || a->command == LARGE;
    a->query.minimum = 100u * 1024 * 1024;
    a->query.limit = 20;
    for (int i = 2; i < argc; ++i) {
        const wchar_t *k = argv[i];
        if (!*k)
            return false;
        if (wcsncmp(k, L"--", 2)) {
            a->roots[a->count++] = k;
            continue;
        }
        if (!wcscmp(k, L"--deep")) {
            a->options.deep = true;
            continue;
        }
        if (!wcscmp(k, L"--include-empty") && a->command == DUPLICATES) {
            a->options.include_empty = true;
            continue;
        }
        if (!wcscmp(k, L"--links") && a->command == SPACE) {
            a->options.deep = a->links = true;
            continue;
        }
        if (++i == argc || !*argv[i] || !wcsncmp(argv[i], L"--", 2))
            return false;
        const wchar_t *v = argv[i];
        if (!wcscmp(k, L"--rules"))
            a->options.rules_file = v;
        else if (!wcscmp(k, L"--top") && (a->command == SPACE || a->command == LARGE)) {
            if (!positive_size(v, &a->query.limit))
                return false;
        } else if (!wcscmp(k, L"--by") && a->command == CLASSIFY) {
            a->usage = !wcscmp(v, L"usage");
            if (!a->usage && wcscmp(v, L"format"))
                return false;
        } else if (a->command != LARGE)
            return false;
        else if (!wcscmp(k, L"--min-size")) {
            if (!dsvm_parse_bytes(v, &a->query.minimum))
                return false;
        } else if (!wcscmp(k, L"--metric")) {
            a->query.allocated = !wcscmp(v, L"allocated");
            if (!a->query.allocated && wcscmp(v, L"logical"))
                return false;
        } else if (!wcscmp(k, L"--order")) {
            a->query.ascending = !wcscmp(v, L"asc");
            if (!a->query.ascending && wcscmp(v, L"desc"))
                return false;
        } else if (!wcscmp(k, L"--usage"))
            a->query.usage = v;
        else if (!wcscmp(k, L"--format"))
            a->query.format = v;
        else if (!wcscmp(k, L"--ext"))
            a->query.extension = v;
        else
            return false;
    }
    return a->count != 0;
}
static void hex(const BYTE *src, size_t n, wchar_t *out)
{
    const wchar_t *alphabet = L"0123456789abcdef";
    for (size_t i = 0; i < n; ++i) {
        *out++ = alphabet[src[i] >> 4];
        *out++ = alphabet[src[i] & 15];
    }
    *out = 0;
}
static void entry(const DsvmAnalysis *r, const DsvmEntry *a)
{
    const DsvmFile *f = &a->file;
    wchar_t alloc[32] = L"unknown", id[33] = L"unknown", stamp[48] = L"unknown";
    SYSTEMTIME s;
    if (f->allocated_known)
        swprintf(alloc, 32, L"%llu", f->allocated_bytes);
    if (f->identity_known)
        hex(f->file_id, 16, id);
    if (FileTimeToSystemTime(&f->modified, &s))
        swprintf(stamp, 48, L"%04u-%02u-%02uT%02u:%02u:%02u.%03uZ", s.wYear, s.wMonth, s.wDay, s.wHour,
                 s.wMinute, s.wSecond, s.wMilliseconds);
    print(STD_OUTPUT_HANDLE,
          L"file\tlogical=%llu\tallocated=%ls\tusage=%ls\tformat=%ls\tvolume=%lc:\tguid=%ls\tserial=%llu\tid="
          L"%ls"
          L"\tlinks=%lu\tseen_paths=%llu\tmodified=%ls\tpath=%ls\n",
          f->logical_bytes, alloc, r->usage[a->usage].name, r->format[a->format].name, f->path[4],
          f->volume_guid, f->volume_serial, id, f->links, (uint64_t)r->entries[a->owner].paths, stamp,
          f->path);
}
static int directory_order(const void *aa, const void *bb)
{
    const DsvmAnalysisDir *a = *(const DsvmAnalysisDir *const *)aa, *b = *(const DsvmAnalysisDir *const *)bb;
    if (a->directory.tree_bytes != b->directory.tree_bytes)
        return a->directory.tree_bytes > b->directory.tree_bytes ? -1 : 1;
    return wcscmp(a->directory.path, b->directory.path);
}
static bool keep_going(void *context)
{
    (void)context;
    return !cli_stopped();
}
static DWORD output(const Args *a, const DsvmAnalysis *r)
{
    if (a->command == CLASSIFY) {
        const DsvmCategory *c = a->usage ? r->usage : r->format;
        size_t n = a->usage ? r->usage_count : r->format_count;
        for (size_t i = 0; i < n && !cli_stopped(); ++i)
            print(STD_OUTPUT_HANDLE, L"category=%ls\tfiles=%llu\tlogical=%llu\n", c[i].name, c[i].files,
                  c[i].logical);
    } else if (a->command == LARGE) {
        const DsvmEntry **rows = NULL;
        size_t n = 0;
        DWORD e = dsvm_large(r, &a->query, &rows, &n);
        if (e)
            return e;
        for (size_t i = 0; i < n && !cli_stopped(); ++i)
            entry(r, rows[i]);
        free(rows);
    } else if (a->command == SPACE) {
        const DsvmAnalysisDir **rows = calloc(r->dir_count, sizeof(*rows));
        if (!rows && r->dir_count)
            return ERROR_OUTOFMEMORY;
        for (size_t i = 0; i < r->dir_count; ++i)
            rows[i] = &r->dirs[i];
        if (r->dir_count)
            qsort(rows, r->dir_count, sizeof(*rows), directory_order);
        for (size_t i = 0; i < r->dir_count && i < a->query.limit && !cli_stopped(); ++i)
            print(STD_OUTPUT_HANDLE,
                  L"directory\tpath_tree=%llu\tpath_direct=%llu\tpath_allocated_known=%llu\tunknown_"
                  L"allocation=%llu\tknown_unique_logical=%llu\tknown_unique_allocated=%llu\tpath=%ls\n",
                  rows[i]->directory.tree_bytes, rows[i]->directory.direct_bytes, rows[i]->path_allocated,
                  rows[i]->unknown_allocation, rows[i]->unique_logical, rows[i]->unique_allocated,
                  rows[i]->directory.path);
        free(rows);
        if (a->links)
            for (size_t i = 0; i < r->count && !cli_stopped(); ++i)
                if (r->entries[i].file.links > 1)
                    entry(r, &r->entries[i]);
    } else {
        print(STD_OUTPUT_HANDLE,
              L"estimate=keep_first_ordinal_path; exclude_unobserved_links_and_unknown_allocation; "
              L"shared_extents_unknown; default_stream_only\n");
        for (size_t i = 0; i < r->group_count && !cli_stopped(); ++i) {
            const DsvmGroup *g = &r->groups[i];
            wchar_t hash[65];
            hex(g->sha256, 32, hash);
            print(STD_OUTPUT_HANDLE,
                  L"group=%llu\tverified=bytes\tlogical=%llu\tsha256=%ls\tobjects=%llu\tpaths=%llu"
                  L"\tredundant_logical=%llu\testimated_reclaim_known=%llu\tuncertain_objects=%llu\n",
                  (uint64_t)i + 1, r->entries[g->members[0]].file.logical_bytes, hash, (uint64_t)g->count,
                  g->paths, g->redundant_logical, g->reclaim_known, g->uncertain_objects);
            for (size_t k = 0; k < g->count && !cli_stopped(); ++k) {
                size_t start = g->members[k];
                for (size_t j = 0; j < r->entries[start].paths && !cli_stopped(); ++j)
                    entry(r, &r->entries[start + j]);
            }
        }
    }
    return cli_stopped() ? ERROR_CANCELLED : 0;
}
int analysis_cli(int argc, wchar_t **argv)
{
    Args a = {0};
    a.roots = calloc((size_t)argc, sizeof(*a.roots));
    if (!a.roots)
        return 1;
    if (!parse(&a, argc, argv)) {
        free(a.roots);
        return 2;
    }
    a.query.keep_going = keep_going;
    ULONGLONG tick = GetTickCount64();
    a.options.context = &tick;
    a.options.progress = observer;
    a.options.issue = issue;
    DsvmAnalysis r;
    DsvmPhase phase = dsvm_analyze(a.roots, a.count, &a.options, &r);
    free(a.roots);
    DsvmTaskProgress *p = &r.progress;
    print(STD_OUTPUT_HANDLE,
          L"state=%ls complete=%u files=%llu directories=%llu logical_bytes=%llu allocation_known=%llu"
          L" path_allocated_known=%llu unknown_allocation=%llu unknown_identity=%llu objects_known=%llu "
          L"unique_logical_known=%llu unique_allocated_known=%llu"
          L" skipped_files=%llu skipped_dirs=%llu errors=%llu candidates=%llu sample_read=%llu "
          L"hash_read=%llu compare_read=%llu groups=%llu unattributed_bytes=unknown\n",
          phases[phase], (unsigned)p->complete, p->files, (uint64_t)r.dir_count, p->logical,
          p->allocation_known, r.path_allocated, r.unknown_allocation, r.unknown_identity, r.objects,
          r.unique_logical, r.unique_allocated, p->skipped_files, p->skipped_dirs, p->errors, p->candidates,
          p->sample_read, p->hash_read, p->compare_read, p->groups);
    DWORD e = 0;
    if (phase == DSVM_DONE || phase == DSVM_INCOMPLETE ||
        (phase == DSVM_STOPPED && a.command == DUPLICATES && r.group_count))
        e = output(&a, &r);
    if (e || phase == DSVM_ERROR)
        diagnostic(L"", L"analysis", e ? e : r.error);
    dsvm_analysis_free(&r);
    if (e == ERROR_CANCELLED)
        return 130;
    return e || phase == DSVM_ERROR ? 1 : phase == DSVM_STOPPED ? 130 : phase == DSVM_INCOMPLETE ? 3 : 0;
}
