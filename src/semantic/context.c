#include "private.h"

/* Only a fixed, reviewable vocabulary is visible beyond this point. */
static const char *ext_words[]={"?","bin","dat","dll","exe","gguf","ini","js","json","log",
    "pak","png","py","safetensors","sav","tmp","txt","xml","zip","zzz"};
static const char *stem_words[]={"module","model","options","slot","texture","main","chunk","debug","block","data","index","part"};
static const char *path_words[]={"bin","models","config","saves","assets","src","cache","logs"};
static const char *peer_words[]={"loader","tokenizer","schema","slotindex","atlas","makefile","cacheindex","trace"};
static const char *scene_words[]={"?","game","trainer","compiler","browser","service","utility","player"};
const char *sem_ext_word(unsigned x){return x<SEM_CAP(ext_words)?ext_words[x]:"?";}
const char *sem_stem_word(unsigned x){return x<SEM_CAP(stem_words)?stem_words[x]:"?";}
const char *sem_path_word(unsigned x){return x<SEM_CAP(path_words)?path_words[x]:"?";}
const char *sem_peer_word(unsigned x){return x<SEM_CAP(peer_words)?peer_words[x]:"?";}
const char *sem_app_word(unsigned x){return x<SEM_CAP(scene_words)?scene_words[x]:"?";}
const char *sem_sig_word(unsigned x)
{
    switch(x){
    case SF_PE:return "executable";
    case SF_C_HEADER:case SF_JS_SOURCE:case SF_PYTHON:return "development";
    case SF_GGUF:case SF_TENSOR:return "ai-model";
    case SF_PNG:case SF_JPEG:case SF_DDS:case SF_GIF:case SF_BMP:case SF_WEBP:return "image";
    case SF_UNITY_STREAM:case SF_PGZP:case SF_FEV:case SF_PAK:case SF_VPK_DATA:case SF_UTOC:case SF_UCAS:case SF_VPK:case SF_SERIALIZED:case SF_UNITY:case SF_GODOT:case SF_KAPI:return "game-resource";
    case SF_PDF:return "document";
    case SF_ZIP:case SF_7Z:case SF_GZIP:case SF_RAR:case SF_XZ:return "archive";
    default:return "?";
    }
}
static bool word_is(const wchar_t *p,size_t n,const char *text)
{
    for(size_t j=0;j<n;j++){
        unsigned c=p[j];if(c>='A'&&c<='Z')c+=32;
        if(!text[j]||c!=(unsigned char)text[j])return false;
    }
    return !text[n];
}
static BYTE projection_extension(const wchar_t *ext)
{
    size_t n=wcslen(ext);
    for(unsigned j=1;j<SEM_CAP(ext_words);j++)if(word_is(ext,n,ext_words[j]))return (BYTE)j;
    return 0;
}
static BYTE projected_name(const wchar_t *name,BYTE *pattern)
{
    const wchar_t *dot=wcsrchr(name,L'.');
    size_t n=dot&&dot>name?(size_t)(dot-name):wcslen(name);
    bool has_num=false,hex=n>=16;
    for(size_t j=0;j<n;j++){
        wchar_t c=name[j];
        if(c>='0'&&c<='9')has_num=true;
        else if(!((c>='A'&&c<='F')||(c>='a'&&c<='f')))hex=false;
    }
    *pattern=hex?2:has_num?1:0;
    for(unsigned j=0;j<SEM_CAP(stem_words);j++)if(word_is(name,n,stem_words[j]))return (BYTE)j;
    return SEM_UNKNOWN;
}
static BYTE byte_bucket(uint64_t bytes)
{
    BYTE n=0;while(bytes>7){bytes>>=3;n++;}return n;
}
static unsigned one_role(uint16_t mask)
{
    if(!mask||(mask&(mask-1)))return SEM_UNKNOWN;
    unsigned p=0;while(!(mask&1)){p++;mask>>=1;}
    return p;
}
bool sem_bad(const SemFile *r)
{
    return (r->evidence&(SE_WEAK_ID|SE_CHANGED|SE_ALIAS|SE_DENIED|SE_LIMIT|SE_CLASH|SE_INVALID|SE_OPAQUE|SE_OWNER_CLASH))!=0;
}
static BYTE neighbor_type(const wchar_t *n)
{
    if(eq(n,L"tokenizer.json")||eq(n,L"tokenizer_config.json"))return SEM_WEIGHTS;
    if(eq(n,L"Makefile")||eq(n,L"CMakeLists.txt")||eq(n,L"pyproject.toml")||eq(n,L"package.json"))return SEM_CODE;
    if(eq(n,L"schema.json")||eq(n,L"settings.schema.json"))return SEM_SETTINGS;
    if(eq(n,L"slotindex")||eq(n,L"slotindex.json"))return SEM_SAVES;
    if(eq(n,L"atlas.json")||eq(n,L"globalgamemanagers")||eq(n,L"UnityPlayer.dll"))return SEM_ASSETS;
    if(eq(n,L"cacheindex")||eq(n,L"cache.index"))return SEM_CACHE;
    if(eq(n,L"trace.etl")||eq(n,L"trace.log"))return SEM_LOGS;
    if(eq(n,L"loader.exe")||eq(n,L"loader.dll"))return SEM_RUNTIME;
    return SEM_UNKNOWN;
}
static bool media_fmt(unsigned fmt)
{
    return (fmt>=SF_PNG&&fmt<=SF_DDS)||(fmt>=SF_FLAC&&fmt<=SF_MP4)||fmt==SF_BINK;
}
/* First aggregate only directly observed member evidence. A plausible folder
   name cannot promote an unproven child into a second observation. */
