#include "analysis_internal.h"
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

bool ds_tick(DsTask *t, DsvmPhase phase, const wchar_t *path)
{
    if (t->r->error || t->r->progress.phase == DSVM_STOPPED)
        return false;
    t->r->progress.phase = phase;
    if (t->opt->progress && !t->opt->progress(&t->r->progress, path, t->opt->context)) {
        t->r->progress.phase = DSVM_STOPPED;
        return false;
    }
    return true;
}
void ds_issue(DsTask *t, const wchar_t *p, const wchar_t *op, DWORD e)
{
    if (e) {
        t->incomplete = true;
        if (!ds_add(t->r->progress.errors, 1, &t->r->progress.errors))
            t->r->error = ERROR_ARITHMETIC_OVERFLOW;
    }
    if (t->opt->issue)
        t->opt->issue(p, op, e, t->opt->context);
}
static bool scanning(const DsvmProgress *p, const wchar_t *path, void *ctx)
{
    DsTask *task = ctx;
    if (!ds_add(task->base, p->directories, &task->r->progress.directories)) {
        task->r->error = ERROR_ARITHMETIC_OVERFLOW;
        return false;
    }
    return p->state != DSVM_RUNNING || ds_tick(ctx, DSVM_SCANNING, path);
}
static void missed(const wchar_t *path, bool dir, DsvmReason why, DWORD e, void *ctx)
{
    DsTask *t = ctx;
    uint64_t *n = dir ? &t->r->progress.skipped_dirs : &t->r->progress.skipped_files;
    if (!ds_add(*n, 1, n))
        t->r->error = ERROR_ARITHMETIC_OVERFLOW;
    ds_issue(t, path,
             why == DSVM_EXCLUDED      ? L"excluded"
             : why == DSVM_REPARSE       ? L"reparse"
             : why == DSVM_PLACEHOLDER ? L"placeholder"
                                       : L"scan",
             e);
}
static bool collect(const DsvmFile *f, void *ctx)
{
    DsTask *t = ctx;
    DsvmAnalysis *r = t->r;
    DsvmEntry *a = ds_grow(r->entries, r->count, &t->entry_cap, sizeof(*a));
    if (!a) {
        r->error = ERROR_OUTOFMEMORY;
        return false;
    }
    r->entries = a;
    const wchar_t *path = f->path;
    DsvmEntry *entry = &a[r->count++];
    *entry = (DsvmEntry){0};
    entry->file = *f;
    entry->file.volume_guid = t->volume_guid;
    entry->file.path = path;
    entry->file.name = wcsrchr(path, L'\\') + 1;
    entry->file.extension = *f->extension ? entry->file.name + (f->extension - f->name) : L"";
    entry->file.directory = NULL;
    entry->directory = t->base + f->directory_index;
    r->progress.files = r->count;
    if (!ds_add(r->progress.logical, f->logical_bytes, &r->progress.logical))
        r->error = ERROR_ARITHMETIC_OVERFLOW;
    if (f->allocated_known) {
        ++r->progress.allocation_known;
        if (!ds_add(r->path_allocated, f->allocated_bytes, &r->path_allocated))
            r->error = ERROR_ARITHMETIC_OVERFLOW;
    } else
        ++r->unknown_allocation;
    if (!f->identity_known)
        ++r->unknown_identity;
    return true;
}
typedef struct {
    wchar_t *path, *key;
    bool covered;
} Scope;
static DWORD scope_key(Scope *s)
{
    DsGuard g;
    DWORD e = ds_guard_open(s->path, 0, true, &g);
    if (e)
        return e;
    DWORD n = GetFinalPathNameByHandleW(g.h, NULL, 0, VOLUME_NAME_GUID);
    if (!n)
        e = GetLastError();
    else if (!(s->key = calloc(n, sizeof(*s->key))))
        e = ERROR_OUTOFMEMORY;
    else {
        DWORD k = GetFinalPathNameByHandleW(g.h, s->key, n, VOLUME_NAME_GUID);
        if (!k || k >= n)
            e = k ? ERROR_INSUFFICIENT_BUFFER : GetLastError();
    }
    ds_guard_close(&g);
    return e;
}
static DWORD select_volume(DsTask *t, const wchar_t *key)
{
    const wchar_t *end = wcschr(key + 4, L'\\');
    if (!end || wcsncmp(key, L"\\\\?\\Volume{", 11))
        return ERROR_INVALID_NAME;
    size_t n = (size_t)(end - key) + 1;
    DsvmAnalysis *r = t->r;
    for (size_t i = 0; i < r->volume_count; ++i) {
        if (wcslen(r->volumes[i]) == n && !wcsncmp(key, r->volumes[i], n)) {
            t->volume_guid = r->volumes[i];
            return 0;
        }
    }
    wchar_t **p = ds_grow(r->volumes, r->volume_count, &t->volume_cap, sizeof(*p));
    if (!p)
        return ERROR_OUTOFMEMORY;
    r->volumes = p;
    wchar_t *copy = calloc(n + 1, sizeof(*copy));
    if (!copy)
        return ERROR_OUTOFMEMORY;
    memcpy(copy, key, n * sizeof(*copy));
    p[r->volume_count++] = copy;
    t->volume_guid = copy;
    return 0;
}
static bool direct_file(const wchar_t *path,const wchar_t *name,DWORD attr,void *ctx)
{
    (void)path;(void)name;(void)ctx;
    return !(attr&FILE_ATTRIBUTE_DIRECTORY);
}
static DWORD scan_one(DsTask *t, const wchar_t *path)
{
    DsvmAnalysis *r = t->r;
    DsvmOptions o = {0};
    o.context = t;
    o.progress = scanning;
    if(t->opt->direct_only)o.include_entry=direct_file;
    o.issue = missed;
    o.parallel_metadata = t->opt->parallel_metadata;
    o.collect_identity = o.collect_allocation = t->opt->deep || t->opt->duplicates;
    t->base = r->dir_count;
    DsvmResult part;
    DsvmState state = ds_inventory_scan(path, &o, &part, collect);
    for (size_t i = 0; i < part.count; ++i) {
        DsvmAnalysisDir *p = ds_grow(r->dirs, r->dir_count, &t->dir_cap, sizeof(*p));
        if (!p) {
            r->error = ERROR_OUTOFMEMORY;
            break;
        }
        r->dirs = p;
        DsvmAnalysisDir *d = &p[r->dir_count++];
        *d = (DsvmAnalysisDir){0};
        d->directory = part.rows[i];
        part.rows[i].path = NULL;
        if (d->directory.parent != SIZE_MAX)
            d->directory.parent += t->base;
    }
    DWORD e = part.fatal_error;
    dsvm_dispose(&part);
    if (r->error)
        return r->error;
    if (state == DSVM_CANCELLED)
        return ERROR_CANCELLED;
    return e;
}
static int identity_order(const void *aa, const void *bb)
{
    const DsvmFile *a = &((const DsvmEntry *)aa)->file, *b = &((const DsvmEntry *)bb)->file;
    if (a->identity_known != b->identity_known)
        return a->identity_known ? -1 : 1;
    if (a->volume_guid != b->volume_guid) {
        int volume = wcscmp(a->volume_guid, b->volume_guid);
        if (volume)
            return volume;
    }
    if (a->volume_serial != b->volume_serial)
        return a->volume_serial < b->volume_serial ? -1 : 1;
    int c = memcmp(a->file_id, b->file_id, 16);
    return c ? c : wcscmp(a->path, b->path);
}
DWORD ds_object_totals(DsTask *t)
{
    DsvmAnalysis *r = t->r;
    if (r->count)
        qsort(r->entries, r->count, sizeof(*r->entries), identity_order);
    for (size_t i = 0; i < r->count;) {
        DsvmEntry *a = &r->entries[i];
        if (!ds_tick(t, DSVM_CLASSIFYING, a->file.path))
            return ERROR_CANCELLED;
        size_t j = i + 1;
        while (j < r->count && ds_same_id(&a->file, &r->entries[j].file))
            ++j;
        a->consistent = true;
        a->paths = j - i;
        for (size_t k = i; k < j; ++k) {
            DsvmEntry *entry = &r->entries[k];
            DsvmAnalysisDir *dir = &r->dirs[entry->directory];
            if (entry->file.allocated_known) {
                if (!ds_add(dir->path_allocated, entry->file.allocated_bytes, &dir->path_allocated))
                    return ERROR_ARITHMETIC_OVERFLOW;
            } else
                ++dir->unknown_allocation;
            r->entries[k].owner = i;
            if (k != i && !ds_same_state(&a->file, &r->entries[k].file))
                a->consistent = false;
        }
        if (a->file.links && a->paths > a->file.links)
            a->consistent = false;
        if (!a->consistent)
            ds_issue(t, a->file.path, L"inconsistent identity observations", ERROR_FILE_INVALID);
        if (a->file.identity_known && a->consistent) {
            ++r->objects;
            DsvmAnalysisDir *d = &r->dirs[a->directory];
            if (!ds_add(r->unique_logical, a->file.logical_bytes, &r->unique_logical) ||
                !ds_add(d->unique_logical, a->file.logical_bytes, &d->unique_logical))
                return ERROR_ARITHMETIC_OVERFLOW;
            if (a->file.allocated_known &&
                (!ds_add(r->unique_allocated, a->file.allocated_bytes, &r->unique_allocated) ||
                 !ds_add(d->unique_allocated, a->file.allocated_bytes, &d->unique_allocated)))
                return ERROR_ARITHMETIC_OVERFLOW;
        }
        i = j;
    }
    for (size_t i = r->dir_count; i; --i) {
        DsvmAnalysisDir *d = &r->dirs[i - 1];
        if (d->directory.parent == SIZE_MAX)
            continue;
        DsvmAnalysisDir *p = &r->dirs[d->directory.parent];
        if (!ds_add(p->path_allocated, d->path_allocated, &p->path_allocated) ||
            !ds_add(p->unknown_allocation, d->unknown_allocation, &p->unknown_allocation) ||
            !ds_add(p->unique_logical, d->unique_logical, &p->unique_logical) ||
            !ds_add(p->unique_allocated, d->unique_allocated, &p->unique_allocated))
            return ERROR_ARITHMETIC_OVERFLOW;
    }
    return 0;
}
static DWORD category(DsvmCategory **list, size_t *count, size_t *cap, const wchar_t *name, uint64_t bytes,
                      size_t *index)
{
    size_t i = 0;
    while (i < *count && wcscmp((*list)[i].name, name))
        ++i;
    if (i == *count) {
        DsvmCategory *p = ds_grow(*list, i, cap, sizeof(*p));
        if (!p)
            return ERROR_OUTOFMEMORY;
        *list = p;
        wchar_t *copy = ds_join(name, L"");
        if (!copy)
            return ERROR_OUTOFMEMORY;
        p[i] = (DsvmCategory){copy, 0, 0, 0};
        ++*count;
    }
    DsvmCategory *c = &(*list)[i];
    ++c->files;
    *index = i;
    return ds_add(c->logical, bytes, &c->logical) ? 0 : ERROR_ARITHMETIC_OVERFLOW;
}
static DWORD complete_inventory(DsTask *,DsRules *,bool);
static DWORD analyze(DsTask *t, const wchar_t *const *roots, size_t count, Scope *s, DsRules *rules)
{
    DsvmAnalysis *r = t->r;
    DWORD last = ERROR_PATH_NOT_FOUND;
    r->roots=calloc(count,sizeof(*r->roots));if(!r->roots)return ERROR_OUTOFMEMORY;
    r->scope_resolved=true;
    for (size_t i = 0; i < count; ++i) {
        if (!ds_tick(t, DSVM_SCANNING, roots[i] ? roots[i] : L""))
            return ERROR_CANCELLED;
        DWORD e = ds_path(roots[i], &s[i].path);
        if (!e)
            e = scope_key(&s[i]);
        if (e) {
            if (e == ERROR_OUTOFMEMORY)
                return e;
            r->scope_resolved=false;
            missed(roots[i] ? roots[i] : L"", true, DSVM_IO, e, t);
            free(s[i].key);
            s[i].key = NULL;
            last = e;
        }
    }
    for (size_t i = 0; i < count; ++i) {
        if (!s[i].key)
            continue;
        for (size_t j = 0; j < count; ++j) {
            if (j == i || !s[j].key || !ds_within(s[j].key, s[i].key, false))
                continue;
            if (wcscmp(s[i].key, s[j].key) || j < i) {
                s[i].covered = true;
                break;
            }
        }
        if (!s[i].covered) {
            DWORD e = select_volume(t, s[i].key);
            if (e)
                return e;
            struct DsvmHistoryRoot *root=&r->roots[r->root_count++];
            root->key=_wcsdup(s[i].key);root->path=_wcsdup(s[i].path);
            if(!root->key||!root->path)return ERROR_OUTOFMEMORY;
            wchar_t drive[]={s[i].path[4],L':',L'\\',0};
            ds_volume_sample(drive,&root->volume);
            if(_wcsicmp(root->volume.guid,t->volume_guid) ||
               (t->opt->accept_root && !t->opt->accept_root(i,root->volume.guid,t->opt->context))) {
                r->scope_resolved=false;return ERROR_MEDIA_CHANGED;
            }
            e = scan_one(t, s[i].path);
            if (e == ERROR_OUTOFMEMORY || e == ERROR_CANCELLED || e == ERROR_ARITHMETIC_OVERFLOW || r->error)
                return e;
            if (e) {
                last = e;
                t->incomplete = true;
            }
        }
    }
    if (!r->dir_count)
        return last;
    return complete_inventory(t,rules,false);
}
DWORD ds_recount(DsvmAnalysis *r,const DsvmTaskOptions *opt,DsRules *rules)
{
    DsTask current={0},*t=&current;t->r=r;t->opt=opt;
    return complete_inventory(t,rules,true);
}
static DWORD complete_inventory(DsTask *t,DsRules *rules,bool recompute)
{
    DsvmAnalysis *r=t->r;
    if(recompute){
        r->progress.directories=r->dir_count;r->progress.files=r->count;
    }
    for (size_t i = 0; i < r->count; ++i) {
        DsvmEntry *a = &r->entries[i];
        if(recompute){
            DsvmDirectory *d=&r->dirs[a->directory].directory;
            if(!ds_add(d->direct_bytes,a->file.logical_bytes,&d->direct_bytes) ||
               !ds_add(r->progress.logical,a->file.logical_bytes,&r->progress.logical))return ERROR_ARITHMETIC_OVERFLOW;
            if(a->file.allocated_known){
                if(!ds_add(r->path_allocated,a->file.allocated_bytes,&r->path_allocated))return ERROR_ARITHMETIC_OVERFLOW;
                r->progress.allocation_known++;
            }else r->unknown_allocation++;
        }
        a->file.directory = r->dirs[a->directory].directory.path;
        if (!ds_tick(t, DSVM_CLASSIFYING, a->file.path))
            return ERROR_CANCELLED;
        DWORD e = category(&r->usage, &r->usage_count, &t->usage_cap, ds_class(rules, &a->file, true),
                           a->file.logical_bytes, &a->usage);
        if (!e)
            e = category(&r->format, &r->format_count, &t->format_cap, ds_class(rules, &a->file, false),
                         a->file.logical_bytes, &a->format);
        if (e)
            return e;
    }
    if(recompute)for(size_t i=r->dir_count;i;i--){
        DsvmDirectory *d=&r->dirs[i-1].directory;
        if(!ds_add(d->tree_bytes,d->direct_bytes,&d->tree_bytes))return ERROR_ARITHMETIC_OVERFLOW;
        if(d->parent!=SIZE_MAX){
            uint64_t *v=&r->dirs[d->parent].directory.tree_bytes;
            if(!ds_add(*v,d->tree_bytes,v))return ERROR_ARITHMETIC_OVERFLOW;
        }
    }
    DWORD e = ds_object_totals(t);
    if(t->incomplete && !e && recompute)return ERROR_FILE_INVALID;
    if (!e && t->opt->duplicates)
        e = ds_duplicates(t, NULL);
    return e;
}
DsvmPhase dsvm_analyze(const wchar_t *const *roots, size_t count, const DsvmTaskOptions *options,
                       DsvmAnalysis *r)
{
    if (!r)
        return DSVM_ERROR;
    memset(r, 0, sizeof(*r));
    DsvmTaskOptions defaults = {0};
    DsTask t = {0};
    t.opt = options ? options : &defaults;
    t.r = r;
    GetSystemTimeAsFileTime(&r->started);r->deep=t.opt->deep||t.opt->duplicates;r->duplicates=t.opt->duplicates;
    DsRules *rules = NULL;
    Scope *s = NULL;
    size_t line = 0;
    DWORD e = !count || !roots ? ERROR_INVALID_PARAMETER : 0;
    if (!e && !(s = calloc(count, sizeof(*s))))
        e = ERROR_OUTOFMEMORY;
    if (!e)
        e = ds_rules_load(t.opt->rules_file, &rules, &line,r->rule_digest);
    if (e && t.opt->rules_file) {
        wchar_t msg[80];
        swprintf(msg, 80, L"classification rules, line %zu", line);
        ds_issue(&t, t.opt->rules_file, msg, e);
    }
    if (!e)
        e = analyze(&t, roots, count, s, rules);
    if (s)
        for (size_t i = 0; i < count; ++i) {
            free(s[i].key);
            free(s[i].path);
        }
    free(s);
    ds_rules_free(rules);
    if (r->error)
        e = r->error;
    r->error = e;
    r->progress.phase = e == ERROR_CANCELLED ? DSVM_STOPPED
                        : e                  ? DSVM_ERROR
                        : t.incomplete       ? DSVM_INCOMPLETE
                                             : DSVM_DONE;
    GetSystemTimeAsFileTime(&r->finished);
    r->progress.complete = r->progress.phase == DSVM_DONE;
    if (t.opt->progress)
        t.opt->progress(&r->progress, L"", t.opt->context);
    return r->progress.phase;
}
void dsvm_analysis_free(DsvmAnalysis *r)
{
    if (!r)
        return;
    for (size_t i = 0; i < r->count; ++i)
        free((void *)r->entries[i].file.path);
    for (size_t i = 0; i < r->dir_count; ++i)
        free(r->dirs[i].directory.path);
    for (size_t i = 0; i < r->usage_count; ++i)
        free(r->usage[i].name);
    for (size_t i = 0; i < r->format_count; ++i)
        free(r->format[i].name);
    for (size_t i = 0; i < r->group_count; ++i)
        free(r->groups[i].members);
    for (size_t i = 0; i < r->volume_count; ++i)
        free(r->volumes[i]);
    for(size_t i=0;i<r->root_count;i++){free(r->roots[i].key);free(r->roots[i].path);}
    free(r->roots);
    free(r->volumes);
    free(r->entries);
    free(r->dirs);
    free(r->usage);
    free(r->format);
    free(r->groups);
    memset(r, 0, sizeof(*r));
}
