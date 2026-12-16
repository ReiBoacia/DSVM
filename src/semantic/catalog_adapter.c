#include "layout_profiles.h"
#include "dkl/dkl.h"
#include "dkl/anchors.h"
#define G(x) DKL_GATE_##x
#define H(x) DKL_ROOT_##x
#define ID(x) DKL_RULE_##x
#define ADD(p,x) dkl_add(&(p),G(x))

/* Companion catalog. No mutable global state and no contact with target paths. */
void sem_layout_begin(SRun *s)
{
    static const BYTE fingerprint[32]=DKL_SHA_BYTES;
    DsvmSemantic *o=s->out;BYTE *bytes=NULL;size_t size=0;
    wchar_t *path=ds_join(s->base,L"packs\\knowledge\\layout.dkl");
    if(!path){o->layout_error=ERROR_OUTOFMEMORY;return;}
    o->layout_error=sem_blob(path,DKL_BYTES,fingerprint,&bytes,&size);free(path);
    if(o->layout_error)return;
    o->layout_index=dkl_load(bytes,size);
    if(!o->layout_index)o->layout_error=ERROR_INVALID_DATA;
    free(bytes);
}
void sem_layout_end(DsvmSemantic *o)
{
    dkl_free(o->layout_index);o->layout_index=NULL;
}
static DklResult evaluate(SRun *s,unsigned root,const wchar_t *path,DklMask proof,bool directory)
{
    if(!path||!*path)return (DklResult){0};
    DklRequest q={path,wcslen(path),proof,root,DKL_ROOT_BOUND|DKL_AUTHORIZED|(directory?DKL_IS_DIR:0u)};
    return dkl_match(s->out->layout_index,&q);
}
/* Lexical boundary for canonical, already authorized inventory names.
   This is not an access check. dkl_match also validates every relative segment. */
const wchar_t *sem_layout_relative(const wchar_t *base,const wchar_t *full)
{
    if(!base||!full)return NULL;
    size_t n=wcslen(base);
    if(!n||n>32767||wcslen(full)<=n||CompareStringOrdinal(base,(int)n,full,(int)n,TRUE)!=CSTR_EQUAL)return NULL;
    if(base[n-1]!='\\'&&full[n++]!='\\')return NULL;
    return full[n]&&full[n]!='\\'&&full[n]!='/'?full+n:NULL;
}
static const wchar_t *relative_path(const SRun *s,uint32_t root,const wchar_t *full)
{
    if(root>=s->out->dir_count)return NULL;
    return sem_layout_relative(s->a->dirs[root].directory.path,full);
}
bool b3_layout_barrier(const SRun *s,uint32_t d)
{
    const wchar_t *n=dname(s,d);
    static const wchar_t *const names[]={L"Users",L"Documents",L"Desktop",L"Downloads",L"Backups",L"Backup",
        L"Personal",L"UserData",L"User Data",L"Profiles",L"Home",L"Saved Games",L"Projects",L"文档",L"桌面",
        L"下载",L"个人",L"备份",L"用户",L"项目"};
    for(size_t i=0;i<SEM_CAP(names);i++)if(eq(n,names[i]))return true;
    return sem_find(s,d,L"pyvenv.cfg")!=SEM_NO||sem_find(s,d,L"pyproject.toml")!=SEM_NO||
        sem_find(s,d,L"project.godot")!=SEM_NO||sem_find(s,d,L"package.json")!=SEM_NO||
        sem_find(s,d,L"Cargo.toml")!=SEM_NO||sem_child(s,d,L".git")!=SEM_NO;
}
static void bind(SBranch *branch,unsigned kind,uint32_t root)
{
    branch->dkl_type=(BYTE)kind;branch->dkl_root=root+1;branch->dkl_aux=0;
}
static DklMask common(unsigned type)
{
    DklMask g={{0,0}};
    switch(type){
    case H(VENV):ADD(g,VENV_LAYOUT);ADD(g,VENV_CFG);break;
    case H(PYTHON_RUNTIME):ADD(g,PYTHON_RUNTIME);break;
    case H(VMWARE_INSTALL):ADD(g,WORKSTATION_INSTALL);break;
    case H(UE_PROJECT):ADD(g,UE_LAYOUT);break;
    case H(UE_ENGINE):ADD(g,ENGINE_ROOT);break;
    case H(UE_PLUGIN):ADD(g,PLUGIN_RECORD);ADD(g,UE_PLUGIN);break;
    case H(UNITY_BUILD):ADD(g,UNITY_TRIPLET);break;
    case H(STEAM_LIBRARY):ADD(g,LIBRARY_VERIFIED);ADD(g,MANIFEST_PATH);ADD(g,MANIFEST_LIVE);break;
    case H(OFFICE):ADD(g,OFFICE_INSTALL);ADD(g,EXCEL_INSTANCE);break;
    default:break;
    }
    return g;
}
static bool executable(const SRun *s,uint32_t i)
{
    if(!b3_usable(s,i))return false;
    const SemFile *r=s->out->rows+i;
    return r->format==SF_PE&&(r->evidence&(SE_BINARY_EXE|SE_LAYOUT))==(SE_BINARY_EXE|SE_LAYOUT)&&
        r->versioned&&r->product&&!(r->extra&(SX_MISMATCH|SX_SETUP));
}
/* Read no new target data. Validate the entire numbered naming sequence,
   binding every member back to the already checked JSON map and header. */
