#ifndef DSVM_FIXTURE_H
#define DSVM_FIXTURE_H
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

typedef struct {
    wchar_t *path;
    bool directory;
} OwnedPath;
typedef struct {
    OwnedPath owned[128];
    size_t count;
    wchar_t *root;
} Fixture;
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s (Win32 %lu)\n", __FILE__, __LINE__, #expr, GetLastError()); \
    return 1; } } while (0)

bool fixture_begin(Fixture *f);
bool fixture_end(Fixture *f);
wchar_t *fixture_dir(Fixture *f, const wchar_t *parent, const wchar_t *name);
wchar_t *fixture_file(Fixture *f, const wchar_t *parent, const wchar_t *name, DWORD bytes);
wchar_t *fixture_link(Fixture *f, const wchar_t *file);
int fixture_console_cancel(Fixture *f, const wchar_t *exe);
bool fixture_junction(const wchar_t *directory, const wchar_t *target);
#endif
