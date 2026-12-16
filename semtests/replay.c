#ifdef __MINGW32__
#define __USE_MINGW_ANSI_STDIO 1
#endif
/* Local performance harness. Input is numeric P0 metadata only. No file is
   opened by the semantic engine and no private identifiers are written. */
#include "dsvm/semantic.h"
#include <stdio.h>
#include <wchar.h>
#include <stdlib.h>
#include <psapi.h>
#include "vocab.h"
#define LEN(a) (sizeof(a)/sizeof((a)[0]))
static uint64_t take(char **p)
{
    char *end;unsigned long long n=strtoull(*p,&end,10);
    if(end==*p||(*end!='\t'&&*end!='\r'&&*end!='\n'&&*end))exit(3);
    *p=end+1;return (uint64_t)n;
}
static double ticks(void)
{
    LARGE_INTEGER t,f;QueryPerformanceCounter(&t);QueryPerformanceFrequency(&f);
    return (double)t.QuadPart/(double)f.QuadPart;
}
static void read_input(const wchar_t *file,DsvmAnalysis *a,size_t limit)
{
    /* The Python driver verifies the allowed P0 volume, file hash and
       regular file status, then pipes the bytes to this test process. */
    if(wcscmp(file,L"-"))exit(2);
    FILE *f=stdin;
    char line[256];size_t fcap=0,dcap=0,filebase=0,dirbase=0;
    while(fgets(line,sizeof(line),f)){
        if(line[1]!='\t'||!strchr(line,'\n'))exit(3);
        char *p=line+2;
        if(*line=='D'){
            size_t i=take(&p),parent=take(&p),d=take(&p);
            if(i==0){dirbase=a->dir_count;filebase=a->count;}
            if(i!=a->dir_count-dirbase||d>=LEN(D)||a->dir_count>=2000000)exit(4);
            if(i&&parent>=i)exit(4);
            parent=i?parent+dirbase:SIZE_MAX;i+=dirbase;
            if(i==dcap){dcap+=32768;a->dirs=realloc(a->dirs,dcap*sizeof(*a->dirs));if(!a->dirs)exit(5);}
            a->dirs[i]=(DsvmAnalysisDir){0};a->dirs[i].directory.parent=parent;
            a->dirs[i].directory.path=D[d];a->dir_count++;
        }else if(*line=='F'){
            size_t dir=take(&p),owner=take(&p),ext=take(&p),name=take(&p),shape=take(&p);
            uint64_t size=take(&p);(void)take(&p);unsigned flags=(unsigned)take(&p);
            if(dir>=a->dir_count-dirbase||ext>=LEN(X)||name>=LEN(N)||owner>a->count-filebase||a->count>=2000000)exit(6);
            dir+=dirbase;owner+=filebase;
            if(a->count==fcap){fcap+=131072;a->entries=realloc(a->entries,fcap*sizeof(*a->entries));if(!a->entries)exit(5);}
            DsvmEntry *e=a->entries+a->count;
            *e=(DsvmEntry){0};e->directory=dir;e->owner=owner;e->consistent=true;
            a->entries[owner].paths++;
            DsvmFile *row=&e->file;
            row->path=L"";row->name=name?N[name]:shape==3?L"0123456789abcdef":shape==2||shape==4?L"x0":L"x";
            row->extension=X[ext];row->logical_bytes=size;
            row->identity_known=row->change_known=true;row->links=1;
            row->attributes=(flags&1?FILE_ATTRIBUTE_HIDDEN:0)|(flags&2?FILE_ATTRIBUTE_SYSTEM:0)|
               (flags&4?FILE_ATTRIBUTE_COMPRESSED:0)|(flags&8?FILE_ATTRIBUTE_SPARSE_FILE:0);
            a->progress.logical+=size;
            if(++a->count==limit)break;
        }else exit(3);
    }
    if(ferror(f))exit(4);
}
int wmain(int argc,wchar_t **argv)
{
    if(argc!=6)return 1;
    DsvmAnalysis a={0};double t=ticks();read_input(argv[2],&a,(size_t)_wtoi(argv[3]));double input=ticks()-t;
    SemOptions opt={0};opt.base_dir=argv[1];opt.metadata_only=true;opt.mode=SEM_SMART;
    opt.no_cache=_wtoi(argv[4])!=0;opt.disable_so=_wtoi(argv[5])!=0;opt.disable_lrm=true;
    DsvmSemantic o={0};t=ticks();DWORD e=dsvm_semantic(&a,&opt,&o);
    double wall=ticks()-t;
    if(e||!o.dkb||o.probes||o.bytes_read||o.count!=a.count||o.purpose.files)return 7;
    uint64_t hash=1469598103934665603ull;
    for(size_t i=0;i<o.count;i++){
        const SemFile *r=o.rows+i;
        hash=(hash^r->purpose)*1099511628211ull;
        hash=(hash^r->reason)*1099511628211ull;
        hash=(hash^r->proposal)*1099511628211ull;
        hash=(hash^r->score)*1099511628211ull;
        hash=(hash^r->evidence)*1099511628211ull;
    }
    PROCESS_MEMORY_COUNTERS pm={0};GetProcessMemoryInfo(GetCurrentProcess(),&pm,sizeof(pm));
    printf("{\"n\":%llu,\"dirs\":%llu,\"bytes\":%llu,\"parse\":%.6f,\"wall\":%.6f,"
           "\"peak_ws\":%llu,\"shared\":%llu,\"shared_bytes\":%llu,\"groups\":%llu,"
           "\"isolated\":%llu,\"overrides\":%llu,\"mixed\":%llu,\"barriers\":%llu,"
           "\"so_calls\":%llu,\"so_candidates\":%llu,\"so_error\":%lu,\"so\":%d,\"hash\":\"%016llx\"}\n",
           (uint64_t)a.count,(uint64_t)a.dir_count,a.progress.logical,input,wall,(uint64_t)pm.PeakWorkingSetSize,
           o.shared.files,o.shared.bytes,o.grouped,o.isolated,o.overrides,o.mixed_dirs,o.barriers,
           o.so_calls,o.so_candidates,o.so_error,(int)o.so,hash);
    dsvm_semantic_free(&o);free(a.entries);free(a.dirs);return 0;
}