static bool shard_set(const SRun *s,uint32_t d)
{
    const SemDir *t=s->out->dirs+d;
    unsigned count=t->shard_count;
    if(!t->shard_table_bound||!count||count>2048)return false;
    uint32_t index=sem_find(s,d,L"model.safetensors.index.json");
    if(!b3_usable(s,index))return false;
    for(unsigned n=1;n<=count;n++){
        wchar_t part[72];swprintf(part,72,L"model-%05u-of-%05u.safetensors",n,count);
        uint32_t i=sem_find(s,d,part);
        if(!b3_usable(s,i))return false;
        const SemFile *r=&s->out->rows[i];
        if(r->format!=SF_TENSOR||r->peer!=index+1||!(r->evidence&SE_INDEX))return false;
    }
    return true;
}
/* Optional testable Steam verification within the supplied tree. No external
   VDF is followed. A stand-alone manifest or copied directory is inadequate. */
static void library_in_inventory(SRun *s,uint32_t d)
{
    if(!eq(dname(s,d),L"steamapps"))return;
    uint32_t folder=sem_parent(s,d);if(folder==SEM_NO)return;
    uint32_t client=sem_find(s,folder,L"Steam.exe"),dll=sem_find(s,folder,L"steamclient.dll");
    if(!executable(s,client)||!eq(sem_product_name(s->out,s->out->rows[client].product),L"Steam")||
       !b3_usable(s,dll)||s->out->rows[dll].format!=SF_PE||!(s->out->rows[dll].evidence&SE_BINARY_DLL))return;
    uint32_t apps=sem_child(s,d,L"common"),vdf=sem_find(s,d,L"libraryfolders.vdf");
    if(apps==SEM_NO||!b3_usable(s,vdf)||(s->review&&!s->review[vdf]))return;
    size_t size=0;char *doc=sem_metadata(s,vdf,1u<<20,&size);
    if(!doc)return;
    unsigned seen=0;
    for(uint32_t k=s->child[apps];k!=SEM_NO;k=s->next[k]){
        SemDir *t=&s->out->dirs[k];
        if(!t->context||!t->manifest_row||t->library_checked||t->loc.trust!=ST_CHECKED||
           t->loc.platform!=SP_STEAM||!(t->loc.attributes&SD_STEAM_LIVE)||t->flags&SE_OWNER_CLASH)continue;
        if(++seen>512||!sem_time(s))break;
        if(sem_library_member(doc,s->a->dirs[k].directory.path,s->out->products[t->context-1].label))
            t->library_checked=true;
    }
    SecureZeroMemory(doc,size);free(doc);
}
bool sem_office_pair(const SRun *s,uint32_t d)
{
    uint32_t e=sem_find(s,d,L"EXCEL.EXE"),w=sem_find(s,d,L"WINWORD.EXE");
    if(!executable(s,e)||!executable(s,w))return false;
    const SemFile *a=s->out->rows+e,*b=s->out->rows+w;
    if(!a->publisher||a->publisher!=b->publisher||!a->file_ms||a->file_ms!=b->file_ms)return false;
    const wchar_t *n=dname(s,d);
    if(_wcsnicmp(n,L"Office",6)||wcslen(n)!=8||n[6]!='1'||n[7]<'4'||n[7]>'9')return false;
    if((a->file_ms>>16)!=(unsigned)(10+n[7]-'0'))return false;
    const wchar_t *x=sem_product_name(s->out,s->out->rows[e].product);
    const wchar_t *y=sem_product_name(s->out,s->out->rows[w].product);
    return (eq(x,L"Microsoft Excel")||eq(x,L"Microsoft Office")||eq(x,L"Microsoft Office 2016"))&&
        (eq(y,L"Microsoft Word")||eq(y,L"Microsoft Office")||eq(y,L"Microsoft Office 2016"));
}
static bool verified_unity(const SBranch *b,const SemDir *dir)
{
    return b->player&&b->unity_data&&dir->layout_kind==SLY_UNITY;
}
static bool unity_child(const SBranch *tree,uint32_t top,const SRun *s,uint32_t d)
{
    uint32_t folder=tree[top].unity_data;
    uint32_t p=sem_parent(s,d);
    if(!folder||p==SEM_NO)return false;
    unsigned inherited=s->out->dirs[p].layout_rule;
    return d+1==folder||p+1==folder||inherited==ID(UNITY_CONTENT)||inherited==ID(UNITY_STREAMING);
}
static bool profile_path(const SRun *s,uint32_t d)
{
    const SemLocation *root=&s->out->dirs[d].loc;
    for(unsigned depth=0;depth<42&&d!=SEM_NO;depth++){
        const SemDir *t=s->out->dirs+d;
        if(t->loc.basis!=SB_KNOWN_FOLDER||t->loc.trust!=ST_CHECKED||t->loc.group!=SG_APPDATA||
           t->loc.scope!=root->scope||t->loc.scope_root!=root->scope_root||t->flags&SE_OWNER_CLASH||
           t->loc.attributes&(SD_SAVE|SD_MOD|SD_INSTALL|SD_PROTECTED|SD_EXCLUDE|SD_VENDOR)||
           b3_layout_barrier(s,d))return false;
        if(t->loc.scope_root==d+1)return true;
        d=sem_parent(s,d);
    }
    return false;
}
static void directory(SRun *s,SBranch *tree,uint32_t d)
{
    DsvmSemantic *o=s->out;SemDir *t=o->dirs+d;
    SBranch *b=tree+d;uint32_t p=sem_parent(s,d);
    const SemLocation *loc=&t->loc;
    if(loc->attributes&(SD_EXCLUDE|SD_PROTECTED|SD_VENDOR)||t->flags&SE_OWNER_CLASH||b->flags&B_THIRD)return;
    bool installed=loc->trust==ST_CHECKED&&loc->scope&&loc->scope_root;
    if(p!=SEM_NO && tree[p].dkl_root&&o->dirs[p].loc.scope_root==loc->scope_root&&
       o->dirs[p].loc.scope==loc->scope&&!b3_layout_barrier(s,d)&&
       (!(loc->attributes&SD_MOD)||tree[p].dkl_type==H(REDMOD_GAME))){
        b->dkl_type=tree[p].dkl_type;b->dkl_root=tree[p].dkl_root;b->dkl_aux=tree[p].dkl_aux;
    }
    if(b3_electron_node(s,b,p)&&eq(dname(s,d),L"node_modules")){
        b->dkl_type=H(NODE_PROJECT);b->dkl_root=p+1;
    }
    bool standalone=b3_observed_root(s,b,d);
    if(b3_public_extra(s,tree,d,standalone))standalone=true;
    if(installed&&!standalone){
        if(t->app_layout==DK_WORKSTATION)bind(b,H(VMWARE_INSTALL),d);
        else if(t->app_layout==DK_CPYTHON)bind(b,H(PYTHON_RUNTIME),d);
        else if(t->app_layout==DK_VIRTUAL_ENV)bind(b,H(VENV),d);
        else if(b->descriptor&&b->descriptor<=o->count&&b3_usable(s,b->descriptor-1)&&
                (o->rows[b->descriptor-1].checks&SV_DESCRIPTOR)){
            bind(b,H(UE_PLUGIN),d);
        }else if(verified_unity(b,t))bind(b,H(UNITY_BUILD),d);
        else if(p!=SEM_NO&&b->engine==p+1&&o->dirs[p].loc.scope_root==loc->scope_root){
            if(eq(dname(s,d),L"Engine")&&sem_child(s,d,L"Binaries")!=SEM_NO)bind(b,H(UE_ENGINE),d);
            else if(o->dirs[p].layout_kind==SLY_UE&&sem_child(s,d,L"Binaries")!=SEM_NO&&
                    sem_child(s,sem_child(s,d,L"Content"),L"Paks")!=SEM_NO)bind(b,H(UE_PROJECT),d);
        }else if(loc->scope_root==d+1&&loc->platform==SP_STEAM&&t->library_checked&&
                (loc->attributes&SD_STEAM_LIVE)&&p!=SEM_NO){
            uint32_t apps=sem_parent(s,p),lib=apps==SEM_NO?SEM_NO:sem_parent(s,apps);
            if(lib!=SEM_NO&&eq(dname(s,apps),L"steamapps")&&eq(dname(s,p),L"common"))bind(b,H(STEAM_LIBRARY),lib);
        }else if(loc->group==SG_APP&&t->verified_pe>=2&&sem_office_pair(s,d))bind(b,H(OFFICE),d);
    }
    if(!b->dkl_root&&!standalone&&!s->opt.inventory_only&&s->profiles&&
       s->opt.mode!=SEM_BASIC&&!s->opt.metadata_only&&loc->group==SG_APPDATA&&s->profiles->local){
        const wchar_t *relative=sem_layout_relative(s->profiles->local,s->a->dirs[d].directory.path);
        if(!relative||_wcsnicmp(relative,L"Packages\\",9)||!profile_path(s,d))return;
        DklRequest q;
        if(b3_package_request(s->profiles,s->a->dirs[d].directory.path,&q)){
            DklResult h=dkl_match(o->layout_index,&q);
            if(h.state==DKL_TIE)o->layout_ties++;
            if(h.state==DKL_PATTERN)o->layout_unresolved++;
            if(h.state==DKL_SUPPORTED){
                t->layout_rule=h.rule;
                if(h.scope!=DKL_LOCATION)o->layout_directories++;
            }
        }
    }
    if(!b->dkl_root||b->dkl_root==d+1)return;
    uint32_t root=b->dkl_root-1;
    const wchar_t *rel=relative_path(s,root,s->a->dirs[d].directory.path);
    DklMask g=common(b->dkl_type);
    b3_observed_gates(s,b,d,&g);
    b3_extra_proofs(b,&g);
    if(b->dkl_type==H(UNITY_BUILD)&&unity_child(tree,root,s,d)){
        ADD(g,BOUND_STEM);ADD(g,DESKTOP_PLAYER);
    }
    if(b->dkl_type==H(OFFICE)&&eq(dname(s,root),L"Office16"))ADD(g,OFFICE16);
    DklResult value=evaluate(s,b->dkl_type,rel,g,true);
    if(value.state==DKL_TIE)o->layout_ties++;
    if(value.state==DKL_PATTERN)o->layout_unresolved++;
    if(value.state==DKL_SUPPORTED){
        t->layout_rule=value.rule;
        if(value.scope!=DKL_LOCATION)o->layout_directories++;
    }
}
static DklResult local_match(SRun *s,const SBranch *tree,uint32_t d,uint32_t i)
{
    const SemFile *f=s->out->rows+i;
    const wchar_t *path=sf(s,i)->path;
    uint32_t p=sem_parent(s,d);
    DklMask g={{0,0}};
    if(s->out->dirs[d].shards_verified&&(f->format==SF_TENSOR||eq(sf(s,i)->name,L"model.safetensors.index.json"))){
        ADD(g,SHARD_SET);ADD(g,SHARD_INDEX);
        if(f->format==SF_TENSOR){
            uint32_t index=sem_find(s,d,L"model.safetensors.index.json");
            if(index==SEM_NO||!(f->evidence&SE_INDEX)||f->peer!=index+1)return (DklResult){0};
            ADD(g,TENSOR_HEADER);
        }
        return evaluate(s,H(MODEL_EXPORT),relative_path(s,d,path),g,false);
    }
    if(f->format==SF_PYC&&f->peer&&f->peer<=s->out->count&&(f->evidence&SE_SOURCE)&&p!=SEM_NO&&
       b3_usable(s,f->peer-1)&&sd(s,f->peer-1)==p){
        ADD(g,PYC_HEADER);ADD(g,PYC_MATCH);
        return evaluate(s,H(PY_PACKAGE),relative_path(s,p,path),g,false);
    }
    if(f->format==SF_GODOT&&(f->checks&SV_PACK_PAIR)&&f->peer&&f->peer<=s->out->count&&b3_usable(s,f->peer-1)){
        ADD(g,GODOT_LAYOUT);ADD(g,PACK_HEADER);ADD(g,PACK_BINDING);
        return evaluate(s,H(GODOT_BUILD),relative_path(s,d,path),g,false);
    }
    if((f->format==SF_RUNTIME_CONFIG||f->format==SF_DEPENDENCIES)&&f->peer&&
       f->peer<=s->out->count&&b3_usable(s,f->peer-1)&&sd(s,f->peer-1)==d){
        ADD(g,DOTNET_SET);ADD(g,BOUND_STEM);
        if(f->format==SF_RUNTIME_CONFIG)ADD(g,RUNTIME_SCHEMA);else ADD(g,DEPENDENCIES_SCHEMA);
        return evaluate(s,H(DOTNET_APP),relative_path(s,d,path),g,false);
    }
    if(p!=SEM_NO&&suffix(dname(s,d),L".dist-info")&&eq(dname(s,p),L"site-packages")&&
        (eq(sf(s,i)->name,L"RECORD")||eq(sf(s,i)->name,L"METADATA"))){
        uint32_t j=sem_find(s,d,L"RECORD"),k=sem_find(s,d,L"METADATA");
        if(b3_usable(s,j)&&b3_usable(s,k)&&(s->out->rows[j].evidence&SE_WHEEL)&&s->out->rows[j].member){
            ADD(g,DIST_METADATA);ADD(g,METADATA_SCHEMA);
            if(s->out->dirs[d].wheel_complete)ADD(g,RECORD_SCHEMA);
        }
        return evaluate(s,H(SITE_PACKAGES),relative_path(s,p,path),g,false);
    }
    if(s->out->dirs[d].local_source&&p!=SEM_NO&&
       (eq(sf(s,i)->name,L"gameinfo.txt")||eq(sf(s,i)->name,L"gameinfo.gi"))){
        bool modern=eq(sf(s,i)->name,L"gameinfo.gi");
        uint32_t engine=modern?sem_parent(s,p):p;
        const SemLocation *l=&s->out->dirs[d].loc;
        if(engine!=SEM_NO&&l->trust==ST_CHECKED&&l->scope_root==engine+1&&
           s->out->dirs[engine].layout_kind==SLY_SOURCE&&(!modern||eq(dname(s,p),L"game"))&&
           s->out->dirs[d].local_source==(modern?2:1)){
            ADD(g,SOURCE_RUNTIME);ADD(g,GAMEINFO_KEYS);ADD(g,VPK_BINDING);
            return evaluate(s,modern?H(SOURCE2_MODULE):H(SOURCE_MODULE),relative_path(s,d,path),g,false);
        }
    }
    if(!tree[d].dkl_root)return (DklResult){0};
    uint32_t top=tree[d].dkl_root-1;
    unsigned type=tree[d].dkl_type;
    if(type==H(ELECTRON_APP)&&b3_electron_node(s,tree+d,d)&&eq(sf(s,i)->name,L"package-lock.json")){
        ADD(g,JS_PROJECT);ADD(g,LOCK_SCHEMA);
        return evaluate(s,H(NODE_PROJECT),relative_path(s,d,path),g,false);
    }
    if(b3_extra_file(s,tree+d,i,&g)||b3_observed_member(s,tree+d,i,&g))return evaluate(s,type,relative_path(s,top,path),g,false);
    if(type==H(UE_PLUGIN)&&d!=top&&tree[d].descriptor==0)return (DklResult){0};
    if(type==H(UNITY_BUILD)&&top!=d)return (DklResult){0};
    if(type==H(OFFICE)||type==H(UE_ENGINE)||type==H(UE_PROJECT)||type==H(STEAM_LIBRARY))return (DklResult){0};
    if(type==H(VENV)&&d!=top&&p!=top)return (DklResult){0};
    if(type!=H(UNITY_BUILD)&&type!=H(UE_PLUGIN)&&type!=H(PYTHON_RUNTIME)&&type!=H(VMWARE_INSTALL)&&type!=H(VENV))
        return (DklResult){0};
    g=common(type);
    if(type==H(UNITY_BUILD)){
        if(i+1==tree[top].player&&executable(s,i)){ADD(g,PE_ENTRY);ADD(g,BOUND_STEM);}
        if((f->checks&SV_UNITY)&&f->format==SF_PE&&(f->evidence&SE_BINARY_DLL)&&
           eq(sf(s,i)->name,L"UnityPlayer.dll")){ADD(g,PE_MODULE);ADD(g,UNITY_RUNTIME);}
    }else if(type==H(PYTHON_RUNTIME)||type==H(VMWARE_INSTALL)||type==H(VENV)){
        if(type==H(PYTHON_RUNTIME)&&d==top&&f->format==SF_PE&&(f->evidence&SE_BINARY_DLL)&&
           f->product&&f->versioned&&sem_family_member(s,i,DK_CPYTHON)){
            uint32_t k=sem_find(s,d,L"python.exe");
            if(executable(s,k)){
                const SemFile *a=s->out->rows+k;
                wchar_t name[40];swprintf(name,40,L"python%u%u.dll",a->file_ms>>16,a->file_ms&65535u);
                if(eq(name,sf(s,i)->name)&&a->file_ms==f->file_ms&&a->publisher&&f->publisher==a->publisher){
                    ADD(g,PE_MODULE);ADD(g,SAME_PRODUCT);ADD(g,RUNTIME_VERSION);
                }
            }
        }else if(executable(s,i)&&sem_family_member(s,i,s->out->dirs[top].app_layout)){
            ADD(g,PE_ENTRY);ADD(g,SAME_PRODUCT);
        }
    }else if(type==H(UE_PLUGIN)&&tree[d].descriptor!=i+1)return (DklResult){0};
    return evaluate(s,type,relative_path(s,top,path),g,false);
}
void sem_layout_pass(SRun *s,SBranch *tree)
{
    DsvmSemantic *o=s->out;
    if(!o->layout_index||s->opt.legacy_layers||o->error||o->cancelled||!sem_time(s))return;
    for(uint32_t d=0;d<o->dir_count;d++){
        if(!(d%512)&&(!sem_tick(s,SEM_HEADERS,d,o->dir_count)||!sem_time(s)))return;
        if(o->dirs[d].shard_count)o->dirs[d].shards_verified=shard_set(s,d);
        if(o->dirs[d].direct)library_in_inventory(s,d);
        directory(s,tree,d);
        const SemDir *t=o->dirs+d;
        if(!t->library_checked||!t->manifest_row||t->manifest_row>o->count||!tree[d].dkl_root||
           t->loc.trust!=ST_CHECKED||t->loc.platform!=SP_STEAM)continue;
        uint32_t file=t->manifest_row-1,common_dir=sem_parent(s,d);
        uint32_t apps=common_dir==SEM_NO?SEM_NO:sem_parent(s,common_dir);
        if(apps==SEM_NO||sd(s,file)!=apps||!b3_usable(s,file))continue;
        uint32_t library=sem_parent(s,apps);if(library==SEM_NO)continue;
        DklMask g={{0,0}};ADD(g,ACF_MATCH);ADD(g,LIBRARY_VERIFIED);
        DklResult hit=evaluate(s,H(STEAM_LIBRARY),relative_path(s,library,sf(s,file)->path),g,false);
        if(hit.state==DKL_SUPPORTED&&hit.rule==ID(STEAM_MANIFEST))o->rows[file].layout_rule=hit.rule;
    }
    for(uint32_t i=0;i<o->count;i++){
        if(!(i%2048)&&(!sem_tick(s,SEM_HEADERS,i,o->count)||!sem_time(s)))return;
        SemFile *r=o->rows+i;uint32_t d=sd(s,i);
        if(r->layout_rule||(s->review&&!s->review[i])||!b3_usable(s,i)||
           r->checks&(SV_STAGED_CONFLICT|SV_THIRD|SV_PROJECT)||r->extra&SX_MISMATCH||
           o->dirs[d].flags&SE_OWNER_CLASH||o->dirs[d].loc.attributes&(SD_EXCLUDE|SD_PROTECTED|SD_VENDOR))continue;
        DklResult hit=local_match(s,tree,d,i);
        if(hit.state==DKL_TIE){o->layout_ties++;continue;}
        if(hit.state==DKL_PATTERN){o->layout_unresolved++;continue;}
        if(hit.state==DKL_SUPPORTED&&hit.scope==DKL_FILE)r->layout_rule=hit.rule;
        else if(o->dirs[d].layout_rule){
            const DklRule *rule=dkl_rule(o->layout_index,o->dirs[d].layout_rule);
            if(rule&&rule->kind==DKL_TREE)r->layout_rule=rule->id;
        }
    }
}
void sem_layout_collect(DsvmSemantic *o,SemFile *f)
{
    if(!f->layout_rule)return;
    bool unsafe=sem_bad(f)||(f->extra&SX_MISMATCH)||sem_conflict(f->owner_fact)||sem_conflict(f->module_fact)||
        (f->checks&SV_STAGED_CONFLICT);
    for(unsigned k=0;k<SL_COUNT;k++)unsafe|=sem_conflict(f->facts[k]);
    const DklRule *r=dkl_rule(o->layout_index,f->layout_rule);
    if(!r||unsafe){f->layout_rule=0;return;}
    if(r->kind==DKL_FILE)o->layout_files++;else o->layout_locations++;
}
bool sem_layout_location(const DsvmSemantic *o,const SemFile *f)
{
    const DklRule *r=dkl_rule(o->layout_index,f->layout_rule);
    return r&&r->kind==DKL_TREE;
}
const wchar_t *sem_layout_label(const DsvmSemantic *o,unsigned id,bool zh)
{
    const DklRule *r=dkl_rule(o->layout_index,id);
    return r?(zh?r->zh:r->en):L"";
}
const char *sem_layout_id(const DsvmSemantic *o,unsigned id)
{
    const DklRule *r=dkl_rule(o->layout_index,id);
    return r?r->name:"";
}

