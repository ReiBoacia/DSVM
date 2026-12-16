#include "semantic_ui.h"
#include <shlwapi.h>
#include <string.h>
#define W(zh,en) ex_word(a,L##zh,L##en)
#define Z(zhText,enText) (zh?L##zhText:L##enText)
const wchar_t *sm_dimension(const App *a,unsigned k)
{
    switch(k){
    case SM_GROUPS:return W("位置","Location");
    case SM_TYPES:return W("类型","Type");
    case SM_USES:return W("用途","Purpose");
    case SM_PROGRAMS:return W("软件和游戏","Apps & games");
    case SM_DETAILS:return W("细分用途","Specific use");
    case SM_ATTRIBUTION:return W("归属状态","Ownership");
    case SM_STORES:return W("平台","Platform");
    case SM_OWNERS:return W("文件归属","Owner");
    case SM_MODULES:return W("模块","Module");
    default:return W("文件","Files");
    }
}
const wchar_t *sm_bucket(const DsvmSemantic *s,int dim,unsigned k,bool zh)
{
    switch(dim){
    case SM_GROUPS:return k?sem_group_name(k,zh):Z("所在范围待确认","Location not verified");
    case SM_TYPES:return k?sem_type_name(k,zh):Z("类型待确认","Type not verified");
    case SM_DETAILS:return sem_detail_name(k,zh);
    case SM_ATTRIBUTION:return sem_attribution_text(k,zh);
    case SM_USES:return k?sem_use_name(k,zh):Z("用途待确认","Purpose not verified");
    case SM_PROGRAMS:return k?sem_scope_title(s,k):Z("安装范围以外或归属待查","Outside or unverified install");
    case SM_OWNERS:return k?sem_scope_title(s,k):Z("文件归属待核对","Unverified membership");
    case SM_MODULES:return k?sem_scope_title(s,k):Z("无已核实的模块或模组","No verified module or mod");
    case SM_STORES:return k?sem_platform_name(k):Z("无已核实的平台","No verified platform");
    default:return L"";
    }
}
static int by_size(const void *left,const void *right)
{
    const SmRank *a=left,*b=right;
    if(a->bytes!=b->bytes)return a->bytes>b->bytes?-1:1;
    return (a->index>b->index)-(a->index<b->index);
}
static int by_name(const void *left,const void *right)
{
    const SmRank *a=left,*b=right;int x=CompareStringOrdinal(a->name,-1,b->name,-1,TRUE);
    return x==CSTR_LESS_THAN?-1:x==CSTR_GREATER_THAN?1:by_size(left,right);
}
static int bucket_size(const void *left,const void *right)
{
    const SmBucket *a=left,*b=right;
    if(a->bytes!=b->bytes)return a->bytes>b->bytes?-1:1;
    if(a->files!=b->files)return a->files>b->files?-1:1;
    return (a->key>b->key)-(a->key<b->key);
}
static int bucket_name(const void *left,const void *right)
{
    const SmBucket *a=left,*b=right;int x=CompareStringOrdinal(a->title,-1,b->title,-1,TRUE);
    return x==CSTR_LESS_THAN?-1:x==CSTR_GREATER_THAN?1:bucket_size(left,right);
}
static bool accept(const SmFilter *q,const SemFile *f,unsigned type,unsigned use,unsigned group,unsigned app,unsigned platform)
{
    if(q->role>=0&&(unsigned)q->role!=use)return false;
    if(q->type&&type+1!=q->type)return false;
    if(q->detail&&q->detail!=1u+(sem_known(f->facts[SL_DETAIL])?f->facts[SL_DETAIL].value:0u))return false;
    if(q->attribution&&q->attribution!=sem_attribution(f)+1u)return false;
    if(q->group&&group+1!=q->group)return false;
    if(q->app&&app+1!=q->app)return false;
    if(q->owner&&q->owner!=1u+(sem_known(f->owner_fact)?f->owner_fact.value:0u))return false;
    if(q->module&&q->module!=1u+(sem_known(f->module_fact)?f->module_fact.value:0u))return false;
    if(q->platform&&platform+1!=q->platform)return false;
    switch(q->filter){
    case SM_KNOWN:return use!=0;
    case SM_UNKNOWN:return !use;
    case SM_CONFLICT:return sem_any_conflict(f);
    case SM_MEMBER:return app!=0;
    case SM_MODEL:return (f->evidence&(SE_SO|SE_LRM))!=0;
    default:return true;
    }
}
/* One filter transaction, immutable snapshot and locale. Values point
   only at stable inventory strings, constant translations and product names.
   A collision needs exact pointer equality to reuse a previous match. */
