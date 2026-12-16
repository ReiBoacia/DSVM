#include "private.h"
#include <shlwapi.h>
uint32_t sem_parent(const SRun *s,uint32_t d)
{
    size_t p=s->a->dirs[d].directory.parent;
    return p==SIZE_MAX?SEM_NO:(uint32_t)p;
}
bool sem_focused(const SRun *s,uint32_t i)
{
    if(s->opt.focus_file)return i==s->opt.focus;
    if(!s->opt.focus_dir)return true;
    uint32_t d=sd(s,i);
    while(d!=SEM_NO&&d>s->opt.focus)d=sem_parent(s,d);
    return d==s->opt.focus;
}
static void blocked(SRun *s,uint32_t d)
{
    SemDir *dir=s->out->dirs+d;
    dir->loc=(SemLocation){0};dir->loc.attributes=SD_EXCLUDE;
    dir->flags|=SE_OWNER_CLASH;dir->context=0;s->out->scope_conflicts++;
}
static bool equivalent(const wchar_t *a,const wchar_t *b)
{
    size_t n=wcslen(a),k=wcslen(b);if(n>k)return equivalent(b,a);
    if(!n||_wcsnicmp(a,b,n))return false;
    if(k==n)return true;
    /* Only a version, architecture or install channel may follow a
       complete name. "Python tools" is not the Python distribution. */
    if(b[n]!=' '&&b[n]!='-'&&b[n]!='(')return false;
    const wchar_t *tail=b+n;
    while(*tail==' '||*tail=='-'||*tail=='(')tail++;
    return (*tail>='0'&&*tail<='9')||((*tail=='v'||*tail=='V')&&tail[1]>='0'&&tail[1]<='9')||
        eq(tail,L"User)")||eq(tail,L"x64)")||eq(tail,L"x86)")||eq(tail,L"x64")||eq(tail,L"x86");
}
void sem_attach(SRun *s,uint32_t d,const wchar_t *label,unsigned group,unsigned platform,
                unsigned basis,unsigned trust,unsigned attributes)
{
    if(d==SEM_NO||!sem_clean_title(label))return;
    if(!s->opt.legacy_layers&&(basis==SB_APP_LAYOUT||basis==SB_REGISTERED)&&sem_broad_location(s->a->dirs[d].directory.path)){
        s->out->layout_broad_rejected++;return;
    }
    SemDir *t=s->out->dirs+d;SemLocation *l=&t->loc;
    if((l->attributes&SD_EXCLUDE)||(t->flags&SE_OWNER_CLASH))return;
    if(l->scope&&l->group==SG_WINDOWS)return;
    if(l->scope&&l->basis!=SB_KNOWN_FOLDER){
        const wchar_t *old=sem_scope_title(s->out,l->scope);
        bool same=equivalent(old,label)||(!_wcsnicmp(old,L"Microsoft ",10)&&equivalent(old+10,label));
        if(basis==SB_APP_LAYOUT){
            if(l->platform==SP_STEAM||l->trust==ST_CHECKED||same){
                l->attributes|=attributes;
                if(same&&l->basis==SB_REGISTERED)l->trust=ST_CHECKED;
                return;
            }
            return;
        }
        if(!same&&l->trust>=trust&&l->basis==basis){blocked(s,d);return;}
        if(l->trust>trust||(same&&l->basis==basis))return;
    }
    wchar_t copy[112];memcpy(copy,label,(wcslen(label)+1)*sizeof(wchar_t));
    uint32_t id=sem_product(s,copy,0x10000u+basis);
    if(!id)return;
    l->scope=id;l->scope_root=d+1;l->group=(BYTE)group;l->basis=(BYTE)basis;
    l->platform=(BYTE)platform;l->trust=(BYTE)trust;l->attributes=attributes;
    s->out->root_matches++;
}
void sem_bind_steam(SRun *s,uint32_t d,uint32_t id,bool live)
{
    SemProduct *m=s->out->products+id-1;
    SemDir *t=s->out->dirs+d;SemLocation *l=&t->loc;
    if(l->group==SG_WINDOWS)return;
    if(!s->opt.legacy_layers&&sem_broad_location(s->a->dirs[d].directory.path)){
        s->out->layout_broad_rejected++;return;
    }
    /* Two otherwise consistent declarations can agree on the numeric ID
       and disagree on the title. Keep their ID as legacy context, never
       select a title, trusted installation, game type or distribution. */
    if(m->ambiguous){
        if(l->scope)return;
        l->scope=id;l->group=SG_PLATFORM;l->scope_root=d+1;l->platform=SP_STEAM;
        l->basis=SB_STEAM;l->trust=ST_HINT;l->attributes=SD_INSTALL;
        t->distributions=0;s->out->scope_conflicts++;return;
    }
    sem_public_steam(s,m,live);
    bool catalog=m->catalog==SCAT_TITLE&&live;
    bool tool=live&&(m->platform_type==SG_APP||(!m->platform_type&&catalog&&m->catalog_kind==2));
    l->scope=id;l->group=(live&&m->platform_type)?m->platform_type:tool?SG_APP:SG_PLATFORM;
    if(!m->platform_type&&catalog&&m->catalog_kind==1){l->group=SG_GAME;s->out->public_new++;}
    if(m->catalog==SCAT_EXTRA&&!m->platform_type)l->group=SG_PLATFORM;
    l->scope_root=d+1;l->platform=SP_STEAM;l->basis=SB_STEAM;
    l->trust=live&&*m->title?ST_CHECKED:ST_LIKELY;
    l->attributes|=SD_INSTALL|(tool?SD_TOOL:0)|(l->group==SG_GAME?SD_GAME:0);
    s->out->root_matches++;
}
/* First attach exactly one location at each recognised directory root.
   No role, product self-report or publisher enters this inheritance. */
