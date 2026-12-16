#include "private.h"
#include <shlwapi.h>

/* uv can install an NTFS hard link from its wheel cache. Applying a folder
   role to all names of the same object would be wrong. Only permit a pair
   with BOTH names present, on a distinct fixed NTFS volume, outside the
   excluded volume. This exception never grants a general alias reader. */
static bool volume_ok(const DsvmFile *f,const wchar_t *private_guid,int *status)
{
    const wchar_t *p=f->path;
    if(!p||!f->volume_guid||!*f->volume_guid||!_wcsicmp(f->volume_guid,private_guid)||
        wcsncmp(p,L"\\\\?\\",4)||p[4]<L'A'||p[4]>L'Z'||p[4]==L'C'||p[5]!=L':'||p[6]!=L'\\')return false;
    int *current=status+(p[4]-L'A');
    if(!*current){
        wchar_t root[4]={p[4],L':',L'\\',0},guid[64],fs[64];
        *current=-1;
        if(!ds_private_volume(p)&&!ds_local_root(root)&&GetDriveTypeW(root)==DRIVE_FIXED&&
           GetVolumeNameForVolumeMountPointW(root,guid,64)&&!_wcsicmp(guid,f->volume_guid)&&
           GetVolumeInformationW(root,NULL,0,NULL,NULL,NULL,fs,64)&&eq(fs,L"NTFS"))*current=1;
    }
    return *current==1;
}
static uint32_t venv(const SRun *s,uint32_t d)
{
    for(unsigned depth=0;d!=SEM_NO&&depth<64;d=sem_parent(s,d),depth++){
        if(!eq(dname(s,d),L"site-packages"))continue;
        uint32_t lib=sem_parent(s,d);
        if(lib==SEM_NO||!eq(dname(s,lib),L"lib"))return SEM_NO;
        uint32_t root=sem_parent(s,lib);
        if(root==SEM_NO||sem_find(s,root,L"pyvenv.cfg")==SEM_NO||
           sem_find(s,sem_child(s,root,L"Scripts"),L"python.exe")==SEM_NO)return SEM_NO;
        return root;
    }
    return SEM_NO;
}
static bool matching(const SRun *s,uint32_t a,uint32_t b)
{
    const DsvmFile *inst=sf(s,a),*cache=sf(s,b);
    const wchar_t *site=StrStrIW(inst->path,L"\\Lib\\site-packages\\");
    const wchar_t *bucket=StrStrIW(cache->path,L"\\uv\\archive-v0\\");
    if(!site||!bucket||StrStrIW(site+1,L"\\Lib\\site-packages\\")||
       StrStrIW(bucket+1,L"\\uv\\archive-v0\\"))return false;
    site+=wcslen(L"\\Lib\\site-packages\\");bucket+=wcslen(L"\\uv\\archive-v0\\");
    size_t len=wcscspn(bucket,L"\\");
    if(len<8||len>96||bucket[len]!=L'\\'||!eq(site,bucket+len+1))return false;
    for(size_t j=0;j<len;j++){
        wchar_t v=bucket[j];
        if(!((v>='a'&&v<='z')||(v>='A'&&v<='Z')||(v>='0'&&v<='9')||v=='-'||v=='_'))return false;
    }
    return venv(s,sd(s,a))!=SEM_NO;
}
void sem_package_pairs(SRun *s)
{
    DsvmSemantic *o=s->out;
    int status[26]={0};wchar_t hidden[64];
    if(!GetVolumeNameForVolumeMountPointW(L"C:\\",hidden,64)||!*hidden)return;
    for(uint32_t i=0;i<o->count;i++){
        if(!(i%2048)&&(!sem_tick(s,SEM_MANIFESTS,i,o->count)||!sem_time(s)))return;
        const DsvmEntry *item=s->a->entries+i;
        uint32_t j=(uint32_t)item->owner;
        /* A focused review keeps unrelated rows intact. Retain both
           directions for any reviewed path or supporting companion.
           Access and identity checks below remain mandatory for a pair. */
        if(j>=o->count||(s->review&&!s->review[i]&&!s->review[j]))continue;
        if(i==j||!(o->rows[i].evidence&SE_ALIAS)||s->a->entries[j].paths!=2||
           !s->a->entries[j].consistent)continue;
        const DsvmFile *a=sf(s,i),*b=sf(s,j);
        if(a->links!=2||b->links!=2||a->attributes&FILE_ATTRIBUTE_ENCRYPTED||
           !ds_same_state(a,b)||ds_policy(a->attributes)!=DSVM_IO||!eq(a->name,b->name)||
           !volume_ok(a,hidden,status)||!volume_ok(b,hidden,status)||a->path[4]!=b->path[4])continue;
        bool left=matching(s,i,j);
        if(!left&&!matching(s,j,i))continue;
        if(sem_skip_row(s,i)||sem_skip_row(s,j))continue;
        if(left)o->rows[i].cache_copy=j+1;
        else o->rows[j].cache_copy=i+1;
    }
}
/* Only installed, declared modules may be read. The companion is opened
   for attributes with deletion sharing disabled. Both handle identities,
   change times and complete link counts are checked again on close. */
