#ifndef DSVM_ANALYSIS_INTERNAL_H
#define DSVM_ANALYSIS_INTERNAL_H
#include "internal.h"
#include "dsvm/analysis.h"

typedef struct {
    HANDLE h, *pins;
    size_t count;
} DsGuard;
DWORD ds_guard_open_share(const wchar_t *, DWORD, bool, DWORD, bool pin_names, DsGuard *);
DWORD ds_guard_open(const wchar_t *extended_path, DWORD access, bool directory, DsGuard *guard);
void ds_guard_close(DsGuard *);
/* Only the inventory builder may retain the scanner's allocated path.
 * true transfers it to the result, false leaves disposal with the scanner. */
typedef bool (*DsRetainFile)(const DsvmFile *,void *);
DsvmState ds_inventory_scan(const wchar_t *,const DsvmOptions *,DsvmResult *,DsRetainFile);
void ds_extra(HANDLE h, DsvmFile *file);
bool ds_same_id(const DsvmFile *, const DsvmFile *);
bool ds_same_state(const DsvmFile *, const DsvmFile *);
typedef struct DsRules DsRules;
DWORD ds_rules_load(const wchar_t *path, DsRules **out, size_t *bad_line, BYTE digest[32]);
void ds_volume_sample(const wchar_t *root,DsvmVolume *out);
void ds_rules_free(DsRules *);
const wchar_t *ds_class(const DsRules *, const DsvmFile *, bool usage);
bool ds_within(const wchar_t *root, const wchar_t *path, bool fold);
typedef struct {
    DsvmAnalysis *r;
    const DsvmTaskOptions *opt;
    size_t entry_cap, dir_cap, usage_cap, format_cap, group_cap, base;
    const wchar_t *volume_guid;
    size_t volume_cap;
    bool incomplete;
} DsTask;
bool ds_tick(DsTask *, DsvmPhase, const wchar_t *);
void ds_issue(DsTask *, const wchar_t *, const wchar_t *, DWORD);
DWORD ds_object_totals(DsTask *);
DWORD ds_recount(DsvmAnalysis *,const DsvmTaskOptions *,DsRules *);
int ds_db_filename(const wchar_t *,bool,wchar_t **,char **,DsGuard *);
typedef void (*DsTestDigest)(BYTE digest[32]);
/* Internal injection seam for forced digest collisions; production passes NULL. */
DWORD ds_duplicates(DsTask *, DsTestDigest);
#endif
