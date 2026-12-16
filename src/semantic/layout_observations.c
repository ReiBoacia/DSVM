/* Bounded evidence providers for independently relocatable public layouts.
   They return no path, publisher string, inventory ID or purpose. */
#include "relationship.h"
#include "version3.h"
#include "dkl/dkl.h"
#define H(x) DKL_ROOT_##x
#define ADD(p,x) dkl_add((p),DKL_GATE_##x)
enum { L_MODEL=1, L_DATASET=2, L_SPACE=3, L_EXT=4, L_LOCK=8, L_HIDDEN=16, L_WRAPPER=32, L_PACK=64, L_APP=128 };
static bool same_branch(const SRun *s,uint32_t root,uint32_t sub)
{
    if(root>=s->out->dir_count||sub>=s->out->dir_count)return false;
    const SemDir *a=s->out->dirs+root,*b=s->out->dirs+sub;
    return !(b->flags&SE_OWNER_CLASH)&&!(b->loc.attributes&(SD_PROTECTED|SD_EXCLUDE|SD_VENDOR|SD_MOD))&&
        a->loc.scope==b->loc.scope&&a->loc.scope_root==b->loc.scope_root;
}
static uint32_t child(const SRun *s,uint32_t d,const wchar_t *n)
{
    uint32_t j=sem_child(s,d,n);
    return same_branch(s,d,j)?j:SEM_NO;
}
static bool present(const SRun *s,uint32_t d,const wchar_t *n)
{
    uint32_t i=sem_find(s,d,n);
    return b3_usable(s,i)&&(!s->review||s->review[i])&&!(s->out->rows[i].extra&SX_MISMATCH);
}
static bool pe(const SRun *s,uint32_t d,const wchar_t *file,unsigned kind)
{
    if(!present(s,d,file))return false;
    const SemFile *r=s->out->rows+sem_find(s,d,file);
    return r->format==SF_PE&&(r->evidence&kind)==kind&&!(r->extra&SX_SETUP);
}
static bool named(const SRun *s,uint32_t d,const wchar_t *file,const wchar_t *product)
{
    if(!pe(s,d,file,SE_BINARY_EXE|SE_LAYOUT))return false;
    const SemFile *r=s->out->rows+sem_find(s,d,file);
    if(!r->product||!r->publisher||!r->versioned)return false;
    const wchar_t *name=sem_product_name(s->out,r->product);
    return name&&eq(name,product);
}
static bool revision(const wchar_t *s)
{
    if(wcslen(s)!=40)return false;
    return wcsspn(s,L"0123456789abcdefABCDEF")==40;
}
/* A repository's direct structure must stand on its own. Never open a cache
   object, reference, snapshot member or any path contained in one. */
static unsigned hub(const SRun *s,uint32_t d)
{
    const wchar_t *n=dname(s,d);
    size_t len=wcslen(n);
    unsigned type=(len>8&&!_wcsnicmp(n,L"models--",8))?L_MODEL:
        (len>10&&!_wcsnicmp(n,L"datasets--",10))?L_DATASET:
        (len>8&&!_wcsnicmp(n,L"spaces--",8))?L_SPACE:0;
    if(!type)return 0;
    const wchar_t *repo=n+(type==L_DATASET?10:8);
    if(*repo=='-'||n[len-1]=='-'||wcsstr(repo,L"---")||wcsstr(repo,L".."))return 0;
    uint32_t refs=child(s,d,L"refs"),snaps=child(s,d,L"snapshots"),blobs=child(s,d,L"blobs");
    if(refs==SEM_NO||blobs==SEM_NO||snaps==SEM_NO)return 0;
    bool ref=false;
    for(uint32_t j=s->offset[refs];j<s->offset[refs+1];j++){
        uint32_t i=s->order[j];uint64_t size=sf(s,i)->logical_bytes;
        if((size==40||size==41||size==42)&&b3_usable(s,i)){ref=true;break;}
    }
    if(ref)for(uint32_t j=s->child[snaps];j!=SEM_NO;j=s->next[j]){
        if(revision(dname(s,j))&&same_branch(s,d,j))return type;
    }
    return 0;
}
/* Only built-in expressions below are executed. Input is always a bound
   string in the run's independent in-memory database. Reject any duplicate
   keys, embedded NULs, invalid UTF-8, excessive size or budget exhaustion.
   No command, path, URL, script or setting read from JSON is ever followed. */
