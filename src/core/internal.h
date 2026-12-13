#ifndef DSVM_INTERNAL_H
#define DSVM_INTERNAL_H
#include "dsvm/dsvm.h"

bool ds_add(uint64_t a, uint64_t b, uint64_t *out);
bool ds_mul(uint64_t a, uint64_t b, uint64_t *out);
void *ds_grow(void *old, size_t used, size_t *capacity, size_t width);
wchar_t *ds_join(const wchar_t *left, const wchar_t *right);
DWORD ds_local_root(const wchar_t *root);
DWORD ds_path(const wchar_t *input, wchar_t **out);
DsvmReason ds_policy(DWORD attributes);
DWORD ds_analyze(DsvmResult *result);
#endif
