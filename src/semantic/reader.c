#include "private.h"
#include "sensitive.h"
bool sem_skip_content(const DsvmFile *f){return sem_sensitive_path(f);}
/* Only whitelisted headers or package metadata can reach this reader.
   Unresolved aliases, encrypted files, recalled data and stale rows are
   ineligible. A fully enumerated off-system uv pair is separately pinned. */
static bool matches(HANDLE h,const DsvmFile *f)
{
    FILE_ID_INFO id;
    BY_HANDLE_FILE_INFORMATION info;
    FILE_BASIC_INFO basic;
    return GetFileInformationByHandleEx(h,FileIdInfo,&id,sizeof(id))&&
        id.VolumeSerialNumber==f->volume_serial&&!memcmp(id.FileId.Identifier,f->file_id,16)&&
        GetFileInformationByHandle(h,&info)&&info.nNumberOfLinks==f->links&&
        info.dwFileAttributes==f->attributes&&ds_policy(info.dwFileAttributes)==DSVM_IO&&
        info.nFileSizeHigh==(DWORD)(f->logical_bytes>>32)&&info.nFileSizeLow==(DWORD)f->logical_bytes&&
        !CompareFileTime(&info.ftLastWriteTime,&f->modified)&&!CompareFileTime(&info.ftCreationTime,&f->created)&&
        GetFileInformationByHandleEx(h,FileBasicInfo,&basic,sizeof(basic))&&basic.ChangeTime.QuadPart==f->change_time;
}
/* Short-lived intra-run reuse of ALREADY pinned paths. Only off the
   protected volume. Pin the entire chain, use its normalized volume GUID,
   and accept only an immediate literal sibling. Each child still gets a
   fresh non-following handle and the same before/after identity checks. */