/* Restricted npm version forms. Pre-releases, aliases, ranges we do not
   implement and external references cannot support a project candidate. */
static bool declared_version(sqlite3_stmt *q)
{
    if(sqlite3_column_type(q,1)!=SQLITE_TEXT||sqlite3_column_type(q,2)!=SQLITE_TEXT)return false;
    const char *want=(const char *)sqlite3_column_text(q,1),*have=(const char *)sqlite3_column_text(q,2);
    int wn=sqlite3_column_bytes(q,1),hn=sqlite3_column_bytes(q,2);
    if(!want||!have||wn<5||hn<5)return false;
    char sign=(*want=='^'||*want=='~')?*want:0;
    if(sign){wn--;want++;}
    unsigned a[3],b[3];
    if(!sem_triplet(want,(size_t)wn,a)||!sem_triplet(have,(size_t)hn,b))return false;
    unsigned equal=!sign?3:sign=='~'?2:a[0]?1:a[1]?2:3;
    for(unsigned k=0;k<3;k++)if(a[k]!=b[k])return k>=equal&&b[k]>a[k];
    return true;
}
static bool checked_document(SRun *s,uint32_t i,const char *predicate,uint32_t other,const wchar_t *folder,bool version)
{
    DsvmSemantic *o=s->out;
    if(!b3_usable(s,i)||!s->json||s->opt.mode==SEM_BASIC||s->opt.metadata_only)return false;
    uint32_t files[2]={i,other};size_t count=other==SEM_NO?1:2;
    size_t len[2]={0,0};char *data[2]={0};
    bool ok=true;
    for(size_t j=0;j<count;j++){
        uint32_t file=files[j];
        if(!b3_usable(s,file)||(s->review&&!s->review[file])||(o->rows[file].extra&SX_MISMATCH)){ok=false;break;}
        uint64_t bytes=sf(s,file)->logical_bytes;
        if(bytes>131072||o->layout_documents>=512||o->layout_bytes+bytes>(8u<<20)){ok=false;break;}
        o->layout_documents++;
        data[j]=sem_metadata(s,file,131072,&len[j]);
        if(!data[j]){ok=false;break;}
        o->layout_bytes+=len[j];
        if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,data[j],(int)len[j],NULL,0)||
            strstr(data[j],"\\u0000")){ok=false;break;}
    }
    sqlite3_stmt *q=NULL;
    const char *guard="SELECT CASE WHEN json_valid(?1) THEN json_type(?1)='object' AND NOT EXISTS("
        "SELECT 1 FROM json_tree(?1) WHERE key IS NOT NULL GROUP BY parent,key COLLATE NOCASE HAVING count(*)>1)"
        " ELSE 0 END";
    const char *body[2]={0};
    if(ok)ok=sqlite3_prepare_v2(s->json,guard,-1,&q,NULL)==SQLITE_OK;
    for(size_t j=0;ok&&j<count;j++){
        body[j]=(len[j]>=3&&!memcmp(data[j],"\xef\xbb\xbf",3))?data[j]+3:data[j];
        ok=sqlite3_bind_text(q,1,body[j],-1,SQLITE_STATIC)==SQLITE_OK&&
            sqlite3_step(q)==SQLITE_ROW&&sqlite3_column_int(q,0)==1&&sqlite3_reset(q)==SQLITE_OK;
    }
    sqlite3_finalize(q);q=NULL;
    if(ok)ok=sqlite3_prepare_v2(s->json,predicate,-1,&q,NULL)==SQLITE_OK&&
        sqlite3_bind_text(q,1,body[0],-1,SQLITE_STATIC)==SQLITE_OK;
    if(ok&&other!=SEM_NO)ok=sqlite3_bind_text(q,2,body[1],-1,SQLITE_STATIC)==SQLITE_OK;
    if(ok&&folder)ok=sqlite3_bind_text16(q,3,folder,-1,SQLITE_STATIC)==SQLITE_OK;
    if(ok)ok=sqlite3_step(q)==SQLITE_ROW&&sqlite3_column_int(q,0)==1;
    if(ok&&version)ok=declared_version(q);
    sqlite3_finalize(q);
    for(size_t j=0;j<count;j++)if(data[j]){SecureZeroMemory(data[j],len[j]);free(data[j]);}
    return ok;
}
static bool document(SRun *s,uint32_t i,const char *predicate,uint32_t other,const wchar_t *folder)
{
    return checked_document(s,i,predicate,other,folder,false);
}
bool b3_mod_manifest(SRun *s,uint32_t i)
{
    return document(s,i,"SELECT json_type(?1,'$.name')='text' AND length(trim(json_extract(?1,'$.name'))) BETWEEN 1 AND 128 "
        "AND json_type(?1,'$.version')='text' AND length(trim(json_extract(?1,'$.version'))) BETWEEN 1 AND 48 "
        "AND json_extract(?1,'$.version') GLOB '[0-9]*'",SEM_NO,NULL);
}
/* Presence of a directory named node_modules does not by itself indicate
   this is an npm project. Hidden-lock state never proves freshness. */
