#include "hub.h"
#include "product.h"
#include "analysis_internal.h"
#include "index_ui.h"
#include "automation_ui.h"
#include <string.h>
static void clipped(wchar_t *dest,size_t cap,const wchar_t *src)
{
    if (!src) src=L"";
    size_t n=wcslen(src);
    if (n<cap) {memcpy(dest,src,(n+1)*sizeof(*dest)); return;}
    size_t tail=(cap-2)/2,head=cap-2-tail;
    memcpy(dest,src,head*sizeof(*dest));dest[head]=0x2026;
    memcpy(dest+head+1,src+n-tail,(tail+1)*sizeof(*dest));
}
void summary_free(Summary *s)
{
    free(s->scope);
    for (size_t i=0;s->usage && i<s->usages;i++) free(s->usage[i].name);
    for (size_t i=0;s->format && i<s->formats;i++) free(s->format[i].name);
    free(s->usage);free(s->format);
    *s=(Summary){0};
}
static bool progress(const DsvmTaskProgress *p,const wchar_t *path,void *ctx)
{
    ScanJob *j=ctx;
    if (WaitForSingleObject(j->cancel,0)==WAIT_OBJECT_0) return false;
    ULONGLONG now=GetTickCount64();
    if (now-j->lastTick>=65 || p->phase!=j->live.counts.phase) {
        AcquireSRWLockExclusive(&j->lock);
        j->live.counts=*p;
        if (path && *path) clipped(j->live.path,1024,path);
        ReleaseSRWLockExclusive(&j->lock);
        j->lastTick=now;
    }
    return true;
}
static void issue(const wchar_t *path,const wchar_t *op,DWORD code,void *ctx)
{
    (void)op;
    ScanJob *j=ctx;
    if (!code) return;
    AcquireSRWLockExclusive(&j->lock);
    if (!j->live.code) {j->live.code=code;clipped(j->live.issuePath,1024,path);}
    ReleaseSRWLockExclusive(&j->lock);
}
static DsvmCategory *copy_categories(const DsvmCategory *items,size_t n)
{
    if(!n)return NULL;
    DsvmCategory *copy=calloc(n,sizeof(*copy));if(!copy)return NULL;
    for(size_t i=0;i<n;i++) {
        copy[i]=items[i];copy[i].name=_wcsdup(items[i].name);
        if(!copy[i].name) {while(i)free(copy[--i].name);free(copy);return NULL;}
    }
    return copy;
}
/* A preview is intentionally small and owns its strings. In a multi-root
   scan only whole-drive roots can contribute a drive-wide breakdown. */