static void aggregate(SRun *s,uint32_t d)
{
    DsvmSemantic *o=s->out;SemDir *t=&o->dirs[d];
    t->local=t->ancestor=t->sibling=SEM_UNKNOWN;t->root=d;
    uint16_t distinct=0,strong=0,declared=0;
    uint32_t first=0,members=0;
    for(uint32_t k=s->offset[d];k<s->offset[d+1];k++){
        uint32_t i=s->order[k];SemFile *r=&o->rows[i];
        if(sem_bad(r))continue;
        if(r->member){
            if(!first)first=r->member;
            else if(r->member!=first)t->flags|=SE_MIXED;
            members++;
        }
        unsigned direct=sem_direct(s,i);
        if(direct<SEM_ROLE_COUNT){strong|=SBIT(direct);t->support++;}
        unsigned hint=one_role(r->candidates);
        if(hint<SEM_ROLE_COUNT)distinct|=SBIT(hint);
        BYTE peer=neighbor_type(sf(s,i)->name);
        if(peer<SEM_ROLE_COUNT)declared|=SBIT(peer);
    }
    if(members>=2)t->flags|=SE_SIBLING;
    /* Detect a layout only inside this inventory. Require a structural
       IoStore index plus its checked sidecar in the Content/Paks sibling. */
    if(eq(dname(s,d),L"Content")){
        uint32_t pk=sem_child(s,d,L"Paks");
        if(pk!=SEM_NO){
            for(uint32_t k=s->offset[pk];k<s->offset[pk+1];k++){
                SemFile *r=o->rows+s->order[k];
                if(r->format==SF_UTOC&&!sem_bad(r)&&(r->evidence&SE_INDEX)&&r->peer&&
                   !sem_bad(o->rows+r->peer-1)){t->flags|=SE_LAYOUT;break;}
            }
        }
    }
    t->signals=strong;t->sibling=(BYTE)one_role(declared);
    if((strong&&(strong&(strong-1)))||(distinct&&(distinct&(distinct-1))))t->flags|=SE_MIXED;
    if(!(t->flags&SE_MIXED)){
        /* A consistent majority of children is allowed to suggest candidates.
           It never supplies new identity or a final purpose. */
        unsigned agree=0;uint16_t child=0;
        for(uint32_t j=s->child[d];j!=SEM_NO;j=s->next[j]){
            const SemDir *c=&o->dirs[j];
            if(c->flags&(SE_MIXED|SE_VENDOR)||c->support<2||!c->signals)continue;
            child|=c->signals;agree++;
        }
        if(agree>=2&&child&&!(child&(child-1))&&(!strong||strong==child)){
            t->signals|=child;t->support+=agree;o->bottom_up++;
        }else if(child&&(child&(child-1)))t->flags|=SE_MIXED;
    }
    t->candidates=t->signals|distinct|declared;
    const SPath *p=sem_path(s->kb,dname(s,d));
    if(p){
        t->local=p->role;t->scene=p->scene;
        if(p->stop)t->flags|=SE_REVIEW;
        if(p->stop==2)t->flags|=SE_VENDOR;
    }
    if(t->python_level&&!eq(dname(s,d),L"site-packages")){t->local=SEM_CODE;t->scene=SC_DEV;}
    if(t->flags&SE_MIXED)o->mixed_dirs++;
}
static void inherit(SRun *s,uint32_t d)
{
    DsvmSemantic *o=s->out;SemDir *t=&o->dirs[d];
    size_t parent=s->a->dirs[d].directory.parent;
    const SemDir *p=parent==SIZE_MAX?NULL:o->dirs+parent;
    bool boundary=!p||(t->flags&(SE_REVIEW|SE_OWNER_CLASH))||
        (t->loc.scope_root!=p->loc.scope_root)||(t->loc.user!=p->loc.user)||
        (t->scene&&p->scene&&t->scene!=p->scene)||(t->context&&p->context!=t->context);
    if(p){
        if(!boundary&&(p->flags&SE_LAYOUT)&&!(p->flags&SE_VENDOR)){
            if(eq(dname(s,(uint32_t)parent),L"Content")&&
               (eq(dname(s,d),L"Movies")||eq(dname(s,d),L"Cinematics")||eq(dname(s,d),L"Cutscenes")))
                t->flags|=SE_LAYOUT;
            else if(!eq(dname(s,(uint32_t)parent),L"Content")&&p->hint==SEM_ASSETS&&
                    p->depth<3&&t->local==SEM_UNKNOWN)t->flags|=SE_LAYOUT;
        }
        t->root=p->root;
        if(!t->scene&&!boundary)t->scene=p->scene;
        if(p->flags&SE_VENDOR)t->flags|=SE_VENDOR;
    }
    if((t->flags&SE_VENDOR)||((t->flags&SE_REVIEW)&&!(t->flags&SE_STEAM))||
       (p&&!p->context&&!(t->flags&SE_STEAM)))t->context=0;
    if(p&&boundary)o->barriers++;
    if(!boundary&&!(p->flags&SE_MIXED)&&p->depth<4)t->ancestor=p->hint;
    if(t->local!=SEM_UNKNOWN){
        if(t->ancestor!=SEM_UNKNOWN&&t->ancestor!=t->local){
            t->flags|=SE_OVERRIDE;t->ancestor=SEM_UNKNOWN;o->overrides++;
        }
        t->hint=t->local;t->depth=0;
    }else if(t->ancestor!=SEM_UNKNOWN){
        t->hint=t->ancestor;t->depth=(BYTE)(p->depth+1);
    }
    if(t->hint<SEM_ROLE_COUNT)t->candidates|=SBIT(t->hint);
    if((t->signals&&t->hint<SEM_ROLE_COUNT&&!(t->signals&SBIT(t->hint)))||t->flags&SE_MIXED){
        if(!(t->flags&SE_MIXED))o->mixed_dirs++;
        t->flags|=SE_MIXED;t->ancestor=SEM_UNKNOWN;
    }
}
/* A cluster key contains the complete SO and LRM categorical projection,
   ownership scope, volume root, rule and per-file trust signals. Hash matches
   are always followed by a full comparison, not by label inheritance. */
