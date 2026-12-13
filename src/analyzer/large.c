#include "analysis_internal.h"
#include <stdlib.h>
#include <wchar.h>

bool dsvm_parse_bytes(const wchar_t *s, uint64_t *bytes)
{
    if (!s || !bytes || *s < L'0' || *s > L'9')
        return false;
    uint64_t value = 0;
    while (*s >= L'0' && *s <= L'9') {
        if (!ds_mul(value, 10, &value) || !ds_add(value, (unsigned)(*s - L'0'), &value))
            return false;
        ++s;
    }
    static const wchar_t *const units[] = {L"B", L"KB", L"MB", L"GB", L"TB", L"KiB", L"MiB", L"GiB", L"TiB"};
    if (!*s) {
        *bytes = value;
        return true;
    }
    for (unsigned i = 0; i < 9; ++i)
        if (!_wcsicmp(s, units[i])) {
            unsigned power = i > 4 ? i - 4 : i;
            while (power--)
                if (!ds_mul(value, i > 4 ? 1024 : 1000, &value))
                    return false;
            *bytes = value;
            return true;
        }
    return false;
}
typedef struct {
    const DsvmEntry *row;
    uint64_t key;
} Match;
static int order(const void *aa, const void *bb)
{
    const Match *a = aa, *b = bb;
    if (a->key != b->key)
        return a->key < b->key ? -1 : 1;
    return wcscmp(a->row->file.path, b->row->file.path);
}
DWORD dsvm_large(const DsvmAnalysis *r, const DsvmLargeQuery *q, const DsvmEntry ***out, size_t *count)
{
    if (!r || !q || !out || !count)
        return ERROR_INVALID_PARAMETER;
    *out = NULL;
    *count = 0;
    if (r->progress.phase != DSVM_DONE && r->progress.phase != DSVM_INCOMPLETE)
        return ERROR_INVALID_DATA;
    Match *list = NULL;
    size_t n = 0, cap = 0;
    for (size_t i = 0; i < r->count; ++i) {
        if (q->keep_going && !q->keep_going(q->context)) {
            free(list);
            return ERROR_CANCELLED;
        }
        const DsvmEntry *a = &r->entries[i];
        const DsvmFile *f = &a->file;
        if (q->allocated && !f->allocated_known)
            continue;
        uint64_t size = q->allocated ? f->allocated_bytes : f->logical_bytes;
        if (size < q->minimum || (q->usage && _wcsicmp(q->usage, r->usage[a->usage].name)) ||
            (q->format && _wcsicmp(q->format, r->format[a->format].name)) ||
            (q->extension && _wcsicmp(q->extension + (*q->extension == L'.'), f->extension)))
            continue;
        Match *p = ds_grow(list, n, &cap, sizeof(*p));
        if (!p) {
            free(list);
            return ERROR_OUTOFMEMORY;
        }
        list = p;
        list[n++] = (Match){a, q->ascending ? size : UINT64_MAX - size};
    }
    if (n) {
        qsort(list, n, sizeof(*list), order);
        if (q->keep_going && !q->keep_going(q->context)) {
            free(list);
            return ERROR_CANCELLED;
        }
        if (q->limit && n > q->limit)
            n = q->limit;
        *out = calloc(n, sizeof(**out));
        if (!*out) {
            free(list);
            return ERROR_OUTOFMEMORY;
        }
        for (size_t i = 0; i < n; ++i)
            (*out)[i] = list[i].row;
    }
    free(list);
    *count = n;
    return 0;
}