static unsigned node(SRun *s,uint32_t d,uint32_t dir)
{
    uint32_t manifest=sem_find(s,d,L"package.json"),lock=sem_find(s,d,L"package-lock.json");
    const char *sql=
        "WITH a(k,v,t,g) AS(SELECT key,value,type,0 FROM json_each(?1,'$.dependencies') "
        "UNION ALL SELECT key,value,type,1 FROM json_each(?1,'$.devDependencies')), "
        "b(k,v,t,g) AS(SELECT t.key,t.value,t.type,0 FROM json_each(?2,'$.packages') p,json_each(p.value,'$.dependencies') t WHERE p.key='' "
        "UNION ALL SELECT t.key,t.value,t.type,1 FROM json_each(?2,'$.packages') p,json_each(p.value,'$.devDependencies') t WHERE p.key='') "
        "SELECT EXISTS(SELECT 1 FROM a) AND NOT EXISTS(SELECT 1 FROM a WHERE t<>'text' OR k IS NULL OR k='' OR v='') "
        "AND NOT EXISTS(SELECT * FROM a EXCEPT SELECT * FROM b) AND NOT EXISTS(SELECT * FROM b EXCEPT SELECT * FROM a) "
        "AND json_type(?1,'$.name')='text' AND length(?1->>'name') BETWEEN 1 AND 214 "
        "AND json_type(?1,'$.version')='text' AND length(?1->>'version') BETWEEN 1 AND 100 "
        "AND (json_type(?1,'$.dependencies')='object' OR json_type(?1,'$.devDependencies')='object') "
        "AND json_type(?2,'$.lockfileVersion')='integer' AND json_extract(?2,'$.lockfileVersion') IN (2,3) "
        "AND (?1->>'name')=(?2->>'name') AND (?1->>'version')=(?2->>'version') "
        "AND EXISTS(SELECT 1 FROM json_each(?2,'$.packages') WHERE key='' AND type='object' "
        "AND json_extract(value,'$.name')=(?1->>'name') AND json_extract(value,'$.version')=(?1->>'version')) "
        "AND EXISTS(SELECT 1 FROM json_each(?2,'$.packages') WHERE substr(key,1,13)='node_modules/' "
        "AND length(key)>13 AND type='object' AND json_type(value,'$.version')='text')";
    if(dir==SEM_NO||lock==SEM_NO||manifest==SEM_NO||!document(s,manifest,sql,lock,NULL))return 0;
    /* The child is selected ONLY from our own enumeration. Never construct
       or open paths from a JSON key. Scoped package names are deferred. */
    const char *binding=
        "WITH a(v) AS(SELECT t.value FROM json_each(?1,'$.packages') p,json_each(p.value,'$.dependencies') t "
        "WHERE p.key='' AND t.key=?3 AND t.type='text' UNION ALL "
        "SELECT t.value FROM json_each(?1,'$.packages') p,json_each(p.value,'$.devDependencies') t "
        "WHERE p.key='' AND t.key=?3 AND t.type='text') "
        "SELECT (SELECT count(*) FROM a)=1 AND json_type(?2,'$.name')='text' AND (?2->>'name')=?3 "
        "AND json_type(?2,'$.version')='text' AND EXISTS(SELECT 1 FROM json_each(?1,'$.packages') "
        "WHERE key='node_modules/'||?3 AND type='object' AND json_extract(value,'$.version')=(?2->>'version') "
        "AND coalesce(json_extract(value,'$.link'),0)=0), (SELECT v FROM a), (?2->>'version')";
    unsigned scanned=0;bool pair=false;
    for(uint32_t j=s->child[dir];j!=SEM_NO&&scanned<8;j=s->next[j]){
        if(!same_branch(s,d,j)||*dname(s,j)=='.'||*dname(s,j)=='@')continue;
        uint32_t package=sem_find(s,j,L"package.json");
        if(package==SEM_NO)continue;
        scanned++;
        if(checked_document(s,lock,binding,package,dname(s,j),true)){pair=true;break;}
    }
    if(!pair)return 0;
    uint32_t hidden=sem_find(s,dir,L".package-lock.json");
    const char *both="SELECT json_type(?2,'$.lockfileVersion')='integer' AND json_extract(?2,'$.lockfileVersion')=3 "
        "AND (?1->>'name')=(?2->>'name') AND (?1->>'version')=(?2->>'version') "
        "AND (SELECT count(*) FROM json_each(?1,'$.packages') WHERE key<>'')=(SELECT count(*) FROM json_each(?2,'$.packages')) "
        "AND NOT EXISTS(SELECT key,json_extract(value,'$.version') FROM json_each(?1,'$.packages') WHERE key<>'' "
        "EXCEPT SELECT key,json_extract(value,'$.version') FROM json_each(?2,'$.packages'))";
    return L_LOCK|((hidden!=SEM_NO&&document(s,lock,both,hidden,NULL))?L_HIDDEN:0);
}
static bool project_editor(SRun *s,uint32_t d,uint32_t packages)
{
    uint32_t settings=child(s,d,L"ProjectSettings");
    if(settings==SEM_NO||packages==SEM_NO||child(s,d,L"Assets")==SEM_NO||
       !present(s,settings,L"ProjectVersion.txt")||!present(s,settings,L"ProjectSettings.asset"))return false;
    uint32_t i=sem_find(s,packages,L"manifest.json");
    return document(s,i,"SELECT json_type(?1,'$.dependencies')='object' "
        "AND EXISTS(SELECT 1 FROM json_each(?1,'$.dependencies') WHERE key LIKE 'com.unity._%' AND type='text') "
        "AND NOT EXISTS(SELECT 1 FROM json_each(?1,'$.dependencies') WHERE type<>'text' OR key='' OR value='')",SEM_NO,NULL);
}
static bool pair_gradle(const SRun *s,uint32_t d)
{
    uint32_t dir=child(s,child(s,d,L"gradle"),L"wrapper");
    if(dir==SEM_NO||!present(s,dir,L"gradle-wrapper.properties")||!present(s,dir,L"gradle-wrapper.jar")||
       !present(s,d,L"gradlew.bat"))return false;
    uint32_t arc=sem_find(s,dir,L"gradle-wrapper.jar");
    return s->out->rows[arc].format==SF_ZIP;
}
static bool extension(SRun *s,uint32_t root,uint32_t ext)
{
    const char *sql="SELECT json_type(?1,'$.name')='text' AND json_type(?1,'$.publisher')='text' "
        "AND json_type(?1,'$.version')='text' AND json_type(?1,'$.engines.vscode')='text' "
        "AND json_extract(?1,'$.engines.vscode') NOT IN ('','*') "
        "AND length(?1->>'name')>0 AND length(?1->>'publisher')>0 AND length(?1->>'version')>0 "
        "AND (?1->>'publisher')||'.'||(?1->>'name')||'-'||(?1->>'version')=?3 COLLATE NOCASE";
    unsigned scanned=0;
    for(uint32_t j=s->child[ext];j!=SEM_NO&&scanned<12;j=s->next[j]){
        if(!same_branch(s,root,j)||*dname(s,j)=='.')continue;
        uint32_t file=sem_find(s,j,L"package.json");
        if(file==SEM_NO)continue;
        scanned++;
        if(document(s,file,sql,SEM_NO,dname(s,j)))return true;
    }
    return false;
}
static bool code_portable(SRun *s,uint32_t d,uint32_t data,BYTE *flags)
{
    const SemLocation *loc=&s->out->dirs[d].loc;
    if(loc->scope_root!=d+1||loc->basis!=SB_APP_LAYOUT||loc->group!=SG_APP||
       !eq(sem_scope_title(s->out,loc->scope),L"Visual Studio Code")||
       !named(s,d,L"Code.exe",L"Visual Studio Code")||!pe(s,d,L"ffmpeg.dll",SE_BINARY_DLL))return false;
    uint32_t ext=child(s,data,L"extensions"),profile=child(s,data,L"user-data");
    if(ext==SEM_NO||profile==SEM_NO||child(s,profile,L"User")==SEM_NO)return false;
    if(extension(s,d,ext))*flags|=L_EXT;
    return true;
}
/* Bind Electron to the desktop runtime, not a vendor, a loose script or
   an arbitrary Chromium application. Do not load the image or follow main. */