void sem_scope_prepare(SRun *s)
{
    if(!sem_time(s))return;
    if(!s->opt.inventory_only)sem_registry(s);
    if(s->out->cancelled||s->out->error||!sem_time(s))return;
    if(!s->opt.inventory_only)sem_external_steam(s);
    for(uint32_t d=0;d<s->out->dir_count;d++){
        SemDir *t=s->out->dirs+d;
        if(t->flags&SE_OWNER_CLASH){blocked(s,d);continue;}
        if((t->flags&SE_STEAM)&&t->context)
            sem_bind_steam(s,d,t->context,(t->loc.attributes&SD_STEAM_LIVE)!=0);
    }
}
static bool has_file(const SRun *s,uint32_t d,const wchar_t *name)
{
    uint32_t i=sem_find(s,d,name);return i!=SEM_NO&&sf(s,i)->logical_bytes&&
        !(s->out->rows[i].evidence&(SE_WEAK_ID|SE_ALIAS|SE_CHANGED|SE_CLASH|SE_INVALID));
}
static bool pe(const SRun *s,uint32_t d,const wchar_t *name)
{
    uint32_t i=sem_find(s,d,name);
    return i!=SEM_NO&&s->out->rows[i].format==SF_PE&&!sem_bad(s->out->rows+i);
}
static bool has_dir(const SRun *s,uint32_t d,const wchar_t *name){return sem_child(s,d,name)!=SEM_NO;}
bool sem_program_target(SRun *s,uint32_t i)
{
    if(s->out->rows[i].hint!=SF_PE)return false;
    const wchar_t *n=sf(s,i)->name;
    return suffix(n,L".exe")||eq(n,L"UnityPlayer.dll")||eq(n,L"GameAssembly.dll");
}
static bool vscode_layout(const SRun *s,uint32_t d)
{
    if(!pe(s,d,L"Code.exe"))return false;
    uint32_t cmd=sem_child(s,d,L"bin");
    if(cmd==SEM_NO||!has_file(s,cmd,L"code.cmd"))return false;
    /* Recent installations keep the Electron resources in a versioned
       child. Require the app manifest and binary siblings in that SAME tree. */
    for(uint32_t child=d;child!=SEM_NO;child=child==d?s->child[d]:s->next[child]){
        if(!has_file(s,child,L"resources.pak")||!has_file(s,child,L"icudtl.dat")||
            !pe(s,child,L"ffmpeg.dll"))continue;
        uint32_t app=sem_child(s,sem_child(s,child,L"resources"),L"app");
        if(has_file(s,app,L"product.json")&&has_file(s,app,L"package.json"))return true;
    }
    return false;
}
static bool named_program(const SRun *s,uint32_t d,const wchar_t *exe,const wchar_t *family)
{
    if(!pe(s,d,exe))return false;
    const SemFile *file=s->out->rows+sem_find(s,d,exe);
    if(!(file->evidence&SE_BINARY_EXE)||!file->product)return false;
    const wchar_t *declared=sem_product_name(s->out,file->product);
    return equivalent(declared,family)||(eq(family,L"Git")&&equivalent(declared,L"Git for Windows"));
}
/* Sibling names select a candidate for review. Approval needs a direct
   versioned PE with a matching original file name and a product identity.
   A second launcher cannot donate identity to the first one. */
