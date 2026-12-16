#include "so.h"
#include "pin.h"
#include "wire.h"
#include "worker_hash.h"
#include <math.h>
#include <psapi.h>
typedef struct {
    DsGuard image;
    HANDLE process,job,send,read,wake;
    bool gpu;
    ULONGLONG deadline;
    DWORD sequence,estimate;
} Session;
static void drop(HANDLE *h)
{
    if(*h&&*h!=INVALID_HANDLE_VALUE)CloseHandle(*h);
    *h=NULL;
}
static void release_session(Session *p,DsvmSemantic *o)
{
    drop(&p->send);
    if(p->process){
        if(WaitForSingleObject(p->process,o->cancelled||o->lrm_error?0:800)==WAIT_TIMEOUT){
            TerminateProcess(p->process,ERROR_CANCELLED);
            WaitForSingleObject(p->process,1500);
        }
        PROCESS_MEMORY_COUNTERS mem={0};
        if(GetProcessMemoryInfo(p->process,&mem,sizeof(mem))&&mem.PeakWorkingSetSize>o->lrm_peak_bytes)o->lrm_peak_bytes=mem.PeakWorkingSetSize;
    }
    drop(&p->wake);drop(&p->job);drop(&p->read);drop(&p->process);ds_guard_close(&p->image);
}
static DWORD spawn_worker(SRun *s,Session *p)
{
    wchar_t *file=ds_join(s->base,L"DSVM-Reason.exe");if(!file)return ERROR_OUTOFMEMORY;
    DWORD error=retain_file(&p->image,file,DSVM_WORKER_BYTES,DSVM_WORKER_HASH);
    if(error){free(file);return error;}
    SECURITY_ATTRIBUTES attr={sizeof(SECURITY_ATTRIBUTES),NULL,TRUE};
    HANDLE handles[4]={0};
    PROCESS_INFORMATION pi={0};
    STARTUPINFOEXW info={0};
    info.StartupInfo.cb=sizeof(info);
    SIZE_T bytes=0;bool initialized=false;
    wchar_t cmd[128]={0};
    /* The child signals after writing a full message. The event has no name
       and is available only through this process pair's handle list. */
    p->wake=CreateEventW(&attr,FALSE,FALSE,NULL);
    if(!p->wake){error=GetLastError();goto end;}
    handles[3]=p->wake;
    if(swprintf(cmd,128,L"DSVM-Reason.exe %ls %llu",p->gpu?L"--pipe-cuda":L"--pipe-cpu",
                (unsigned long long)(uintptr_t)p->wake)<=0){error=ERROR_INVALID_DATA;goto end;}
    if(!CreatePipe(handles,&p->send,&attr,4096)||!CreatePipe(&p->read,handles+1,&attr,4096)||
       !SetHandleInformation(p->send,HANDLE_FLAG_INHERIT,0)||!SetHandleInformation(p->read,HANDLE_FLAG_INHERIT,0)){
        error=GetLastError();goto end;
    }
    handles[2]=CreateFileW(L"NUL",GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&attr,OPEN_EXISTING,0,NULL);
    if(handles[2]==INVALID_HANDLE_VALUE){error=GetLastError();goto end;}
    info.StartupInfo.dwFlags=STARTF_USESTDHANDLES|STARTF_USESHOWWINDOW;info.StartupInfo.wShowWindow=SW_HIDE;
    info.StartupInfo.hStdInput=handles[0];info.StartupInfo.hStdOutput=handles[1];info.StartupInfo.hStdError=handles[2];
    InitializeProcThreadAttributeList(NULL,1,0,&bytes);
    info.lpAttributeList=malloc(bytes);
    if(!info.lpAttributeList){error=ERROR_OUTOFMEMORY;goto end;}
    if(!InitializeProcThreadAttributeList(info.lpAttributeList,1,0,&bytes)){error=GetLastError();goto end;}
    initialized=true;
    if(!UpdateProcThreadAttribute(info.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                 handles,sizeof(handles),NULL,NULL)){error=GetLastError();goto end;}
    p->job=CreateJobObjectW(NULL,NULL);
    if(!p->job){error=GetLastError();goto end;}
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits={0};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_ACTIVE_PROCESS|
        JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    limits.BasicLimitInformation.ActiveProcessLimit=1;
    limits.ProcessMemoryLimit=(SIZE_T)4096*1024*1024;
    if(!SetInformationJobObject(p->job,JobObjectExtendedLimitInformation,&limits,sizeof(limits))){
        error=GetLastError();goto end;
    }
    if(!CreateProcessW(file,cmd,NULL,NULL,TRUE,EXTENDED_STARTUPINFO_PRESENT|CREATE_NO_WINDOW|CREATE_SUSPENDED,
                       NULL,NULL,&info.StartupInfo,&pi)){error=GetLastError();goto end;}
    p->process=pi.hProcess;
    if(!AssignProcessToJobObject(p->job,pi.hProcess)||ResumeThread(pi.hThread)==(DWORD)-1){
        error=GetLastError();TerminateProcess(pi.hProcess,error);
    }
    CloseHandle(pi.hThread);
end:
    if(initialized)DeleteProcThreadAttributeList(info.lpAttributeList);
    free(info.lpAttributeList);
    for(unsigned j=0;j<3;j++)drop(handles+j);
    free(file);return error;
}
static DWORD response(SRun *s,Session *p,LrmAnswer *out,SemDeviceInfo *detail)
{
    DsvmSemantic *o=s->out;
    DWORD need=detail?(DWORD)sizeof(LrmHello):(DWORD)sizeof(*out);
    ULONGLONG until=GetTickCount64()+(p->sequence?20000:p->gpu?18000:45000);
    if(until>p->deadline)until=p->deadline;
    for(;;){
        if(!sem_tick(s,SEM_REASONING,o->lrm_calls,o->lrm_planned))return ERROR_CANCELLED;
        if(GetTickCount64()>=until)return ERROR_TIMEOUT;
        DWORD size=0;
        if(!PeekNamedPipe(p->read,NULL,0,NULL,&size,NULL))return GetLastError();
        if(size>=need){
            DWORD n=0;
            LrmHello packet={0};
            if(!ReadFile(p->read,&packet,need,&n,NULL))return GetLastError();
            if(n!=need||packet.result.protocol!=LRM_PROTOCOL||packet.result.sequence!=p->sequence)return ERROR_BAD_FORMAT;
            *out=packet.result;
            if(detail)*detail=packet.info;
            return out->error;
        }
        HANDLE wait_for[]={p->wake,p->process};
        DWORD result=WaitForMultipleObjects(2,wait_for,FALSE,40);
        if(result==WAIT_FAILED)return GetLastError();
        if(result==WAIT_OBJECT_0+1){
            if(PeekNamedPipe(p->read,NULL,0,NULL,&size,NULL)&&size>=need)continue;
            return ERROR_PROCESS_ABORTED;
        }
    }
}
/* One isolated CPU retry at most. Common model, adapter and worker integrity
   failures never authorize a different model, missing adapter or unpinned DLL. */