static bool electron_root(const SRun *s,uint32_t d,uint32_t resources)
{
    if(d==SEM_NO||resources==SEM_NO||child(s,d,L"resources")!=resources||
       sem_broad_location(s->a->dirs[d].directory.path)||
       !named(s,d,L"electron.exe",L"Electron")||!pe(s,d,L"ffmpeg.dll",SE_BINARY_DLL)||
       !present(s,d,L"icudtl.dat")||!present(s,d,L"resources.pak"))return false;
    const SemDir *root=s->out->dirs+d;
    if(root->loc.scope&&root->loc.group!=SG_USER&&root->loc.group!=SG_APPDATA)return false;
    if(s->out->rows[sem_find(s,d,L"icudtl.dat")].format!=SF_ICU||
       s->out->rows[sem_find(s,d,L"resources.pak")].format!=SF_CHROME_PACK)return false;
    for(uint32_t k=s->offset[d];k<s->offset[d+1];k++){
        uint32_t i=s->order[k];
        if(s->out->rows[i].format==SF_PE&&(s->out->rows[i].evidence&SE_BINARY_EXE)&&
           !eq(sf(s,i)->name,L"electron.exe"))return false;
    }
    return true;
}
static bool electron_archive(const SRun *s,uint32_t root,uint32_t res)
{
    if(res==SEM_NO||sem_child(s,res,L"app")!=SEM_NO||!present(s,res,L"app.asar"))return false;
    const SemFile *r=s->out->rows+sem_find(s,res,L"app.asar");
    return r->format==SF_ASAR&&(r->checks&SV_ASAR_MANIFEST)&&electron_root(s,root,res);
}
static uint32_t electron_directory(SRun *s,uint32_t app)
{
    uint32_t res=sem_parent(s,app);
    if(res==SEM_NO||!eq(dname(s,res),L"resources")||child(s,res,L"app")!=app||
       sem_find(s,res,L"app.asar")!=SEM_NO||sem_find(s,app,L"project.godot")!=SEM_NO||
       sem_find(s,app,L"pyvenv.cfg")!=SEM_NO||sem_child(s,app,L".git")!=SEM_NO)return SEM_NO;
    uint32_t root=sem_parent(s,res);
    if(!electron_root(s,root,res))return SEM_NO;
    const wchar_t *entry=NULL;
    for(uint32_t k=s->offset[app];k<s->offset[app+1];k++){
        const wchar_t *n=sf(s,s->order[k])->name;
        if((eq(n,L"main.js")||eq(n,L"main.mjs")||eq(n,L"main.cjs")||
           eq(n,L"index.js")||eq(n,L"app.js"))&&present(s,app,n)){
            /* Strictly local entry only. Ambiguous entry layouts are deferred. */
            if(entry)return SEM_NO;
            entry=n;
        }
    }
    if(!entry)return SEM_NO;
    const char *sql="SELECT json_type(?1,'$.main')='text' AND json_extract(?1,'$.main')=?3 COLLATE NOCASE";
    return document(s,sem_find(s,app,L"package.json"),sql,SEM_NO,entry)?root:SEM_NO;
}
static bool after_effects(const SRun *s,uint32_t sub)
{
    return child(s,sub,L"Scripts")!=SEM_NO&&child(s,sub,L"Plug-ins")!=SEM_NO&&
        named(s,sub,L"AfterFX.exe",L"Adobe After Effects");
}
static bool godot(const SRun *s,uint32_t d,uint32_t local)
{
    /* Derived import directory and editor cache must agree. Do not inspect
       editor state or project content and do not assume an author. */
    return present(s,d,L"project.godot")&&child(s,local,L"imported")!=SEM_NO&&
        child(s,local,L"editor")!=SEM_NO&&present(s,local,L"global_script_class_cache.cfg");
}
static void propose(unsigned *kind,unsigned add)
{
    if(*kind&&*kind!=add)*kind=UINT_MAX;
    else *kind=add;
}
/* Called once per directory. The parent is never nominated as the root of
   an application. A Hub cache prefix can be used only inside one valid repo. */
