#ifdef __MINGW32__
#define __USE_MINGW_ANSI_STDIO 1
#endif
/* A bounded journal provider for isolated test directories. Never linked into either product. */
#include "private.h"
#include <psapi.h>
#define CHECK(x) do { if(!(x)){fprintf(stderr,"failed at %d: %s\n",__LINE__,#x);return 1;} } while(0)
typedef struct {const wchar_t *kind;int64_t pos;unsigned queries;HANDLE cancel;} Fake;
#define CASE(s) (!wcscmp(f->kind,L##s))
static unsigned mark(void *arg,IxMark *m,DWORD *err)
{
    Fake *f=arg;
    if(CASE("denied")){*err=5;return IX_DENIED;}
    if(CASE("nolog"))return IX_NOLOG;
    if(CASE("fs"))return IX_FS;
    if(CASE("compensate") && f->queries==1){
        HANDLE h=CreateFileW(L"data\\a\\during.txt",GENERIC_WRITE,0,NULL,CREATE_NEW,0,NULL);
        if(h==INVALID_HANDLE_VALUE)return IX_STORAGE;
        DWORD n;BOOL ok=WriteFile(h,"during",6,&n,NULL);CloseHandle(h);
        if(!ok || n!=6)return IX_STORAGE;
        f->pos++;
    }
    if(CASE("unstable"))f->pos++;
    if(CASE("cancel") && f->queries==2)SetEvent(f->cancel);
    f->queries++;*m=(IxMark){CASE("jid")?56:55,CASE("gap")?101:1,f->pos,CASE("lowest")?101:1};
    return IX_OK;
}
static unsigned events(void *arg,uint64_t jid,int64_t start,int64_t stop,IxSink sink,void *ctx,DWORD *err)
{
    Fake *f=arg;(void)err;
    if(!jid || stop<=start)return IX_TRUNCATED;
    if(CASE("badversion"))return IX_RECORD;
    FILE *in=_wfopen(L"events.bin",L"rb");if(!in)return IX_STORAGE;
    IxEvent e={0};e.usn=start;unsigned rc=0;
    while(fread(&e,1,40,in)==40)if(!sink(&e,ctx)){rc=IX_STORAGE;break;}
    fclose(in);return rc;
}
static bool count_event(const IxEvent *event,void *p)
{
    unsigned *n=p;
    if(event->file[0]!=97 || event->parent[0]!=98 || event->file[15]!=(*n?99:0) ||
       event->reason!=12 || event->attr!=32)return false;
    ++*n;return true;
}
static int parse(const wchar_t *kind)
{
    BYTE b[152]={0},*p=b+8;int64_t next=0;
    b[0]=100;
    for(int i=0;i<2;i++){
        int w=i?16:8,h=44+w*2;
        p[0]=(BYTE)(h+4);p[4]=(BYTE)(i+2);p[8]=97;p[8+w]=98;
        if(i)p[23]=99;
        p[h-36]=(BYTE)(10+i);p[h-20]=12;p[h-8]=32;p[h-4]=2;p[h-2]=(BYTE)h;p[h]='x';p+=h+4;
    }
    unsigned count=0,expected=IX_RECORD;size_t size=sizeof(b);
    if(!wcscmp(kind,L"wire"))expected=0;
    else if(!wcscmp(kind,L"short"))size--;
    else if(!wcscmp(kind,L"overflow"))memset(b+8,255,4);
    else if(!wcscmp(kind,L"offset"))b[66]=58;
    else if(!wcscmp(kind,L"odd"))b[64]=5;
    else if(!wcscmp(kind,L"version"))b[12]=4;
    else if(!wcscmp(kind,L"backward")){b[0]=0;expected=IX_TRUNCATED;}
    else return 1;
    CHECK(ix_parse(b,size,1,90,count_event,&count,&next)==expected);
    CHECK(expected || (count==2 && next==90));return 0;
}
static int folder_cmp(const void *a,const void *b)
{
    const DsvmAnalysisDir *const *x=a,*const *y=b;
    return wcscmp((*x)->directory.path,(*y)->directory.path);
}
static bool categories(const DsvmCategory *a,const DsvmCategory *b,size_t n)
{
    for(size_t i=0;i<n;i++){
        size_t j=0;while(j<n && wcscmp(a[i].name,b[j].name))j++;
        if(j==n || a[i].files!=b[j].files || a[i].logical!=b[j].logical)return false;
    }
    return true;
}
static int compare(DsvmAnalysis *a,DsvmAnalysis *b)
{
#define SAME(x) CHECK(a->x==b->x)
    SAME(count);SAME(dir_count);SAME(progress.logical);SAME(path_allocated);SAME(progress.allocation_known);
    SAME(unique_logical);SAME(unique_allocated);SAME(unknown_identity);SAME(unknown_allocation);SAME(objects);
    SAME(usage_count);SAME(format_count);
    CHECK(categories(a->usage,b->usage,a->usage_count));CHECK(categories(a->format,b->format,a->format_count));
    for(size_t i=0;i<a->count;i++){
        DsvmEntry *u=&a->entries[i],*v=&b->entries[i];DsvmFile *x=&u->file,*y=&v->file;
        CHECK(!wcscmp(x->path,y->path) && !wcscmp(x->directory,y->directory));
        CHECK(!memcmp(x->file_id,y->file_id,16) && x->volume_serial==y->volume_serial);
        CHECK(x->logical_bytes==y->logical_bytes && x->allocated_known==y->allocated_known && x->allocated_bytes==y->allocated_bytes);
        CHECK(!CompareFileTime(&x->modified,&y->modified) && !CompareFileTime(&x->created,&y->created));
        CHECK(x->attributes==y->attributes && x->links==y->links && u->owner==v->owner && u->paths==v->paths);
        CHECK(!wcscmp(a->usage[u->usage].name,b->usage[v->usage].name) && !wcscmp(a->format[u->format].name,b->format[v->format].name));
    }
    size_t n=a->dir_count;DsvmAnalysisDir **l=calloc(n*2,sizeof(*l));CHECK(l);
    for(size_t i=0;i<n;i++){l[i]=a->dirs+i;l[i+n]=b->dirs+i;}
    qsort(l,n,sizeof(*l),folder_cmp);qsort(l+n,n,sizeof(*l),folder_cmp);
    for(size_t i=0;i<n;i++){
        DsvmDirectory *x=&l[i]->directory,*y=&l[i+n]->directory;
        CHECK(!wcscmp(x->path,y->path) && !memcmp(&x->identity,&y->identity,sizeof(FILE_ID_INFO)));
        CHECK((x->parent==SIZE_MAX)==(y->parent==SIZE_MAX));
        if(x->parent!=SIZE_MAX)CHECK(!wcscmp(a->dirs[x->parent].directory.path,b->dirs[y->parent].directory.path));
        CHECK(x->direct_bytes==y->direct_bytes && x->tree_bytes==y->tree_bytes);
        CHECK(l[i]->path_allocated==l[i+n]->path_allocated && l[i]->unknown_allocation==l[i+n]->unknown_allocation);
        CHECK(l[i]->unique_logical==l[i+n]->unique_logical && l[i]->unique_allocated==l[i+n]->unique_allocated);
    }
    free(l);return 0;
}
static uint64_t cpu(void)
{
    FILETIME a,b,k,u;GetProcessTimes(GetCurrentProcess(),&a,&b,&k,&u);
    return (((uint64_t)k.dwHighDateTime+u.dwHighDateTime)<<32)+k.dwLowDateTime+u.dwLowDateTime;
}
static double clock_ms(void)
{
    LARGE_INTEGER t,f;QueryPerformanceCounter(&t);QueryPerformanceFrequency(&f);
    return t.QuadPart*1000.0/(double)f.QuadPart;
}
int wmain(int argc,wchar_t **argv)
{
    if(argc==2)return parse(argv[1]);
    CHECK(argc==4);
    wchar_t path[32768],db[32768],hist[32768];
    CHECK(GetFullPathNameW(argv[1],32768,path,NULL));CHECK(GetFullPathNameW(L"index.db",32768,db,NULL));
    CHECK(GetFullPathNameW(L"history.db",32768,hist,NULL));
    const wchar_t *root=path;
    Fake sim={argv[2],_wtoi64(argv[3]),0,CreateEventW(NULL,TRUE,FALSE,NULL)},*f=&sim;
    IxSource provider={f,mark,events};IxRequest q={db,true,CASE("force")?IX_FULL:IX_AUTO,7,sim.cancel};
    DsvmTaskOptions opts={0};opts.deep=true;if(CASE("rules"))opts.rules_file=L"rules.txt";
    DsvmAnalysis a={0},b={0};
    if(CASE("pre"))SetEvent(sim.cancel);
    double t0=clock_ms();uint64_t c0=cpu();
    DsvmPhase phase=ix_run(root,&opts,&q,&a,&provider,NULL);
    uint64_t used=cpu()-c0;double elapsed=clock_ms()-t0;
    PROCESS_MEMORY_COUNTERS m={0};m.cb=sizeof(m);CHECK(GetProcessMemoryInfo(GetCurrentProcess(),&m,sizeof(m)));
    IxReport z=a.index;
    double full=0;int same=-1;
    if(phase==DSVM_DONE && !CASE("unknown")){
        double before=clock_ms();CHECK(dsvm_analyze(&root,1,&opts,&b)==DSVM_DONE);
        full=clock_ms()-before;same=compare(&a,&b)?0:1;
    }
    if(CASE("snapshot")){
        History *h=NULL;HistError err={0};int64_t id=0;
        CHECK(!hist_open(hist,true,NULL,&h,&err));CHECK(!hist_save(h,&a,root,&id,&err));hist_close(h);
    }
    if(CASE("unknown"))CHECK(a.unknown_allocation==1);
    if(CASE("page")){
        IxPage p={0};CHECK(!ix_list(db,0,1,&p) && p.count==1 && p.more);int64_t id=p.rows[0].id;
        ix_free(&p);CHECK(!ix_list(db,1,1,&p) && p.count==1 && !p.more && p.rows[0].id!=id);ix_free(&p);
    }
    printf("phase=%d actual=%u reason=%u state=%u examined=%llu reused=%llu elapsed=%.3f journal=%llu write=%llu load=%llu metadata=%llu "
           "full=%.3f cpu=%.2f peak=%llu same=%d files=%llu logical=%llu\n",phase,z.actual,z.reason,z.state,z.examined,z.reused,
           elapsed,z.journal_ms,z.write_ms,z.load_ms,z.metadata_ms,full,elapsed>0?used/(100.0*elapsed):0,(uint64_t)m.PeakWorkingSetSize,
           same,(uint64_t)a.count,a.progress.logical);
    dsvm_analysis_free(&a);dsvm_analysis_free(&b);CloseHandle(sim.cancel);return same==0;
}
