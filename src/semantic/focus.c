#include "private.h"
/* A review updates selected rows of a single, immutable inventory. A
   previous classification is display state. It never authenticates a new
   observation. Re-open selected files, necessary peers and install anchors.
   A changed file cannot borrow the prior result. */
enum { KEEP=0, SUPPORT=1, SELECTED=2 };
static void helpers(SRun *s,uint32_t i)
{
    if(!i||i>s->out->count)return;
    if(!s->review[i-1])s->review[i-1]=SUPPORT;
}
static void parents(SRun *s,uint32_t d)
{
    for(;d!=SEM_NO&&s->branch[d]==KEEP;d=sem_parent(s,d))s->branch[d]=SUPPORT;
}
static bool related(SRun *s,uint32_t d,uint32_t i)
{
    const wchar_t *name=sf(s,i)->name;
    uint32_t parent=sem_parent(s,d);
    if(!s->opt.legacy_layers){
        bool anchor=eq(name,L"gameinfo.gi")||eq(name,L"gameinfo.txt")||eq(name,L"engine2.dll")||eq(name,L"engine.dll")||
            suffix(name,L"_dir.vpk")||suffix(name,L".utoc")||suffix(name,L".ucas")||suffix(name,L".pak")||
            eq(name,L"globalgamemanagers")||eq(name,L"resources.assets")||eq(name,L"sharedassets0.assets")||
            (suffix(name,L".exe")&&(eq(dname(s,d),L"Win64")||eq(dname(s,d),L"Win32")));
        if(anchor){
            uint32_t at=d;
            for(unsigned j=0;at!=SEM_NO&&j<6;at=sem_parent(s,at),j++){
                if(s->branch[at]&&sem_parent(s,at)!=SEM_NO&&
                    (s->out->dirs[at].loc.scope_root==at+1||sem_child(s,at,L"Engine")!=SEM_NO||
                     sem_find(s,at,L"UnityPlayer.dll")!=SEM_NO||suffix(dname(s,at),L"_Data")||
                     sem_child(s,at,L"game")!=SEM_NO||sem_child(s,at,L"Content")!=SEM_NO))return true;
            }
        }
    }
    if(s->branch[d]){
        if(!_wcsnicmp(name,L"Manifest_",9)||suffix(name,L".uplugin"))return true;
        if(sem_program_target(s,i)||eq(name,L"MicrosoftGame.config")||eq(name,L"UnityPlayer.dll")||
           eq(name,L"ffmpeg.dll")||eq(name,L"__init__.py")||eq(name,L"model.safetensors.index.json")||
           (eq(dname(s,d),L"steamapps")&&suffix(name,L".acf")))return true;
        if(s->opt.focus_file&&sd(s,s->opt.focus)==d){
            const DsvmFile *focus=sf(s,s->opt.focus),*f=sf(s,i);
            const wchar_t *x=focus->extension,*ext=f->extension;
            if((eq(x,L"vpk")&&suffix(name,L"_dir.vpk"))||
               (eq(x,L"ucas")&&eq(ext,L"utoc"))||(eq(x,L"utoc")&&eq(ext,L"ucas"))||
               (eq(x,L"bdt")&&eq(ext,L"bhd"))||
               ((eq(x,L"ress")||eq(x,L"resource"))&&(eq(ext,L"assets")||!ext[0]))||
               ((eq(x,L"exe")||eq(x,L"dll"))&&(suffix(name,L".deps.json")||suffix(name,L".runtimeconfig.json")))||
               (eq(x,L"json")&&(eq(ext,L"dll")||eq(ext,L"safetensors")||eq(ext,L"gguf"))))return true;
        }
    }
    if(parent!=SEM_NO&&s->branch[parent]){
        const wchar_t *base=dname(s,d);
        if(suffix(base,L".dist-info")&&(eq(name,L"RECORD")||eq(name,L"METADATA")||eq(name,L"WHEEL")))return true;
        if(eq(base,L"Scripts")&&eq(name,L"python.exe"))return true;
        if(eq(base,L"bin")&&(eq(name,L"gcc.exe")||eq(name,L"g++.exe")))return true;
        if(eq(name,L"ffmpeg.dll")&&sem_find(s,parent,L"Code.exe")!=SEM_NO)return true;
    }
    return false;
}
DWORD sem_prepare_review(SRun *s)
{
    const SemHistory *h=s->opt.history;DsvmSemantic *o=s->out;
    if(!s->kb||s->opt.no_cache||s->opt.metadata_only||s->opt.mode!=SEM_DEEP||
       !(s->opt.focus_dir||s->opt.focus_file)||!h||!h->inventory||!h->result||
       h->inventory->entries!=s->a->entries||h->inventory->dirs!=s->a->dirs||
       !h->result->dkb||h->result->error||h->result->cancelled||h->result->count!=o->count||
       h->result->dir_count!=o->dir_count||!h->result->rows||!h->result->dirs||
       (h->result->product_count&&!h->result->products))return 0;
    s->review=calloc(o->count+1,1);s->branch=calloc(o->dir_count+1,1);
    if(!s->review||!s->branch)return ERROR_OUTOFMEMORY;
    uint32_t root=s->opt.focus_dir?s->opt.focus:sd(s,s->opt.focus);
    parents(s,root);
    if(s->opt.focus_dir){
        s->branch[root]=SELECTED;
        for(uint32_t d=root+1;d<o->dir_count;d++){
            uint32_t p=sem_parent(s,d);
            if(p!=SEM_NO&&s->branch[p]==SELECTED)s->branch[d]=SELECTED;
        }
    }
    for(uint32_t i=0;i<o->count;i++){
        if(!(i%4096)&&!sem_tick(s,SEM_PREPARE,i,o->count+1))return ERROR_CANCELLED;
        if((s->opt.focus_file&&s->opt.focus==i)||s->branch[sd(s,i)]==SELECTED){
            s->review[i]=SELECTED;
            const SemFile *r=h->result->rows+i;
            helpers(s,r->peer);helpers(s,r->cache_copy);
            uint32_t owner=(uint32_t)s->a->entries[i].owner;
            if(owner!=i&&sf(s,i)->links==2)helpers(s,owner+1);
        }
    }
    for(uint32_t i=0;i<o->count;i++){
        const SemFile *r=h->result->rows+i;
        if((r->peer&&r->peer<=o->count&&s->review[r->peer-1]==SELECTED)||
           (r->cache_copy&&r->cache_copy<=o->count&&s->review[r->cache_copy-1]==SELECTED)||
           (sf(s,i)->links==2&&s->review[s->a->entries[i].owner]==SELECTED))helpers(s,i+1);
        if(s->review[i]==SUPPORT)parents(s,sd(s,i));
    }
    for(uint32_t i=0;i<o->count;i++){
        if(!s->review[i]&&related(s,sd(s,i),i))s->review[i]=SUPPORT;
    }
    return 0;
}
/* Rebind retained names by full product record, never by table slot.
   A declaration that changed between observations must keep distinct titles. */