static bool retry_allowed(const SRun *s,const Session *p,DWORD err)
{
    return s->opt.accelerator==SEM_AUTO&&p->gpu&&!s->out->cancelled&&
           err!=ERROR_CANCELLED&&GetTickCount64()+1300<p->deadline;
}
static void reset_worker(Session *p,DsvmSemantic *o)
{
    ULONGLONG deadline=p->deadline;
    DWORD saved=o->lrm_error;o->lrm_error=ERROR_PROCESS_ABORTED;
    release_session(p,o);o->lrm_error=saved;
    *p=(Session){0};p->deadline=deadline;p->estimate=400;
}
static DWORD connect_worker(SRun *s,Session *p)
{
    DsvmSemantic *o=s->out;
    DWORD err=spawn_worker(s,p);if(err)return err;
    ++o->lrm_attempts;
    LrmAnswer ready={0};SemDeviceInfo d={0};
    err=response(s,p,&ready,&d);
    if(p->gpu){
        /* Preserve actual placement and the diagnostic probe even if we
           switch to a different worker for the rest of the run. */
        o->lrm_cuda_info=d;
        if(err&&d.reason>0&&d.reason<SEM_GPU_COUNT){
            o->lrm_fallback=d.reason;o->lrm_gpu_error=err;
        }else if(err&&!ready.protocol&&err!=ERROR_CANCELLED){
            o->lrm_fallback=err==ERROR_TIMEOUT?SEM_GPU_TIMEOUT:SEM_GPU_CRASH;o->lrm_gpu_error=err;
        }
    }
    if(err)return err;
    if((p->gpu?(ready.backend!=SEM_DEVICE_CUDA||d.layers!=29||d.total_layers!=29):
       (ready.backend!=SEM_DEVICE_AVX2&&ready.backend!=SEM_DEVICE_X64))||
       d.reason||d.adapter!=1||!memchr(d.device,0,sizeof(d.device)))return ERROR_INVALID_DATA;
    if(p->gpu)o->lrm_gpu_load_ms=ready.elapsed;else o->lrm_cpu_load_ms=ready.elapsed;
    o->lrm=true;o->lrm_backend=ready.backend;o->lrm_load_ms+=ready.elapsed;o->lrm_device=d;
    return 0;
}
static void ids(char dest[10],BYTE mask)
{
    unsigned n=0;
    for(unsigned i=0;i<8;i++)if(mask&SBIT(i))dest[n++]=(char)('A'+i);
    if(!n)dest[n++]='-';
    dest[n]=0;
}
static unsigned log_size(uint64_t bytes)
{
    unsigned n=0;while(bytes>1){bytes>>=1;n++;}return n;
}
/* Exactly the P1 non-thinking template and the start of its constrained
   completion. Every interpolation comes from a fixed vocabulary or number. */