typedef struct {
    SView view;
    uint32_t root,member,context,evidence,attr,scope,user,install,area;
    uint16_t rule,candidates;
} ClusterKey;
static ClusterKey cluster_key(const SRun *s,uint32_t i)
{
    const SemFile *r=&s->out->rows[i];
    ClusterKey c;
    memset(&c,0,sizeof(c));
    c.view=s->views[i];c.root=s->out->dirs[sd(s,i)].root;c.member=r->member;
    c.scope=r->scope;c.user=r->user;c.install=s->out->dirs[sd(s,i)].loc.scope_root;
    c.area=s->out->dirs[sd(s,i)].loc.attributes;
    c.context=r->context;c.evidence=r->evidence;c.attr=sf(s,i)->attributes;
    c.rule=r->rule;c.candidates=r->candidates;
    return c;
}
static void group_item(SRun *s,uint32_t i,uint32_t *slots,size_t len)
{
    SemFile *r=s->out->rows+i;r->representative=i;
    if(!slots||!len||(r->evidence&(SE_EXCEPTION|SE_VENDOR))||!r->rule||
       ((r->evidence&SE_MIXED)&&!(r->evidence&SE_SUBGROUP)))return;
    ClusterKey key=cluster_key(s,i);
    const BYTE *b=(const BYTE *)&key;
    uint32_t hash=2166136261u;
    for(size_t j=0;j<sizeof(key);j++)hash=(hash^b[j])*16777619u;
    size_t p=hash&(len-1);
    for(size_t step=0;step<32;step++,p=(p+1)&(len-1)){
        uint32_t id=slots[p];
        if(!id){slots[p]=i+1;return;}
        ClusterKey old=cluster_key(s,id-1);
        if(!memcmp(&key,&old,sizeof(key))){
            r->representative=id-1;
            s->out->shared.files++;s->out->shared.bytes+=sf(s,i)->logical_bytes;
            return;
        }
    }
}
static void members(SRun *s,uint32_t d,uint32_t *slots,size_t len)
{
    DsvmSemantic *o=s->out;
    SemDir *t=o->dirs+d;
    uint32_t hist[513]={0};
    uint32_t checked[SF_COUNT]={0};
    for(uint32_t k=s->offset[d];k<s->offset[d+1];k++){
        SemFile *row=o->rows+s->order[k];hist[row->rule]++;
        if(row->format&&!sem_bad(row))checked[row->format]++;
    }
    for(uint32_t k=s->offset[d];k<s->offset[d+1];k++){
        if(!(k%4096)&&!sem_tick(s,SEM_CONTEXT,o->dir_count+d,o->dir_count*2))return;
        uint32_t i=s->order[k];
        SemFile *r=o->rows+i;const DsvmFile *f=sf(s,i);SView *v=s->views+i;
        r->evidence|=t->flags&(SE_MIXED|SE_VENDOR|SE_OVERRIDE|SE_SIBLING);
        if(!t->context){r->context=0;r->evidence&=~(uint32_t)SE_STEAM;}
        /* A movie in a verified group under Videos may be reported as media
           without inventing a game or an owner for the containing folder. */
        if(r->format==SF_BINK&&!sem_bad(r)&&checked[SF_BINK]>=2&&
           t->hint==SEM_MEDIA&&t->scene==SC_MEDIA&&!(t->flags&(SE_VENDOR|SE_MIXED))){
            uint32_t at=d;
            for(unsigned depth=0;depth<t->depth;depth++){
                size_t parent=s->a->dirs[at].directory.parent;
                if(parent==SIZE_MAX)break;
                at=(uint32_t)parent;
            }
            if(eq(dname(s,at),L"Videos"))r->candidates|=SBIT(SEM_MEDIA);
        }
        bool mismatch=t->hint<SEM_ROLE_COUNT&&r->candidates&&!(r->candidates&SBIT(t->hint));
        bool anomaly=sem_bad(r)||!r->rule||!f->logical_bytes||(f->attributes&FILE_ATTRIBUTE_SPARSE_FILE)||
            (t->direct>=8&&hist[r->rule]==1)||mismatch||(t->flags&SE_VENDOR);
        if(anomaly){r->evidence|=SE_EXCEPTION;t->isolated++;o->isolated++;}
        if(!anomaly&&t->hint<SEM_ROLE_COUNT&&(r->candidates&SBIT(t->hint))){
            r->evidence|=SE_PATH;o->dir_supported++;
        }
        if(!anomaly&&(t->flags&SE_MIXED)&&r->format&&(r->evidence&SE_PATH)&&
           checked[r->format]>=4&&4ull*checked[r->format]>=3ull*t->direct&&
           (r->context||(r->evidence&SE_WHEEL)))r->evidence|=SE_SUBGROUP;
        BYTE other=t->sibling;
        if(other!=SEM_UNKNOWN&&neighbor_type(f->name)==other)other=SEM_UNKNOWN;
        if(other!=SEM_UNKNOWN||(t->support>=2&&t->signals&&!(t->flags&SE_MIXED)))r->evidence|=SE_NEIGHBOR;
        v->ext=projection_extension(f->extension);v->stem=projected_name(f->name,&v->pattern);
        v->bucket=byte_bucket(f->logical_bytes);
        v->parent=t->local;v->ancestor=t->ancestor;
        if(mismatch||t->flags&SE_VENDOR)v->parent=v->ancestor=SEM_UNKNOWN;
        if(t->flags&SE_MIXED)v->ancestor=SEM_UNKNOWN;
        v->peer=other;v->app=sem_scope_game(s,d)?SC_GAME:t->scene;v->sig=r->format;
        v->kind=(r->evidence&SE_VENDOR)!=0;v->manifest=r->context!=0||(t->loc.trust==ST_CHECKED&&
            (t->loc.basis==SB_XBOX||t->loc.basis==SB_EPIC));
        v->reference=r->member!=0;v->sibling=(t->flags&SE_SIBLING)!=0;
        v->mixed=(r->evidence&SE_MIXED)!=0;v->repeat=hist[r->rule]>1;
        v->conflict=(r->evidence&(SE_CLASH|SE_OWNER_CLASH))!=0;
        group_item(s,i,slots,len);
    }
}
void sem_context(SRun *s)
{
    DsvmSemantic *o=s->out;size_t m=o->dir_count,n=o->count;
    if(!sem_tick(s,SEM_CONTEXT,0,m*2))return;
    s->views=calloc(n+1,sizeof(*s->views));
    if(!s->views){o->error=ERROR_OUTOFMEMORY;return;}
    for(uint32_t j=(uint32_t)m;j>0;j--){
        if(!(j%512)&&!sem_tick(s,SEM_CONTEXT,m-j,m*2))return;
        aggregate(s,j-1);
    }
    size_t capacity=64;
    while(capacity<n*2&&capacity<(1u<<22))capacity*=2;
    uint32_t *slots=s->opt.no_cache?NULL:calloc(capacity,sizeof(*slots));
    for(uint32_t j=0;j<m;j++){
        if(!(j%512)&&!sem_tick(s,SEM_CONTEXT,m+j,m*2))break;
        inherit(s,j);members(s,j,slots,capacity);
        if(o->cancelled)break;
    }
    o->grouped=n-o->shared.files;
    free(slots);
}
/* Directory evidence can resolve only specific independently corroborated
   cases. A strong individual observation always wins. */
