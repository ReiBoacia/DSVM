#include "internal.h"
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

bool ds_add(uint64_t a, uint64_t b, uint64_t *out)
{
    if (a > UINT64_MAX - b) return false;
    *out = a + b;
    return true;
}

bool ds_mul(uint64_t a, uint64_t b, uint64_t *out)
{
    if (a && b > UINT64_MAX / a) return false;
    *out = a * b;
    return true;
}

void *ds_grow(void *old, size_t used, size_t *capacity, size_t width)
{
    if (used < *capacity) return old;
    if (*capacity > SIZE_MAX / 2) return NULL;
    size_t next = *capacity ? *capacity * 2 : 16;
    if (!width || next > SIZE_MAX / width) return NULL;
    void *p = realloc(old, next * width);
    if (p) *capacity = next;
    return p;
}

wchar_t *ds_join(const wchar_t *left, const wchar_t *right)
{
    size_t a = wcslen(left), b = wcslen(right);
    bool slash = a && left[a - 1] != L'\\' && b;
    if (a > SIZE_MAX / sizeof(wchar_t) - 2 ||
        b > SIZE_MAX / sizeof(wchar_t) - 2 - a) return NULL;
    wchar_t *s = malloc((a + (slash ? 1u : 0u) + b + 1) * sizeof(*s));
    if (s) {
        memcpy(s, left, a * sizeof(*s));
        if (slash) s[a++] = L'\\';
        memcpy(s + a, right, (b + 1) * sizeof(*s));
    }
    return s;
}

void dsvm_dispose(DsvmResult *result)
{
    if (!result) return;
    for (size_t i = 0; i < result->count; ++i) free(result->rows[i].path);
    free(result->rows);
    memset(result, 0, sizeof(*result));
}
