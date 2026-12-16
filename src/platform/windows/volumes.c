#include "internal.h"
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/* The older MinGW SDK lacks DISK_SPACE_INFORMATION. This private layout
   matches fileapi.h and is used only across the documented Kernel32 ABI. */
typedef struct {
    ULONGLONG total, available, pool_unavailable, caller_total, caller_available;
    ULONGLONG caller_pool_unavailable, used, reserved, storage_reserve;
    ULONGLONG committed, pool_available;
    DWORD sectors, bytes_per_sector;
} SpaceInfo;
_Static_assert(sizeof(SpaceInfo) == 96, "DISK_SPACE_INFORMATION ABI");
typedef HRESULT (WINAPI *SpaceQuery)(LPCWSTR, SpaceInfo *);

static void capacity(DsvmVolume *v)
{
    ULARGE_INTEGER available, total, free_bytes;
    if (GetDiskFreeSpaceExW(v->root, &available, &total, &free_bytes)) {
        v->caller_space_known = true;
        v->caller_total = total.QuadPart;
        v->caller_available = available.QuadPart;
        v->free = free_bytes.QuadPart;
    } else {
        v->caller_error = GetLastError();
    }
    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    FARPROC proc = kernel ? GetProcAddress(kernel, "GetDiskSpaceInformationW") : NULL;
    if (!proc) {
        v->space_error = ERROR_PROC_NOT_FOUND;
        return;
    }
    SpaceQuery query;
    _Static_assert(sizeof(query) == sizeof(proc), "Win32 function pointer ABI");
    memcpy(&query, &proc, sizeof(query));
    SpaceInfo info = {0};
    HRESULT hr = query(v->root, &info);
    if (FAILED(hr)) {
        v->space_error = HRESULT_FACILITY(hr) == FACILITY_WIN32 ? HRESULT_CODE(hr) : (DWORD)hr;
        return;
    }
    uint64_t unit = (uint64_t)info.sectors * info.bytes_per_sector;
    uint64_t volume_free;
    if (!unit || !ds_mul(info.total, unit, &v->total) ||
        !ds_mul(info.available, unit, &volume_free) || !ds_mul(info.used, unit, &v->used)) {
        v->space_error = ERROR_ARITHMETIC_OVERFLOW;
        return;
    }
    v->free = volume_free;
    v->volume_space_known = true;
}

DWORD ds_local_root(const wchar_t *root)
{
    /* Reject DOS path aliases (SUBST may hide a junction or UNC path). */
    wchar_t letter[3] = {root[0], L':', 0}, target[1024];
    if (!QueryDosDeviceW(letter, target, 1024)) return GetLastError();
    if (!wcsncmp(target,L"\\??\\",4) || _wcsnicmp(target,L"\\Device\\",8) ||
        !target[8] || wcschr(target+8,L'\\')) return ERROR_NOT_SUPPORTED;
    UINT t = GetDriveTypeW(root);
    if (t == DRIVE_REMOTE) return ERROR_BAD_NETPATH;
    if (t != DRIVE_FIXED && t != DRIVE_REMOVABLE && t != DRIVE_RAMDISK && t != DRIVE_CDROM)
        return ERROR_NOT_READY;
    return ERROR_SUCCESS;
}

static void describe(const wchar_t *root, DsvmVolumeVisitor visit, void *context)
{
    DsvmVolume v = {0};
    v.root[0] = root[0];
    v.root[1] = L':';
    v.root[2] = L'\\';
    v.type = GetDriveTypeW(root);
    if (v.type == DRIVE_REMOTE) return;
    v.info_error = ds_local_root(root);
    if (v.info_error == ERROR_BAD_NETPATH) return;
    if (v.info_error) {
        v.guid_error = v.caller_error = v.space_error = v.info_error;
    } else {
        if (!GetVolumeInformationW(root, v.label, MAX_PATH + 1, NULL, NULL, NULL,
                                   v.filesystem, MAX_PATH + 1)) v.info_error = GetLastError();
        if (!GetVolumeNameForVolumeMountPointW(root, v.guid, 64)) v.guid_error = GetLastError();
        capacity(&v);
        v.accessible = !v.info_error || v.caller_space_known || v.volume_space_known;
        v.known_filesystem = !_wcsicmp(v.filesystem, L"NTFS") ||
                             !_wcsicmp(v.filesystem, L"exFAT") || !_wcsicmp(v.filesystem, L"FAT32");
    }
    visit(&v, context);
}

static void sampled(const DsvmVolume *v,void *out) {*(DsvmVolume *)out=*v;}
void ds_volume_sample(const wchar_t *root,DsvmVolume *out) {describe(root,sampled,out);}
DWORD dsvm_volumes(DsvmVolumeVisitor visit, void *context)
{
    if (!visit) return ERROR_INVALID_PARAMETER;
    wchar_t roots[26 * 4 + 1];
    DWORD n = GetLogicalDriveStringsW((DWORD)(sizeof(roots) / sizeof(*roots)), roots);
    if (!n) return GetLastError();
    if (n >= sizeof(roots) / sizeof(*roots)) return ERROR_INSUFFICIENT_BUFFER;
    DWORD previous=0;
    if (!SetThreadErrorMode(SEM_FAILCRITICALERRORS, &previous)) return GetLastError();
    for (const wchar_t *r = roots; *r; r += wcslen(r) + 1) describe(r, visit, context);
    SetThreadErrorMode(previous, NULL);
    return ERROR_SUCCESS;
}