static bool app_matches(const SRun *s,uint32_t d,const wchar_t *file,const wchar_t *label)
{
    uint32_t i=sem_find(s,d,file);
    if(!pe(s,d,file))return false;
    const SemFile *r=s->out->rows+i;
    if(!r->versioned||!r->product||!r->publisher||(r->extra&(SX_SETUP|SX_MISMATCH))||
       (r->evidence&(SE_LAYOUT|SE_BINARY_EXE))!=(SE_LAYOUT|SE_BINARY_EXE))return false;
    const wchar_t *value=sem_product_name(s->out,r->product);
    if(equivalent(value,label))return true;
    if(eq(label,L"Mozilla Firefox"))return equivalent(value,L"Firefox");
    if(eq(label,L"OBS Studio"))return equivalent(value,L"OBS");
    if(eq(label,L"7-Zip"))return equivalent(value,L"7-Zip File Manager");
    if(eq(label,L"Git"))return equivalent(value,L"Git for Windows");
    if(eq(label,L"Node.js"))return equivalent(value,L"Node.js JavaScript Runtime");
    if(eq(label,L"Visual Studio Code"))return equivalent(value,L"Microsoft Visual Studio Code");
    if(eq(label,L"Dev-C++"))return equivalent(value,L"Embarcadero Dev-C++");
    if(eq(label,L"GCC"))return equivalent(value,L"GNU Compiler Collection");
    return false;
}
static bool combination_bound(const SRun *s,uint32_t d,const wchar_t *label)
{
    static const struct {const wchar_t *title,*entry,*second,*module;} table[]={
        {L"Visual Studio Code",L"Code.exe",NULL,NULL},
        {L"Git",L"git-bash.exe",NULL,NULL},
        {L"7-Zip",L"7zFM.exe",NULL,L"7z.dll"},
        {L"Blender",L"blender.exe",NULL,NULL},
        {L"Dev-C++",L"devcpp.exe",NULL,NULL},
        {L"Steam",L"Steam.exe",NULL,L"steamclient.dll"},
        {L"Rockstar Games Launcher",L"Launcher.exe",NULL,NULL},
        {L"Grand Theft Auto V",L"GTA5.exe",NULL,NULL},
        {L"Red Dead Redemption 2",L"RDR2.exe",NULL,NULL},
        {L"Microsoft Edge",L"msedge.exe",L"msedge_proxy.exe",NULL},
        {L"Google Chrome",L"chrome.exe",L"chrome_proxy.exe",NULL},
        {L"Mozilla Firefox",L"firefox.exe",NULL,L"xul.dll"},
        {L"Microsoft Visual Studio",L"devenv.exe",NULL,NULL},
        {L"Node.js",L"node.exe",NULL,NULL},
        {L"GCC",L"gcc.exe",L"g++.exe",NULL},
        {L"OBS Studio",L"obs64.exe",NULL,L"obs.dll"}
    };
    for(size_t k=0;k<SEM_CAP(table);k++){
        if(!eq(label,table[k].title))continue;
        const wchar_t *first=table[k].entry,*second=table[k].second,*module=table[k].module;
        if(eq(label,L"GCC"))d=sem_child(s,d,L"bin");
        if(eq(label,L"Grand Theft Auto V")&&sem_find(s,d,first)==SEM_NO)first=L"GTA5_Enhanced.exe";
        if(!app_matches(s,d,first,label))return false;
        if(eq(label,L"Blender")&&sem_find(s,d,L"blender-launcher.exe")!=SEM_NO)second=L"blender-launcher.exe";
        if(module&&(!pe(s,d,module)||!(s->out->rows[sem_find(s,d,module)].evidence&SE_BINARY_DLL)))return false;
        if(!second)return true;
        if(!app_matches(s,d,second,label))return false;
        const SemFile *x=s->out->rows+sem_find(s,d,first),*y=s->out->rows+sem_find(s,d,second);
        return x->publisher==y->publisher&&x->file_ms==y->file_ms;
    }
    return false;
}
static bool combination(SRun *s,uint32_t d,const wchar_t **app,unsigned *attrs)
{
    *attrs=0;
    if(vscode_layout(s,d))
        *app=L"Visual Studio Code";
    else if(named_program(s,d,L"git-bash.exe",L"Git")&&pe(s,d,L"git-cmd.exe")&&
            has_dir(s,d,L"usr")&&(has_dir(s,d,L"mingw64")||has_dir(s,d,L"mingw32"))&&
            pe(s,sem_child(s,d,L"cmd"),L"git.exe")){*app=L"Git";*attrs=SD_DEV;}
    else if(named_program(s,d,L"7zFM.exe",L"7-Zip")&&pe(s,d,L"7z.exe")&&
            pe(s,d,L"7z.dll")&&(has_dir(s,d,L"Lang")||has_dir(s,d,L"Langs")))*app=L"7-Zip";
    else if(pe(s,d,L"blender.exe")&&(pe(s,d,L"blender-launcher.exe")||has_file(s,d,L"blender.crt")||
            has_file(s,d,L"blender-thumbnailer.exe")||has_file(s,d,L"blender-launcher.exe")))
        *app=L"Blender";
    else if(s->opt.legacy_layers&&pe(s,d,L"vmware.exe")&&(has_file(s,d,L"vmware-vdiskmanager.exe")||has_file(s,d,L"vmplayer.exe")))
        *app=L"VMware Workstation";
    else if(s->opt.legacy_layers&&pe(s,d,L"WINWORD.EXE")&&(pe(s,d,L"EXCEL.EXE")||pe(s,d,L"POWERPNT.EXE")))
        *app=L"Microsoft Office";
    else if(s->opt.legacy_layers&&pe(s,d,L"python.exe")&&(pe(s,d,L"pythonw.exe")||has_file(s,d,L"python3.dll"))&&
            has_file(s,sem_child(s,d,L"Lib"),L"abc.py")){*app=L"Python";*attrs=SD_DEV;}
    else if(s->opt.legacy_layers&&has_file(s,d,L"pyvenv.cfg")&&pe(s,sem_child(s,d,L"Scripts"),L"python.exe")&&
            has_dir(s,sem_child(s,d,L"Lib"),L"site-packages")){*app=L"Python venv";*attrs=SD_DEV;}
    else if(pe(s,d,L"devcpp.exe")&&(has_dir(s,d,L"TDM-GCC-64")||has_dir(s,d,L"MinGW64")||has_dir(s,d,L"MinGW")))
        {*app=L"Dev-C++";*attrs=SD_DEV;}
    else if(pe(s,d,L"Steam.exe")&&has_dir(s,d,L"steamapps")&&has_file(s,d,L"steamclient.dll"))*app=L"Steam";
    else if(pe(s,d,L"Launcher.exe")&&has_file(s,d,L"LauncherPatcher.exe")&&
            (has_file(s,d,L"RockstarService.exe")||StrStrIW(s->a->dirs[d].directory.path,L"Rockstar Games\\")))
        *app=L"Rockstar Games Launcher";
    else if((pe(s,d,L"GTA5.exe")||pe(s,d,L"GTA5_Enhanced.exe"))&&has_file(s,d,L"PlayGTAV.exe")&&
            has_file(s,d,L"common.rpf")){*app=L"Grand Theft Auto V";*attrs=SD_GAME;}
    else if(pe(s,d,L"RDR2.exe")&&has_file(s,d,L"PlayRDR2.exe")&&has_file(s,d,L"appdata0_update.rpf"))
        {*app=L"Red Dead Redemption 2";*attrs=SD_GAME;}
    else if(pe(s,d,L"msedge.exe")&&has_file(s,d,L"msedge_proxy.exe"))*app=L"Microsoft Edge";
    else if(pe(s,d,L"chrome.exe")&&has_file(s,d,L"chrome_proxy.exe"))*app=L"Google Chrome";
    else if(pe(s,d,L"firefox.exe")&&has_file(s,d,L"xul.dll"))*app=L"Mozilla Firefox";
    else if(pe(s,d,L"devenv.exe")&&has_file(s,d,L"devenv.exe.config")){*app=L"Microsoft Visual Studio";*attrs=SD_DEV;}
    else if(pe(s,d,L"node.exe")&&has_dir(s,d,L"node_modules")&&has_file(s,d,L"npm.cmd"))
        {*app=L"Node.js";*attrs=SD_DEV;}
    else if(pe(s,sem_child(s,d,L"bin"),L"gcc.exe")&&pe(s,sem_child(s,d,L"bin"),L"g++.exe")&&
        has_dir(s,d,L"lib")){*app=L"GCC";*attrs=SD_DEV;}
    else if(pe(s,d,L"obs64.exe")&&has_file(s,d,L"obs.dll"))*app=L"OBS Studio";
    else return false;
    return true;
}
static bool engine_root(SRun *s,uint32_t d,const SemFile *r,const DsvmFile *f,bool *game)
{
    *game=false;
    if(!suffix(f->name,L".exe")||!r->product||!(r->evidence&SE_BINARY_EXE)||sem_bad(r))return false;
    size_t len=wcslen(f->name);
    if(len<5||len>240)return false;
    wchar_t n[260];memcpy(n,f->name,(len-4)*sizeof(wchar_t));memcpy(n+len-4,L"_Data",sizeof(L"_Data"));
    uint32_t data=sem_child(s,d,n);
    if(data!=SEM_NO&&pe(s,d,L"UnityPlayer.dll")&&has_file(s,data,L"globalgamemanagers")&&
       (has_dir(s,data,L"Managed")||pe(s,d,L"GameAssembly.dll"))){
        *game=eq(dname(s,sem_parent(s,d)==SEM_NO?d:sem_parent(s,d)),L"Games")||
            StrStrIW(f->path,L"\\XboxGames\\")||StrStrIW(f->path,L"\\Epic Games\\");
        return true;
    }
    if(has_dir(s,d,L"Engine")){
        for(uint32_t j=s->child[d];j!=SEM_NO;j=s->next[j]){
            if(eq(dname(s,j),L"Engine")||!has_dir(s,j,L"Binaries"))continue;
            uint32_t pak=sem_child(s,sem_child(s,j,L"Content"),L"Paks");
            if(pak!=SEM_NO&&s->out->dirs[pak].resources){*game=true;return true;}
        }
    }
    return false;
}
static void inspect_roots(SRun *s,uint32_t d)
{
    SemDir *t=s->out->dirs+d;
    uint32_t anchor=0;bool multiple=false,engine=false,game=false;
    for(uint32_t j=s->offset[d];j<s->offset[d+1];j++){
        uint32_t i=s->order[j];SemFile *r=s->out->rows+i;
        if(sem_bad(r))continue;
        if(r->format==SF_PE){
            t->verified_pe++;
            if(r->evidence&SE_BINARY_EXE){
                if(r->product){
                    if(!anchor)anchor=r->product;else if(anchor!=r->product)multiple=true;
                }
                bool video_game=false;
                if(engine_root(s,d,r,sf(s,i),&video_game)){engine=true;anchor=r->product;if(video_game)game=true;}
            }
        }else if(r->format==SF_UTOC||r->format==SF_VPK||r->format==SF_UNITY||r->format==SF_PAK||
           r->format==SF_GODOT||r->format==SF_SERIALIZED||r->format==SF_RPF)t->resources++;
    }
    if(sem_vendor_resolve(s,d))return;
    if(t->loc.basis==SB_REGISTERED){
        const wchar_t *name=sem_scope_title(s->out,t->loc.scope);
        /* A Click-to-Run installation can keep the registered parent free of
           programs. Bind it only to a version directory with multiple Office
           executables and matching registered family. */
        if((!_wcsnicmp(name,L"Microsoft 365",13)||!_wcsnicmp(name,L"Microsoft Office",16))&&
           eq(dname(s,d),L"Microsoft Office")){
            uint32_t root=sem_child(s,d,L"root");
            if(root==SEM_NO)root=d;
            for(unsigned v=14;v<=19;v++){
                wchar_t label[20];swprintf(label,20,L"Office%u",v);
                uint32_t app=sem_child(s,root,label);
                if(app==SEM_NO)continue;
                if(s->opt.legacy_layers){
                    if(!pe(s,app,L"WINWORD.EXE")||(!pe(s,app,L"POWERPNT.EXE")&&!pe(s,app,L"EXCEL.EXE")))continue;
                }else if(!sem_office_pair(s,app))continue;
                t->loc.trust=ST_CHECKED;break;
            }
        }
        if(t->verified_pe&&((t->loc.attributes&SD_EXACT)||(anchor&&equivalent(name,sem_product_name(s->out,anchor)))))
            t->loc.trust=ST_CHECKED;
        if(t->loc.trust==ST_CHECKED)s->out->registry_matches++;
    }
    if(t->loc.group==SG_WINDOWS)return;
    if((t->loc.group==SG_USER||t->loc.group==SG_APPDATA)&&
       t->loc.specificity>=wcslen(s->a->dirs[d].directory.path))return;
    if(!s->opt.legacy_layers){
        if(sem_broad_location(s->a->dirs[d].directory.path)){
            if(anchor||t->verified_pe)s->out->layout_broad_rejected++;
            return;
        }
        sem_install_proof(s,d,anchor,multiple);
        if(t->layout_kind&&t->loc.scope&&t->loc.trust==ST_CHECKED&&t->loc.platform==SP_STEAM){
            unsigned pub=s->out->products[t->loc.scope-1].public_engine;
            if(pub==t->layout_kind)s->out->engine_agree++;
            else if(pub)s->out->engine_review++;
        }
        /* Suite members carry distinct product names. Bind only the version
           folder containing two mutually consistent installed desktop PEs. */
        if(!t->loc.scope&&t->verified_pe>=2&&sem_office_pair(s,d)){
            sem_attach(s,d,L"Microsoft Office",SG_APP,SP_NONE,SB_APP_LAYOUT,ST_CHECKED,0);
        }
        if(!t->loc.scope&&multiple){s->out->layout_weak_rejected++;return;}
    }
    if(t->loc.platform==SP_STEAM){
        if(t->loc.group==SG_PLATFORM&&!(t->loc.attributes&SD_TOOL)&&
           (!t->loc.scope||(s->out->products[t->loc.scope-1].catalog!=SCAT_EXTRA&&
             s->out->products[t->loc.scope-1].platform_type!=SG_PLATFORM))&&
           (s->opt.legacy_layers?(game||(engine&&has_dir(s,d,L"MonoBleedingEdge"))):
               (t->layout_kind==SLY_UE||t->layout_kind==SLY_SOURCE))){
            t->loc.group=SG_GAME;t->loc.attributes|=SD_GAME;
        }
        return;
    }
    if(!s->opt.legacy_layers&&t->loc.basis==SB_APP_LAYOUT&&t->loc.trust==ST_CHECKED)return;
    const wchar_t *label=NULL;unsigned attrs;
    if(combination(s,d,&label,&attrs)&&(s->opt.legacy_layers||combination_bound(s,d,label))){
        unsigned sp=(attrs&SD_GAME)||!wcsncmp(label,L"Rockstar",8)?SP_ROCKSTAR:SP_NONE;
        sem_attach(s,d,label,(attrs&SD_GAME)?SG_GAME:SG_APP,sp,SB_APP_LAYOUT,ST_CHECKED,attrs|SD_PORTABLE);
    }else if(engine&&!multiple&&anchor){
        sem_attach(s,d,sem_product_name(s->out,anchor),game?SG_GAME:SG_APP,SP_NONE,SB_APP_LAYOUT,ST_LIKELY,
                   SD_PORTABLE|(game?SD_GAME:0));
    }else if(dname(s,d)[0]&&anchor&&!multiple&&t->verified_pe>=3&&
        !eq(dname(s,d),L"bin")&&!eq(dname(s,d),L"System32")&&!eq(dname(s,d),L"SysWOW64")&&
        wcslen(dname(s,d))>=4&&StrStrIW(sem_product_name(s->out,anchor),dname(s,d))&&
        (has_dir(s,d,L"resources")||has_dir(s,d,L"plugins")||has_dir(s,d,L"locales"))){
        sem_attach(s,d,sem_product_name(s->out,anchor),SG_APP,SP_NONE,SB_APP_LAYOUT,ST_LIKELY,SD_PORTABLE);
    }
}

