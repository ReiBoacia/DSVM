#include "private.h"
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
static double clock_s(void){LARGE_INTEGER now,f;QueryPerformanceCounter(&now);QueryPerformanceFrequency(&f);return (double)now.QuadPart/(double)f.QuadPart;}
static int profile(unsigned flag,void *unused,void *statement,void *ns)
{
    (void)unused;
    if(flag==SQLITE_TRACE_PROFILE)fprintf(stderr,"%.3f ms  %.100s\n",*(sqlite3_int64 *)ns/1000000.,sqlite3_sql(statement));
    return 0;
}
int wmain(int argc,wchar_t **argv)
{
    if(argc!=4)return 2;
    bool save=!wcscmp(argv[1],L"save");if(!save&&wcscmp(argv[1],L"compare"))return 2;
    History *h=NULL;HistError error={0};int rc=hist_open(argv[2],save,NULL,&h,&error);if(rc)return 1;
    if(GetEnvironmentVariableW(L"DSVM_BENCH_PROFILE",NULL,0))sqlite3_trace_v2(h->db,SQLITE_TRACE_PROFILE,profile,NULL);
    double start;size_t files=0,changes=0;double seconds=0,query=0,scan=0;
    if(save){DsvmTaskOptions options={0};options.deep=true;DsvmAnalysis a;const wchar_t *root=argv[3];start=clock_s();
        if(dsvm_analyze(&root,1,&options,&a)!=DSVM_DONE)rc=1;
        scan=clock_s()-start;files=a.count;int64_t id;start=clock_s();if(!rc)rc=hist_save(h,&a,root,&id,&error);seconds=clock_s()-start;dsvm_analysis_free(&a);}
    else{start=clock_s();rc=hist_compare(h,1,2,&error);seconds=clock_s()-start;HistGrid g={0};HistQuery q={0};q.a=1;q.b=2;q.limit=100;
        start=clock_s();if(!rc)rc=hist_query(h,H_EVENTS,&q,&g,&error);changes=g.rows;hist_grid_free(&g);
        if(!rc)rc=hist_query(h,H_DIRS,&q,&g,&error);
        hist_grid_free(&g);query=clock_s()-start;}
    PROCESS_MEMORY_COUNTERS p={0};GetProcessMemoryInfo(GetCurrentProcess(),&p,sizeof(p));hist_close(h);
    printf("{\"rc\":%d,\"files\":%llu,\"scan_s\":%.6f,\"operation_s\":%.6f,\"query_s\":%.6f,\"events\":%llu,\"peak_bytes\":%llu}\n",
        rc,(unsigned long long)files,scan,seconds,query,(unsigned long long)changes,(unsigned long long)p.PeakWorkingSetSize);
    if(rc)fwprintf(stderr,L"%ls\n",error.text);
    return rc?1:0;
}
