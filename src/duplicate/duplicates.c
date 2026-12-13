#include "analysis_internal.h"
#include <bcrypt.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

enum { BLOCK = 128 * 1024, SAMPLE = 4096 };
typedef struct {
    size_t index, leader;
    const DsvmFile *file;
    BYTE sample[32], hash[32];
    bool active;
} Candidate;
typedef struct {
    DsTask *task;
    BCRYPT_ALG_HANDLE alg;
    BYTE *left, *right;
    DsTestDigest inject;
} Detector;
static DWORD validate(HANDLE h, const DsvmFile *original)
{
    BY_HANDLE_FILE_INFORMATION i;
    FILE_ID_INFO id;
    if (!GetFileInformationByHandle(h, &i) || !GetFileInformationByHandleEx(h, FileIdInfo, &id, sizeof(id)))
        return GetLastError();
    wchar_t local[512], *name = local;
    DWORD cap = 512, flags = VOLUME_NAME_GUID | FILE_NAME_OPENED;
    DWORD n = GetFinalPathNameByHandleW(h, name, cap, flags);
    if (n >= cap) {
        cap = n + 1;
        name = calloc(cap, sizeof(*name));
        if (!name)
            return ERROR_OUTOFMEMORY;
        n = GetFinalPathNameByHandleW(h, name, cap, flags);
    }
    DWORD err =
        !n         ? GetLastError()
        : n >= cap ? ERROR_INSUFFICIENT_BUFFER
        : !original->volume_guid || wcsncmp(name, original->volume_guid, wcslen(original->volume_guid))
            ? ERROR_FILE_INVALID
            : 0;
    if (name != local)
        free(name);
    if (err)
        return err;
    DsvmFile f = {0};
    f.volume_guid = original->volume_guid;
    f.identity_known = true;
    f.volume_serial = id.VolumeSerialNumber;
    memcpy(f.file_id, id.FileId.Identifier, 16);
    f.logical_bytes = ((uint64_t)i.nFileSizeHigh << 32) | i.nFileSizeLow;
    f.created = i.ftCreationTime;
    f.modified = i.ftLastWriteTime;
    f.links = i.nNumberOfLinks;
    f.attributes = i.dwFileAttributes;
    if (ds_policy(f.attributes) != DSVM_IO || (f.attributes & FILE_ATTRIBUTE_DIRECTORY))
        return ERROR_NOT_SUPPORTED;
    ds_extra(h, &f);
    return ds_same_state(&f, original) ? 0 : ERROR_FILE_INVALID;
}
static DWORD open_checked(const Candidate *c, DWORD access, DsGuard *g)
{
    DWORD e = ds_guard_open(c->file->path, access, false, g);
    if (!e)
        e = validate(g->h, c->file);
    if (e)
        ds_guard_close(g);
    return e;
}
static void exclude(Detector *d, Candidate *c, const wchar_t *why, DWORD e)
{
    c->active = false;
    ds_issue(d->task, c->file->path, why, e);
}
static DWORD block_read(Detector *d, HANDLE h, BYTE *buf, DWORD n, uint64_t *counter, DsvmPhase phase,
                        const wchar_t *path)
{
    if (!ds_tick(d->task, phase, path))
        return ERROR_CANCELLED;
    DWORD got = 0;
    if (!ReadFile(h, buf, n, &got, NULL))
        return GetLastError();
    if (!ds_add(*counter, got, counter))
        return ERROR_ARITHMETIC_OVERFLOW;
    return got == n ? 0 : ERROR_HANDLE_EOF;
}
static DWORD digest(Detector *d, Candidate *c, bool sample)
{
    DsvmTaskProgress *p = &d->task->r->progress;
    DsvmPhase phase = sample ? DSVM_FILTERING : DSVM_HASHING;
    if (!ds_tick(d->task, phase, c->file->path))
        return ERROR_CANCELLED;
    DsGuard g;
    DWORD e = open_checked(c, GENERIC_READ, &g);
    if (e) {
        exclude(d, c, L"open or metadata changed", e);
        return 0;
    }
    BCRYPT_HASH_HANDLE hash = NULL;
    if (BCryptCreateHash(d->alg, &hash, NULL, 0, NULL, 0, 0) < 0)
        e = ERROR_GEN_FAILURE;
    bool crypto_error = e != 0;
    uint64_t size = c->file->logical_bytes, offset = 0;
    uint64_t positions[3] = {0, size / 2 - SAMPLE / 2, size - SAMPLE};
    for (unsigned window = 0; !e && (sample ? window < 3 : offset < size); ++window) {
        DWORD n = sample ? SAMPLE : (size - offset > BLOCK ? BLOCK : (DWORD)(size - offset));
        if (sample) {
            LARGE_INTEGER pos;
            pos.QuadPart = (LONGLONG)positions[window];
            if (!SetFilePointerEx(g.h, pos, NULL, FILE_BEGIN)) {
                e = GetLastError();
                break;
            }
        }
        e = block_read(d, g.h, d->left, n, sample ? &p->sample_read : &p->hash_read, phase, c->file->path);
        if (!e && BCryptHashData(hash, d->left, n, 0) < 0) {
            e = ERROR_GEN_FAILURE;
            crypto_error = true;
        }
        offset += n;
    }
    if (!e && BCryptFinishHash(hash, sample ? c->sample : c->hash, 32, 0) < 0) {
        e = ERROR_GEN_FAILURE;
        crypto_error = true;
    }
    if (!e)
        e = validate(g.h, c->file);
    if (hash)
        BCryptDestroyHash(hash);
    ds_guard_close(&g);
    if (e == ERROR_CANCELLED || e == ERROR_ARITHMETIC_OVERFLOW || crypto_error)
        return e;
    if (e)
        exclude(d, c, L"read or metadata changed", e);
    else if (!sample && d->inject)
        d->inject(c->hash);
    return 0;
}
static int keys(const Candidate *a, const Candidate *b, int stage)
{
    if (a->active != b->active)
        return a->active ? -1 : 1;
    if (a->file->logical_bytes != b->file->logical_bytes)
        return a->file->logical_bytes < b->file->logical_bytes ? -1 : 1;
    int v = stage >= 1 ? memcmp(a->sample, b->sample, 32) : 0;
    if (!v && stage >= 2)
        v = memcmp(a->hash, b->hash, 32);
    return v;
}
static int size_order(const void *a, const void *b)
{
    return keys(a, b, 0);
}
static int sample_order(const void *a, const void *b)
{
    return keys(a, b, 1);
}
static int hash_order(const void *a, const void *b)
{
    int v = keys(a, b, 2);
    return v ? v : wcscmp(((const Candidate *)a)->file->path, ((const Candidate *)b)->file->path);
}
static DWORD pass(Detector *d, Candidate *a, size_t n, bool sample)
{
    if (n)
        qsort(a, n, sizeof(*a), sample ? size_order : sample_order);
    for (size_t i = 0; i < n && a[i].active;) {
        size_t end = i + 1;
        while (end < n && !keys(&a[i], &a[end], sample ? 0 : 1))
            ++end;
        if (end - i == 1)
            a[i].active = false;
        else
            for (size_t j = i; j < end; ++j) {
                if (!ds_tick(d->task, DSVM_FILTERING, a[j].file->path))
                    return ERROR_CANCELLED;
                if (sample && a[j].file->logical_bytes <= 3 * SAMPLE)
                    continue;
                if (!sample)
                    ++d->task->r->progress.candidates;
                DWORD e = digest(d, &a[j], sample);
                if (e)
                    return e;
            }
        i = end;
    }
    return 0;
}
static DWORD compare(Detector *d, Candidate *a, HANDLE stable, Candidate *b, bool *same, bool *digest_checked)
{
    *same = false;
    if (!ds_tick(d->task, DSVM_VERIFYING, b->file->path))
        return ERROR_CANCELLED;
    LARGE_INTEGER zero = {0};
    if (!SetFilePointerEx(stable, zero, NULL, FILE_BEGIN)) {
        exclude(d, a, L"seek representative", GetLastError());
        return 0;
    }
    DsGuard right = {0};
    DWORD e = open_checked(b, GENERIC_READ, &right);
    if (e) {
        exclude(d, b, L"verify candidate", e);
        return 0;
    }
    BCRYPT_HASH_HANDLE checked = NULL;
    if (!*digest_checked && BCryptCreateHash(d->alg, &checked, NULL, 0, NULL, 0, 0) < 0) {
        ds_guard_close(&right);
        return ERROR_GEN_FAILURE;
    }
    bool equal = true;
    uint64_t *bytes = &d->task->r->progress.compare_read;
    for (uint64_t left_bytes = a->file->logical_bytes; left_bytes && !e && equal;) {
        DWORD n = left_bytes > BLOCK ? BLOCK : (DWORD)left_bytes;
        e = block_read(d, stable, d->left, n, bytes, DSVM_VERIFYING, a->file->path);
        Candidate *failed = a;
        if (!e) {
            failed = b;
            e = block_read(d, right.h, d->right, n, bytes, DSVM_VERIFYING, b->file->path);
        }
        if (e && e != ERROR_CANCELLED && e != ERROR_ARITHMETIC_OVERFLOW)
            exclude(d, failed, L"verify read", e);
        if (!e) {
            equal = !memcmp(d->left, d->right, n);
            if (equal && checked && BCryptHashData(checked, d->left, n, 0) < 0)
                e = ERROR_GEN_FAILURE;
        }
        left_bytes -= n;
    }
    if (!e && equal && checked) {
        BYTE hash[32];
        if (BCryptFinishHash(checked, hash, 32, 0) < 0)
            e = ERROR_GEN_FAILURE;
        else {
            if (d->inject)
                d->inject(hash);
            if (memcmp(hash, a->hash, 32))
                exclude(d, a, L"representative digest changed", ERROR_FILE_INVALID);
            else
                *digest_checked = true;
        }
    }
    if (checked)
        BCryptDestroyHash(checked);
    if (!e) {
        DWORD err = validate(stable, a->file);
        if (err)
            exclude(d, a, L"representative changed", err);
        err = validate(right.h, b->file);
        if (err)
            exclude(d, b, L"candidate changed", err);
        *same = equal && a->active && b->active;
    }
    ds_guard_close(&right);
    return e == ERROR_CANCELLED || e == ERROR_ARITHMETIC_OVERFLOW || e == ERROR_GEN_FAILURE ? e : 0;
}
static DWORD publish(Detector *d, Candidate *a, size_t begin, size_t end)
{
    DsTask *t = d->task;
    DsvmAnalysis *r = t->r;
    DsvmGroup g = {0};
    for (size_t k = begin; k < end; ++k) {
        if (!a[k].active || a[k].leader != begin)
            continue;
        if (!ds_tick(t, DSVM_VERIFYING, a[k].file->path)) {
            free(g.members);
            return ERROR_CANCELLED;
        }
        const DsvmEntry *object = &r->entries[a[k].index];
        for (size_t alias = 0; alias < object->paths; ++alias) {
            Candidate path = a[k];
            path.file = &r->entries[a[k].index + alias].file;
            if (!ds_tick(t, DSVM_VERIFYING, path.file->path)) {
                free(g.members);
                return ERROR_CANCELLED;
            }
            DsGuard guard;
            DWORD e = open_checked(&path, 0, &guard);
            if (e) {
                ds_issue(t, path.file->path, L"final path or link changed", e);
                a[k].active = false;
                break;
            }
            ds_guard_close(&guard);
        }
        if (!a[k].active) {
            if (k == begin)
                break;
            continue;
        }
        size_t *m = ds_grow(g.members, g.count, &g.capacity, sizeof(*m));
        if (!m) {
            free(g.members);
            return ERROR_OUTOFMEMORY;
        }
        g.members = m;
        m[g.count++] = a[k].index;
        const DsvmEntry *entry = &r->entries[a[k].index];
        if (!ds_add(g.paths, entry->paths, &g.paths)) {
            free(m);
            return ERROR_ARITHMETIC_OVERFLOW;
        }
        if (k == begin)
            continue;
        if (!ds_add(g.redundant_logical, entry->file.logical_bytes, &g.redundant_logical)) {
            free(m);
            return ERROR_ARITHMETIC_OVERFLOW;
        }
        if (entry->file.allocated_known && entry->file.links && entry->paths == entry->file.links) {
            if (!ds_add(g.reclaim_known, entry->file.allocated_bytes, &g.reclaim_known)) {
                free(m);
                return ERROR_ARITHMETIC_OVERFLOW;
            }
        } else
            ++g.uncertain_objects;
    }
    if (g.count < 2) {
        free(g.members);
        return 0;
    }
    DsvmGroup *p = ds_grow(r->groups, r->group_count, &t->group_cap, sizeof(*p));
    if (!p) {
        free(g.members);
        return ERROR_OUTOFMEMORY;
    }
    memcpy(g.sha256, a[begin].hash, 32);
    r->groups = p;
    p[r->group_count++] = g;
    r->progress.groups = r->group_count;
    return 0;
}
static DWORD verify(Detector *d, Candidate *a, size_t n)
{
    if (n)
        qsort(a, n, sizeof(*a), hash_order);
    for (size_t i = 0; i < n && a[i].active;) {
        size_t end = i + 1;
        while (end < n && !keys(&a[i], &a[end], 2))
            ++end;
        /* One representative per distinct byte sequence within this digest bucket. */
        for (size_t rep = i; rep + 1 < end; ++rep) {
            if (!a[rep].active || a[rep].leader != SIZE_MAX)
                continue;
            a[rep].leader = rep;
            if (!ds_tick(d->task, DSVM_VERIFYING, a[rep].file->path))
                return ERROR_CANCELLED;
            DsGuard guard;
            DWORD e = open_checked(&a[rep], GENERIC_READ, &guard);
            if (e) {
                exclude(d, &a[rep], L"verify representative", e);
                continue;
            }
            bool matched = false, digest_checked = false;
            for (size_t j = rep + 1; j < end && a[rep].active; ++j) {
                if (!a[j].active || a[j].leader != SIZE_MAX)
                    continue;
                bool same = false;
                e = compare(d, &a[rep], guard.h, &a[j], &same, &digest_checked);
                if (e)
                    break;
                if (same) {
                    a[j].leader = rep;
                    matched = true;
                }
            }
            if (!e && matched && a[rep].active)
                e = publish(d, a, rep, end);
            ds_guard_close(&guard);
            if (e)
                return e;
        }
        i = end;
    }
    return 0;
}
DWORD ds_duplicates(DsTask *t, DsTestDigest inject)
{
    DsvmAnalysis *r = t->r;
    Candidate *a = NULL;
    size_t n = 0, cap = 0;
    for (size_t i = 0; i < r->count; ++i) {
        DsvmEntry *entry = &r->entries[i];
        DsvmFile *f = &entry->file;
        if (!ds_tick(t, DSVM_FILTERING, f->path)) {
            free(a);
            return ERROR_CANCELLED;
        }
        if (entry->owner != i || (!f->logical_bytes && !t->opt->include_empty))
            continue;
        if (!f->identity_known || !f->change_known || !entry->consistent) {
            ds_issue(t, f->path, L"unverifiable file identity or state", ERROR_INVALID_DATA);
            continue;
        }
        Candidate *p = ds_grow(a, n, &cap, sizeof(*p));
        if (!p) {
            free(a);
            return ERROR_OUTOFMEMORY;
        }
        a = p;
        a[n] = (Candidate){0};
        a[n].file = f;
        a[n].index = i;
        a[n].leader = SIZE_MAX;
        a[n++].active = true;
    }
    Detector d = {0};
    d.task = t;
    d.inject = inject;
    DWORD e = 0;
    if (n >= 2) {
        d.left = malloc(BLOCK);
        d.right = malloc(BLOCK);
        if (!d.left || !d.right)
            e = ERROR_OUTOFMEMORY;
        if (!e && BCryptOpenAlgorithmProvider(&d.alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0)
            e = ERROR_GEN_FAILURE;
        if (!e)
            e = pass(&d, a, n, true);
        if (!e)
            e = pass(&d, a, n, false);
        if (!e)
            e = verify(&d, a, n);
    }
    if (d.alg)
        BCryptCloseAlgorithmProvider(d.alg, 0);
    free(d.left);
    free(d.right);
    free(a);
    return e;
}