unsigned sem_supported(const SRun *s,uint32_t i)
{
    const SemFile *r=s->out->rows+i;
    const SemDir *d=s->out->dirs+sd(s,i);
    if(sem_bad(r)||s->opt.metadata_only||!r->rule)return SEM_UNKNOWN;
    if(r->format==SF_PE&&r->versioned&&r->dependency&&r->member&&(r->evidence&SE_INDEX)&&
       (r->managed||(r->evidence&SE_LAYOUT)))return SEM_RUNTIME;
    if((r->format==SF_RUNTIME_CONFIG||r->format==SF_DEPENDENCIES)&&r->peer&&(r->evidence&SE_LAYOUT)&&
       s->out->rows[r->peer-1].managed&&s->out->rows[r->peer-1].format==SF_PE&&!sem_bad(s->out->rows+r->peer-1))return SEM_SETTINGS;
    if(r->format==SF_GVAS&&(r->evidence&SE_LAYOUT)&&d->hint==SEM_SAVES&&d->scene==SC_GAME&&
       (r->evidence&SE_PATH)&&!(r->evidence&(SE_MIXED|SE_VENDOR)))return SEM_SAVES;
    if(r->format==SF_XML&&r->peer&&(r->evidence&SE_LAYOUT)&&(r->evidence&SE_PATH)&&
       !(r->evidence&SE_VENDOR)&&s->out->rows[r->peer-1].format==SF_ZIP&&
       !sem_bad(s->out->rows+r->peer-1))return SEM_ASSETS;
    if(d->python_level&&r->format==SF_PYTHON&&(r->evidence&SE_LAYOUT)&&
       (r->evidence&SE_NEIGHBOR)&&!(r->evidence&(SE_VENDOR|SE_WHEEL))&&
       d->hint==SEM_CODE&&eq(sf(s,i)->extension,L"py"))return SEM_CODE;
    /* A named Python package anchor and a checked per-file source signature
       must both belong to the same declared distribution. A caller cannot
       infer the purpose of a payload from its parent or suffix alone. */
    if((r->evidence&SE_WHEEL)&&(r->evidence&SE_LAYOUT)&&r->member&&
       (r->evidence&SE_SIBLING)&&eq(sf(s,i)->extension,L"py")){
        uint32_t anchor=sem_find(s,sd(s,i),L"__init__.py");
        if(anchor!=SEM_NO){
            const SemFile *p=s->out->rows+anchor;
            if(p->member==r->member&&!sem_bad(p)&&(p->evidence&SE_WHEEL)&&
               ((p->evidence&SE_LAYOUT)||anchor!=i))return SEM_CODE;
        }
    }
    if((r->evidence&(SE_VENDOR|SE_EXCEPTION))||
       ((r->evidence&SE_MIXED)&&!(r->evidence&SE_SUBGROUP)))return SEM_UNKNOWN;
    if(r->format==SF_TENSOR&&d->sibling==SEM_WEIGHTS&&
       (r->evidence&SE_PATH)&&eq(sf(s,i)->name,L"model.safetensors")&&
       sem_find(s,sd(s,i),L"config.json")!=SEM_NO)return SEM_WEIGHTS;
    if((r->evidence&SE_WHEEL)&&(r->evidence&SE_LAYOUT)&&d->scene==SC_DEV&&(r->evidence&SE_SIBLING)&&
       (eq(sf(s,i)->extension,L"py")||eq(sf(s,i)->extension,L"pyi")))return SEM_CODE;
    if(!(r->evidence&SE_PATH))return SEM_UNKNOWN;
    if(r->format==SF_BINK&&d->hint==SEM_ASSETS&&(d->flags&SE_LAYOUT))return SEM_ASSETS;
    if(media_fmt(r->format)){
        if(d->hint==SEM_MEDIA&&d->scene==SC_MEDIA)return SEM_MEDIA;
        if(d->hint==SEM_ASSETS&&(r->context||(r->evidence&SE_WHEEL)))return SEM_ASSETS;
    }
    if(r->format==SF_PE&&(r->evidence&SE_BINARY_DLL)&&d->hint==SEM_RUNTIME&&
       (r->context||d->support>=2))return SEM_RUNTIME;
    return SEM_UNKNOWN;
}