bool sem_pair_eligible(const SRun *s,uint32_t i)
{
    const SemFile *r=s->out->rows+i;
    const DsvmFile *f=sf(s,i);
    if(!r->cache_copy||r->cache_copy>s->out->count||f->links!=2||ds_private_volume(f->path)||
        (r->evidence&(SE_OWNER_CLASH|SE_WEAK_ID|SE_CHANGED|SE_DENIED)))return false;
    uint32_t copy=r->cache_copy-1;const DsvmFile *b=sf(s,copy);
    if(!ds_same_state(f,b)||sem_skip_content(b)||ds_private_volume(b->path))return false;
    if(suffix(dname(s,sd(s,i)),L".dist-info")&&(eq(f->name,L"WHEEL")||eq(f->name,L"METADATA")))return true;
    if(!r->member||!(r->evidence&SE_WHEEL))return false;
    const wchar_t *x=f->extension;
    return eq(x,L"py")||eq(x,L"pyi")||eq(x,L"h")||eq(x,L"hpp")||eq(x,L"hxx")||
        eq(x,L"cuh")||eq(x,L"js")||eq(x,L"pyd")||eq(x,L"dll")||eq(x,L"lib")||
        eq(x,L"woff")||eq(x,L"woff2")||eq(x,L"ttf")||eq(x,L"png");
}
void sem_pair_observations(SRun *s)
{
    DsvmSemantic *o=s->out;
    for(uint32_t k=0;k<o->count;k++){
        if(!(k%512)&&(!sem_tick(s,SEM_HEADERS,k,o->count)||!sem_time(s)))return;
        uint32_t i=s->order[k];SemFile *r=o->rows+i;
        if(!r->cache_copy||!r->member||!(r->evidence&SE_WHEEL))continue;
        const DsvmFile *f=sf(s,i);
        if(!r->pair_checked&&!r->format&&s->opt.mode!=SEM_BASIC&&sem_pair_eligible(s,i)){
            const wchar_t *x=f->extension;
            if(eq(x,L"py")||eq(x,L"pyi")||eq(x,L"js"))sem_package_text(s,i,eq(x,L"js"));
            else if(eq(x,L"h")||eq(x,L"hxx")||eq(x,L"hpp")||eq(x,L"cuh"))sem_compiler_header(s,i);
        }
        uint32_t j=r->cache_copy-1;SemFile *cache=o->rows+j;
        if(!r->pair_checked||!f->logical_bytes||
           ((r->evidence|cache->evidence)&(SE_WEAK_ID|SE_DENIED|SE_CHANGED|SE_LIMIT|SE_CLASH|SE_INVALID|SE_OWNER_CLASH)))continue;
        /* This is a second path to that exact physical object, not a
           prediction for a directory neighbour. No scope or final label
           is inherited. Only the shared byte-level structural fields pass. */
        if(r->format&&r->hint==cache->hint&&r->format==r->hint){
            cache->format=r->format;cache->evidence|=r->evidence&(SE_HEADER|SE_BINARY_DLL|SE_BINARY_EXE);
        }
        if(r->extra&SX_SOURCE)cache->extra|=SX_SOURCE;
        cache->pair_checked=true;cache->evidence|=SE_NEIGHBOR;
        cache->peer=i+1;o->peer_checks++;
    }
}