typedef struct {const wchar_t *key[512];BYTE match[512];} SmTokens;
static bool contains(SmTokens *memo,const wchar_t *text,const wchar_t *term)
{
    if(!text||!*text)return false;
    uintptr_t a=(uintptr_t)text>>1;
    size_t slot=(a^(a>>7)^(a>>13))&511;
    if(memo->key[slot]!=text){
        memo->key[slot]=text;
        memo->match[slot]=(BYTE)(StrStrIW(text,term)!=NULL);
    }
    return memo->match[slot]!=0;
}
static bool text_match(const SmSet *s,uint32_t i,const wchar_t *term,bool zh,SmTokens *memo)
{
    const DsvmSemantic *o=&s->result;const SemFile *r=o->rows+i;
    if(!*term||contains(memo,s->inventory.entries[i].file.path,term)||
       (r->member&&contains(memo,sem_product_name(o,r->member),term))||
       (r->scope&&contains(memo,sem_scope_title(o,r->scope),term))||
       (r->product&&contains(memo,sem_product_name(o,r->product),term))||
       (r->publisher&&contains(memo,sem_product_name(o,r->publisher),term))||
       (r->owner_fact.value&&contains(memo,sem_relation_name(o,r->owner_fact,zh),term))||
       (r->module_fact.value&&contains(memo,sem_relation_name(o,r->module_fact,zh),term))||
       (r->layout_rule&&contains(memo,sem_layout_label(o,r->layout_rule,zh),term))||
       (r->store_kind&&contains(memo,sem_store_kind(r->store_kind,zh),term))||
       (r->directory_hint&&contains(memo,sem_directory_hint(r->directory_hint,zh),term))||
       (r->public_hint&&contains(memo,sem_suffix_hint(r->public_hint,zh),term))||
       (r->scope&&contains(memo,sem_catalog_note(o,r,zh),term))||
       contains(memo,sem_engine_note(r,zh),term)||contains(memo,sem_special(r,zh),term)||contains(memo,sem_need(r,zh),term)||
       (r->format&&contains(memo,sem_format_name(r->format),term)))return true;
    for(unsigned k=0;k<SL_COUNT;k++)
        if(r->facts[k].value&&contains(memo,sem_fact_name(o,r,k,zh),term))return true;
    return false;
}
DWORD sm_filter_rows(SemPanel *p)
{
    const SmSet *s=p->searching?&p->display:&p->incoming;
    const DsvmSemantic *o=&s->result;const DsvmAnalysis *d=&s->inventory;
    SmView *v=&p->next;const SmFilter *q=&v->spec;
    const int dim=q->dimension;size_t limit=0;
    switch(dim){
    case SM_GROUPS:limit=SG_COUNT;break;
    case SM_USES:limit=SU_COUNT;break;
    case SM_DETAILS:limit=SDETAIL_COUNT;break;
    case SM_ATTRIBUTION:limit=SA_COUNT;break;
    case SM_TYPES:limit=STY_COUNT;break;
    case SM_STORES:limit=SP_COUNT;break;
    case SM_PROGRAMS:case SM_OWNERS:case SM_MODULES:limit=o->product_count+1;break;
    default:break;
    }
    if(q->directory>d->dir_count||o->count>UINT32_MAX||o->count!=d->count||o->dir_count!=d->dir_count)
        return ERROR_INVALID_DATA;
    unsigned char *keep=NULL;
    if(q->directory){
        keep=calloc(d->dir_count,1);if(!keep)return ERROR_OUTOFMEMORY;
        /* Directories precede their children. One pass suffices, even on deep trees. */
        for(size_t j=0;j<d->dir_count;j++){
            size_t parent=d->dirs[j].directory.parent;
            keep[j]=(j+1==q->directory)||(parent<j&&keep[parent]);
        }
    }
    DWORD err=0;
    SmRank *rank=NULL;
    SmTokens memo={0};
    if(limit){
        v->buckets=calloc(limit,sizeof(*v->buckets));
        if(!v->buckets){err=ERROR_OUTOFMEMORY;goto done;}
    }else{
        v->ids=malloc((o->count+1)*sizeof(*v->ids));rank=malloc((o->count+1)*sizeof(*rank));
        if(!v->ids||!rank){err=ERROR_OUTOFMEMORY;goto done;}
    }
    for(uint32_t i=0;i<o->count;i++){
        if(!(i%512)&&WaitForSingleObject(p->stop,0)!=WAIT_TIMEOUT){err=ERROR_CANCELLED;goto done;}
        const DsvmEntry *e=d->entries+i;
        if(q->drive){
            const wchar_t *path=ex_path(e->file.path);
            if(!path||path[0]!=(wchar_t)(L'A'+q->drive-1)||path[1]!=L':')continue;
        }
        if(q->format&&q->format!=1u+(sem_known(o->rows[i].facts[SL_FORMAT])?o->rows[i].facts[SL_FORMAT].value:0u))continue;
        if(q->rcCard&&(!s->ledger.which||s->ledger.which[i]+1!=q->rcCard))continue;
        if(keep&&(e->directory>=d->dir_count||!keep[e->directory]))continue;
        const SemFile *r=o->rows+i;
        unsigned group=sem_known(r->facts[SL_SCOPE])?r->kind:0;
        unsigned use=sem_known(r->facts[SL_USE])?r->facts[SL_USE].value:0;
        unsigned type=sem_known(r->facts[SL_TYPE])?r->facts[SL_TYPE].value:0;
        bool install=group==SG_APP||group==SG_GAME||group==SG_PLATFORM;
        unsigned app=install?r->scope:0,platform=install?r->platform:0;
        if(!accept(q,r,type,use,group,app,platform)||!text_match(s,i,q->term,p->zh,&memo))continue;
        unsigned allocation=sem_allocation(d,i);
        v->unknown+=allocation==SA_ALLOCATION_UNKNOWN;
        v->alias+=allocation==SA_ALREADY_COUNTED;
        uint64_t bytes=q->charge?sem_charge(d,i):e->file.logical_bytes;
        if(limit){
            unsigned key=dim==SM_DETAILS?(sem_known(r->facts[SL_DETAIL])?r->facts[SL_DETAIL].value:0):
                dim==SM_ATTRIBUTION?sem_attribution(r):dim==SM_OWNERS?(sem_known(r->owner_fact)?r->owner_fact.value:0):
                dim==SM_MODULES?(sem_known(r->module_fact)?r->module_fact.value:0):dim==SM_PROGRAMS?app:dim==SM_GROUPS?group:dim==SM_TYPES?type:dim==SM_USES?use:platform;
            if(key>=limit){err=ERROR_INVALID_DATA;goto done;}
            SmBucket *b=v->buckets+key;
            if(!b->files){b->group=group;b->platform=platform;}
            else{
                if(b->group!=group)b->group=SG_COUNT;
                if(b->platform!=platform)b->platform=SP_COUNT;
            }
            b->files++;b->known+=use!=0;b->bytes+=bytes;b->key=key;
        }else rank[v->count++]=(SmRank){bytes,i,e->file.name};
        v->bytes+=bytes;v->files++;
    }
    if(limit){
        for(unsigned n=0;n<limit;n++)if(v->buckets[n].files){
            v->buckets[n].title=sm_bucket(o,dim,n,p->zh);
            v->buckets[v->count++]=v->buckets[n];
        }
        qsort(v->buckets,v->count,sizeof(*v->buckets),q->by_name?bucket_name:bucket_size);
    }else{
        qsort(rank,v->count,sizeof(*rank),q->by_name?by_name:by_size);
        for(size_t j=0;j<v->count;j++)v->ids[j]=rank[j].index;
    }
done:
    free(keep);free(rank);return err;
}
bool sm_same(const App *a)
{
    if(!a->sem||!a->sem->display.ready||!a->browser)return false;
    const Inventory *s=&a->browser->cache;
    return !s->stale&&s->owners&&s->owners==a->sem->display.owners;
}
/* A location can have several snapshots. Only an inventory identity match
   allows a background answer to be reused as the current directory result. */