enum { PIN_COUNT=12, PIN_CHARS=1024 };
typedef struct SPin {
    DsGuard held;
    wchar_t base[PIN_CHARS],volume_path[PIN_CHARS];
    ULONGLONG until,used;
    size_t length;
    unsigned remaining;
} SPin;
static void unpin(SPin *p)
{
    ds_guard_close(&p->held);SecureZeroMemory(p,sizeof(*p));
}
void sem_release_pins(SRun *s)
{
    if(!s->pins)return;
    for(size_t i=0;i<PIN_COUNT;i++)if(s->pins[i].length)unpin(s->pins+i);
    free(s->pins);s->pins=NULL;
}
static bool ordinary(const DsvmFile *f)
{
    return f->volume_guid&&!wcsncmp(f->volume_guid,L"\\\\?\\Volume{",11)&&
        wcslen(f->volume_guid)==49&&f->volume_guid[47]=='}'&&f->volume_guid[48]=='\\'&&
        f->path&&!wcsncmp(f->path,L"\\\\?\\",4)&&f->path[4]>='A'&&f->path[4]<='Z'&&
        f->path[4]!='C'&&f->path[5]==':'&&f->path[6]=='\\'&&f->path[7];
}
static void keep(SRun *s,const DsvmFile *f,DsGuard *g)
{
    if(s->opt.no_cache||s->stage>SEM_HEADERS||g->count<2||g->count>32||!ordinary(f)||ds_private_volume(f->path))return;
    const wchar_t *slash=wcsrchr(f->path,'\\');
    if(!slash||slash-f->path<8||slash-f->path>750)return;
    size_t len=(size_t)(slash-f->path);
    wchar_t path[PIN_CHARS];
    DWORD n=GetFinalPathNameByHandleW(g->pins[g->count-1],path,PIN_CHARS,FILE_NAME_NORMALIZED|VOLUME_NAME_GUID);
    if(n>=PIN_CHARS||n!=len-7+49||_wcsnicmp(path,f->volume_guid,49)||
       wcsncmp(path+49,f->path+7,len-7))return;
    if(!s->pins){s->pins=calloc(PIN_COUNT,sizeof(SPin));if(!s->pins)return;}
    SPin *p=s->pins;
    for(int j=1;j<PIN_COUNT;j++)if(s->pins[j].used<p->used)p=s->pins+j;
    if(p->length)unpin(p);
    p->held.pins=g->pins;p->held.count=g->count;g->pins=NULL;g->count=0;
    p->length=len;memcpy(p->base,f->path,len*sizeof(wchar_t));p->base[len]=0;
    memcpy(p->volume_path,path,(n+1)*sizeof(wchar_t));p->remaining=80;
    p->used=GetTickCount64();p->until=p->used+110;
}
static DWORD open_checked(SRun *s,const DsvmFile *f,DWORD access,DsGuard *g)
{
    if(s->pins&&ordinary(f)&&!ds_protected_path(f->path)){
        ULONGLONG now=GetTickCount64();
        for(unsigned j=0;j<PIN_COUNT;j++){
            SPin *p=s->pins+j;
            if(!p->length)continue;
            if(now>=p->until||!p->remaining){unpin(p);continue;}
            if(wcsncmp(p->base,f->path,p->length)||f->path[p->length]!='\\'||
               _wcsnicmp(f->volume_guid,p->volume_path,49))continue;
            const wchar_t *child=f->path+p->length+1;
            if(!*child||wcscmp(child,f->name)||wcspbrk(child,L"\\/:?*<>|\"")||
               eq(child,L".")||eq(child,L".."))continue;
            wchar_t current[PIN_CHARS];
            if(wcslen(child)>255||swprintf(current,PIN_CHARS,L"%ls\\%ls",p->volume_path,child)<0)continue;
            p->remaining--;p->used=now;
            DWORD a=GetFileAttributesW(current);
            if(a==INVALID_FILE_ATTRIBUTES)return GetLastError();
            if(ds_policy(a)!=DSVM_IO||a&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_ENCRYPTED))return ERROR_ACCESS_DENIED;
            *g=(DsGuard){0};
            g->h=CreateFileW(current,access|FILE_READ_ATTRIBUTES,FILE_SHARE_READ,NULL,OPEN_EXISTING,
                FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_OPEN_NO_RECALL,NULL);
            if(g->h==INVALID_HANDLE_VALUE)return GetLastError();
            s->out->parent_reuses++;
            return ERROR_SUCCESS;
        }
    }
    return ds_guard_open_share(f->path,access,false,FILE_SHARE_READ,true,g);
}
static bool reader_open(SRun *s,uint32_t i,SReader *rd,DWORD access)
{
    SemFile *row=&s->out->rows[i];
    const DsvmFile *f=sf(s,i);
    *rd=(SReader){0};
    if(s->opt.metadata_only||!s->kb||(s->review&&!s->review[i]))return false;
    bool restricted=sem_skip_content(f);
    if(s->metadata_flags)s->metadata_flags[i]=(BYTE)(restricted?2:1);
    if(restricted){row->evidence|=SE_OPAQUE;s->out->skipped++;return false;}
    bool paired=f->links==2&&row->cache_copy&&sem_pair_eligible(s,i);
    if(!f->identity_known||!f->change_known||(!paired&&f->links!=1)||f->attributes&FILE_ATTRIBUTE_ENCRYPTED||
       ds_policy(f->attributes)!=DSVM_IO||!s->a->entries[s->a->entries[i].owner].consistent){
        row->evidence|=SE_WEAK_ID;s->out->skipped++;return false;
    }
    if(!sem_time(s)||s->out->probes>=s->opt.max_probes||s->out->bytes_read>=s->opt.max_read_bytes){
        row->evidence|=SE_LIMIT;s->out->limited=true;return false;
    }
    if(paired){
        if(s->opt.max_probes-s->out->probes<2){row->evidence|=SE_LIMIT;s->out->limited=true;return false;}
        s->out->probes++;rd->other=sf(s,row->cache_copy-1);
        if(open_checked(s,rd->other,FILE_READ_ATTRIBUTES,&rd->companion)){
            row->evidence|=SE_DENIED;s->out->denied++;return false;
        }
        if(!matches(rd->companion.h,rd->other)){
            row->evidence|=SE_CHANGED;s->out->skipped++;ds_guard_close(&rd->companion);return false;
        }
    }
    s->out->probes++;
    if(open_checked(s,f,access,&rd->guard)){
        if(paired)ds_guard_close(&rd->companion);
        s->out->denied++;row->evidence|=SE_DENIED;return false;
    }
    if(!matches(rd->guard.h,f)){
        if(paired)ds_guard_close(&rd->companion);
        row->evidence|=SE_CHANGED;s->out->skipped++;ds_guard_close(&rd->guard);return false;
    }
    rd->run=s;rd->id=i;rd->source=f;
    return true;
}
bool sem_open_attributes(SRun *s,uint32_t i,SReader *rd)
{
    return reader_open(s,i,rd,FILE_READ_ATTRIBUTES);
}
bool sem_open(SRun *s,uint32_t i,SReader *rd)
{
    return reader_open(s,i,rd,GENERIC_READ);
}
bool sem_read(SReader *r,uint64_t offset,void *buffer,DWORD n)
{
    SRun *s=r->run;
    SemFile *row=&s->out->rows[r->id];
    if(n>SEM_META_MAX||offset>INT64_MAX||offset>r->source->logical_bytes||
       n>r->source->logical_bytes-offset)return false;
    if(n>s->opt.max_read_bytes-s->out->bytes_read||!sem_time(s)){
        row->evidence|=SE_LIMIT;s->out->limited=true;return false;
    }
    DWORD got=0;LARGE_INTEGER o;o.QuadPart=(LONGLONG)offset;
    if(!SetFilePointerEx(r->guard.h,o,NULL,FILE_BEGIN)||!ReadFile(r->guard.h,buffer,n,&got,NULL)||got!=n){
        row->evidence|=SE_DENIED;s->out->denied++;return false;
    }
    s->out->bytes_read+=got;return true;
}
bool sem_close(SReader *r)
{
    bool ok=matches(r->guard.h,r->source);
    if(r->other){
        ok=ok&&matches(r->companion.h,r->other);
        if(ok)keep(r->run,r->other,&r->companion);
        ds_guard_close(&r->companion);
        r->run->out->rows[r->id].pair_checked=ok;
    }
    if(!ok){r->run->out->rows[r->id].evidence|=SE_CHANGED;r->run->out->skipped++;}
    if(ok)keep(r->run,r->source,&r->guard);
    ds_guard_close(&r->guard);r->run=NULL;
    return ok;
}
char *sem_metadata(SRun *s,uint32_t i,DWORD limit,size_t *size)
{
    *size=0;
    if(i==SEM_NO)return NULL;
    uint64_t len=sf(s,i)->logical_bytes;
    if(!len||len>limit||len>SEM_META_MAX)return NULL;
    SReader r;
    if(!sem_open(s,i,&r))return NULL;
    char *p=malloc((size_t)len+1);
    bool ok=p&&sem_read(&r,0,p,(DWORD)len);
    if(!sem_close(&r)||!ok||memchr(p,0,(size_t)len)){free(p);return NULL;}
    *size=(size_t)len;p[len]=0;
    return p;
}
