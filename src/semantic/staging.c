#include "relationship.h"
#include <wctype.h>
/* Only lookup inventory IDs. No stage-provided text is ever used in an open,
   directory enumeration or joined to a filesystem path. Whole-list commit. */
enum { STAGE_NON=1u,STAGE_VIRTUAL=2u,STAGE_DEBUG=4u };
typedef struct {
    uint32_t root,which,rows,hit,cap,items,packed,related,entry,desc;
    uint32_t *indexes;
    uint64_t *seen;
    size_t slots;
    bool mod;
} SList;
static bool timestamp(const char *s)
{
    static const char pattern[]="0000-00-00T00:00:00.000Z";
    if(strlen(s)!=sizeof(pattern)-1)return false;
    for(size_t j=0;j<sizeof(pattern)-1;j++)
        if(pattern[j]=='0'?(s[j]<'0'||s[j]>'9'):s[j]!=pattern[j])return false;
#define DB(n) ((s[n]-'0')*10+(s[(n)+1]-'0'))
    SYSTEMTIME t={0};FILETIME file;
    t.wYear=(WORD)(DB(0)*100+DB(2));t.wMonth=(WORD)DB(5);t.wDay=(WORD)DB(8);
    t.wHour=(WORD)DB(11);t.wMinute=(WORD)DB(14);t.wSecond=(WORD)DB(17);
#undef DB
    /* Windows epoch values are allowed in packaged virtual entries.
       This timestamp validates grammar, never file identity or recency. */
    return t.wYear>=1601&&t.wYear<=2199&&SystemTimeToFileTime(&t,&file);
}
static bool clean_piece(const wchar_t *w,size_t n)
{
    if(!n||n>255||w[n-1]=='.'||w[n-1]==' ')return false;
    for(size_t j=0;j<n;j++){
        wchar_t c=w[j];
        if(c<32||wcschr(L"\\:*?<>\"|",c)||(c>=0x202a&&c<=0x202e)||(c>=0x2066&&c<=0x2069))return false;
    }
    return true;
}
static bool distinct(SList *r,const wchar_t *p)
{
    uint64_t h=UINT64_C(14695981039346656037);
    for(;*p;p++)h=(h^(uint64_t)towlower(*p))*UINT64_C(1099511628211);
    h|=1;size_t at=(size_t)(h>>1)&(r->slots-1);
    for(unsigned j=0;j<128;j++,at=(at+1)&(r->slots-1)){
        if(r->seen[at]==h)return false;
        if(!r->seen[at]){r->seen[at]=h;return true;}
    }
    return false;
}
static bool entry(SRun *s,SList *r,char *line)
{
    if(r->rows>=r->cap)return false;
    if(!r->rows&&!strncmp(line,"\xef\xbb\xbf",3))line+=3;
    char *tab=strchr(line,'\t');
    if(!tab||!timestamp(tab+1))return false;
    *tab=0;
    wchar_t path[1024];
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,line,-1,path,SEM_CAP(path))||
       !distinct(r,path))return false;
    uint32_t d=r->root;bool within=!r->mod;
    unsigned level=0;wchar_t *p=path;
    for(;;){
        wchar_t *slash=wcschr(p,'/');
        if(slash)*slash=0;
        if(++level>48||!clean_piece(p,wcslen(p)))return false;
        if(!slash)break;
        if(r->mod&&!within){
            if(eq(p,dname(s,r->root)))within=true;
        }else if(d!=SEM_NO){
            d=sem_child(s,d,p);
            if(d!=SEM_NO&&s->out->dirs[d].loc.scope_root!=s->out->dirs[r->root].loc.scope_root)d=SEM_NO;
        }
        p=slash+1;
    }
    r->rows++;
    if(within)r->related++;
    if(within&&(suffix(p,L".uasset")||suffix(p,L".uexp")||suffix(p,L".umap")||suffix(p,L".ubulk")||
                suffix(p,L".locres")||suffix(p,L".ushaderbytecode")))r->packed++;
    if(!within||d==SEM_NO)return true;
    uint32_t i=sem_find(s,d,p);
    if(i==SEM_NO||i==r->entry||!sf(s,i)->logical_bytes||sf(s,i)->links!=1)return true;
    if(r->mod&&r->which==STAGE_NON&&i!=r->desc)return true;
    r->indexes[r->hit++]=i;
    return true;
}
static bool validate(SRun *s,SList *r)
{
    uint64_t size=sf(s,r->entry)->logical_bytes;
    if(size<27||size>(32u<<20))return false;
    r->cap=(uint32_t)(size/26)+1;
    if(r->cap>300000)r->cap=300000;
    r->slots=8;while(r->slots<3*r->cap)r->slots*=2;
    r->seen=calloc(r->slots,sizeof(uint64_t));r->indexes=calloc(r->cap,sizeof(uint32_t));
    BYTE *buf=malloc(65536);
    if(!r->seen||!r->indexes||!buf){free(buf);s->out->limited=true;return false;}
    SReader rd;bool ok=sem_open(s,r->entry,&rd);
    char line[4100];unsigned n=0;
    if(ok){
        for(uint64_t offset=0;offset<size&&ok;){
            DWORD amount=size-offset<65536?(DWORD)(size-offset):65536;
            ok=sem_read(&rd,offset,buf,amount)&&sem_tick(s,SEM_HEADERS,r->entry,s->out->count+1);
            for(DWORD j=0;j<amount&&ok;j++){
                BYTE ch=buf[j];
                if(!ch||n>=sizeof(line)-1){ok=false;break;}
                if(ch!='\n'){line[n++]=(char)ch;continue;}
                if(n&&line[n-1]=='\r')n--;
                line[n]=0;ok=n&&entry(s,r,line);n=0;
            }
            offset+=amount;
        }
        if(n&&ok){line[n]=0;ok=entry(s,r,line);}
        ok=sem_close(&rd)&&ok;
    }
    SecureZeroMemory(buf,65536);free(buf);
    return ok&&r->rows>0;
}
static uint32_t choose(SRun *s,uint32_t d,const wchar_t *prefix)
{
    static const wchar_t *const tail[]={L"Win64.txt",L"Windows.txt"};
    uint32_t result=SEM_NO;
    for(unsigned k=0;k<SEM_CAP(tail);k++){
        wchar_t label[72];swprintf(label,SEM_CAP(label),L"%ls%ls",prefix,tail[k]);
        uint32_t i=sem_find(s,d,label);if(i==SEM_NO)continue;
        if(result!=SEM_NO)return SEM_NO;
        result=i;
    }
    return result;
}
void b3_stage(SRun *s,SBranch *tree,uint32_t root)
{
    static const wchar_t *const list[]={L"Manifest_NonUFSFiles_",L"Manifest_UFSFiles_",L"Manifest_DebugFiles_"};
    static const unsigned role[]={SDETAIL_NONUFS,SDETAIL_UFS,SDETAIL_DEBUGLIST};
    bool mod=tree[root].mod==root+1;
    for(unsigned k=0;k<SEM_CAP(list);k++){
        uint32_t i=choose(s,root,list[k]);
        if(i==SEM_NO||!b3_usable(s,i)||s->out->cancelled)continue;
        SList r={0};r.which=1u<<k;r.entry=i;r.root=root;r.mod=mod;r.desc=tree[root].descriptor-1;
        bool valid=validate(s,&r);
        /* A virtual list can be entirely packed. Only accept it with a
           physical staging anchor and a large enough set of real asset shapes. */
        if(valid&&r.which==STAGE_VIRTUAL){
            valid=(tree[root].stage&STAGE_NON)&&r.rows>=2&&r.packed>=1&&
                  (!mod||r.related==r.rows);
        }else if(valid){
            valid=r.hit>0&&r.hit*5>=r.rows*4&&(r.which==STAGE_DEBUG?(tree[root].stage&STAGE_NON)!=0:
                mod?(r.hit==1&&r.indexes[0]==r.desc):r.hit>=2);
        }
        if(valid){
            tree[root].stage|=r.which;s->out->stage_valid++;
            s->out->stage_lines+=r.rows;s->out->stage_matches+=r.hit;
            if(r.which==STAGE_VIRTUAL)s->out->stage_virtual+=r.rows-r.hit;
            SemFile *a=s->out->rows+i;
            a->checks|=SV_LIST|SV_CHECKED|(mod?SV_MOD:SV_UE);
            a->artifact=(BYTE)(mod?(r.which==STAGE_VIRTUAL?SDETAIL_MOD_ASSETS:SDETAIL_MOD_LIST):role[k]);
            a->encoding=SF_STAGE;
            for(unsigned j=0;j<r.hit;j++){
                SemFile *f=s->out->rows+r.indexes[j];
                if(f->checks&SV_DECLARED){
                    if(!(f->checks&SV_STAGED_CONFLICT))s->out->stage_collisions++;
                    f->checks|=SV_STAGED_CONFLICT;
                }else f->checks|=SV_DECLARED;
                if(r.which==STAGE_DEBUG)f->checks|=SV_DEBUG;
            }
        }else s->out->stage_rejected++;
        free(r.indexes);free(r.seen);
    }
}
