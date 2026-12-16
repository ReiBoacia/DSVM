#ifndef DSVM_H
#define DSVM_H

#include <windows.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* All sizes are bytes. Strings are UTF-16. Callback arguments are borrowed
   only until the callback returns. No callback runs on a separate thread. */
typedef struct {
    wchar_t root[4], label[MAX_PATH + 1], filesystem[MAX_PATH + 1], guid[64];
    UINT type;
    bool accessible, known_filesystem, volume_space_known, caller_space_known;
    uint64_t total, free, used, caller_total, caller_available;
    DWORD info_error, guid_error, space_error, caller_error;
} DsvmVolume;

typedef void (*DsvmVolumeVisitor)(const DsvmVolume *, void *);
/* Returns an enumeration-level Win32 error or ERROR_SUCCESS.
   Individual volume query failures are delivered in the record. */
DWORD dsvm_volumes(DsvmVolumeVisitor visit, void *context);

typedef enum { DSVM_RUNNING, DSVM_COMPLETE, DSVM_PARTIAL, DSVM_CANCELLED, DSVM_FAILED } DsvmState;
typedef enum { DSVM_IO, DSVM_REPARSE, DSVM_PLACEHOLDER, DSVM_EXCLUDED } DsvmReason;

typedef struct {
    DsvmState state;
    uint64_t files, directories, logical_bytes, skipped_files, skipped_dirs, errors;
} DsvmProgress;

typedef struct {
    const wchar_t *path, *name, *extension, *directory;
    DWORD attributes;
    FILETIME created, modified;
    uint64_t logical_bytes;
    bool identity_known, allocated_known;
    uint64_t volume_serial, allocated_bytes;
    BYTE file_id[16];
    DWORD links;
    bool change_known;
    LONGLONG change_time;
    size_t directory_index;
    const wchar_t *volume_guid; /* Available on multi-range analysis records. */
} DsvmFile;

typedef struct {
    void *context;
    bool collect_identity;
    /* Return false to cancel. Called before processing entries and once at termination.
       The return value of the terminal notification is ignored. */
    bool (*progress)(const DsvmProgress *, const wchar_t *path, void *);
    void (*file)(const DsvmFile *, void *);
    /* code is a Win32 error for IO, zero for policy skips. */
    void (*issue)(const wchar_t *path, bool directory, DsvmReason, DWORD code, void *);
    bool collect_allocation;
    /* Optional policy filter before descending or opening an enumerated entry. */
    bool (*include_entry)(const wchar_t *path, const wchar_t *name, DWORD attributes, void *);
    bool parallel_metadata; /* Internal inventory batching, callbacks remain serialized. */
} DsvmOptions;

typedef struct {
    wchar_t *path;
    size_t parent; /* SIZE_MAX for root. Parent precedes children. */
    uint64_t direct_bytes, tree_bytes;
    FILETIME modified,created;
    DWORD attributes;
    FILE_ID_INFO identity;
    bool identified;
} DsvmDirectory;

typedef struct {
    DsvmProgress progress;
    DWORD fatal_error;
    DsvmDirectory *rows;
    size_t count;
} DsvmResult;

/* Synchronous scan. Supply fresh output (or dispose the previous result first).
   NULL options select defaults. Result owns its directory rows even on failure. */
DsvmState dsvm_scan(const wchar_t *target, const DsvmOptions *options, DsvmResult *out);
void dsvm_dispose(DsvmResult *result);
/* On success, *order is a malloc-owned array of borrowed row pointers.
   Sorting never changes row indices or parent links. Free with free(). */
DWORD dsvm_rank(const DsvmResult *result, const DsvmDirectory ***order);
#endif