bool b3_observed_root(SRun *s,SBranch *b,uint32_t d)
{
    const SemDir *here=s->out->dirs+d;
    uint32_t p=sem_parent(s,d);
    if(s->opt.metadata_only||s->opt.mode==SEM_BASIC||!s->kb||s->child[d]==SEM_NO||
       here->loc.group==SG_WINDOWS||here->loc.attributes&(SD_MOD|SD_EXCLUDE|SD_PROTECTED|SD_VENDOR|SD_SAVE))return false;
    unsigned kind=0;BYTE mode=0;
    uint32_t app_root=SEM_NO;
    bool app=here->loc.scope&&here->loc.group==SG_APP&&here->loc.trust==ST_CHECKED&&here->loc.scope_root==d+1;
    if(app){
        uint32_t data=child(s,d,L"data");
        if(data!=SEM_NO&&code_portable(s,d,data,&mode))propose(&kind,H(VSCODE_PORTABLE));
    }else if(!here->loc.scope||here->loc.group==SG_USER||here->loc.group==SG_APPDATA){
        unsigned type=p==SEM_NO?0:hub(s,d);
        if(type){propose(&kind,H(HF_HUB_CACHE));mode=(BYTE)type;}
        if(here->direct){
            if(sem_find(s,d,L"electron.exe")!=SEM_NO&&electron_archive(s,d,child(s,d,L"resources"))){
                propose(&kind,H(ELECTRON_APP));mode|=L_PACK;
            }
            if(sem_find(s,d,L"package-lock.json")!=SEM_NO&&sem_find(s,d,L"package.json")!=SEM_NO){
                unsigned locks=node(s,d,child(s,d,L"node_modules"));
                if(locks){
                    app_root=electron_directory(s,d);
                    if(app_root!=SEM_NO){propose(&kind,H(ELECTRON_APP));mode|=(BYTE)(L_APP|locks);}
                    else {propose(&kind,H(NODE_PROJECT));mode|=(BYTE)locks;}
                }
            }
            if(sem_find(s,d,L"project.godot")!=SEM_NO&&godot(s,d,child(s,d,L".godot")))propose(&kind,H(GODOT_PROJECT));
            if((present(s,d,L"settings.gradle")!=present(s,d,L"settings.gradle.kts"))&&
               (present(s,d,L"build.gradle")!=present(s,d,L"build.gradle.kts"))&&pair_gradle(s,d)){
                propose(&kind,H(GRADLE_PROJECT));mode|=L_WRAPPER;
            }
        }
        uint32_t packages=child(s,d,L"Packages");
        if(packages!=SEM_NO&&project_editor(s,d,packages))propose(&kind,H(UNITY_PROJECT));
        uint32_t sub=child(s,d,L"Support Files");
        if(sub!=SEM_NO&&after_effects(s,sub))propose(&kind,H(AFTER_EFFECTS));
    }
    if(!kind)return false;
    if(kind==UINT_MAX){s->out->layout_ties++;b->dkl_type=0;b->dkl_root=0;b->dkl_aux=0;return true;}
    b->dkl_type=(BYTE)kind;b->dkl_root=(kind==H(HF_HUB_CACHE)?p:d)+1;b->dkl_aux=mode;
    if(app_root!=SEM_NO)b->dkl_root=app_root+1;
    return true;
}
void b3_observed_gates(const SRun *s,const SBranch *b,uint32_t d,DklMask *g)
{
    switch(b->dkl_type){
    case H(UNITY_PROJECT):ADD(g,UNITY_PROJECT);break;
    case H(GODOT_PROJECT):ADD(g,GODOT_PROJECT);break;
    case H(NODE_PROJECT):ADD(g,JS_PROJECT);break;
    case H(ELECTRON_APP):
        ADD(g,ELECTRON_RUNTIME);
        if(b->dkl_aux&L_APP)ADD(g,JS_PROJECT);
        break;
    case H(GRADLE_PROJECT):ADD(g,GRADLE_PROJECT);if(b->dkl_aux&L_WRAPPER)ADD(g,WRAPPER_PAIR);break;
    case H(AFTER_EFFECTS):ADD(g,AE_LAYOUT);break;
    case H(VSCODE_PORTABLE):ADD(g,CODE_INSTALL);ADD(g,PORTABLE_DATA);if(b->dkl_aux&L_EXT)ADD(g,EXTENSION_MANIFEST);break;
    case H(HF_HUB_CACHE):{
        ADD(g,HF_REPO);
        if(b->dkl_aux==L_DATASET)ADD(g,DATASET_REPO);
        if(b->dkl_aux==L_SPACE)ADD(g,SPACE_REPO);
        uint32_t j=d;
        for(unsigned k=0;k<12&&j!=SEM_NO;k++){
            uint32_t p=sem_parent(s,j);
            if(p==SEM_NO||p+1==b->dkl_root)break;
            if(eq(dname(s,p),L"snapshots")&&revision(dname(s,j))){ADD(g,REVISION_LAYOUT);break;}
            j=p;
        }
        break;
    }
    default:break;
    }
}
/* A verified loose Electron project is also a Node project. Prefer the
   corresponding lock record and dependencies over a broad location hint. */