static bool prompt(LrmQuestion *q,const SView *v,unsigned size)
{
    SInput f;sem_vector(v,&f);
    char choices[4][10];
    for(unsigned j=0;j<4;j++)ids(choices[j],f.candidates[j]);
    int n=snprintf(q->text,sizeof(q->text),
        "<|im_start|>user\nResolve file purpose using supported evidence. Owner alone is insufficient. Return JSON {\"choice\":\"X\"}. "
        "A runtime B weights C settings D saves E assets F code G cache H logs I request peers J request manifest K request header L unknown.\n"
        "%s/%s/%s.%s peer=%s type=%s app=%s component=%s manifest=%u reference=%u neighbor_owner=%u mixed=%u log2bytes=%u. "
        "Candidates path=%s peer=%s name=%s ext=%s.<|im_end|>\n<|im_start|>assistant\n<think>\n\n</think>\n\n{\"choice\":\"",
        sem_path_word(v->ancestor),sem_path_word(v->parent),sem_stem_word(v->stem),sem_ext_word(v->ext),
        sem_peer_word(v->peer),sem_sig_word(v->sig),sem_app_word(v->app),v->kind?"vendor":"normal",
        (unsigned)v->manifest,(unsigned)v->reference,(unsigned)v->sibling,(unsigned)v->mixed,size,
        choices[0],choices[1],choices[2],choices[3]);
    return n>0&&(size_t)n<sizeof(q->text);
}
typedef struct {
    uint32_t id,priority;
    uint64_t bytes;
} Case;
typedef struct {
    SView view;
    BYTE size,choice,pass;
    bool used;
    uint16_t score;
} Decision;
static int compare_case(const void *a,const void *b)
{
    const Case *x=a,*y=b;
    if(x->priority!=y->priority)return x->priority>y->priority?-1:1;
    if(x->bytes!=y->bytes)return x->bytes>y->bytes?-1:1;
    return (x->id>y->id)-(x->id<y->id);
}
static unsigned priority(SRun *s,uint32_t i)
{
    const SemFile *r=s->out->rows+i;
    const SView *v=s->views+i;
    const DsvmFile *f=sf(s,i);
    if(!sem_focused(s,i))return 0;
    /* Conflicting signatures may be explained or trigger a fixed evidence
       request, but the validator cannot accept a role on these rows. */
    if((r->evidence&SE_CLASH)&&r->format&&v->ext&&v->sig&&
       !(r->evidence&(SE_CHANGED|SE_DENIED|SE_LIMIT|SE_WEAK_ID|SE_ALIAS)))return 6;
    if(!r->rule||!f->logical_bytes||sem_bad(r)||sem_resolved_basic(s,i)||!(r->candidates&255u)||
       sem_direct(s,i)!=SEM_UNKNOWN||sem_supported(s,i)!=SEM_UNKNOWN||
       ((r->evidence&SE_SO_PASS)&&sem_permitted(s,i,r->proposal)))return 0;
    bool useful=v->reference||v->manifest||v->kind||v->sig||v->peer<8||v->sibling||v->parent<8||v->ancestor<8;
    if(!useful)return 0;
    /* Hard structural/owner conflicts must remain refused. Softer conflicts
       between parent context, siblings and candidates can be reviewed. */
    unsigned benefit=0;
    for(unsigned k=0;k<8;k++)if(sem_permitted(s,i,k)){benefit=8;break;}
    return 1+benefit+(f->logical_bytes>=((uint64_t)16<<20)?4u:0u)+
        (v->mixed||v->kind||(r->evidence&SE_EXCEPTION)?2u:0u)+(v->manifest||v->reference?1u:0u);
}
static DWORD decide(SRun *s,Session *p,const SView *v,unsigned size,Decision *dest)
{
    LrmQuestion q={0};q.protocol=LRM_PROTOCOL;q.sequence=++p->sequence;
    if(!prompt(&q,v,size))return ERROR_INVALID_DATA;
    DWORD sent=0;
    if(!WriteFile(p->send,&q,sizeof(q),&sent,NULL)||sent!=sizeof(q))return ERROR_WRITE_FAULT;
    LrmAnswer reply={0};DWORD error=response(s,p,&reply,NULL);
    if(error)return error;
    if(reply.backend!=s->out->lrm_backend||!reply.tokens||reply.tokens>512)return ERROR_INVALID_DATA;
    unsigned best=0;
    for(unsigned k=0;k<12;k++){
        if(!isfinite(reply.logits[k]))return ERROR_INVALID_DATA;
        if(reply.logits[k]>reply.logits[best])best=k;
    }
    double sum=0;
    for(unsigned k=0;k<12;k++)sum+=exp((reply.logits[k]-reply.logits[best])/.9);
    double score=1/sum;
    *dest=(Decision){*v,(BYTE)size,(BYTE)best,(BYTE)(best<8&&score>=.67),true,(uint16_t)(score*1000+.5)};
    p->estimate=(3*p->estimate+reply.elapsed+3)/4;
    if(p->gpu)s->out->lrm_gpu_calls++;else s->out->lrm_cpu_calls++;
    s->out->lrm_calls++;s->out->lrm_tokens+=reply.tokens;
    return 0;
}
static void record(SRun *s,uint32_t i,const Decision *y)
{
    DsvmSemantic *o=s->out;
    SemFile *r=o->rows+i;
    o->lrm_scored++;r->evidence|=SE_LRM;r->lrm_score=y->score;
    if(y->choice<8){r->lrm_role=y->choice;r->lrm_pass=y->pass;return;}
    r->request=(BYTE)(y->choice-7);
    if(r->request==4)return;
    o->lrm_requests++;
    uint32_t before=r->evidence;
    bool checked=false;
    switch(r->request){
    case 1:
        /* No search outside the current directory. Existing verified peers,
           names in the reviewed vocabulary and counts were already indexed. */
        checked=true;
        if(r->peer||s->views[i].peer<8||o->dirs[sd(s,i)].support>=2)r->requested=2;
        break;
    case 2:
        checked=true;
        if(r->member&&(r->evidence&(SE_WHEEL|SE_PE_PRODUCT)))r->requested=2;
        break;
    case 3:
        if(r->format){checked=true;r->requested=2;}
        else if(sem_supplement(s,i))checked=true;
        break;
    }
    if(checked){
        o->lrm_checked++;
        if((r->evidence&SE_HEADER)&&!(before&SE_HEADER)){
            o->lrm_new_evidence++;r->requested=3;
        }else if(!r->requested)r->requested=1;
    }
}
void sem_reason(SRun *s)
{
    DsvmSemantic *o=s->out;
    if(s->opt.metadata_only||!o->count||!sem_tick(s,SEM_REASONING,0,o->count)||!sem_time(s))return;
    const ULONGLONG start=GetTickCount64();
    Case *list=malloc(o->count*sizeof(*list));
    if(!list){o->lrm_error=ERROR_OUTOFMEMORY;return;}
    size_t n=0;
    for(uint32_t i=0;i<o->count;i++){
        if(!(i%2048)&&!sem_tick(s,SEM_REASONING,i,o->count)){free(list);return;}
        unsigned benefit=priority(s,i);
        if(benefit)list[n++]=(Case){i,benefit,sf(s,i)->logical_bytes};
    }
    o->lrm_candidates=n;
    if(!n){free(list);return;}
    qsort(list,n,sizeof(*list),compare_case);
    Session p={0};p.estimate=400;
    /* Reserve a final validation pass and stop launching new work as the
       rolling measured cost approaches the remaining time. */
    ULONGLONG reserve=120+o->count/1500;
    o->lrm_planned=n<s->opt.max_lrm?n:s->opt.max_lrm;
    if(s->opt.deadline<=GetTickCount64()+reserve+1300){
        free(list);o->limited=o->lrm_limited=true;return;
    }
    p.deadline=s->opt.deadline-reserve;
    p.gpu=s->opt.accelerator!=SEM_CPU;
    DWORD error=connect_worker(s,&p);
    if(error&&o->lrm_fallback&&retry_allowed(s,&p,error)){
        ULONGLONG restart=GetTickCount64();
        reset_worker(&p,o);
        error=connect_worker(s,&p);
        o->lrm_retry_ms=GetTickCount64()-restart;
    }
    size_t cap=128;
    while(cap<o->lrm_planned*4)cap*=2;
    Decision *cache=s->opt.no_cache?NULL:calloc(cap,sizeof(*cache));
    if(!error){
        for(size_t j=0;j<n;j++){
            if(!(j%128)&&!sem_tick(s,SEM_REASONING,o->lrm_calls,o->lrm_planned))break;
            if(GetTickCount64()>=p.deadline){o->limited=o->lrm_limited=true;break;}
            uint32_t i=list[j].id;
            const SView *v=s->views+i;
            unsigned size=log_size(list[j].bytes);
            Decision local={0},*y=&local;
            if(cache){
                uint32_t hash=2166136261u^size;
                const BYTE *b=(const BYTE *)v;
                for(unsigned k=0;k<sizeof(*v);k++)hash=(hash^b[k])*16777619u;
                for(unsigned k=0;k<24;k++){
                    Decision *e=cache+((hash+k)&(cap-1));
                    if(!e->used||(e->size==size&&!memcmp(v,&e->view,sizeof(*v)))){y=e;break;}
                }
            }
            if(!y->used){
                if(o->lrm_calls>=s->opt.max_lrm){o->lrm_limited=true;continue;}
                if(GetTickCount64()+p.estimate+50>=p.deadline){o->limited=o->lrm_limited=true;break;}
                error=decide(s,&p,v,size,y);
                if(error&&p.gpu&&error!=ERROR_CANCELLED){
                    o->lrm_fallback=error==ERROR_TIMEOUT?SEM_GPU_TIMEOUT:SEM_GPU_INFERENCE;
                    o->lrm_gpu_error=error;
                    if(retry_allowed(s,&p,error)){
                        ULONGLONG restart=GetTickCount64();
                        reset_worker(&p,o);
                        error=connect_worker(s,&p);
                        o->lrm_retry_ms=GetTickCount64()-restart;
                        if(!error)error=decide(s,&p,v,size,y);
                    }
                }
                if(error)break;
            }
            record(s,i,y);
        }
    }
    o->lrm_error=error;
    if(error==ERROR_TIMEOUT)o->limited=o->lrm_limited=true;
    release_session(&p,o);
    o->lrm_ms=GetTickCount64()-start;
    free(cache);free(list);
}