static bool clone_card(Summary *dest,const Summary *s)
{
    Summary c=*s;
    c.scope=_wcsdup(s->scope);
    c.usage=copy_categories(s->usage,s->usages);c.format=copy_categories(s->format,s->formats);
    if(!c.usage)c.usages=0;
    if(!c.format)c.formats=0;
    if(!c.scope || c.usages!=s->usages || c.formats!=s->formats){summary_free(&c);return false;}
    summary_free(dest);*dest=c;return true;
}
DWORD summary_build(Inventory *s)
{
    DsvmAnalysis *d=&s->data;
    if(!d->root_count || !s->scope)return 0;
    s->cards=calloc(26,sizeof(Summary));if(!s->cards)return ERROR_OUTOFMEMORY;
    for(size_t i=0;i<d->root_count;i++){
        const wchar_t *root=ex_path(d->roots[i].path);
        if(d->root_count>1 && wcslen(root)!=3)continue;
        int k=root[0]-L'A';if(k<0 || k>=26)continue;
        Summary *c=s->cards+k;if(c->scope)continue;
        c->scope=_wcsdup(d->root_count==1?s->scope:root);c->at=s->at;c->verified=s->verified;
        c->phase=d->progress.phase;c->index=d->index;c->last=s->status;c->last.counts=d->progress;
        c->elapsed=(ex_time(d->finished)-ex_time(d->started))/10000;
        c->usage=copy_categories(d->usage,d->usage_count);c->usages=c->usage?d->usage_count:0;
        c->format=copy_categories(d->format,d->format_count);c->formats=c->format?d->format_count:0;
        if(!c->scope || c->usages!=d->usage_count || c->formats!=d->format_count)return ERROR_OUTOFMEMORY;
        for(size_t j=0;j<c->usages;j++)c->usage[j].logical=c->usage[j].files=c->usage[j].charged=0;
        for(size_t j=0;j<c->formats;j++)c->format[j].logical=c->format[j].files=c->format[j].charged=0;
        c->last.counts.files=c->last.counts.logical=c->last.counts.allocation_known=0;
    }
    for(size_t j=0;j<d->count;j++){
        DsvmEntry *e=d->entries+j;DsvmFile *f=&e->file;
        int k=ex_path(f->path)[0]-L'A';if(k<0 || k>=26)continue;
        Summary *c=s->cards+k;if(!c->scope)continue;
        if(e->usage>=c->usages || e->format>=c->formats)return ERROR_INVALID_DATA;
        c->last.counts.files++;c->last.counts.logical+=f->logical_bytes;
        uint64_t charged=0;
        if(!f->allocated_known || !f->identity_known || e->owner>=d->count || !d->entries[e->owner].consistent)c->unknown++;
        else {
            c->last.counts.allocation_known++;
            if(j==e->owner)charged=f->allocated_bytes;
        }
        c->allocated+=charged;
        DsvmCategory *pair[]={c->usage+e->usage,c->format+e->format};
        for(int n=0;n<2;n++){
            pair[n]->files++;pair[n]->logical+=f->logical_bytes;pair[n]->charged+=charged;
        }
    }
    return 0;
}
void summary_observe(App *a,const Inventory *s)
{
    if(!s->cards || s->stale)return;
    rc_top_observe(a,s);
    for(int k=0;k<26;k++){
        const Summary *c=s->cards+k;
        if(!c->scope || !a->present[k])continue;
        for(size_t i=0;i<s->data.root_count;i++){
            const DsvmVolume *v=&s->data.roots[i].volume;
            if(!*v->guid || _wcsicmp(v->guid,a->volumes[k].guid))continue;
            if(clone_card(a->results+k,c)){
                a->results[k].restored=s->restored;
                if(s->data.root_count==1)a->results[k].last=s->status;
            }
            break;
        }
    }
}
static DWORD WINAPI scan_worker(void *ctx)
{
    ScanJob *j=ctx;
    Summary *s=&j->result;s->at=j->at;
    const wchar_t *scope=s->scope;
    if(wcslen(scope)==3 && scope[1]==L':' && scope[2]==L'\\' && (!j->index.enabled || j->index.mode==IX_FULL)){
        DsvmVolume current={0};
        ds_volume_sample(scope,&current);
        if(current.volume_space_known && !_wcsicmp(current.guid,j->guid)){
            AcquireSRWLockExclusive(&j->lock);
            j->live.reference=current.used;
            ReleaseSRWLockExclusive(&j->lock);
        }
    }
    DsvmTaskOptions options={0};
    options.deep=true;options.parallel_metadata=true; options.progress=progress; options.issue=issue; options.context=j;
    if (j->rules[0]) options.rules_file=j->rules;
    DsvmAnalysis data={0};
    s->phase=ix_scan(&scope,1,&options,&j->index,&data);s->index=data.index;
    s->last=j->live; s->last.counts=data.progress;
    if (!s->last.code) s->last.code=data.error;
    if (data.volume_count && _wcsicmp(data.volumes[0],j->guid)) {
        s->phase=DSVM_ERROR;s->last.code=ERROR_MEDIA_CHANGED;
    } else {
        s->allocated=data.path_allocated;s->unknown=data.unknown_allocation;
        s->usage=copy_categories(data.usage,data.usage_count);s->usages=s->usage?data.usage_count:0;
        s->format=copy_categories(data.format,data.format_count);s->formats=s->format?data.format_count:0;
        if(s->usages!=data.usage_count || s->formats!=data.format_count) {
            s->phase=DSVM_ERROR;s->last.code=ERROR_OUTOFMEMORY;
        } else {
            Inventory *inv=calloc(1,sizeof(*inv));
            if(inv) {
                inv->data=data;data=(DsvmAnalysis){0};inv->scope=_wcsdup(scope);inv->at=j->at;inv->status=s->last;
                bool diagnostic=s->phase==DSVM_STOPPED || s->phase==DSVM_ERROR;
                if(inv->scope && (diagnostic || !ex_index(inv))) j->inventory=inv;
                else {ex_inventory_free(inv);free(inv);}
            }
        }
    }
    dsvm_analysis_free(&data);
    s->elapsed=GetTickCount64()-j->start;
    return 0;
}
bool job_start(App *a,int slot,const wchar_t *scope)
{
    if (slot<0 || slot>=26 || !a->present[slot] || a->job.thread || ex_busy(a) || hu_saving(a) || !scope) return false;
    DsvmVolume *v=&a->volumes[slot];
    wchar_t actual[64];
    if (!v->accessible || !v->guid[0] || _wcsnicmp(v->root,scope,3) ||
        !GetVolumeNameForVolumeMountPointW(v->root,actual,64) || _wcsicmp(actual,v->guid)) {
        SetLastError(ERROR_MEDIA_CHANGED);return false;
    }
    ScanJob *j=&a->job;
    a->showPath=false;
    *j=(ScanJob){0};InitializeSRWLock(&j->lock);
    GetLocalTime(&j->at);j->slot=slot;memcpy(j->guid,actual,(wcslen(actual)+1)*sizeof(*actual));j->start=GetTickCount64();
    j->result.scope=_wcsdup(scope);
    if (!j->result.scope) {SetLastError(ERROR_OUTOFMEMORY);return false;}
    int n=swprintf(j->rules,32768,L"%ls\\config\\classification.rules",a->baseDir);
    if (n<0) {summary_free(&j->result);SetLastError(ERROR_FILENAME_EXCED_RANGE);return false;}
    DWORD attr=GetFileAttributesW(j->rules);
    if (attr==INVALID_FILE_ATTRIBUTES && GetLastError()==ERROR_FILE_NOT_FOUND) j->rules[0]=0;
    if(!am_lock(a,true)){summary_free(&j->result);return false;}
    j->cancel=CreateEventW(NULL,TRUE,FALSE,NULL);
    j->index=im_request(a,j->cancel);
    if (j->cancel) j->thread=CreateThread(NULL,0,scan_worker,j,0,NULL);
    if (!j->thread) {
        DWORD e=GetLastError();if (j->cancel) CloseHandle(j->cancel);
        am_unlock(a);j->cancel=NULL;summary_free(&j->result);SetLastError(e);return false;
    }
    return true;
}
void job_cancel(App *a) {if (a->job.cancel) SetEvent(a->job.cancel);}
bool job_collect(App *a)
{
    ScanJob *j=&a->job;
    if (!j->thread || WaitForSingleObject(j->thread,0)!=WAIT_OBJECT_0) return false;
    DWORD code=0;
    if (!GetExitCodeThread(j->thread,&code) || code || j->result.phase<DSVM_DONE) {
        j->result.phase=DSVM_ERROR;j->result.last.code=code?code:ERROR_OPERATION_ABORTED;
    }
    CloseHandle(j->thread);CloseHandle(j->cancel);j->thread=NULL;j->cancel=NULL;am_unlock(a);
    if (a->present[j->slot] && !_wcsicmp(j->guid,a->volumes[j->slot].guid)) {
        summary_free(&a->results[j->slot]);a->results[j->slot]=j->result;j->result=(Summary){0};
        bool ready=j->inventory && (a->results[j->slot].phase==DSVM_DONE || a->results[j->slot].phase==DSVM_INCOMPLETE);
        if(ready){
            j->inventory->insightsPending=j->insights&&!a->prefs.skipInsights&&!a->closing;
            summary_observe(a,j->inventory);
        }
        ex_take_overview(a,j->inventory);j->inventory=NULL;
        if(ready){recent_save(a,false);if(!a->closing)volume_start(a);}
    } else {if(j->inventory){ex_inventory_free(j->inventory);free(j->inventory);j->inventory=NULL;}
        summary_free(&j->result);a->banner=T_deviceChanged;}
    return true;
}
static void receive(const DsvmVolume *v,void *ctx)
{
    VolumeJob *j=ctx;
    if (j->count<26) j->list[j->count++]=*v;
}
static DWORD WINAPI enumerate(void *ctx)
{
    VolumeJob *j=ctx;j->error=dsvm_volumes(receive,j);
    if(!j->error){
        /* The scanner intentionally omits remote drives. Keep their letters
           visible without contacting the share or offering analysis. */
        DWORD mask=GetLogicalDrives();
        for(size_t i=0;i<j->count;i++){
            unsigned k=(unsigned)(j->list[i].root[0]-L'A');
            if(k<26)mask&=~(1u<<k);
        }
        for(unsigned k=0;k<26&&j->count<26;k++)if(mask&(1u<<k)){
            DsvmVolume absent={0};absent.root[0]=(wchar_t)(L'A'+k);
            absent.root[1]=L':';absent.root[2]=L'\\';
            absent.type=DRIVE_REMOTE;absent.info_error=ERROR_NOT_SUPPORTED;
            j->list[j->count++]=absent;
        }
    }
    if(!j->error)for(size_t i=0;i<j->count;i++)
        disk_query(j->list+i,j->devices+i,j->devices,i);
    return 0;
}
void volume_start(App *a)
{
    if (a->enumeration.thread) {a->refreshing=true;return;}
    a->enumeration.count=0;a->enumeration.error=0;
    a->enumeration.thread=CreateThread(NULL,0,enumerate,&a->enumeration,0,NULL);
    if (!a->enumeration.thread) a->volumeError=GetLastError();
}
bool volume_collect(App *a)
{
    VolumeJob *j=&a->enumeration;
    if (!j->thread || WaitForSingleObject(j->thread,0)!=WAIT_OBJECT_0) return false;
    CloseHandle(j->thread);j->thread=NULL;a->volumeError=j->error;
    if (!j->error) {
        for(int i=0;i<26;i++)disk_clear(a->hardware+i);
        GetSystemTimeAsFileTime(&a->sampled);
        bool seen[26]={0};
        for (size_t i=0;i<j->count;i++) {
            DsvmVolume *v=&j->list[i];int k=v->root[0]-L'A';
            if (k<0 || k>=26) continue;
            seen[k]=true;
            if (_wcsicmp(v->guid,a->volumes[k].guid)){summary_free(&a->results[k]);rc_top_clear(a,k);}
            a->volumes[k]=*v;
            a->hardware[k]=j->devices[i];j->devices[i]=(DiskSet){0};
        }
        for (int i=0;i<26;i++) if (!seen[i]){summary_free(&a->results[i]);rc_top_clear(a,i);}
        memcpy(a->present,seen,sizeof(seen));
        if(a->hub.view.drive&&!seen[a->hub.view.drive-1])a->hub.view.drive=0;
        if(a->hub.drawer==RC_VOLUME&&!seen[a->hub.focusDisk])rc_close(a);
        if (a->job.thread && (!seen[a->job.slot] || _wcsicmp(a->job.guid,a->volumes[a->job.slot].guid))) job_cancel(a);
        if (a->detail>=0 && !seen[a->detail]) a->detail=-1;
    }
    for(size_t i=0;i<26;i++)disk_clear(j->devices+i);
    if (a->refreshing && !a->closing) {a->refreshing=false;volume_start(a);}
    return true;
}
void task_release(App *a)
{
    recent_release(a);
    rp_release(a);trail_free(a);free(a->product);a->product=NULL;
    am_release(a);
    hu_free(a);
    ex_release(a);
    job_cancel(a);
    if (a->job.thread) {WaitForSingleObject(a->job.thread,INFINITE);job_collect(a);}
    a->refreshing=false;
    if (a->enumeration.thread) {WaitForSingleObject(a->enumeration.thread,INFINITE);volume_collect(a);}
    im_free(a);am_unlock(a);rc_release(a);
    for (int i=0;i<26;i++) {summary_free(&a->results[i]);disk_clear(a->hardware+i);}
}
