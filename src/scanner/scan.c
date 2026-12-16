#include "analysis_internal.h"
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef struct {
    HANDLE guard, find;
    WIN32_FIND_DATAW entry;
    size_t row;
    bool ready;
} Frame;

typedef struct {
    wchar_t *path;
    DsvmFile file;
    DsvmReason why;
    DWORD code;
} Pending;
enum { BATCH_SIZE=128, HELPERS=5 };
typedef struct {
    PTP_WORK work;
    LONG count;
    volatile LONG cursor;
    Pending slots[BATCH_SIZE];
} Batch;
typedef struct {
    Batch *batch;
    const DsvmOptions *options;
    DsvmResult *result;
    DsRetainFile retain;
    bool protected_volume;
    Frame *frames;
    size_t depth, frame_capacity, row_capacity;
} Scan;

static void fail(Scan *s, DWORD code)
{
    s->result->fatal_error = code;
    s->result->progress.state = DSVM_FAILED;
}

static void issue(Scan *s, const wchar_t *path, bool dir, DsvmReason why, DWORD code)
{
    DsvmProgress *p = &s->result->progress;
    uint64_t *n = dir ? &p->skipped_dirs : &p->skipped_files;
    if (!ds_add(*n, 1, n) || (code && !ds_add(p->errors, 1, &p->errors))) {
        fail(s, ERROR_ARITHMETIC_OVERFLOW);
    }
    if (s->options->issue) s->options->issue(why==DSVM_EXCLUDED?L"":path, dir, why, code, s->options->context);
}

static bool proceed(Scan *s, const wchar_t *path)
{
    if (s->options->progress &&
        !s->options->progress(&s->result->progress, path, s->options->context)) {
        s->result->progress.state = DSVM_CANCELLED;
        return false;
    }
    return true;
}

/* Attribute-only opens inspect components but may allow a second open for deletion.
   Request list access as well when sharing must constrain a later open. */
static DWORD guard_directory(const wchar_t *path, bool list, bool restricted, HANDLE *guard, DsvmReason *why)
{
    DWORD attr = GetFileAttributesW(path);
    if (attr == INVALID_FILE_ATTRIBUTES) return GetLastError();
    *why = ds_policy(attr);
    if (*why != DSVM_IO) return ERROR_NOT_SUPPORTED;
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) return ERROR_DIRECTORY;
    HANDLE h = CreateFileW(path, FILE_READ_ATTRIBUTES | (list ? FILE_LIST_DIRECTORY : 0),
                           FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT |
                           FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_NO_RECALL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError();
    BY_HANDLE_FILE_INFORMATION info;
    DWORD e = ERROR_SUCCESS;
    if (!GetFileInformationByHandle(h, &info)) e = GetLastError();
    else if ((*why = ds_policy(info.dwFileAttributes)) != DSVM_IO) e = ERROR_NOT_SUPPORTED;
    else if (!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) e = ERROR_DIRECTORY;
    if (!e && restricted && !ds_ordinary_ancestor(h,path)) {
        *why=DSVM_EXCLUDED;e=ERROR_ACCESS_DENIED;
    }
    if (e) CloseHandle(h);
    else *guard = h;
    return e;
}

static void pop(Scan *s)
{
    Frame *f = &s->frames[--s->depth];
    if (f->find != INVALID_HANDLE_VALUE) FindClose(f->find);
    CloseHandle(f->guard);
}

