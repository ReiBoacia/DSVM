#include "dsvm/semantic.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"contract failure at %d\n",__LINE__);return 1;}}while(0)
extern bool sem_library_member(const char *,const wchar_t *,const wchar_t *);
static int library_contract(void)
{
    static const char cat[]="\"libraryfolders\"{\"0\"{\"path\" \"D:\\\\Library\" \"apps\"{\"101\" \"12\"}}}";
    static const wchar_t path[]=L"\\\\?\\D:\\Library\\steamapps\\common\\Game";
    CHECK(sem_library_member(cat,path,L"Steam #101"));
    CHECK(!sem_library_member(cat,path,L"Steam #102"));
    CHECK(!sem_library_member(cat,path,L"Steam #0101"));
    CHECK(!sem_library_member(cat,L"\\\\?\\D:\\Other\\steamapps\\common\\Game",L"Steam #101"));
    CHECK(!sem_library_member(cat,L"\\\\?\\D:\\Library\\steamapps\\common\\Game\\Backup",L"Steam #101"));
    CHECK(!sem_library_member(cat,L"\\\\?\\D:\\Library\\steamapps\\common\\..",L"Steam #101"));
    CHECK(!sem_library_member("\"libraryfolders\"{\"0\"{\"path\" \"D:/Library\" \"apps\"{\"101\" \"0\"}}}",path,L"Steam #101"));
    CHECK(!sem_library_member("\"libraryfolders\"{\"0\"{\"path\" \"D:/Library\" \"apps\"{\"101\" \"12\" \"101\" \"12\"}}}",path,L"Steam #101"));
    CHECK(!sem_library_member("\"libraryfolders\"{\"0\"{\"path\" \"D:/Library\"} \"1\"{\"path\" \"E:/Library\" \"apps\"{\"101\" \"13\"}}}",path,L"Steam #101"));
    return 0;
}
static bool cancel_at(const SemProgress *p,void *ctx)
{
    return p->stage!=*(SemStage *)ctx;
}
/* Simulate a stale observation without touching the scanned files. */
static int test_pair(const wchar_t *dir,const wchar_t *base)
{
    DsvmTaskOptions scan={0};scan.deep=true;
    DsvmAnalysis a={0};DsvmSemantic s={0};SemOptions opt={0};
    opt.mode=SEM_SMART;opt.base_dir=base;
    CHECK(dsvm_analyze(&dir,1,&scan,&a)==DSVM_DONE&&a.count==2);
    unsigned main_id=!_wcsicmp(a.entries[0].file.extension,L"assets")?0u:1u;
    unsigned side=1u-main_id;
    CHECK(!dsvm_semantic(&a,&opt,&s)&&s.purpose.files==2&&s.rows[side].format==SF_UNITY_STREAM);
    uint64_t full=s.bytes_read;
    dsvm_semantic_free(&s);
    a.entries[side].file.file_id[3]^=1;
    CHECK(!dsvm_semantic(&a,&opt,&s)&&s.purpose.files==1&&s.rows[side].reason==SR_CHANGED);
    dsvm_semantic_free(&s);a.entries[side].file.file_id[3]^=1;
    a.entries[main_id].file.change_time++;
    CHECK(!dsvm_semantic(&a,&opt,&s)&&!s.purpose.files&&!s.rows[side].format);
    dsvm_semantic_free(&s);a.entries[main_id].file.change_time--;
    HANDLE locked=CreateFileW(a.entries[side].file.path,GENERIC_READ,0,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    CHECK(locked!=INVALID_HANDLE_VALUE);
    CHECK(!dsvm_semantic(&a,&opt,&s)&&s.denied==1&&s.purpose.files==1&&s.rows[side].reason==SR_UNREADABLE);
    dsvm_semantic_free(&s);CloseHandle(locked);
    opt.max_probes=2;
    CHECK(!dsvm_semantic(&a,&opt,&s)&&s.limited&&s.purpose.files==1&&s.rows[side].reason==SR_BUDGET);
    dsvm_semantic_free(&s);opt.max_probes=0;
    uint64_t limits[]={131,331,full-2};
    for(unsigned j=0;j<3;j++){
        opt.max_read_bytes=limits[j];
        CHECK(!dsvm_semantic(&a,&opt,&s)&&s.limited&&s.bytes_read<=limits[j]&&s.purpose.files==1);
        CHECK(s.rows[main_id].format==SF_SERIALIZED&&s.rows[side].reason==SR_BUDGET);
        dsvm_semantic_free(&s);
    }
    dsvm_analysis_free(&a);
    puts("External stream: held-open companion, stale pair, byte/probe shortfalls and preservation of primary passed.");
    return 0;
}
extern unsigned sem_store_code(const char *);
extern bool sem_broad_location(const wchar_t *path);
int wmain(int argc,wchar_t **argv)
{
    CHECK(sem_store_code("Demo")==SPK_DEMO&&sem_store_code("DLC")==SPK_DLC&&sem_store_code("Tool")==SPK_TOOL);
    CHECK(sem_store_code("gAmE")==SPK_GAME&&sem_store_code("Software")==SPK_APP&&sem_store_code("Game Tool")==SPK_NONE);
    CHECK(sem_store_code("Launcher")==SPK_LAUNCHER&&sem_store_code("SharedDepot")==SPK_SHARED&&sem_store_code("")==SPK_NONE);
    CHECK(sem_broad_location(L"X:\\")&&sem_broad_location(L"\\\\?\\Y:\\")&&sem_broad_location(L"Z:"));
    CHECK(sem_broad_location(L"\\\\?\\X:\\Users\\Example")&&sem_broad_location(L"X:\\SteamLibrary\\"));
    CHECK(!sem_broad_location(L"X:\\Games\\Meadow")&&!sem_broad_location(L"X:\\Downloads\\Meadow"));
    CHECK(!library_contract());
    if(argc==4&&!wcscmp(argv[3],L"pair"))return test_pair(argv[1],argv[2]);
    if(argc!=3)return 2;
    const wchar_t *dir=argv[1];
    DsvmTaskOptions scan={0};scan.deep=true;
    DsvmAnalysis a={0};DsvmSemantic sem={0};
    CHECK(dsvm_analyze(&dir,1,&scan,&a)==DSVM_DONE);
    CHECK(a.count==1&&a.dir_count==1&&a.entries[0].file.identity_known);
    SemOptions opt={0};opt.mode=SEM_SMART;opt.base_dir=argv[2];opt.disable_lrm=true;
    CHECK(!dsvm_semantic(&a,&opt,&sem));
    CHECK(sem.rows[0].format==SF_PNG&&sem.dkb);
    dsvm_semantic_free(&sem);
    SemStage stops[]={SEM_PREPARE,SEM_MANIFESTS,SEM_HEADERS,SEM_VALIDATE};
    for(unsigned i=0;i<sizeof(stops)/sizeof(stops[0]);i++){
        opt.progress=cancel_at;opt.context=stops+i;
        CHECK(dsvm_semantic(&a,&opt,&sem)==ERROR_CANCELLED);
        CHECK(sem.cancelled);dsvm_semantic_free(&sem);dsvm_semantic_free(&sem);
    }
    opt.progress=NULL;opt.context=NULL;
    a.entries[0].file.file_id[0]^=1;
    CHECK(!dsvm_semantic(&a,&opt,&sem));
    CHECK(sem.rows[0].reason==SR_CHANGED&&!sem.bytes_read&&!sem.format.files);
    dsvm_semantic_free(&sem);a.entries[0].file.file_id[0]^=1;
    ++a.entries[0].file.change_time;
    CHECK(!dsvm_semantic(&a,&opt,&sem)&&!sem.bytes_read&&sem.rows[0].reason==SR_CHANGED);
    dsvm_semantic_free(&sem);--a.entries[0].file.change_time;
    HANDLE lock=CreateFileW(a.entries[0].file.path,GENERIC_READ,0,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    CHECK(lock!=INVALID_HANDLE_VALUE);
    CHECK(!dsvm_semantic(&a,&opt,&sem));
    CHECK(sem.denied==1&&!sem.bytes_read&&sem.rows[0].reason==SR_UNREADABLE);
    dsvm_semantic_free(&sem);CloseHandle(lock);
    opt.deadline=1;
    CHECK(!dsvm_semantic(&a,&opt,&sem)&&sem.limited&&!sem.bytes_read);
    dsvm_semantic_free(&sem);opt.deadline=0;
    opt.max_read_bytes=8;
    CHECK(!dsvm_semantic(&a,&opt,&sem)&&sem.limited&&sem.bytes_read<=8&&!sem.format.files);
    dsvm_semantic_free(&sem);
    a.entries[0].directory=SIZE_MAX;
    CHECK(dsvm_semantic(&a,&opt,&sem)==ERROR_INVALID_DATA);
    dsvm_semantic_free(&sem);a.entries[0].directory=0;
    dsvm_analysis_free(&a);
    puts("Cancellation, stale ID/time, exclusive sharing, deadline, byte budget, invalid indices passed.");
    return 0;
}
