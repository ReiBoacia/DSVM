#include "console.h"
#include "dsvm/index.h"
#include <shlobj.h>
#include <stdio.h>
#include <wchar.h>
HANDLE cli_history_cancel(void);
static bool progress(const DsvmTaskProgress *p,const wchar_t *path,void *ctx)
{
    (void)p;(void)path;(void)ctx;return !cli_stopped();
}
static int list(const wchar_t *path)
{
    size_t offset=0;
    for(;;){
        IxPage p={0};int rc=ix_list(path,offset,40,&p);
        if(!offset)print(STD_OUTPUT_HANDLE,L"index_bytes=%llu state=%ls sqlite=%d\n",p.bytes,ix_state(p.state,false),rc);
        if(rc)return 1;
        for(size_t i=0;i<p.count;i++){
            IxScope *s=p.rows+i;
            print(STD_OUTPUT_HANDLE,L"id=%lld state=%ls fs=%ls full_utc_filetime=%llu updated_utc_filetime=%llu incremental_utc_filetime=%llu files=%llu logical=%llu known_allocated=%llu unknown=%llu reason=\"%ls\" scope=\"%ls\"\n",
                s->id,ix_state(s->state,false),s->fs,s->full_at,s->updated,s->incremental_at,s->files,s->logical,s->allocated,s->unknown,ix_reason(s->reason,false),s->path);
        }
        bool more=p.more;offset+=p.count;ix_free(&p);if(!more)return 0;
    }
}
static int index_command(int argc,wchar_t **argv,wchar_t *db)
{
    if(argc<3)return 2;
    bool scan=!wcscmp(argv[1],L"scan"),status=!scan && !wcscmp(argv[2],L"status");
    bool rebuild=!scan && !wcscmp(argv[2],L"rebuild"),drop=!scan && !wcscmp(argv[2],L"remove");
    if(!scan && !status && !rebuild && !drop)return 2;
    if(!status && argc<4)return 2;
    bool custom=false,confirmed=false;
    IxRequest q={db,false,IX_FULL,7,cli_history_cancel()};
    DsvmTaskOptions opt={0};opt.progress=progress;opt.deep=true;
    if(scan)q.mode=!wcscmp(argv[3],L"--auto")?IX_AUTO:!wcscmp(argv[3],L"--incremental")?IX_DELTA:IX_FULL;
    for(int i=status?3:4;i<argc;i++){
        if(!wcscmp(argv[i],L"--db") && !custom && i+1<argc){
            DWORD n=GetFullPathNameW(argv[++i],32768,db,NULL);
            if(!n || n>=32768)return 2;
            custom=true;
        }else if(!wcscmp(argv[i],L"--confirm-remove") && drop)confirmed=true;
        else if(!wcscmp(argv[i],L"--allow-index") && (scan || rebuild))q.enabled=true;
        else if(!wcscmp(argv[i],L"--rules") && (scan || rebuild) && i+1<argc)opt.rules_file=argv[++i];
        else if(!wcscmp(argv[i],L"--days") && scan && i+1<argc){
            size_t d;if(!positive_size(argv[++i],&d) || d>3650)return 2;q.days=(unsigned)d;
        }else return 2;
    }
    if(!custom && ix_path(NULL,db))return 1;
    const wchar_t *leaf=wcsrchr(db,L'\\');
    if(!leaf || _wcsicmp(leaf+1,L"index.db"))return 2;
    if(status)return list(db);
    if(drop){
        size_t id=0;
        if(!confirmed || !positive_size(argv[3],&id) || id>INT64_MAX)return 2;
        int rc=ix_remove(db,(int64_t)id,q.cancel);
        print(STD_OUTPUT_HANDLE,L"removed=%u sqlite=%d\n",!rc,rc);return rc?1:0;
    }
    const wchar_t *root=argv[scan?2:3];
    if(!*root || !wcsncmp(root,L"--",2) || (rebuild && !q.enabled))return 2;
    if(q.enabled && !custom){
        wchar_t *end=wcsrchr(db,L'\\');*end=0;
        bool ok=CreateDirectoryW(db,NULL) || GetLastError()==ERROR_ALREADY_EXISTS;
        *end=L'\\';if(!ok)return 1;
    }
    DsvmAnalysis a={0};DsvmPhase phase=ix_scan(&root,1,&opt,&q,&a);
    IxReport *s=&a.index;
    print(STD_OUTPUT_HANDLE,L"requested=%ls actual=%ls index=%ls reason=\"%ls\" reanalyzed=%llu reused=%llu elapsed_ms=%llu journal_ms=%llu write_ms=%llu load_ms=%llu win32=%lu\n",
        ix_mode(q.mode,false),ix_mode(s->actual,false),ix_state(s->state,false),ix_reason(s->reason,false),
        s->examined,s->reused,s->elapsed_ms,s->journal_ms,s->write_ms,s->load_ms,s->system_error);
    print(STD_OUTPUT_HANDLE,L"phase=%d files=%llu directories=%llu logical=%llu known_allocated=%llu unknown=%llu unique_logical=%llu unique_allocated=%llu error=%lu\n",
        phase,a.count,a.dir_count,a.progress.logical,a.path_allocated,a.unknown_allocation,a.unique_logical,a.unique_allocated,a.error);
    bool failed=rebuild && s->state!=IX_VALID && s->state!=IX_STALE;
    dsvm_analysis_free(&a);
    return phase==DSVM_STOPPED?130:failed || phase==DSVM_ERROR?1:phase==DSVM_DONE?0:3;
}

int index_cli(int argc,wchar_t **argv)
{
    wchar_t *db=calloc(32768,sizeof(*db));
    if(!db)return 1;
    int rc=index_command(argc,argv,db);
    free(db);
    return rc;
}
