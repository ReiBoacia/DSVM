#ifndef CU_FIXTURE
#error Fixture builds only
#endif
/* Only the interactive cleanup page can produce a confirmed plan. No file
 * contents, overwrite, disposition, directory removal or shell deletion. */
#include "cache_plan.h"
#include "index_ui.h"
#include <shlobj.h>
#include <objbase.h>
#include <stddef.h>
#include <wctype.h>
#include <shlwapi.h>
#ifdef CU_FIXTURE
#include <stdio.h>
#endif

static bool stopped(CleanupPage *p)
{
    return WaitForSingleObject(p->cancel,0)!=WAIT_TIMEOUT;
}
static bool local_path(wchar_t **out)
{
    *out=NULL;
#ifdef CU_FIXTURE
    wchar_t full[1024];
    DWORD n=GetFullPathNameW(CU_FIXTURE L"\\Case93\\Local",ARRAYSIZE(full),full,NULL);
    return n && n<ARRAYSIZE(full) && !ds_path(full,out);
#endif
}
static bool on_volume(const CachePlan *p,const CuHit *hit)
{
    wchar_t drive[]={p->local[4],L':',L'\\',0},fs[32],guid[64];
    return GetDriveTypeW(drive)==DRIVE_FIXED &&
        GetVolumeInformationW(drive,NULL,0,NULL,NULL,NULL,fs,32) && !_wcsicmp(fs,L"NTFS") &&
        GetVolumeNameForVolumeMountPointW(drive,guid,64) && !_wcsicmp(guid,hit->volume);
}
static bool exact_name(const CachePlan *p,const CacheItem *i,const CuCandidate *c)
{
    const CuHit *hit=i->hit;const DsvmFile *f=&hit->file;
    if(!f->identity_known || !f->allocated_known || !f->change_known || f->links!=1 ||
       (f->attributes & ~(FILE_ATTRIBUTE_NORMAL|FILE_ATTRIBUTE_ARCHIVE|FILE_ATTRIBUTE_NOT_CONTENT_INDEXED|
          FILE_ATTRIBUTE_COMPRESSED|FILE_ATTRIBUTE_SPARSE_FILE)) ||
       !f->logical_bytes || !ds_within(p->local,hit->path,false) || !ds_within(c->path,hit->path,false))return false;
    const wchar_t *name=wcsrchr(hit->path,L'\\');if(!name)return false;
    ++name;
    if(!ds_within(p->local,c->path,false))return false;
    const wchar_t *prefix=c->path+wcslen(p->local)+1;
    const wchar_t *sub=i->group==CU_EDGE?L"Microsoft\\Edge\\User Data\\":
        i->group==CU_CHROME?L"Google\\Chrome\\User Data\\":L"Mozilla\\Firefox\\Profiles\\";
    if(wcsncmp(prefix,sub,wcslen(sub)))return false;
    const wchar_t *profile=prefix+wcslen(sub),*slash=wcschr(profile,L'\\');
    if(!slash || slash==profile || slash-profile>100 || profile[0]==L'.' || slash[-1]==L' ' || slash[-1]==L'.')return false;
    const wchar_t *relative=hit->path+wcslen(c->path)+1;
    size_t hex=wcsspn(name,L"0123456789abcdefABCDEF");
    if(i->group==CU_FIREFOX)return c->rule.kind==FIREFOX_ENTRY && !wcscmp(slash,L"\\cache2\\entries") &&
        relative==name && hex==40 && !name[hex];
    return (i->group==CU_EDGE || i->group==CU_CHROME) && c->rule.kind==WEB_CACHE &&
        !wcscmp(slash,L"\\Cache") && !wcsncmp(relative,L"Cache_Data\\",11) && name==relative+11 &&
        hex==16 && !wcscmp(name+16,L"_0");
}
static bool ordinary(HANDLE h,const CuHit *hit)
{
    FILE_ID_INFO id;BY_HANDLE_FILE_INFORMATION info;DsvmFile now={0};
    if(!GetFileInformationByHandleEx(h,FileIdInfo,&id,sizeof(id)) ||
       !GetFileInformationByHandle(h,&info))return false;
    now.attributes=info.dwFileAttributes;now.created=info.ftCreationTime;now.modified=info.ftLastWriteTime;
    now.logical_bytes=((uint64_t)info.nFileSizeHigh<<32)|info.nFileSizeLow;
    now.identity_known=true;now.volume_serial=id.VolumeSerialNumber;
    memcpy(now.file_id,id.FileId.Identifier,16);ds_extra(h,&now);
    /* Reject additional streams. Failure to obtain a complete list fails closed. */
    union { FILE_STREAM_INFO info;BYTE bytes[512]; } stream;
    return ds_same_state(&hit->file,&now) && GetFileInformationByHandleEx(h,FileStreamInfo,&stream,sizeof(stream)) &&
        !stream.info.NextEntryOffset && stream.info.StreamNameLength==7*sizeof(wchar_t) &&
        !wmemcmp(stream.info.StreamName,L"::$DATA",7);
}
static bool index_present(const CacheItem *i)
{
    wchar_t *parent=_wcsdup(i->hit->path);if(!parent)return false;
    *wcsrchr(parent,L'\\')=0;
    if(i->group==CU_FIREFOX)*wcsrchr(parent,L'\\')=0;
    wchar_t *marker=ds_join(parent,L"index");free(parent);
    DWORD a=marker?GetFileAttributesW(marker):INVALID_FILE_ATTRIBUTES;free(marker);
    return a!=INVALID_FILE_ATTRIBUTES && !(a&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_SYSTEM)) && ds_policy(a)==DSVM_IO;
}
static bool guard_folder(const wchar_t *path,DsGuard *g)
{
    /* Opening an uncreated leaf pins its ancestors only transiently. Open
       the folder with list access as well to hold its name during rename. */
    if(ds_guard_open_share(path,0,true,FILE_SHARE_READ,true,g))return false;
    HANDLE h=CreateFileW(path,FILE_LIST_DIRECTORY|FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_NO_RECALL,NULL);
    BY_HANDLE_FILE_INFORMATION info;
    if(h==INVALID_HANDLE_VALUE || !GetFileInformationByHandle(h,&info) ||
       !(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) || ds_policy(info.dwFileAttributes)!=DSVM_IO){
        if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);
        ds_guard_close(g);return false;
    }
    CloseHandle(g->h);g->h=h;return true;
}
static bool ensure_folder(const wchar_t *parent,const wchar_t *child,bool fresh)
{
    DsGuard held={0};if(!guard_folder(parent,&held))return false;
    bool ok=CreateDirectoryW(child,NULL) || (!fresh && GetLastError()==ERROR_ALREADY_EXISTS);
    DsGuard next={0};if(ok)ok=guard_folder(child,&next);
    ds_guard_close(&next);ds_guard_close(&held);return ok;
}
static bool recovery_batch(CachePlan *p)
{
    GUID id;wchar_t name[48];
    if(FAILED(CoCreateGuid(&id)) || !StringFromGUID2(&id,name,48))return false;
    wchar_t *folder=ds_join(p->local,L"DSVM");
    p->recovery=folder?ds_join(folder,L"Recovery"):NULL;
    p->batch=p->recovery?ds_join(p->recovery,name):NULL;
    bool ok=p->batch && ensure_folder(p->local,folder,false) && ensure_folder(folder,p->recovery,false) &&
        ensure_folder(p->recovery,p->batch,true);
    free(folder);return ok;
}
static bool transfer(CachePlan *p,CacheItem *i,HANDLE source,HANDLE cancel)
{
    /* One newly allocated batch, original path relative to LocalAppData.
       A partial batch remains recoverable even if DSVM exits unexpectedly. */
    wchar_t *dest=ds_join(p->batch,i->hit->path+wcslen(p->local)+1);if(!dest)return false;
    size_t len=wcslen(dest),base=wcslen(p->batch),size=sizeof(FILE_RENAME_INFO)+len*sizeof(wchar_t);
    bool ok=len<32760;
    for(size_t j=base+1;j<len && ok;j++)if(dest[j]==L'\\'){
        dest[j]=0;wchar_t *parent=_wcsdup(dest);
        if(parent)*wcsrchr(parent,L'\\')=0;
        ok=parent && ensure_folder(parent,dest,false);free(parent);dest[j]=L'\\';
    }
    DsGuard target={0};wchar_t *leaf=wcsrchr(dest,L'\\');*leaf=0;
    if(ok)ok=guard_folder(dest,&target);
    *leaf=L'\\';
    FILE_RENAME_INFO *move=ok?calloc(1,size):NULL;
    if(move){
        move->ReplaceIfExists=FALSE;move->RootDirectory=NULL;move->FileNameLength=(DWORD)(len*sizeof(wchar_t));
        memcpy(move->FileName,dest,move->FileNameLength);
        ok=ordinary(source,i->hit) && WaitForSingleObject(cancel,0)==WAIT_TIMEOUT &&
           SetFileInformationByHandle(source,FileRenameInfo,move,(DWORD)size);
#ifdef CU_FIXTURE
        if(!ok)fprintf(stderr,"fixture move failed %lu\n",GetLastError());
#endif
    }else ok=false;
    ds_guard_close(&target);free(move);free(dest);return ok;
}
static int verify(CleanupPage *page,CacheItem *item,bool move)
{
    CachePlan *p=page->plan;CuHit *hit=item->hit;
    const CuCandidate *c=page->result.items+hit->row;
    if(!exact_name(p,item,c) || !on_volume(p,hit))return OUTSIDE;
#ifdef CU_FIXTURE
    if(move && p->denyOne){p->denyOne=false;return BLOCKED;}
#endif
    DsGuard g={0};DWORD e=ds_guard_open_share(hit->path,DELETE,false,0,true,&g);
    if(e)return e==ERROR_ACCESS_DENIED?BLOCKED:e==ERROR_SHARING_VIOLATION?BUSY_FILE:
        e==ERROR_FILE_NOT_FOUND || e==ERROR_PATH_NOT_FOUND?MISSING:META_ERROR;
    FILE_ID_INFO id;
    bool ok=g.count && GetFileInformationByHandleEx(g.pins[g.count-1],FileIdInfo,&id,sizeof(id)) &&
        !memcmp(&hit->parent,&id,sizeof(id)) && index_present(item) && ordinary(g.h,hit);
    int result=ok?AVAILABLE:CHANGED;
    if(ok && move)result=transfer(p,item,g.h,page->cancel)?MOVED:stopped(page)?STOPPED:META_ERROR;
    ds_guard_close(&g);return result;
}
static void add_item(CacheSum *s,CacheItem *i,bool on)
{
    uint64_t bytes=i->hit->file.logical_bytes,size=i->hit->file.allocated_bytes;
    if(on){s->count++;s->logical+=bytes;s->allocated+=size;}
    else {s->count--;s->logical-=bytes;s->allocated-=size;}
}
void cache_select(CachePlan *p,CacheItem *i,bool on)
{
    if(!i->allowed || i->selected==on)return;
    i->selected=on;
    add_item(&p->sums[i->group],i,on);add_item(&p->sums[CU_GROUPS],i,on);
}
static int by_group(const void *left,const void *right)
{
    const CacheItem *a=left,*b=right;
    if(a->group!=b->group)return (int)a->group-(int)b->group;
    if(a->allowed!=b->allowed)return a->allowed?-1:1;
    return wcscmp(a->hit->path,b->hit->path);
}
void cache_prepare(CleanupPage *page)
{
    CuTask *t=page->result.internal;
    if(!t || page->scope!=CU_ALL || page->result.cancelled)return;
    CachePlan *p=page->plan=calloc(1,sizeof(*p));if(!p)return;
    const size_t capacity=t->hit_count?t->hit_count:1;
    if(capacity>SIZE_MAX/sizeof(CacheItem)){cache_free(page);return;}
    p->items=calloc(capacity,sizeof(CacheItem));
    if(!p->items || !local_path(&p->local)){cache_free(page);return;}
    p->allOpen=true;
    for(size_t j=0;j<t->hit_count;j=t->ends[j]){
        if(stopped(page)){cache_free(page);page->result.cancelled=true;return;}
        CuHit *h=t->hits+j;
        if(p->count>=capacity || !t->ends || t->ends[j]<=j || t->ends[j]>t->hit_count || h->row>=page->result.count){
            cache_free(page);return;
        }
        CuCandidate *c=page->result.items+h->row;
        if((unsigned)c->rule.group>=CU_GROUPS){cache_free(page);return;}
        CacheItem *i=p->items+p->count++;i->group=c->rule.group;i->hit=h;i->reason=OUTSIDE;
        if(t->ends[j]!=j+1 || c->running!=CU_NO || (c->status!=CU_FOUND && c->status!=CU_PARTIAL) ||
           (i->group!=CU_EDGE && i->group!=CU_CHROME && i->group!=CU_FIREFOX))continue;
        i->reason=verify(page,i,false);i->allowed=i->reason==AVAILABLE;
        if(i->allowed){
            p->sums[i->group].possible++;p->sums[CU_GROUPS].possible++;
            p->sums[i->group].eligible+=h->file.logical_bytes;p->sums[CU_GROUPS].eligible+=h->file.logical_bytes;
        }
    }
    p->rulesOpen=!p->count;
    if(p->count>1 && p->count<=capacity)qsort(p->items,p->count,sizeof(*p->items),by_group);
}
void cache_free(CleanupPage *page)
{
    CachePlan *p=page->plan;if(!p)return;
    free(p->items);free(p->local);free(p->batch);free(p->recovery);free(p->recentPath);free(p->indexPath);free(p);page->plan=NULL;
}