static uint32_t translate(SRun *s,uint32_t *map,uint32_t id)
{
    if(!id||s->out->error)return 0;
    const DsvmSemantic *prior=s->opt.history->result;
    if(id>prior->product_count){s->out->error=ERROR_INVALID_DATA;return 0;}
    if(map[id])return map[id];
    const SemProduct *p=prior->products+id-1;
    DsvmSemantic *o=s->out;
    for(size_t j=0;j<o->product_count;j++){
        if(!memcmp(o->products+j,p,sizeof(*p)))return map[id]=(uint32_t)j+1;
    }
    if(o->product_count>=SEM_MAX_PRODUCTS){o->error=ERROR_INSUFFICIENT_BUFFER;return 0;}
    SemProduct *items=ds_grow(o->products,o->product_count,&s->cap,sizeof(*items));
    if(!items){o->error=ERROR_OUTOFMEMORY;return 0;}
    o->products=items;items[o->product_count++]=*p;
    return map[id]=(uint32_t)o->product_count;
}
void sem_restore_review(SRun *s)
{
    if(!s->review)return;
    const DsvmSemantic *prior=s->opt.history->result;
    if(prior->product_count>SEM_MAX_PRODUCTS){s->out->error=ERROR_INVALID_DATA;return;}
    uint32_t *map=calloc(prior->product_count+1,sizeof(*map));
    if(!map){s->out->error=ERROR_OUTOFMEMORY;return;}
    DsvmSemantic *o=s->out;
    for(uint32_t i=0;i<o->count&&!o->error;i++){
        if(!(i%4096)&&!sem_tick(s,SEM_VALIDATE,i,o->count+1))break;
        if(s->review[i]==SELECTED)continue;
        SemFile *r=o->rows+i;
        *r=prior->rows[i];o->focus_retained++;
        r->context=translate(s,map,r->context);r->scope=translate(s,map,r->scope);
        r->owner_fact.value=(uint16_t)translate(s,map,r->owner_fact.value);
        r->module_fact.value=(uint16_t)translate(s,map,r->module_fact.value);
        r->member=translate(s,map,r->member);r->product=translate(s,map,r->product);
        r->user=translate(s,map,r->user);r->publisher=translate(s,map,r->publisher);
    }
    for(uint32_t d=0;d<o->dir_count&&!o->error&&!o->cancelled;d++){
        if(s->branch[d]==SELECTED)continue;
        SemDir *dir=o->dirs+d;*dir=prior->dirs[d];
        dir->context=translate(s,map,dir->context);dir->loc.scope=translate(s,map,dir->loc.scope);
        dir->loc.user=translate(s,map,dir->loc.user);
        dir->type_mask=dir->dominant_scope=0;
        dir->known_count=dir->known_bytes=dir->unresolved_bytes=0;
    }
    free(map);
}
