/* Read-only analysis probe. Subtree sharding measures an upper bound only. */
#ifdef __MINGW32__
#define __USE_MINGW_ANSI_STDIO 1
#endif
#include "dsvm/analysis.h"
#include <stdio.h>
#include <wchar.h>
#include "quality_stats.h"
typedef struct {
    double klass,objects;
    size_t callbacks,classified;
} Timing;
static bool observe(const DsvmTaskProgress *p,const wchar_t *path,void *ctx){
    Timing *t=ctx;(void)path;t->callbacks++;
    if(p->phase==DSVM_CLASSIFYING){
        if(!t->classified)t->klass=q_ms();
        if(t->classified++==p->files)t->objects=q_ms();
    }
    return true;
}
static int run(const wchar_t *root,const wchar_t *rules,bool dup){
    DsvmAnalysis a;Timing t={0};DsvmTaskOptions o={0};
    o.deep=true;o.duplicates=dup;o.rules_file=rules;o.progress=observe;o.context=&t;
    q_stats("start",0);double start=q_ms();
    DsvmPhase phase=dsvm_analyze(&root,1,&o,&a);double end=q_ms();
    q_stats("held",0);
    printf("{\"ms\":%.3f,\"walk_ms\":%.3f,\"class_sort_ms\":%.3f,\"remaining_ms\":%.3f,"
        "\"ticks\":%zu,\"files\":%zu,\"dirs\":%zu,\"objects\":%llu,\"logical\":%llu,\"allocated\":%llu,"
        "\"unknown\":%llu,\"groups\":%zu,\"sample\":%llu,\"hash\":%llu,\"compare\":%llu,"
        "\"entry_size\":%zu,\"sha\":\"",end-start,t.klass-start,t.objects-t.klass,end-t.objects,
        t.callbacks,a.count,a.dir_count,a.objects,a.progress.logical,a.path_allocated,a.unknown_allocation,a.group_count,
        a.progress.sample_read,a.progress.hash_read,a.progress.compare_read,sizeof(DsvmEntry));
    if(a.group_count)for(int j=0;j<32;j++)printf("%02x",(unsigned)a.groups[0].sha256[j]);
    printf("\",\"members\":%zu,\"formats\":[",a.group_count?a.groups[0].count:0);
    for(size_t i=0;i<a.format_count;i++)printf("%s%llu",i?",":"",a.format[i].files);
    printf("],\"phase\":%u}\n",(unsigned)phase);
    dsvm_analysis_free(&a);q_stats("free",0);return phase!=DSVM_DONE;
}
typedef struct { const wchar_t *root,*rules; wchar_t prefix; LONG next; uint64_t files[10],bytes[10],objects[10];} Shards;
static DWORD WINAPI worker(void *ctx){
    Shards *s=ctx;DsvmTaskOptions o={0};o.deep=true;o.rules_file=s->rules;
    for(;;){
        LONG i=InterlockedIncrement(&s->next)-1;if(i>=10)return 0;
        wchar_t path[1024];const wchar_t *p=path;DsvmAnalysis a;
        if(swprintf(path,1024,L"%ls\\%lc%ld",s->root,s->prefix,i)<0)return 1;
        DsvmPhase state=dsvm_analyze(&p,1,&o,&a);
        s->files[i]=a.count;s->bytes[i]=a.progress.logical;s->objects[i]=a.objects;
        dsvm_analysis_free(&a);if(state!=DSVM_DONE)return 1;
    }
}
int wmain(int argc,wchar_t **argv){
    if(argc!=4)return 2;
    if(!wcscmp(argv[1],L"scan")||!wcscmp(argv[1],L"dup"))return run(argv[2],argv[3],argv[1][0]==L'd');
    unsigned n=(unsigned)wcstoul(argv[1],NULL,10);if(n!=1&&n!=2&&n!=4)return 2;
    Shards s={0};s.root=argv[2];s.rules=argv[3];
    const wchar_t *last=wcsrchr(s.root,L'\\');bool small=last && last[1]==L's';s.prefix=small?L'd':L's';HANDLE threads[4];double start=q_ms();
    for(unsigned i=0;i<n;i++)if(!(threads[i]=CreateThread(NULL,0,worker,&s,0,NULL)))return 1;
    uint64_t files=0,bytes=0,objects=0;
    for(unsigned i=0;i<n;i++){
        DWORD code;
        if(WaitForSingleObject(threads[i],INFINITE)!=WAIT_OBJECT_0||!GetExitCodeThread(threads[i],&code)||code)return 1;
        CloseHandle(threads[i]);
    }
    for(int i=0;i<10;i++){files+=s.files[i];bytes+=s.bytes[i];objects+=s.objects[i];}
    printf("{\"ms\":%.3f,\"workers\":%u,\"files\":%llu,\"logical\":%llu,\"objects\":%llu}\n",
        q_ms()-start,n,files,bytes,objects);
    q_stats("free",0);return files!=(small?10000u:100000u)||objects!=files||bytes!=(small?474772u:4749000u);
}
