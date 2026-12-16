#ifdef __MINGW32__
#define __USE_MINGW_ANSI_STDIO 1
#endif
#include "dsvm/semantic.h"
#include <stdio.h>
typedef struct {ULONGLONG start;unsigned calls;} Probe;
static bool cancel(const SemProgress *p,void *u)
{
    Probe *h=u;
    if(p->stage!=SEM_REASONING)return true;
    if(!h->calls++)h->start=GetTickCount64();
    return GetTickCount64()-h->start<200;
}
int wmain(int argc,wchar_t **argv)
{
    if(argc!=3)return 2;
    DsvmTaskOptions scan={0};scan.deep=true;const wchar_t *path=argv[1];
    DsvmAnalysis a={0};DsvmSemantic output={0};
    if(dsvm_analyze(&path,1,&scan,&a)!=DSVM_DONE)return 3;
    SemOptions opt={0};opt.mode=SEM_DEEP;opt.base_dir=argv[2];opt.disable_so=true;
    Probe p={0};opt.progress=cancel;opt.context=&p;
    DWORD e=dsvm_semantic(&a,&opt,&output);
    bool ok=e==ERROR_CANCELLED&&output.cancelled&&p.calls>=2&&GetTickCount64()-p.start<8000;
    printf("{\"error\":%lu,\"elapsed_ms\":%llu,\"ticks\":%u}\n",e,GetTickCount64()-p.start,p.calls);
    dsvm_semantic_free(&output);dsvm_analysis_free(&a);
    return ok?0:4;
}