static bool available_space(CachePlan *p,uint64_t *out)
{
    ULARGE_INTEGER freeBytes;
    if(!GetDiskFreeSpaceExW(p->local,NULL,NULL,&freeBytes))return false;
    *out=freeBytes.QuadPart;return true;
}
static void observe_apps(CuTask *t)
{
#ifdef CU_FIXTURE
    memset(t->apps,0,sizeof(t->apps));
#else
    cu_processes(t);
#endif
}
static DWORD WINAPI process_plan(void *opaque)
{
    CleanupPage *page=opaque;CachePlan *p=page->plan;CuTask apps={0};
    bool move=p->stage==MOVING;HRESULT hr=CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
    wchar_t *current=NULL,drive[]={p->local[4],L':',L'\\',0};
    bool ok=SUCCEEDED(hr) && local_path(&current) && !wcscmp(current,p->local);
    free(current);observe_apps(&apps);
    if(move && ok && !stopped(page)){
        p->beforeKnown=available_space(p,&p->before);
        p->invalidated=true;
        ok=recent_retire(p->recentPath,drive,false) && recent_retire(p->indexPath,drive,true) && recovery_batch(p);
    }
    ULONGLONG last=GetTickCount64(),observed=last;
    for(size_t k=0;k<p->count;k++){
        CacheItem *i=p->items+k;if(!i->selected)continue;
        if(GetTickCount64()-observed>=200){observe_apps(&apps);observed=GetTickCount64();}
        const CuRule *rule=&page->result.items[i->hit->row].rule;
        i->reason=stopped(page)?STOPPED:!ok?CACHE_ERROR:cu_app(&apps,rule)!=CU_NO?BUSY_FILE:verify(page,i,move);
        if(i->reason==MOVED){p->moved++;p->bytes+=i->hit->file.logical_bytes;p->possible+=i->hit->file.allocated_bytes;}
        else if(i->reason==STOPPED)p->cancelled=true;
        else if(i->reason!=AVAILABLE)p->rejected++;
        InterlockedIncrement64(&p->progress);
        if(GetTickCount64()-last>45){
            last=GetTickCount64();
            if(!InterlockedExchange(&page->queued,1))PostMessageW(page->window,CU_NOTIFY,0,0);
        }
#ifdef CU_FIXTURE
        if(move && p->moved==1 && p->pause && p->proceed){
            SetEvent(p->pause);HANDLE waits[]={page->cancel,p->proceed};
            WaitForMultipleObjects(2,waits,FALSE,15000);
        }
#endif
    }
    if(!move && stopped(page))p->cancelled=true;
    if(move)p->afterKnown=available_space(p,&p->after);
    if(SUCCEEDED(hr))CoUninitialize();
    PostMessageW(page->window,CU_NOTIFY,0,0);return 0;
}
bool cache_start(App *a,CleanupPage *page,int stage)
{
    CachePlan *p=page->plan;
    if(!p || page->thread || page->restored || !page->completed || a->closing || a->page!=4 ||
       a->report || im_busy(a) || ex_busy(a) || a->job.thread || recent_busy(a) || !a->indexes ||
       !p->sums[CU_GROUPS].count || !((stage==CHECKING && p->stage==REVIEW) || (stage==MOVING && p->stage==ASK)))return false;
    if(!am_lock(a,true))return false;
    if(!p->recentPath){
        wchar_t *folder=_wcsdup(a->settingsPath);
        if(folder && wcsrchr(folder,L'\\')){
            *wcsrchr(folder,L'\\')=0;p->recentPath=ds_join(folder,L"results.db");
        }
        free(folder);
    }
    if(!p->indexPath)p->indexPath=_wcsdup(a->indexes->db);
    int previous=p->stage;
    if(stage==CHECKING){
        for(size_t k=0;k<p->count;k++)p->items[k].requested=p->items[k].selected;
        p->requested=p->sums[CU_GROUPS].count;p->rejected=0;p->cancelled=false;}
    p->selected=p->sums[CU_GROUPS].count;page->handling=true;p->stage=stage;p->progress=0;
    page->cancel=CreateEventW(NULL,TRUE,FALSE,NULL);
    if(page->cancel && p->recentPath && p->indexPath)page->thread=CreateThread(NULL,0,process_plan,page,0,NULL);
    if(page->thread)return true;
    if(page->cancel)CloseHandle(page->cancel);
    page->cancel=NULL;p->stage=previous;page->handling=false;am_unlock(a);return false;
}
void cache_finish(App *a,CleanupPage *page)
{
    CachePlan *p=page->plan;page->handling=false;
    if(p->stage==CHECKING){
        for(size_t k=0;k<p->count;k++){
            CacheItem *i=p->items+k;
            if(!i->selected || i->reason==AVAILABLE || i->reason==STOPPED)continue;
            cache_select(p,i,false);i->allowed=false;
            p->sums[i->group].possible--;p->sums[CU_GROUPS].possible--;
            p->sums[i->group].eligible-=i->hit->file.logical_bytes;
            p->sums[CU_GROUPS].eligible-=i->hit->file.logical_bytes;
        }
        p->stage=p->cancelled?REVIEW:p->sums[CU_GROUPS].count?ASK:FINISHED;
    }else{
        p->stage=FINISHED;page->retired=true;
        if(p->invalidated){
            int slot=towupper(p->local[4])-L'A';
            if(slot>=0 && slot<26)summary_free(a->results+slot);
            wchar_t drive[]={p->local[4],L':',L'\\',0};
            Inventory *views[]={&a->browser->cache,&a->browser->parked};
            for(size_t j=0;j<ARRAYSIZE(views);j++)
                if(!views[j]->scope || StrStrIW(views[j]->scope,drive))views[j]->stale=true;
            recent_invalidate(a);
            if(a->indexes && !im_busy(a))ix_free(&a->indexes->list);
            if(!a->closing)volume_start(a);
        }
    }
    if(a->page==4){a->scroll=0;a->focus=a->hot=a->pressed=-1;}
}