static uint32_t category_flags(const wchar_t *n)
{
    if(eq(n,L"mods")||eq(n,L"mod")||eq(n,L"workshop"))return SD_MOD;
    if(eq(n,L"thirdparty")||eq(n,L"third_party")||eq(n,L"vendor")||eq(n,L"redist")||
       eq(n,L"_commonredist")||eq(n,L"dependencies")||eq(n,L"redistributables"))return SD_VENDOR;
    if(eq(n,L"dlc")||eq(n,L"dlcs")||eq(n,L"add-ons"))return SD_DLC;
    if(eq(n,L"plugins")||eq(n,L"extensions")||eq(n,L"addons"))return SD_PLUGIN;
    if(eq(n,L"assets")||eq(n,L"textures")||eq(n,L"resources")||eq(n,L"paks")||
       eq(n,L"streamingassets")||eq(n,L"shaders")||eq(n,L"movies")||suffix(n,L"_Data"))return SD_ASSETS;
    if(eq(n,L"savegames")||eq(n,L"saves")||eq(n,L"saved games")||eq(n,L"savedata"))return SD_SAVE;
    if(eq(n,L"settings")||eq(n,L"config")||eq(n,L"preferences"))return SD_CONFIG;
    if(eq(n,L"cache")||eq(n,L"__pycache__")||eq(n,L"gpucache")||eq(n,L"code cache")||
       eq(n,L"shadercache")||eq(n,L".cache")||eq(n,L"caches"))return SD_CACHE;
    if(eq(n,L"logs")||eq(n,L"log")||eq(n,L"crashreports"))return SD_LOG;
    if(eq(n,L"include")||eq(n,L"src")||eq(n,L"source")||eq(n,L"scripts")||eq(n,L"headers"))return SD_SOURCE;
    if(eq(n,L"bin")||eq(n,L"lib")||eq(n,L"lib64")||eq(n,L"binaries")||eq(n,L"managed")||
        eq(n,L"site-packages")||eq(n,L"node_modules"))return SD_RUNTIME;
    return 0;
}
static void descend(SRun *s,uint32_t d)
{
    DsvmSemantic *o=s->out;SemDir *dir=o->dirs+d;
    uint32_t p=sem_parent(s,d);const wchar_t *n=dname(s,d);
    SemLocation *loc=&dir->loc;
    bool barrier=(loc->attributes&SD_EXCLUDE)||(dir->flags&SE_OWNER_CLASH);
    if(p!=SEM_NO&&!barrier){
        const SemLocation *up=&o->dirs[p].loc;
        if(!loc->user)loc->user=up->user;
        /* A platform bucket inside a verified game's content tree is not
           a shell profile. Keep the location only. Every file still needs
           its own role proof. An explicit user folder always has priority. */
        bool target=false;
        if(eq(n,L"Desktop")&&up->group==SG_GAME&&up->trust==ST_CHECKED&&
           (up->attributes&SD_INSTALL)&&!(up->attributes&(SD_EXCLUDE|SD_VENDOR|SD_MOD|SD_SAVE))){
            uint32_t at=p;
            for(unsigned k=0;at!=SEM_NO&&k<4;k++,at=sem_parent(s,at)){
                if(o->dirs[at].loc.scope!=up->scope)break;
                if(eq(dname(s,at),L"Content")){target=true;break;}
            }
        }
        bool split=eq(n,L"$Recycle.Bin")||eq(n,L"System Volume Information")||
            (eq(n,L"common")&&eq(dname(s,p),L"steamapps"))||
            ((up->group==SG_APP||up->group==SG_GAME||up->group==SG_PLATFORM)&&
              (eq(n,L"downloads")||(!target&&eq(n,L"desktop"))||eq(n,L"documents")||eq(n,L"backup")||
               eq(n,L"backups")||eq(n,L"steamapps")||eq(n,L"users")));
        if(!loc->scope&&!split&&!(up->attributes&SD_EXCLUDE)){
            *loc=*up;
            if(loc->scope&&loc->platform==SP_STEAM&&!dir->context){
                dir->context=loc->scope;
            }
            if(loc->scope)o->shared_scopes+=dir->direct;
        }else if(loc->scope&&up->scope&&loc->scope!=up->scope){
            if((loc->attributes&SD_PORTABLE)&&up->group==SG_WINDOWS)*loc=*up;
            else{
                o->root_overrides++;
                if(dir->context!=loc->scope&&!(dir->flags&SE_STEAM))dir->context=0;
            }
        }else if(split)dir->context=0;
    }
    if(!s->opt.legacy_layers&&loc->scope&&loc->scope_root&&loc->trust==ST_CHECKED&&
       o->dirs[loc->scope_root-1].layout_kind==SLY_SOURCE&&p!=SEM_NO&&o->dirs[p].loc.scope_root==loc->scope_root)
        dir->local_source|=o->dirs[p].local_source;
    if(loc->platform!=SP_STEAM||!loc->scope||dir->context!=loc->scope)dir->context=0;
    uint32_t attr=category_flags(n);
    const uint32_t detail=SD_SAVE|SD_CONFIG|SD_CACHE|SD_LOG|SD_SOURCE|SD_RUNTIME|SD_ASSETS;
    if(attr&detail)loc->attributes&=~detail;
    loc->attributes|=attr;
    if(eq(n,L"site-packages")||eq(n,L"node_modules")||eq(n,L"include")||dir->python_level)loc->attributes|=SD_DEV;
    if(sem_find(s,d,L"pyvenv.cfg")!=SEM_NO||sem_find(s,d,L"pyproject.toml")!=SEM_NO||
       (sem_find(s,d,L"cmakelists.txt")!=SEM_NO&&has_dir(s,d,L"src")))loc->attributes|=SD_DEV;
    unsigned vm=0;
    for(uint32_t k=s->offset[d];k<s->offset[d+1];k++){
        uint32_t i=s->order[k];SemFile *r=o->rows+i;
        if(r->format==SF_VMDK||r->format==SF_VDI||r->format==SF_VHDX)vm++;
    }
    if(vm)loc->attributes|=SD_VM;
    if(loc->scope&&loc->platform==SP_STEAM&&loc->scope_root==d+1)o->shared_scopes+=dir->direct;
    for(uint32_t j=s->offset[d];j<s->offset[d+1];j++){
        uint32_t i=s->order[j];SemFile *r=o->rows+i;
        r->known_folder=loc->known_folder;
        r->scope=loc->scope;r->user=loc->user;r->platform=loc->platform;r->kind=loc->group;
        if(dir->context&&loc->platform==SP_STEAM&&loc->scope&&dir->context==loc->scope){
            r->context=loc->scope;r->evidence|=SE_STEAM;
        }else if(!dir->context){r->context=0;r->evidence&=~(uint32_t)SE_STEAM;}
        if(loc->attributes&SD_VENDOR)r->evidence|=SE_VENDOR;
    }
}
bool sem_scope_game(const SRun *s,uint32_t d)
{
    const SemLocation *l=&s->out->dirs[d].loc;
    return l->group==SG_GAME&&l->trust==ST_CHECKED;
}
void sem_scope_resolve(SRun *s)
{
    sem_platforms(s);
    for(uint32_t i=(uint32_t)s->out->dir_count;i;i--){
        if(!(i%512)&&!sem_tick(s,SEM_HEADERS,s->out->count,s->out->count+1))return;
        SemDir *dir=s->out->dirs+i-1;
        dir->subtree_files+=dir->direct;
        uint32_t parent=sem_parent(s,i-1);
        if(parent!=SEM_NO)s->out->dirs[parent].subtree_files+=dir->subtree_files;
        inspect_roots(s,i-1);
        if(dir->subtree_files>=10000&&dir->loc.scope_root==i&&dir->loc.trust==ST_CHECKED&&
           (dir->loc.group==SG_APP||dir->loc.group==SG_GAME||dir->loc.group==SG_PLATFORM))s->out->layout_large++;
    }
    for(uint32_t i=0;i<s->out->dir_count;i++){
        if(!(i%512)&&!sem_tick(s,SEM_HEADERS,s->out->count,s->out->count+1))return;
        descend(s,i);
    }
}
