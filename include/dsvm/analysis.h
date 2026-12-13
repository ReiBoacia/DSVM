#ifndef DSVM_ANALYSIS_H
#define DSVM_ANALYSIS_H
#include "dsvm.h"

typedef enum {
    DSVM_IDLE,
    DSVM_SCANNING,
    DSVM_CLASSIFYING,
    DSVM_FILTERING,
    DSVM_HASHING,
    DSVM_VERIFYING,
    DSVM_DONE,
    DSVM_INCOMPLETE,
    DSVM_STOPPED,
    DSVM_ERROR
} DsvmPhase;
typedef struct {
    DsvmPhase phase;
    uint64_t files, logical, allocation_known, candidates, sample_read, hash_read, compare_read;
    uint64_t groups, errors, skipped_files, skipped_dirs;
    bool complete;
    uint64_t reused;
    uint64_t directories; /* Includes entered roots across all scopes. */
} DsvmTaskProgress;

typedef struct {
    bool deep, duplicates, include_empty;
    const wchar_t *rules_file; /* Optional explicit UTF-8 rule book. */
    void *context;
    bool (*progress)(const DsvmTaskProgress *, const wchar_t *, void *);
    void (*issue)(const wchar_t *, const wchar_t *operation, DWORD, void *);
    /* Optional final identity check on a resolved root, before traversal. */
    bool (*accept_root)(size_t index,const wchar_t *volume_guid,void *context);
    bool direct_only; /* Internal dirty directory rescan, excludes child directories. */
    bool parallel_metadata; /* Opt in to bounded handle queries. */
} DsvmTaskOptions;

typedef struct {
    DsvmFile file;
    size_t directory, usage, format;
    size_t owner, paths; /* owner is first path index in the identity range; paths is set on owner. */
    bool consistent;
} DsvmEntry;
typedef struct {
    DsvmDirectory directory;
    uint64_t path_allocated, unknown_allocation;
    uint64_t unique_logical, unique_allocated; /* Subtree totals charged to one owning path. */
} DsvmAnalysisDir;
typedef struct {
    wchar_t *name;
    uint64_t files, logical;
    uint64_t charged; /* GUI summary only. Consistent object owners, known allocation. */
} DsvmCategory;
typedef struct {
    BYTE sha256[32];
    size_t *members, count, capacity; /* Owner indices, first member is hypothetical keeper. */
    uint64_t paths, redundant_logical, reclaim_known, uncertain_objects;
} DsvmGroup;
typedef struct {
    unsigned requested,actual,state,reason;
    uint64_t examined,reused,elapsed_ms,journal_ms,write_ms,load_ms,full_at,incremental_at;
    DWORD system_error;
    uint64_t metadata_ms; /* Full traversal or dirty subtree verification. */
} IxReport;
typedef struct {
    IxReport index;
    DsvmTaskProgress progress;
    FILETIME started,finished;
    bool deep,duplicates,scope_resolved;
    BYTE rule_digest[32];
    struct DsvmHistoryRoot {wchar_t *path,*key; DsvmVolume volume;} *roots;
    size_t root_count;
    DWORD error;
    wchar_t **volumes;
    size_t volume_count;
    DsvmEntry *entries;
    size_t count;
    DsvmAnalysisDir *dirs;
    size_t dir_count;
    DsvmCategory *usage, *format;
    size_t usage_count, format_count;
    uint64_t path_allocated, unique_logical, unique_allocated, unknown_identity, unknown_allocation, objects;
    DsvmGroup *groups;
    size_t group_count;
} DsvmAnalysis;

/* Runs synchronously on the caller's thread. Output owns all returned data.
   Deep mode never reads content unless duplicates is explicitly requested.
   A callback may cancel by returning false. Dispose all terminal results. */
DsvmPhase dsvm_analyze(const wchar_t *const *roots, size_t count, const DsvmTaskOptions *options,
                       DsvmAnalysis *result);
void dsvm_analysis_free(DsvmAnalysis *result);
typedef struct {
    uint64_t minimum;
    bool allocated, ascending;
    size_t limit; /* zero = all */
    const wchar_t *usage, *format, *extension;
    bool (*keep_going)(void *);
    void *context;
} DsvmLargeQuery;
/* Returned array of borrowed entry pointers is owned by caller (free). */
DWORD dsvm_large(const DsvmAnalysis *, const DsvmLargeQuery *, const DsvmEntry ***rows, size_t *count);
bool dsvm_parse_bytes(const wchar_t *text, uint64_t *bytes);
#endif
