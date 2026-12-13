#include "analysis_internal.h"
#include "dsvm/automation.h"
#include <stdlib.h>
#include <string.h>

static bool identify(const wchar_t *path,AuIdentity *id,DsGuard *guard)
{
    wchar_t root[]={path[4],L':',L'\\',0};
    if(ds_local_root(root) || !GetVolumeNameForVolumeMountPointW(root,id->guid,64) ||
       ds_guard_open_share(path,0,true,FILE_SHARE_READ,true,guard))return false;
    DWORD n=GetFinalPathNameByHandleW(guard->h,NULL,0,VOLUME_NAME_GUID);
    wchar_t *key=n?calloc(n,sizeof(*key)):NULL;
    DWORD written=key?GetFinalPathNameByHandleW(guard->h,key,n,VOLUME_NAME_GUID):0;
    bool ok=written && written<n && !_wcsnicmp(key,id->guid,wcslen(id->guid)) &&
        GetFileInformationByHandleEx(guard->h,FileIdInfo,&id->identity,sizeof(id->identity));
    free(key);return ok;
}
bool au_target(const wchar_t *input,AuTarget *out)
{
    *out=(AuTarget){0};
    if(!input)return false;
    const wchar_t *s=!wcsncmp(input,L"\\\\?\\",4)?input+4:input;
    if(!*s || s[1]!=L':' || s[2]!=L'\\' || ds_path(input,&out->path))return false;
    DsGuard g={0};
    bool ok=identify(out->path,&out->ref,&g);
    ds_guard_close(&g);
    if(ok)out->ref.length=(uint32_t)wcslen(out->path)+1;
    else {free(out->path);out->path=NULL;}
    return ok;
}
static wchar_t *resolve(const AuTarget *target,DsGuard *pin)
{
    wchar_t drives[105];
    DWORD n=GetLogicalDriveStringsW(105,drives);
    if(!n || n>=105)return NULL;
    for(wchar_t *r=drives;*r;r+=wcslen(r)+1){
        wchar_t guid[64];
        if(ds_local_root(r) || !GetVolumeNameForVolumeMountPointW(r,guid,64) ||
           _wcsicmp(guid,target->ref.guid))continue;
        wchar_t *path=_wcsdup(target->path);
        if(!path)return NULL;
        path[4]=r[0];
        AuIdentity now={0};
        if(identify(path,&now,pin) && !_wcsicmp(now.guid,guid) &&
           !memcmp(&target->ref.identity,&now.identity,sizeof(now.identity)))return path;
        ds_guard_close(pin);*pin=(DsGuard){0};free(path);
    }
    return NULL;
}
static bool expected(size_t index,const wchar_t *guid,void *ctx)
{
    AuWork *w=ctx;
    return index<w->task.spec.count && !_wcsicmp(w->task.targets[index].ref.guid,guid);
}
static bool advance(const DsvmTaskProgress *p,const wchar_t *path,void *ctx)
{
    (void)path;
    AuWork *w=ctx;
    if(WaitForSingleObject(w->cancel,0)!=WAIT_TIMEOUT)return false;
    ULONGLONG tick=GetTickCount64();
    if(tick-w->tick>=250){
        InterlockedExchange64(&w->files,(LONG64)p->files);
        InterlockedExchange64(&w->bytes,(LONG64)p->logical);InterlockedExchange64(&w->errors,(LONG64)p->errors);
        InterlockedExchange64(&w->skips,(LONG64)(p->skipped_dirs+p->skipped_files));
        InterlockedExchange64(&w->reused,(LONG64)p->reused);InterlockedExchange(&w->phase,(LONG)p->phase);w->tick=tick;
    }
    return true;
}
DWORD WINAPI au_worker(void *ctx)
{
    AuWork *w=ctx;
    if(w->task.spec.flags&AU_LOW)SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
    DWORD previous=0;SetThreadErrorMode(SEM_FAILCRITICALERRORS,&previous);
    unsigned count=w->task.spec.count;
    AuRecord *r=&w->result;
    r->state=AU_FAILED;r->code=ERROR_OUTOFMEMORY;
    wchar_t **paths=calloc(count,sizeof(*paths));
    DsGuard *guards=calloc(count,sizeof(*guards));
    DsvmAnalysis data={0};
    if(!paths || !guards)goto done;
    for(unsigned i=0;i<count;i++){
        if(WaitForSingleObject(w->cancel,0)!=WAIT_TIMEOUT){r->state=AU_CANCELLED;r->code=0;goto done;}
        paths[i]=resolve(w->task.targets+i,guards+i);
        if(!paths[i]){r->state=AU_MISSING;r->code=ERROR_MEDIA_CHANGED;goto done;}
    }
    DsvmTaskOptions o={0};o.deep=true;o.accept_root=expected;o.progress=advance;o.context=w;
    if(w->rules && GetFileAttributesW(w->rules)!=INVALID_FILE_ATTRIBUTES)o.rules_file=w->rules;
    w->index.mode=(w->task.spec.flags&AU_INCREMENTAL)?IX_DELTA:(w->task.spec.flags&AU_AUTOMATIC)?IX_AUTO:IX_FULL;
    w->index.cancel=w->cancel;
    DsvmPhase phase=ix_scan((const wchar_t *const *)paths,count,&o,&w->index,&data);
    r->actual=(uint16_t)data.index.actual;r->reason=(uint16_t)data.index.reason;
    r->files=data.progress.files;r->logical=data.progress.logical;r->code=data.error;
    r->state=data.error==ERROR_MEDIA_CHANGED?AU_MISSING:phase==DSVM_STOPPED?AU_CANCELLED:phase==DSVM_ERROR?AU_FAILED:
        hist_complete(&data)?AU_DONE:AU_PARTIAL;
    if(r->state==AU_DONE && (w->task.spec.flags&AU_SNAPSHOT)){
        History *h=NULL;HistError e={0};
        int rc=hist_open(w->history,true,w->cancel,&h,&e);
        if(!rc)rc=hist_save(h,&data,count==1?paths[0]:L"DSVM • multiple roots",&r->snapshot,&e);
        if(h)hist_close(h);
        if(rc){
            r->snapshot=0;r->save_error=(uint32_t)rc;
            if(WaitForSingleObject(w->cancel,0)==WAIT_OBJECT_0)r->state=AU_CANCELLED;
        }
    }
done:
    for(unsigned i=0;i<count;i++){
        if(guards)ds_guard_close(guards+i);
        if(paths)free(paths[i]);
    }
    free(guards);free(paths);dsvm_analysis_free(&data);SetThreadErrorMode(previous,NULL);
    return 0;
}