/* On success, ownership of path moves into the result row. */
static DWORD enter(Scan *s, wchar_t *path, size_t parent, DsvmReason *why)
{
    Frame f = {0};
    DWORD e = guard_directory(path, true, s->protected_volume, &f.guard, why);
    if (e) return e;
    f.find = INVALID_HANDLE_VALUE;
    wchar_t *pattern = ds_join(path, L"*");
    if (!pattern) { e = ERROR_OUTOFMEMORY; goto bad; }
    f.find = FindFirstFileExW(pattern, FindExInfoBasic, &f.entry,
                              FindExSearchNameMatch, NULL, 0);
    e = f.find == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    free(pattern);
    if (e && e != ERROR_FILE_NOT_FOUND && e != ERROR_NO_MORE_FILES) goto bad;
    f.ready = f.find != INVALID_HANDLE_VALUE;
    Frame *frames = ds_grow(s->frames, s->depth, &s->frame_capacity, sizeof(*frames));
    if (!frames) { e = ERROR_OUTOFMEMORY; goto bad; }
    s->frames = frames;
    DsvmResult *r = s->result;
    DsvmDirectory *rows = ds_grow(r->rows, r->count, &s->row_capacity, sizeof(*rows));
    if (!rows) { e = ERROR_OUTOFMEMORY; goto bad; }
    r->rows = rows;
    f.row = r->count++;
    rows[f.row] = (DsvmDirectory){0};
    rows[f.row].path = path;
    rows[f.row].parent = parent;
    DsvmDirectory *row=rows+f.row;
    GetFileTime(f.guard,&row->created,NULL,&row->modified);
    if(s->options->collect_identity){
        BY_HANDLE_FILE_INFORMATION info={0};
        row->identified=GetFileInformationByHandleEx(f.guard,FileIdInfo,&row->identity,sizeof(row->identity)) &&
            GetFileInformationByHandle(f.guard,&info);
        if(row->identified)row->attributes=info.dwFileAttributes;
    }
    r->progress.directories = (uint64_t)r->count;
    frames[s->depth++] = f;
    return ERROR_SUCCESS;
bad:
    if (f.find != INVALID_HANDLE_VALUE) FindClose(f.find);
    CloseHandle(f.guard);
    return e;
}

