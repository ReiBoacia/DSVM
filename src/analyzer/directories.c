#include "internal.h"
#include <stdlib.h>
#include <wchar.h>

DWORD ds_analyze(DsvmResult *r)
{
    for (size_t i = 0; i < r->count; ++i) r->rows[i].tree_bytes = r->rows[i].direct_bytes;
    for (size_t i = r->count; i > 1; --i) {
        DsvmDirectory *child = &r->rows[i - 1];
        DsvmDirectory *parent = &r->rows[child->parent];
        if (!ds_add(parent->tree_bytes, child->tree_bytes, &parent->tree_bytes))
            return ERROR_ARITHMETIC_OVERFLOW;
    }
    return ERROR_SUCCESS;
}

static int by_size(const void *a, const void *b)
{
    const DsvmDirectory *x = *(const DsvmDirectory *const *)a;
    const DsvmDirectory *y = *(const DsvmDirectory *const *)b;
    if (x->tree_bytes != y->tree_bytes) return x->tree_bytes > y->tree_bytes ? -1 : 1;
    return wcscmp(x->path, y->path);
}

DWORD dsvm_rank(const DsvmResult *r, const DsvmDirectory ***order)
{
    if (!order) return ERROR_INVALID_PARAMETER;
    *order = NULL;
    if (!r || (r->count && !r->rows)) return ERROR_INVALID_PARAMETER;
    if (!r->count) return ERROR_SUCCESS;
    if (r->count > SIZE_MAX / sizeof(**order)) return ERROR_ARITHMETIC_OVERFLOW;
    const DsvmDirectory **p = malloc(r->count * sizeof(*p));
    if (!p) return ERROR_OUTOFMEMORY;
    for (size_t i = 0; i < r->count; ++i) p[i] = &r->rows[i];
    qsort(p, r->count, sizeof(*p), by_size);
    *order = p;
    return ERROR_SUCCESS;
}
