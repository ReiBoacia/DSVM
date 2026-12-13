#include "dsvm/automation.h"
#include "analysis_internal.h"
#include <bcrypt.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

/* v1 is a little-endian Windows x64 format. No pointers or queue handles on disk.
   Reject any ABI drift before appending data, even in a different compiler. */
_Static_assert(sizeof(AuIdentity)==160 && sizeof(AuSpec)==248 && sizeof(AuRecord)==64 &&
               sizeof(AuMonitor)==208 && sizeof(AuHeader)==2080,"automation v1 ABI");
typedef struct {HANDLE file; BCRYPT_HASH_HANDLE hash; uint64_t remaining; bool writing;} Stream;
static bool chunk(Stream *s,void *data,DWORD n)
{
    DWORD got;
    if(s->writing){
        if(!WriteFile(s->file,data,n,&got,NULL) || got!=n)return false;
    }else{
        if(n>s->remaining || !ReadFile(s->file,data,n,&got,NULL) || got!=n)return false;
        s->remaining-=n;
    }
    return BCryptHashData(s->hash,data,n,0)>=0;
}
static bool guid_ok(const wchar_t *p)
{
    return !wcsncmp(p,L"\\\\?\\Volume{",11) && !p[49] && p[47]==L'}' && p[48]==L'\\' &&
           wcslen(p)==49;
}
static bool payload(Stream *s,AuModel *m)
{
    const BYTE magic[8]={'D','S','V','M','A','U',1,0};
    BYTE id[8];memcpy(id,magic,sizeof(id));
    AuHeader *h=&m->h;
    if(!chunk(s,id,sizeof(id)) || memcmp(magic,id,sizeof(id)) || !chunk(s,h,sizeof(*h)) ||
       h->version!=1 || h->options>15 || h->records>AU_RECORDS)return false;
    for(unsigned i=0;i<h->records;i++)if(h->log[i].state>AU_DISABLED || h->log[i].notice>AU_UNCONFIRMED)return false;
    if(!s->writing){
        if((uint64_t)h->count*sizeof(AuSpec)+(uint64_t)h->disks*sizeof(AuMonitor)>s->remaining)return false;
        if(h->count && !(m->tasks=calloc(h->count,sizeof(AuTask))))return false;
        if(h->disks && !(m->volumes=calloc(h->disks,sizeof(AuMonitor))))return false;
    }
    for(unsigned i=0;i<h->disks;i++){
        AuMonitor *v=m->volumes+i;
        if(!chunk(s,v,sizeof(*v)) || !guid_ok(v->guid) || v->root[3] ||
           v->flags>15 || !(v->flags&(AU_FREE|AU_USED)) || !v->period || !v->cooldown ||
           !v->gib || !v->percent || v->percent>100 || v->state>AU_UNKNOWN ||
           v->latched>AU_CRITICAL || v->notice>AU_UNCONFIRMED || v->sampled<0 || v->alerted<0)return false;
        for(unsigned j=0;j<i;j++)if(!_wcsicmp(v->guid,m->volumes[j].guid))return false;
    }
    uint64_t prior=0;
    for(unsigned i=0;i<h->count;i++){
        AuTask *t=m->tasks+i;
        AuSpec *a=&t->spec;AuSchedule *p=&a->plan;
        if(!chunk(s,a,sizeof(*a)) || a->id<=prior || a->id>h->serial ||
           a->name[79] || !a->name[0] || !a->count || a->flags>127 || (a->flags&96)==96 ||
           p->cycle>AU_INTERVAL || p->hour>23 || p->minute>59 || p->weekday>6 ||
           !p->day || p->day>31 || !p->interval || p->next<0 || p->watermark<0 || p->civil<0 ||
           a->state>AU_DISABLED || a->result>AU_DISABLED)return false;
        prior=a->id;
        if(!s->writing && (a->count>s->remaining/sizeof(AuIdentity) ||
           !(t->targets=calloc(a->count,sizeof(AuTarget)))))return false;
        for(unsigned j=0;j<a->count;j++){
            AuTarget *r=t->targets+j;
            if(!chunk(s,&r->ref,sizeof(r->ref)) || !guid_ok(r->ref.guid))return false;
            unsigned n=r->ref.length;
            if(n<8 || n>32767 || (!s->writing && !(r->path=calloc(n,sizeof(wchar_t)))) ||
               !chunk(s,r->path,n*2) || r->path[n-1] || wcslen(r->path)!=n-1 ||
               wcsncmp(r->path,L"\\\\?\\",4) || r->path[5]!=L':' || r->path[6]!=L'\\')return false;
        }
    }
    return true;
}
static bool transfer(HANDLE file,AuModel *m,bool writing)
{
    BCRYPT_ALG_HANDLE alg=NULL;
    Stream s={file,NULL,0,writing};
    LARGE_INTEGER size={0};BYTE actual[32],expected[32];DWORD n;
    if(!writing && (!GetFileSizeEx(file,&size) || size.QuadPart<32))return false;
    if(!writing)s.remaining=(uint64_t)size.QuadPart-32;
    bool ok=BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,NULL,0)>=0 &&
        BCryptCreateHash(alg,&s.hash,NULL,0,NULL,0,0)>=0 && payload(&s,m) &&
        BCryptFinishHash(s.hash,actual,32,0)>=0;
    if(ok && writing)ok=WriteFile(file,actual,32,&n,NULL) && n==32 && FlushFileBuffers(file);
    else if(ok)ok=!s.remaining && ReadFile(file,expected,32,&n,NULL) && n==32 && !memcmp(expected,actual,32);
    if(s.hash)BCryptDestroyHash(s.hash);
    if(alg)BCryptCloseAlgorithmProvider(alg,0);
    return ok;
}
bool au_load(const wchar_t *path,AuModel *m)
{
    *m=(AuModel){0};m->h.version=1;
    HANDLE f=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,
                        FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_OPEN_NO_RECALL,NULL);
    if(f==INVALID_HANDLE_VALUE)return GetLastError()==ERROR_FILE_NOT_FOUND;
    BY_HANDLE_FILE_INFORMATION info;
    bool ok=GetFileInformationByHandle(f,&info) && info.nNumberOfLinks==1 &&
        ds_policy(info.dwFileAttributes)==DSVM_IO && transfer(f,m,false);
    CloseHandle(f);
    if(!ok)au_free(m);
    return ok;
}
bool au_save(const wchar_t *path,const AuModel *m)
{
    wchar_t *tmp=calloc(32768,sizeof(*tmp));
    if(!tmp)return false;
    bool ok=false;
    if(swprintf(tmp,32768,L"%ls.%lu.%llu.tmp",path,GetCurrentProcessId(),GetTickCount64())>0){
        HANDLE file=CreateFileW(tmp,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
        if(file!=INVALID_HANDLE_VALUE){
            AuModel view=*m;view.h.version=1;
            ok=transfer(file,&view,true);
            if(!CloseHandle(file))ok=false;
            ok=ok && MoveFileExW(tmp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
            if(!ok)DeleteFileW(tmp);
        }
    }
    free(tmp);
    return ok;
}
/* One owner per physical profile directory, including alternate spellings. */
HANDLE au_owner(const wchar_t *path)
{
    wchar_t *dir=NULL;
    if(ds_path(path,&dir))return NULL;
    wchar_t *end=wcsrchr(dir,L'\\');
    if(!end){free(dir);return NULL;}
    end[end==dir+6?1:0]=0;
    DsGuard g={0};FILE_ID_INFO id={0};
    bool ok=!ds_guard_open(dir,0,true,&g) && g.h && g.h!=INVALID_HANDLE_VALUE && GetFileInformationByHandleEx(g.h,FileIdInfo,&id,sizeof(id));
    ds_guard_close(&g);free(dir);
    if(!ok)return NULL;
    wchar_t key[128];int n=swprintf(key,128,L"Global\\DSVM.Au1.%016llx.",id.VolumeSerialNumber);
    for(int i=0;i<16;i++)swprintf(key+n+2*i,3,L"%02x",id.FileId.Identifier[i]);
    HANDLE h=CreateMutexW(NULL,FALSE,key);
    if(h && GetLastError()==ERROR_ALREADY_EXISTS){CloseHandle(h);return NULL;}
    return h;
}