bool b3_electron_node(const SRun *s,const SBranch *b,uint32_t d)
{
    if(d==SEM_NO||b->dkl_type!=H(ELECTRON_APP)||!(b->dkl_aux&L_APP)||!b->dkl_root)return false;
    return d==child(s,child(s,b->dkl_root-1,L"resources"),L"app");
}
bool b3_observed_member(const SRun *s,const SBranch *b,uint32_t i,DklMask *g)
{
    uint32_t d=sd(s,i),root=b->dkl_root-1;
    const wchar_t *n=sf(s,i)->name;
    switch(b->dkl_type){
    case H(ELECTRON_APP):
        if((b->dkl_aux&L_PACK)&&eq(n,L"app.asar")&&d==child(s,root,L"resources")&&
           s->out->rows[i].format==SF_ASAR&&s->out->rows[i].checks&SV_ASAR_MANIFEST){
            ADD(g,ELECTRON_RUNTIME);ADD(g,PACK_HEADER);ADD(g,PACK_BINDING);return true;
        }
        if((b->dkl_aux&L_APP)&&eq(n,L"package.json")&&d==child(s,child(s,root,L"resources"),L"app")){
            ADD(g,ELECTRON_RUNTIME);ADD(g,JS_PROJECT);ADD(g,ENTRY_SCHEMA);return true;
        }
        return false;
    case H(NODE_PROJECT):
        if((d==root&&(b->dkl_aux&L_LOCK)&&eq(n,L"package-lock.json"))||
           ((b->dkl_aux&L_HIDDEN)&&eq(n,L".package-lock.json")&&d==sem_child(s,root,L"node_modules"))){
            ADD(g,JS_PROJECT);ADD(g,LOCK_SCHEMA);return true;
        }
        return eq(n,L".package-lock.json"); /* Match the narrower pattern, never inherit from node_modules. */
    case H(UNITY_PROJECT):
        if(eq(n,L"manifest.json")&&sem_parent(s,d)==root&&eq(dname(s,d),L"Packages")){
            ADD(g,UNITY_PROJECT);ADD(g,DEPENDENCIES_SCHEMA);return true;
        }
        return false;
    default:return false;
    }
}