bool sm_previous(const App *a)
{
    if(!a->sem||!a->sem->display.ready||!a->browser||a->sem->display.browse)return false;
    const SmSet *old=&a->sem->display;const Inventory *s=&a->browser->cache;
    return s->scope&&old->scope&&!wcscmp(s->scope,old->scope)&&!sm_same(a);
}
bool sm_can_use(const App *a)
{
    if(!a->browser||ex_busy(a)||a->job.thread||sm_busy(a)||a->closing||recent_busy(a))return false;
    const Inventory *s=&a->browser->cache;DsvmPhase phase=s->data.progress.phase;
    return s->scope&&!s->stale&&!s->restored&&(phase==DSVM_DONE||phase==DSVM_INCOMPLETE);
}
bool sm_hint(const App *a,const ViewRow *row,wchar_t *out,size_t cap)
{
    if(!sm_same(a)||row->kind==ROW_GROUP||!cap)return false;
    const SmSet *s=&a->sem->display;bool zh=*W("中","en")==L'中';
    if(row->kind==ROW_FILE){
        if(row->index>=s->result.count)return false;
        const SemFile *r=s->result.rows+row->index;
        wchar_t word[520]={0};sem_description(&s->result,r,zh,word,520);
        gui_copy(out,word,cap);
    }else{
        if(row->index>=s->result.dir_count)return false;
        const SemDir *d=s->result.dirs+row->index;
        uint32_t scope=d->dominant_scope;
        const wchar_t *loc=scope&&scope!=UINT32_MAX?sem_scope_title(&s->result,scope):L"";
        unsigned type=0;
        if(d->type_mask&&!(d->type_mask&(d->type_mask-1))){
            uint32_t m=d->type_mask;while(m){type++;m>>=1;}
        }
        unsigned primary=sem_majority(d);
        const wchar_t *what=primary?sem_use_name(primary,zh):type?sem_type_name(type,zh):d->type_mask?W("多种类型","Mixed types"):W("类型待确认","Types pending");
        swprintf(out,cap,W("%ls%ls%ls%ls  ·  含子目录，已知 %llu / %llu 项","%ls%ls%ls%ls  ·  Known in tree %llu / %llu"),
            loc,*loc?W(" 目录  ·  "," folder  ·  "):L"",primary?W("主要为","Mostly "):type?W("含","Includes "):L"",what,d->known_count,row->files);
    }
    out[cap-1]=0;return true;
}
