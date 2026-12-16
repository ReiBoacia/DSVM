/* In-memory inventory and registration replies only. All package names,
 * paths, objects and executable metadata below are test fixtures. No
 * registry requests or profile scans take place. */
#include "layout_profiles.h"
#define T(cond) do { if(!(cond)){fprintf(stderr,"profile assertion at line %d\n",__LINE__);return 1;} checks++; } while(0)
#define EXPECT(d,k) T(dirs[D_##d].layout_rule==DKL_RULE_##k)
enum { D_Cargo,D_Registry,D_Index,D_Cache,D_Source,D_IndexId,D_CacheId,D_SourceId,D_Unpacked,D_Git,D_Checkouts,D_GitRemote,D_GitCommit,D_GitMeta,D_Gradle,D_Wrapper,D_Dist,D_Zip,D_Hash,D_Unzip,D_LBin,D_LLib,D_Caches,D_Modules,D_Version,D_Daemon,D_Process,D_Sdks,D_Jdk,D_Java,D_Local,D_Packages,D_Family,D_State,D_Roam,D_Temp,D_PrivateCache,D_Doc,D_Data,D_Teams,D_TeamsCache,D_Publisher,D_Current,ND };
enum { F_Repo,F_Crate,F_Manifest,F_Checkout,F_Runner,F_Packed,F_Register,F_Info,F_JavaFile,F_Photo,F_Private,F_Note,F_Attachment,NF };
static unsigned fault,calls,checks;
static wchar_t backing[70];
static LONG WINAPI lookup(PCWSTR name,UINT32 *count,PWSTR *items,UINT32 *length,WCHAR *text)
{
    calls++;
    if(fault==1)return ERROR_ACCESS_DENIED;
    if(fault==2){*count=0;return ERROR_SUCCESS;}
    if(fault==3){*count=2;return ERROR_INSUFFICIENT_BUFFER;}
    if(fault==4){*count=1;*length=257;items[0]=text;return ERROR_SUCCESS;}
    if(*count!=1||*length<128||wcslen(name)>=SEM_CAP(backing))return ERROR_INVALID_PARAMETER;
    wmemcpy(backing,name,wcslen(name)+1);
    const wchar_t full[]=L"Example_1.0.0.0_x64__123456789abcd";
    *length=SEM_CAP(full);wmemcpy(text,full,*length);
    items[0]=fault==5?NULL:text;
    if(fault==6)text[1]=0;
    return ERROR_SUCCESS;
}
static LONG WINAPI normalize(PCWSTR fullname,UINT32 *n,PWSTR out)
{
    if(fault==7||!fullname||!*fullname)return ERROR_INVALID_DATA;
    if(fault==8){*n=71;return ERROR_SUCCESS;}
    if(fault==9)backing[0]=L'X';
    size_t k=wcslen(backing)+1;
    if(k>*n)return ERROR_INSUFFICIENT_BUFFER;
    wmemcpy(out,backing,k);*n=(UINT32)k;
    if(fault==10)out[3]=0;
    return ERROR_SUCCESS;
}
static SRun run;
static DsvmSemantic result;
static DsvmAnalysis analysis;
static B3Profiles homes;
static SBranch tree[ND];
static SemDir dirs[ND];
static SemFile rows[NF];
static wchar_t path[ND][300],names[NF][350];
static uint32_t child[ND],nextdir[ND],order[NF],offsets[ND+1];
static void folder(unsigned i,unsigned parent,const wchar_t *leafname)
{
    if(parent==SEM_NO)wmemcpy(path[i],leafname,wcslen(leafname)+1);
    else {
        swprintf(path[i],SEM_CAP(path[i]),L"%ls\\%ls",path[parent],leafname);
        nextdir[i]=child[parent];child[parent]=i;
    }
    analysis.dirs[i].directory.parent=parent==SEM_NO?SIZE_MAX:parent;
    analysis.dirs[i].directory.path=path[i];
}
static void file(unsigned i,unsigned parent,const wchar_t *name,unsigned format)
{
    DsvmFile *f=&analysis.entries[i].file;
    swprintf(names[i],SEM_CAP(names[i]),L"%ls\\%ls",path[parent],name);
    const wchar_t *dot=wcsrchr(name,L'.');f->extension=dot?dot+1:L"";
    f->name=name;f->path=names[i];f->links=1;f->identity_known=true;f->change_known=true;f->logical_bytes=3800;
    analysis.entries[i].directory=parent;order[i]=i;dirs[parent].direct++;
    offsets[parent+1]++;rows[i].format=(uint8_t)format;
    if(format==SF_PE)rows[i].evidence=SE_BINARY_EXE|SE_HEADER;
}
static void in_memory(void)
{
    memset(child,0xff,sizeof(child));memset(nextdir,0xff,sizeof(nextdir));
    folder(D_Cargo,SEM_NO,L"Q:\\lab\\Rust Tools");
    folder(D_Registry,D_Cargo,L"registry");
    folder(D_Index,D_Registry,L"index");
    folder(D_Cache,D_Registry,L"cache");
    folder(D_Source,D_Registry,L"src");
    folder(D_IndexId,D_Index,L"example.net-0123456789abcdef");
    folder(D_CacheId,D_Cache,L"example.net-0123456789abcdef");
    folder(D_SourceId,D_Source,L"example.net-0123456789abcdef");
    folder(D_Unpacked,D_SourceId,L"demo-1.2.3");
    folder(D_Git,D_Cargo,L"git");
    folder(D_Checkouts,D_Git,L"checkouts");
    folder(D_GitRemote,D_Checkouts,L"demo-0000beefbeef0000");
    folder(D_GitCommit,D_GitRemote,L"abcdef0");
    folder(D_GitMeta,D_GitCommit,L".git");
    folder(D_Gradle,SEM_NO,L"Z:\\lab\\移动\\build home");
    folder(D_Wrapper,D_Gradle,L"wrapper");
    folder(D_Dist,D_Wrapper,L"dists");
    folder(D_Zip,D_Dist,L"gradle-8.13-bin");
    folder(D_Hash,D_Zip,L"abc12345abc12345abc12345");
    folder(D_Unzip,D_Hash,L"gradle-8.13");
    folder(D_LBin,D_Unzip,L"bin");
    folder(D_LLib,D_Unzip,L"lib");
    folder(D_Caches,D_Gradle,L"caches");
    folder(D_Modules,D_Caches,L"modules-2");
    folder(D_Version,D_Caches,L"8.13");
    folder(D_Daemon,D_Gradle,L"daemon");
    folder(D_Process,D_Daemon,L"8.13");
    folder(D_Sdks,D_Gradle,L"jdks");
    folder(D_Jdk,D_Sdks,L"example");
    folder(D_Java,D_Jdk,L"bin");
    folder(D_Local,SEM_NO,L"M:\\Owner\\AppData\\Local");
    folder(D_Packages,D_Local,L"Packages");
    folder(D_Family,D_Packages,L"Kit.Example_123456789abcd");
    folder(D_State,D_Family,L"LocalState");
    folder(D_Roam,D_Family,L"RoamingState");
    folder(D_Temp,D_Family,L"TempState");
    folder(D_PrivateCache,D_Family,L"LocalCache");
    folder(D_Doc,D_State,L"Documents");
    folder(D_Data,D_State,L"Data");
    folder(D_Teams,D_Packages,L"MSTeams_8wekyb3d8bbwe");
    folder(D_TeamsCache,D_Teams,L"LocalCache");
    folder(D_Publisher,D_TeamsCache,L"Microsoft");
    folder(D_Current,D_Publisher,L"MSTeams");
    file(F_Repo,D_IndexId,L"config.json",SF_NONE);
    file(F_Crate,D_CacheId,L"demo-1.2.3.crate",SF_GZIP);
    file(F_Manifest,D_Unpacked,L"Cargo.toml",SF_NONE);
    file(F_Checkout,D_GitCommit,L"Cargo.toml",SF_NONE);
    file(F_Runner,D_LBin,L"gradle.bat",SF_NONE);
    file(F_Packed,D_LLib,L"gradle-launcher-8.13.jar",SF_ZIP);
    file(F_Register,D_Process,L"registry.bin",SF_NONE);
    file(F_Info,D_Jdk,L"release",SF_NONE);
    file(F_JavaFile,D_Java,L"java.exe",SF_PE);
    file(F_Photo,D_State,L"example.png",SF_PNG);
    file(F_Private,D_Doc,L"photo.png",SF_PNG);
    file(F_Note,D_Data,L"note.png",SF_PNG);
    file(F_Attachment,D_Current,L"attachment.png",SF_PNG);
    for(unsigned j=1;j<=ND;j++)offsets[j]+=offsets[j-1];
    for(unsigned j=D_Local;j<ND;j++){
        dirs[j].loc.group=SG_APPDATA;dirs[j].loc.basis=SB_KNOWN_FOLDER;
        dirs[j].loc.trust=ST_CHECKED;dirs[j].loc.scope_root=D_Local+1;
    }
    run.opt.mode=SEM_SMART;run.opt.deadline=UINT64_MAX;
    run.out=&result;run.a=&analysis;
    result.rows=rows;result.dirs=dirs;
    analysis.count=result.count=NF;analysis.dir_count=result.dir_count=ND;
    run.order=order;run.offset=offsets;run.child=child;run.next=nextdir;
    run.profiles=&homes;homes.cargo=path[D_Cargo];homes.gradle=path[D_Gradle];homes.local=path[D_Local];
    homes.list=lookup;homes.family=normalize;
}
static void trial(void)
{
    calls=0;homes.seen=0;
    memset(tree,0,sizeof(tree));
    for(unsigned j=0;j<ND;j++)dirs[j].layout_rule=0;
    for(unsigned j=0;j<NF;j++)rows[j].layout_rule=0;
    sem_layout_pass(&run,tree);
}
int main(void)
{
    static wchar_t module[32768];
    T(GetModuleFileNameW(NULL,module,SEM_CAP(module))>0);
    wchar_t *at=wcsrchr(module,L'\\');T(at!=NULL);*at=0;
    analysis.dirs=calloc(ND,sizeof(*analysis.dirs));analysis.entries=calloc(NF,sizeof(*analysis.entries));
    T(analysis.dirs&&analysis.entries);in_memory();
    T(ds_path(module,&run.base)==0);sem_layout_begin(&run);free(run.base);run.base=NULL;T(result.layout_index);
    trial();
    EXPECT(Index,CARGO_INDEX);EXPECT(Cache,CARGO_CACHE);EXPECT(Source,CARGO_SOURCE);EXPECT(Checkouts,CARGO_GIT);
    EXPECT(Caches,GRADLE_CACHE);EXPECT(Dist,GRADLE_DIST);EXPECT(Daemon,GRADLE_DAEMON);EXPECT(Sdks,GRADLE_JDK);
    EXPECT(State,UWP_LOCAL);EXPECT(Roam,UWP_ROAMING);EXPECT(Temp,UWP_TEMPORARY);EXPECT(PrivateCache,UWP_CACHE);
    EXPECT(Current,TEAMS_CACHE);T(calls==2);
    T(rows[F_Photo].layout_rule==DKL_RULE_UWP_LOCAL);T(rows[F_Note].layout_rule==DKL_RULE_UWP_LOCAL);
    T(rows[F_Attachment].layout_rule==DKL_RULE_TEAMS_CACHE);
    T(!dirs[D_Doc].layout_rule&&!rows[F_Private].layout_rule);
    unsigned hits=0;
    for(unsigned j=0;j<ND;j++)if(dirs[j].layout_rule)hits++;
    run.opt.inventory_only=true;trial();
    for(unsigned j=0;j<ND;j++)T(!dirs[j].layout_rule);
    T(!calls);run.opt.inventory_only=false;
    run.opt.mode=SEM_BASIC;trial();T(!calls&&!dirs[D_Cache].layout_rule&&!dirs[D_Dist].layout_rule);
    run.opt.mode=SEM_SMART;
    for(fault=1;fault<=10;fault++){
        trial();T(!dirs[D_State].layout_rule&&!dirs[D_Current].layout_rule&&!rows[F_Note].layout_rule);
        T(calls==2);
    }
    fault=0;homes.list=NULL;trial();T(!dirs[D_State].layout_rule&&!calls);homes.list=lookup;
    homes.local=path[D_Packages];trial();T(!calls&&!dirs[D_State].layout_rule);homes.local=path[D_Local];
    homes.cargo=path[D_Registry];homes.gradle=path[D_Wrapper];trial();
    T(!dirs[D_Index].layout_rule&&!dirs[D_Dist].layout_rule);EXPECT(State,UWP_LOCAL);
    homes.cargo=path[D_Cargo];homes.gradle=homes.cargo;trial();T(!dirs[D_Index].layout_rule);
    homes.gradle=path[D_Gradle];
    rows[F_Crate].format=SF_ZIP;trial();T(!dirs[D_Checkouts].layout_rule&&!dirs[D_Source].layout_rule);EXPECT(Dist,GRADLE_DIST);
    rows[F_Crate].format=SF_GZIP;
    rows[F_Packed].format=SF_NONE;trial();T(!dirs[D_Dist].layout_rule&&!dirs[D_Sdks].layout_rule);EXPECT(Index,CARGO_INDEX);
    rows[F_Packed].format=SF_ZIP;
    analysis.entries[F_Register].file.links=2;trial();T(!dirs[D_Daemon].layout_rule);EXPECT(Dist,GRADLE_DIST);
    analysis.entries[F_Register].file.links=1;
    analysis.entries[F_Manifest].file.attributes=FILE_ATTRIBUTE_OFFLINE;trial();T(!dirs[D_Index].layout_rule);
    analysis.entries[F_Manifest].file.attributes=0;
    dirs[D_Hash].loc.attributes=SD_VENDOR;trial();T(!dirs[D_Dist].layout_rule);dirs[D_Hash].loc.attributes=0;
    dirs[D_Teams].flags|=SE_OWNER_CLASH;
    dirs[D_TeamsCache].loc.scope=5;dirs[D_Current].loc.basis=SB_REGISTERED;
    trial();T(!dirs[D_Current].layout_rule);
    DklRequest q;
    static const wchar_t *const examples[]={L"Packages\\Short\\LocalState",L"Backup\\Kit.Example_123456789abcd\\LocalState",
        L"Packages\\Kit.Example_123456789abcd\\LocalCache\\Docs\\Backup",
        L"Packages\\Kit.Example_123456789abcd\\..\\TempState",L"Packages\\Wrong_0000\\LocalCache",
        L"Packages\\Kit.Example_123456789abcd\\LocalState\\x:stream",
        L"Packages\\Kit.Example_123456789abcd\\LocalState\\Projects\\files",
        L"Packages\\Kit.Example_123456789abcd\\LocalState2",L"Packages\\Kit.Example_123456789abcd\\",
        L"Packages\\Kit.Example_123456789abcd\\TempState\\Other\\LocalState"};
    calls=0;homes.seen=0;
    for(size_t i=0;i<SEM_CAP(examples);i++){
        wchar_t full[400];swprintf(full,SEM_CAP(full),L"%ls\\%ls",path[D_Local],examples[i]);
        T(!b3_package_request(&homes,full,&q));T(!q.flags&&!q.relative&&!q.root);
    }
    T(!calls);
    run.profiles=NULL;
    /* Resolve official API exports and parse only a synthetic package name.
     * Deliberately do not call the current-user registration enumerator. */
    run.opt.inventory_only=true;
    b3_profile_start(&run,path[D_Local],true);T(!run.profiles);
    run.opt.inventory_only=false;
    b3_profile_start(&run,path[D_Local],true);
    T(run.profiles&&run.profiles->local);
    bool api=run.profiles->list&&run.profiles->family;
    if(api){
        wchar_t roundtrip[70];UINT32 size=SEM_CAP(roundtrip);
        LONG answer=run.profiles->family(L"Example.Studio_1.0.0.0_x64__8wekyb3d8bbwe",&size,roundtrip);
        T(answer==ERROR_SUCCESS&&size>1&&size<=SEM_CAP(roundtrip)&&
          eq(roundtrip,L"Example.Studio_8wekyb3d8bbwe")&&size==wcslen(roundtrip)+1);
    }
    b3_profile_stop(&run);T(!run.profiles);
    sem_layout_end(&result);free(analysis.dirs);free(analysis.entries);
    printf("checks=%u supported_nodes=%u profiles=13 malformed_registration=10 invalid_branches=10 api_symbols=%u inventory_queries=0\n",checks,hits,(unsigned)api);
    return 0;
}
