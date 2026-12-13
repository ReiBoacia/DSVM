#include "fixture.h"
#include <winioctl.h>
#include <string.h>

static wchar_t *record(Fixture *f, wchar_t *path, bool directory)
{
    f->owned[f->count++] = (OwnedPath){path, directory};
    return path;
}

wchar_t *fixture_dir(Fixture *f, const wchar_t *parent, const wchar_t *name)
{
    if (f->count >= 128) return NULL;
    wchar_t *p = ds_join(parent, name);
    if (!p || !CreateDirectoryW(p, NULL)) { free(p); return NULL; }
    return record(f, p, true);
}

bool fixture_begin(Fixture *f)
{
    wchar_t *base = NULL;
    if (ds_path(FIXTURE_BASE, &base)) return false;
    /* All writes belong to a newly-created private leaf inside the build's
       source test-work directory. Reject substituted or redirected ancestors. */
    for (size_t i = 7; base[i]; ++i) {
        if (base[i] != L'\\') continue;
        base[i] = 0;
        DWORD a = GetFileAttributesW(base);
        base[i] = L'\\';
        if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_REPARSE_POINT)) {
            free(base); return false;
        }
    }
    if (!CreateDirectoryW(base, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
        free(base); return false;
    }
    DWORD a = GetFileAttributesW(base);
    if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY) ||
        (a & FILE_ATTRIBUTE_REPARSE_POINT)) { free(base); return false; }
    FILETIME t;
    GetSystemTimeAsFileTime(&t);
    wchar_t leaf[96];
    swprintf(leaf, 96, L"run-%lu-%08lx%08lx", GetCurrentProcessId(), t.dwHighDateTime, t.dwLowDateTime);
    f->root = fixture_dir(f, base, leaf);
    free(base);
    return f->root != NULL;
}

wchar_t *fixture_file(Fixture *f, const wchar_t *parent, const wchar_t *name, DWORD bytes)
{
    static const char data[256] = {0};
    if (bytes > sizeof(data) || f->count >= 128) return NULL;
    wchar_t *p = ds_join(parent, name);
    if (!p) return NULL;
    HANDLE h = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) { free(p); return NULL; }
    record(f, p, false);
    DWORD n = 0;
    bool ok = WriteFile(h, data, bytes, &n, NULL) && n == bytes;
    CloseHandle(h);
    return ok ? p : NULL;
}

wchar_t *fixture_link(Fixture *f, const wchar_t *file)
{
    if (f->count >= 128) return NULL;
    wchar_t *p = ds_join(f->root, L"second-link");
    if (!p || !CreateHardLinkW(p, file, NULL)) {
        DWORD e = GetLastError();
        free(p); SetLastError(e); return NULL;
    }
    return record(f, p, false);
}

/* Turn the newly-created, empty fixture directory into an NTFS junction. */
bool fixture_junction(const wchar_t *directory, const wchar_t *target)
{
    wchar_t *native = ds_join(L"\\??\\", target + 4);
    if (!native) return false;
    size_t n = wcslen(native) * sizeof(wchar_t);
    if (n > 16000) { free(native); return false; }
    struct {
        DWORD tag;
        WORD size, reserved, sub_offset, sub_length, print_offset, print_length;
        wchar_t names[8100];
    } buffer = {0};
    buffer.tag = IO_REPARSE_TAG_MOUNT_POINT;
    buffer.sub_length = (WORD)n;
    buffer.print_offset = (WORD)(n + 2);
    buffer.size = (WORD)(8 + n + 4);
    memcpy(buffer.names, native, n);
    free(native);
    HANDLE h = CreateFileW(directory, GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD bytes;
    BOOL ok = DeviceIoControl(h, FSCTL_SET_REPARSE_POINT, &buffer, 8u + buffer.size, NULL, 0, &bytes, NULL);
    DWORD e = ok ? 0 : GetLastError();
    CloseHandle(h);
    SetLastError(e);
    return ok != 0;
}

bool fixture_end(Fixture *f)
{
    bool ok = true;
    while (f->count) {
        OwnedPath item = f->owned[--f->count];
        BOOL removed = item.directory ? RemoveDirectoryW(item.path) : DeleteFileW(item.path);
        if (!removed && GetLastError() != ERROR_FILE_NOT_FOUND) {
            fwprintf(stderr, L"Fixture cleanup: %ls (%lu)\n", item.path, GetLastError());
            ok = false;
        }
        free(item.path);
    }
    return ok;
}
