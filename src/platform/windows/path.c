#include "internal.h"
#include <wchar.h>
#include <stdlib.h>
#include <string.h>

static bool drive_path(const wchar_t *s)
{
    return ((s[0] >= L'a' && s[0] <= L'z') || (s[0] >= L'A' && s[0] <= L'Z')) &&
           s[1] == L':' && s[2] == L'\\';
}

DWORD ds_path(const wchar_t *input, wchar_t **out)
{
    *out = NULL;
    if (!input || !*input) return ERROR_INVALID_PARAMETER;
    wchar_t *copy = ds_join(input, L"");
    if (!copy) return ERROR_OUTOFMEMORY;
    for (wchar_t *p = copy; *p; ++p) if (*p == L'/') *p = L'\\';
    bool extended = !wcsncmp(copy, L"\\\\?\\", 4);
    const wchar_t *s = extended ? copy + 4 : copy;
    DWORD error = ERROR_INVALID_NAME;
    wchar_t *full = NULL;
    if ((extended && !drive_path(s)) || !wcsncmp(s, L"\\\\", 2) ||
        wcspbrk(s, L"*?<>|\"") || wcschr(s + (s[0] && s[1] == L':' ? 2 : 0), L':')) goto done;
    if (extended) {
        /* Literal extended paths cannot contain relative path components. */
        for (const wchar_t *p = s + 3; *p;) {
            size_t len = wcscspn(p, L"\\");
            if (!len || (len == 1 && *p == L'.') ||
                (len == 2 && p[0] == L'.' && p[1] == L'.')) goto done;
            p += len;
            if (*p) ++p;
        }
        full = ds_join(s, L"");
        if (!full) { error = ERROR_OUTOFMEMORY; goto done; }
    } else {
        DWORD n = GetFullPathNameW(s, 0, NULL, NULL);
        if (!n) { error = GetLastError(); goto done; }
        if (n < 4) goto done;
        if (n > 32767) { error = ERROR_FILENAME_EXCED_RANGE; goto done; }
        full = malloc((size_t)n * sizeof(*full));
        if (!full) { error = ERROR_OUTOFMEMORY; goto done; }
        DWORD written = GetFullPathNameW(s, n, full, NULL);
        if (!written || written >= n) {
            error = written ? ERROR_INSUFFICIENT_BUFFER : GetLastError();
            goto done;
        }
    }
    size_t len = wcslen(full);
    if (len < 3 || !drive_path(full)) goto done;
    while (len > 3 && full[len - 1] == L'\\') full[--len] = 0;
    if (len + 5 > 32767) { error = ERROR_FILENAME_EXCED_RANGE; goto done; }
    if(ds_protected_path(full)){error=ERROR_ACCESS_DENIED;goto done;}
    wchar_t root[4] = {full[0], L':', L'\\', 0};
    error = ds_local_root(root);
    if (error) goto done;
    *out = ds_join(L"\\\\?\\", full);
    if (!*out) error = ERROR_OUTOFMEMORY;
done:
    free(full);
    free(copy);
    return error;
}

DsvmReason ds_policy(DWORD attributes)
{
    /* FILE_ATTRIBUTE_RECALL_ON_OPEN / RECALL_ON_DATA_ACCESS. */
    if (attributes & (FILE_ATTRIBUTE_OFFLINE | 0x00040000u | 0x00400000u))
        return DSVM_PLACEHOLDER;
    if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) return DSVM_REPARSE;
    return DSVM_IO;
}
