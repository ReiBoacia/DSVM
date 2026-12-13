#ifndef DSVM_CLEANUP_H
#define DSVM_CLEANUP_H
#include "dsvm.h"

enum { CU_SYSTEM=1, CU_APPLICATIONS=2, CU_ALL=3 };
typedef enum { CU_FOUND, CU_NOT_FOUND, CU_EMPTY, CU_RUNNING, CU_IN_USE, CU_DENIED, CU_PARTIAL,
               CU_UNSUPPORTED, CU_UNKNOWN, CU_ERROR } CuStatus;
typedef enum { CU_NO, CU_YES, CU_UNCERTAIN } CuObservation;
typedef enum { CU_WINDOWS, CU_EDGE, CU_CHROME, CU_FIREFOX, CU_USER_RULE, CU_GROUPS } CuGroup;
typedef struct {
    const wchar_t *id, *name, *name_zh, *purpose, *purpose_zh;
    const wchar_t *impact, *impact_zh, *target, *match, *exclude, *process;
    unsigned version, category, risk, provider, kind;
    CuGroup group;
    bool enabled;
} CuRule;
typedef struct {
    uint64_t files, logical, allocated, unknown;
    bool incomplete;
} CuTotals;
typedef struct {
    size_t id;
    CuRule rule;
    wchar_t *path;
    CuTotals totals;
    CuStatus status;
    CuObservation running;
    DWORD error;
    FILETIME detected, modified;
    uint64_t protected_entries, unrecognized;
    bool target_exists;
} CuCandidate;
typedef struct {
    CuCandidate *items;
    size_t count;
    void *internal;
    DWORD error;
    size_t error_line;
    bool partial, cancelled;
} CuResult;
typedef struct {
    unsigned categories;
    const wchar_t *rules_file;
    bool (*progress)(size_t candidates, uint64_t files, void *context);
    void *context;
} CuOptions;
DWORD cu_detect(const CuOptions *options, CuResult *result);
void cu_dispose(CuResult *result);
/* Deduplicate independently within each requested projection. CU_GROUPS includes all groups. */
DWORD cu_summary(const CuResult *, unsigned categories, CuGroup group, CuTotals *);
const wchar_t *cu_status_name(CuStatus status);
const wchar_t *cu_category_name(unsigned category);
const wchar_t *cu_group_name(CuGroup group);
const wchar_t *cu_management_uri(const CuRule *rule);
#endif