/* Descriptions are evidence summaries, never product or ownership proofs.
   The detail dialog and both export paths share this exact function. */
const wchar_t *sem_layout_basis(const DsvmSemantic *o,unsigned id,bool zh)
{
    const DklRule *rule=dkl_rule(o->layout_index,id);
    if(!rule)return L"";
#define EXPLAIN(a,b) (zh?L##a:L##b)
    switch(rule->root){
    case H(STEAM_LIBRARY):return EXPLAIN("同一库的安装清单、在用状态和实际目录相符","Library record, active manifest and installation folder agree");
    case H(UNITY_BUILD):return EXPLAIN("已校验的程序、同名数据目录和播放器组件相互匹配","Matching application, data directory and player module");
    case H(UE_PROJECT):return EXPLAIN("发布目录中的二进制组件与同一项目的资源结构相符","Build binaries and packaged content agree within the project");
    case H(UE_ENGINE):return EXPLAIN("引擎目录与已核验的项目组件相邻","Engine folder alongside a verified build");
    case H(UE_PLUGIN):return EXPLAIN("已核验的插件描述文件及其所在层级","Checked plug-in descriptor and its directory");
    case H(OFFICE):return EXPLAIN("同一版本目录内的 Word 和 Excel 程序身份、发布者与版本信息相符","Word and Excel identities, declared publishers and versions in one version folder");
    case H(PYTHON_RUNTIME):return EXPLAIN("解释器身份、标准库及配套程序或安装登记相符","Interpreter identity and standard library with a matching peer or registration");
    case H(VENV):return EXPLAIN("环境配置结构、Scripts 中的解释器与环境库目录相符","Matching environment configuration, interpreter and library folder");
    case H(PY_PACKAGE):return EXPLAIN("编译缓存的标记与相邻源文件相符","Cache header and neighboring source agree");
    case H(SITE_PACKAGES):
        if(id==ID(PYTHON_RECORD))return EXPLAIN("包名和版本相符，清单条目已通过范围、重复和散列核验","Package identity, manifest bounds, distinct entries and digests agree");
        return EXPLAIN("包名和版本与本层发行包目录相符","Package name and version agree with the distribution directory");
    case H(VMWARE_INSTALL):return EXPLAIN("本层主程序与配套程序或同级登记相符，未使用镜像数量","Workstation executable with a peer or exact registration in this folder");
    case H(MODEL_EXPORT):return EXPLAIN("分片序号完整，索引与各片张量表一致，未读取参数值","Complete shard sequence and matching tensor tables. Tensor values are not inspected");
    case H(GODOT_BUILD):return EXPLAIN("有效资源包和相配的程序同目录","Validated resource pack and matching executable");
    case H(DOTNET_APP):return EXPLAIN("同名托管组件与对应的配置或依赖结构相符","Managed assembly and matching runtime or dependency record");
    case H(SOURCE_MODULE):return EXPLAIN("同代引擎组件、搜索路径结构和本模块资源包相符","Engine, nested search-path declaration and local VPK files agree");
    case H(UNITY_PROJECT):return EXPLAIN("工程设置标记、资源目录和包依赖声明相符","Project settings, assets and package dependencies agree");
    case H(GODOT_PROJECT):return EXPLAIN("项目标记、编辑器缓存和导入目录相符","Project marker, editor cache and import directory agree");
    case H(ELECTRON_APP):
        if(id==ID(ELECTRON_ARCHIVE))return EXPLAIN("运行库与资源包相配，归档索引包含应用清单，未解包","Runtime and ASAR index with a package manifest. No extraction");
        return EXPLAIN("运行库、程序入口声明、依赖锁与同级文件相符","Runtime, entry declaration, local dependency and lockfile agree");
    case H(NODE_PROJECT):return EXPLAIN("锁文件和项目清单版本相符，至少一项依赖与本地包相符","Project and lockfile agree with at least one local dependency");
    case H(GRADLE_PROJECT):return EXPLAIN("工程设置与构建文件、Wrapper 归档及配置位于同一项目","Settings, build file, wrapper archive and properties in the same project");
    case H(AFTER_EFFECTS):return EXPLAIN("程序身份与脚本、插件目录相符，未执行脚本","Application identity with matching scripts and plug-in folders. No script is executed");
    case H(VSCODE_PORTABLE):return EXPLAIN("应用程序及其资源与同级便携数据结构相符","Application, resources and portable data structure agree");
    case H(LOCAL):return EXPLAIN("系统已知的本地数据位置与当前用户的单一应用包登记相符，文件用途另行判断","Known local data root matches a single current-user package registration. File purpose is independent");
    case H(CARGO_HOME):return EXPLAIN("已知工具根中同一源的索引、包名与展开目录相符","Known Cargo home with matching index, package and source layout");
    case H(GRADLE_HOME_USER):return EXPLAIN("用户工具根内的分发包、启动组件和缓存版本相符","User home contains matching Gradle distribution, launcher and cache version");
    case H(ANDROID_SDK):return EXPLAIN("同一 SDK 内多类配套工具及本工具包的版本声明相符，不确认所属 IDE","Multiple SDK tools match their package versions. No IDE is inferred");
    case H(REDMOD_GAME):return id==ID(REDMOD_TOOLS)?
        EXPLAIN("同库安装清单、游戏程序与模组工具身份相符","Active local manifest, game and mod utility agree"):
        EXPLAIN("已核对游戏和工具、同级模组清单及内容目录，名称和启用状态仍未确认","Game, utility, local mod record and content folder agree. Name and activation unconfirmed");
    case H(RENPY_GAME):return id==ID(RENPY_ARCHIVE)?
        EXPLAIN("运行环境、归档头与索引位置相符，未解包","Runtime and archive header with bounded index offset. No unpacking"):
        EXPLAIN("程序和配套脚本、引擎组件及独立解释器相符","Application and companion script, engine modules and bundled runtime agree");
    case H(COMFY_APP):return id==ID(COMFY_EXTRA)?
        EXPLAIN("项目与版本声明相符，未读取附加路径","Project and version match. Extra paths were not read"):
        EXPLAIN("项目、版本和默认模型目录声明相符，启动参数与模型内容未核实","Project, version and default model layout agree. Startup options and model content unverified");
    case H(HF_HUB_CACHE):return EXPLAIN("同一仓库有对象、版本引用和快照，目录形态相符","Objects, references and revision folders in one repository");
    default:return EXPLAIN("已核验本级目录和相对结构","Checked root and relative layout");
    }
#undef EXPLAIN
}