static DWORD inspect(const Scan *s, const wchar_t *path, DsvmReason *why, DsvmFile *out)
{
    HANDLE h = CreateFileW(path, FILE_READ_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_OPEN_NO_RECALL, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError();
    if (s->protected_volume && !ds_single_name(h)) {
        CloseHandle(h);*why=DSVM_EXCLUDED;return ERROR_ACCESS_DENIED;
    }
    BY_HANDLE_FILE_INFORMATION i;
    if (!GetFileInformationByHandle(h, &i)) {
        DWORD e = GetLastError();
        CloseHandle(h);
        return e;
    }
    DsvmFile file = {0};
    file.attributes = i.dwFileAttributes;
    *why = ds_policy(file.attributes);
    if (*why != DSVM_IO || (file.attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        CloseHandle(h);
        return ERROR_FILE_INVALID;
    }
    if (s->options->collect_identity) {
        FILE_ID_INFO id;
        if (GetFileInformationByHandleEx(h, FileIdInfo, &id, sizeof(id))) {
            static const BYTE zero[16] = {0};
            file.identity_known = memcmp(id.FileId.Identifier, zero, sizeof(zero)) != 0;
            file.volume_serial = id.VolumeSerialNumber;
            memcpy(file.file_id, id.FileId.Identifier, sizeof(file.file_id));
        }
    }
    file.links = i.nNumberOfLinks;
    if (s->options->collect_allocation) ds_extra(h, &file);
    CloseHandle(h);
    file.created = i.ftCreationTime;
    file.modified = i.ftLastWriteTime;
    file.logical_bytes = ((uint64_t)i.nFileSizeHigh << 32) | i.nFileSizeLow;
    *out = file;
    return ERROR_SUCCESS;
}

/* Only the traversal thread touches result storage or invokes callbacks. */
static DWORD accept_file(Scan *s, size_t row, const wchar_t *path, const wchar_t *name,
                         DsvmFile file, bool *retained)
{
    if (s->protected_volume && s->options->include_entry &&
        !s->options->include_entry(path,name,file.attributes,s->options->context)) return 0;
    file.directory_index = row;
    DsvmDirectory *dir = &s->result->rows[row];
    DsvmProgress *p = &s->result->progress;
    file.path = path;
    file.name = name;
    const wchar_t *dot = wcsrchr(name, L'.');
    file.extension = dot && dot != name ? dot + 1 : L"";
    file.directory = dir->path;
    uint64_t total, direct;
    if (!ds_add(p->logical_bytes, file.logical_bytes, &total) ||
        !ds_add(dir->direct_bytes, file.logical_bytes, &direct) || p->files == UINT64_MAX)
        return ERROR_ARITHMETIC_OVERFLOW;
    dir->direct_bytes = direct;
    p->logical_bytes = total;
    ++p->files;
    if (s->retain) *retained = s->retain(&file, s->options->context);
    else if (s->options->file) s->options->file(&file, s->options->context);
    return ERROR_SUCCESS;
}

static void CALLBACK inspect_batch(PTP_CALLBACK_INSTANCE instance, void *ctx, PTP_WORK work)
{
    (void)instance; (void)work;
    Scan *s = ctx;
    Batch *b = s->batch;
    for (;;) {
        LONG i = InterlockedIncrement(&b->cursor) - 1;
        if (i >= b->count) break;
        Pending *p = &b->slots[i];
        p->code = inspect(s, p->path, &p->why, &p->file);
    }
}

/* Flush before crossing a directory boundary. The original frame and all
   guards stay pinned until the last handle closes. Never queue the full tree. */
static void flush_files(Scan *s, size_t row)
{
    Batch *b = s->batch;
    if (!b || !b->count) return;
    if (s->result->progress.state == DSVM_RUNNING) {
        b->cursor = 0;
        for (int i = 0; i < HELPERS && b->count >= 8; ++i) SubmitThreadpoolWork(b->work);
        inspect_batch(NULL,s,NULL);
        WaitForThreadpoolWorkCallbacks(b->work,FALSE);
    }
    for (LONG i = 0; i < b->count; ++i) {
        Pending *p = &b->slots[i];
        bool kept = false;
        if (s->result->progress.state == DSVM_RUNNING) {
            DWORD e = p->code;
            if (!e) {
                const wchar_t *leaf = p->path ? wcsrchr(p->path,L'\\') : NULL;
                if (!leaf || !leaf[1]) fail(s,ERROR_INVALID_NAME);
                else e = accept_file(s,row,p->path,leaf+1,p->file,&kept);
            }
            if (e == ERROR_ARITHMETIC_OVERFLOW || e == ERROR_OUTOFMEMORY) fail(s,e);
            else if (e) issue(s,s->protected_volume?L"":p->path,false,p->why,p->why == DSVM_IO ? e : 0);
        }
        if (!kept) free(p->path);
        p->path = NULL;
    }
    b->count = 0;
}

static void step(Scan *s)
{
    Frame *f = &s->frames[s->depth - 1];
    size_t row = f->row;
    const wchar_t *parent = s->result->rows[row].path;
    if (!f->ready) {
        if (f->find == INVALID_HANDLE_VALUE || !FindNextFileW(f->find, &f->entry)) {
            DWORD e = f->find == INVALID_HANDLE_VALUE ? ERROR_NO_MORE_FILES : GetLastError();
            if (e != ERROR_NO_MORE_FILES) issue(s, parent, true, DSVM_IO, e);
            flush_files(s,row);
            pop(s);
            return;
        }
    }
    f->ready = false;
    const wchar_t *name = f->entry.cFileName;
    if (!wcscmp(name, L".") || !wcscmp(name, L"..")) return;
    if (s->protected_volume && ds_protected_child(parent,name)) {
        SecureZeroMemory(&f->entry,sizeof(f->entry));
        issue(s,L"",true,DSVM_EXCLUDED,0);return;
    }
    DWORD attr = f->entry.dwFileAttributes;
    wchar_t *path = ds_join(parent, name);
    if (!path) { fail(s, ERROR_OUTOFMEMORY); return; }
    bool dir = (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
    bool defer=s->protected_volume&&!dir;
    if (proceed(s, defer?parent:path) && (defer||!s->options->include_entry ||
        s->options->include_entry(path,name,attr,s->options->context))) {
        DsvmReason why = ds_policy(attr);
        DWORD e = ERROR_SUCCESS;
        if (why == DSVM_IO) {
            if (dir) {
                flush_files(s,row);
                if (s->result->progress.state != DSVM_RUNNING) { free(path); return; }
                e = enter(s, path, row, &why);
                if (!e) return;
            } else {
                bool retained = false;
                if (s->batch) {
                    Batch *b = s->batch;
                    Pending *item = &b->slots[b->count];
                    *item = (Pending){path,{0},DSVM_IO,0};
                    ++b->count;
                    if (b->count == BATCH_SIZE) flush_files(s,row);
                    return;
                }
                DsvmFile file = {0};
                e = inspect(s,path,&why,&file);
                if (!e) e = accept_file(s,row,path,name,file,&retained);
                if (retained) return;
            }
        }
        if (e == ERROR_OUTOFMEMORY || e == ERROR_ARITHMETIC_OVERFLOW) fail(s, e);
        else if (why != DSVM_IO || e) issue(s, defer?L"":path, dir, why, why == DSVM_IO ? e : 0);
    }
    free(path);
}

/* Retain ancestors including the drive root. Never fall back to a weaker
   access mask after a denied execution guard. No enumeration occurs here. */
static DWORD pin_ancestors(wchar_t *path, HANDLE **pins, size_t *count, bool pin_names, DsvmReason *why)
{
    bool restricted=ds_private_volume(path);
    if(restricted&&ds_protected_path(path)){*why=DSVM_EXCLUDED;return ERROR_ACCESS_DENIED;}
    size_t capacity = 0, length = wcslen(path);
    for (size_t end = 7; end < length;) {
        wchar_t saved = path[end];
        path[end] = 0;
        HANDLE h = INVALID_HANDLE_VALUE;
        DWORD e = guard_directory(path, pin_names, restricted, &h, why);
        if (!e && restricted && !ds_allowed_branch(path,path+end+1)) {
            CloseHandle(h);*why=DSVM_EXCLUDED;e=ERROR_ACCESS_DENIED;
        }
        path[end] = saved;
        if (e) return e;
        HANDLE *grown = ds_grow(*pins, *count, &capacity, sizeof(h));
        if (!grown) { CloseHandle(h); return ERROR_OUTOFMEMORY; }
        *pins = grown;
        (*pins)[(*count)++] = h;
        size_t start = end + (saved == L'\\' ? 1u : 0u);
        end = start + wcscspn(path + start, L"\\");
    }
    return ERROR_SUCCESS;
}

void ds_guard_close(DsGuard *g)
{
    if (g->h && g->h != INVALID_HANDLE_VALUE) CloseHandle(g->h);
    while (g->count) CloseHandle(g->pins[--g->count]);
    free(g->pins);
    memset(g, 0, sizeof(*g));
}

DWORD ds_guard_open_share(const wchar_t *path, DWORD access, bool directory, DWORD share, bool pin_names, DsGuard *g)
{
    memset(g, 0, sizeof(*g));
    if (!path || wcsncmp(path,L"\\\\?\\",4) || wcslen(path)<7 ||
        ds_protected_path(path)) return ERROR_ACCESS_DENIED;
    if (path[5]!=':'||path[6]!='\\'||wcspbrk(path+6,L":/*?<>|\"")) return ERROR_INVALID_NAME;
    for (const wchar_t *c=path+7;*c;){
        size_t n=wcscspn(c,L"\\");
        if(!n||(n==1&&c[0]=='.')||(n==2&&!wcsncmp(c,L"..",2)))return ERROR_INVALID_NAME;
        c+=n;if(*c)c++;
    }
    wchar_t root[4]={path[4],L':',L'\\',0};
    DWORD check=ds_local_root(root);
    if(check)return check;
    bool restricted=ds_private_volume(path);
    wchar_t *copy = ds_join(path, L"");
    if (!copy) return ERROR_OUTOFMEMORY;
    DsvmReason why = DSVM_IO;
    DWORD e = pin_ancestors(copy, &g->pins, &g->count, pin_names, &why);
    if(!e && restricted && !directory){
        HANDLE gate=CreateFileW(copy,FILE_READ_ATTRIBUTES,FILE_SHARE_READ,NULL,OPEN_EXISTING,
             FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_OPEN_NO_RECALL,NULL);
        if(gate==INVALID_HANDLE_VALUE)e=GetLastError();
        else{
            if(!ds_single_name(gate))e=ERROR_ACCESS_DENIED;
            else{
                HANDLE *pins=realloc(g->pins,(g->count+1)*sizeof(*g->pins));
                if(!pins)e=ERROR_OUTOFMEMORY;
                else{g->pins=pins;g->pins[g->count++]=gate;gate=INVALID_HANDLE_VALUE;}
            }
            if(gate!=INVALID_HANDLE_VALUE)CloseHandle(gate);
        }
    }
    if (!e && directory) e = guard_directory(copy, false, restricted, &g->h, &why);
    else if (!e) {
        DWORD a = GetFileAttributesW(copy);
        if (a == INVALID_FILE_ATTRIBUTES) e = GetLastError();
        else if (ds_policy(a) != DSVM_IO || (a & FILE_ATTRIBUTE_DIRECTORY)) e = ERROR_NOT_SUPPORTED;
        else {
            g->h = CreateFileW(copy, access | FILE_READ_ATTRIBUTES, share, NULL,
                OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_OPEN_NO_RECALL, NULL);
            if (g->h == INVALID_HANDLE_VALUE) e = GetLastError();
            else {
                BY_HANDLE_FILE_INFORMATION i;
                if (restricted && !ds_single_name(g->h)) e=ERROR_ACCESS_DENIED;
                else if (!GetFileInformationByHandle(g->h, &i)) e = GetLastError();
                else if (ds_policy(i.dwFileAttributes) != DSVM_IO ||
                         (i.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) e = ERROR_NOT_SUPPORTED;
            }
        }
    }
    free(copy);
    if (e) ds_guard_close(g);
    return e;
}

DWORD ds_guard_open(const wchar_t *path, DWORD access, bool directory, DsGuard *g)
{
    return ds_guard_open_share(path,access,directory,FILE_SHARE_READ,false,g);
}

DsvmState dsvm_scan(const wchar_t *target, const DsvmOptions *options, DsvmResult *out)
{
    return ds_inventory_scan(target, options, out, NULL);
}

DsvmState ds_inventory_scan(const wchar_t *target, const DsvmOptions *options, DsvmResult *out,
                            DsRetainFile retain)
{
    if (!out) return DSVM_FAILED;
    memset(out, 0, sizeof(*out));
    DsvmOptions defaults = {0};
    Scan s = {0};
    s.result = out;
    s.retain = retain;
    s.options = options ? options : &defaults;
    wchar_t *path = NULL;
    HANDLE *pins = NULL;
    size_t count = 0;
    DsvmReason why = DSVM_IO;
    DWORD e = ds_path(target, &path);
    if(!e)s.protected_volume=ds_private_volume(path);
    if(e==ERROR_ACCESS_DENIED)why=DSVM_EXCLUDED;
    if (!e && proceed(&s, path)) {
        e = pin_ancestors(path, &pins, &count, s.protected_volume, &why);
        if (!e) e = enter(&s, path, SIZE_MAX, &why);
        if (!e) path = NULL;
    }
    if (e) {
        issue(&s, target ? target : L"", true, why, why == DSVM_IO ? e : 0);
        fail(&s, e);
    }
    free(path);
    if (s.depth && retain && s.options->parallel_metadata) {
        s.batch = calloc(1,sizeof(*s.batch));
        if (s.batch && !(s.batch->work = CreateThreadpoolWork(inspect_batch,&s,NULL))) {
            free(s.batch); s.batch = NULL;
        }
    }
    while (s.depth && out->progress.state == DSVM_RUNNING) step(&s);
    if (s.batch) {
        if (s.depth) flush_files(&s,s.frames[s.depth-1].row);
        CloseThreadpoolWork(s.batch->work);
        free(s.batch);
    }
    while (s.depth) pop(&s);
    free(s.frames);
    while (count) CloseHandle(pins[--count]);
    free(pins);
    e = ds_analyze(out);
    if (e) fail(&s, e);
    if (out->progress.state == DSVM_RUNNING)
        out->progress.state = out->progress.errors ? DSVM_PARTIAL : DSVM_COMPLETE;
    if (s.options->progress) s.options->progress(&out->progress, why!=DSVM_EXCLUDED&&target ? target : L"",
                                                 s.options->context);
    return out->progress.state;
}
