#ifndef DSVM_CLEANUP_PRIVATE_H
#define DSVM_CLEANUP_PRIVATE_H
#include "dsvm/cleanup.h"
#include "analysis_internal.h"
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

enum { USER_TEMP, WINDOWS_DIR, LOCAL_DATA, ROOT_COUNT, EDGE_PROFILE, CHROME_PROFILE, FIREFOX_LOCAL, CUSTOM };
enum { TEMP_FILE, THUMBNAIL, SHADER, UPDATE_PACKAGE, DELIVERY, WEB_CACHE, CODE_CACHE, GPU_CACHE, FIREFOX_ENTRY, USER_CACHE };
typedef struct {
    size_t row;
    wchar_t *path;
    DsvmFile file;
    FILE_ID_INFO parent;
    wchar_t volume[52];
} CuHit;
typedef struct {
    WCHAR *config;
    wchar_t **protected_roots;
    size_t protected_count;
    CuRule *custom;
    size_t custom_count, custom_cap, row_cap, hit_cap, hit_count;
    CuHit *hits;
    size_t *ends;
    uint64_t seen;
    const CuOptions *options;
    CuResult *out;
    wchar_t *roots[ROOT_COUNT];
    CuObservation apps[4];
} CuTask;
DWORD cu_detect_at(const CuOptions *,CuResult *,const wchar_t *const roots[ROOT_COUNT],const CuObservation apps[4]);
extern const CuRule cu_builtin[];
extern const size_t cu_builtin_count;
DWORD cu_load(CuTask *, const wchar_t *, size_t *);
bool cu_safe_relative(const wchar_t *);
bool cu_sensitive(const wchar_t *);
DWORD cu_roots(CuTask *);
void cu_processes(CuTask *);
CuObservation cu_app(CuTask *, const CuRule *);
DWORD cu_custom_path(const CuTask *, const CuRule *, wchar_t **);
void cu_provide(CuTask *, const CuRule *);
void cu_target(CuTask *,const CuRule *,const wchar_t *,DWORD);
bool cu_continue(CuTask *);
DWORD cu_group(CuTask *);
CuCandidate *cu_row(CuTask *,const CuRule *,const wchar_t *);
CuStatus cu_error_status(DWORD);
bool cu_match(const CuRule *,const wchar_t *relative,const wchar_t *name,bool directory);
#endif
