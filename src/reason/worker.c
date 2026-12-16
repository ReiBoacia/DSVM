/* DSVM-Reason. One process per explicit Deep session. Verified local CPU or CUDA execution. The IPC data contains no caller-supplied filename. */
#include "pin.h"
#include "wire.h"
#include <math.h>
#include <string.h>
#include <stdbool.h>
#include <llama.h>
#ifdef _MSC_VER
#include <intrin.h>
#else
#include <cpuid.h>
#endif
typedef struct {const wchar_t *name;uint64_t length;const char *sha;} ModelItem;
#include "lrm_hash.h"
enum {OMP,BASE,GGML,X64,AVX2,LLAMA,ADAPTER,MODEL,CUBLASLT,CUBLAS,CUDA,N_FILES};
_Static_assert(N_FILES==sizeof(lrm_files)/sizeof(lrm_files[0]),"LRM component count");
typedef struct llama_model Model;
typedef struct llama_context Context;
typedef struct llama_adapter_lora Adapter;
typedef struct llama_batch_ext Batch;
typedef struct llama_vocab Vocab;
typedef struct {
    ggml_backend_reg_t (*backend_load)(const char *);
    void (*init)(void);
    void (*stop)(void);
    struct llama_model_params (*mp)(void);
    struct llama_context_params (*cp)(void);
    Model *(*load)(const char *,struct llama_model_params);
    Context *(*context)(Model *,struct llama_context_params);
    Adapter *(*adapter)(Model *,const char *);
    int32_t (*set)(Context *,Adapter **,size_t,float *);
    const Vocab *(*vocab)(const Model *);
    int32_t (*count)(const Vocab *);
    int32_t (*tokens)(const Vocab *,const char *,int32_t,llama_token *,int32_t,bool,bool);
    Batch *(*batch)(Context *);
    void (*release)(Batch *);
    void (*clear_batch)(Batch *);
    int32_t (*add)(Batch *,llama_seq_id,llama_token);
    bool (*set_pos)(Batch *,int32_t,const llama_pos *);
    bool (*set_logits)(Batch *,int32_t,bool);
    int32_t (*process)(Context *,enum llama_process_type,Batch *);
    float *(*logits)(Context *,int32_t);
    llama_memory_t (*memory)(const Context *);
    void (*reset)(llama_memory_t,bool);
    void (*free_context)(Context *);
    void (*free_model)(Model *);
    void (*log)(ggml_log_callback,void *);
} Api;
typedef struct {
    Api api;
    DsGuard locks[N_FILES];
    wchar_t *path[N_FILES];
    HMODULE modules[N_FILES];
    Model *model;
    Context *context;
    Adapter *adapter;
    Batch *batch;
    const Vocab *vocab;
    llama_token codes[12];
    DWORD cpu;
    bool active;
} Worker;
static char *utf8(const wchar_t *path);
#include "cuda.h"
static void silence(enum ggml_log_level level,const char *text,void *user)
{
    (void)level;(void)user;observe_layers(text);
}
static bool has_avx2(void)
{
    if(!IsProcessorFeaturePresent(40))return false; /* PF_AVX2_INSTRUCTIONS_AVAILABLE */
    unsigned one=0,seven=0;
#ifdef _MSC_VER
    int c[4];__cpuid(c,1);one=(unsigned)c[2];__cpuidex(c,7,0);seven=(unsigned)c[1];
#else
    unsigned a,b,c,d;
    if(!__get_cpuid(1,&a,&b,&c,&d))return false;
    one=c;if(!__get_cpuid_count(7,0,&a,&b,&c,&d))return false;
    seven=b;
#endif
    const unsigned f=(1u<<12)|(1u<<27)|(1u<<28)|(1u<<29);
    return (one&f)==f&&(seven&0x128u)==0x128u;
}
static DWORD bind_runtime(Worker *w)
{
    if(!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32))return GetLastError();
    /* Libraries are loaded in dependency order. No PATH or CWD fallback. */
    for(unsigned j=0;j<=LLAMA;j++){
        if((j==X64||j==AVX2)&&j!=w->cpu)continue;
        w->modules[j]=LoadLibraryExW(w->path[j],NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!w->modules[j])return GetLastError();
    }
    Api *a=&w->api;
    FARPROC p=GetProcAddress(w->modules[GGML],"ggml_backend_load");
    if(!p)return ERROR_PROC_NOT_FOUND;
    memcpy(&a->backend_load,&p,sizeof(p));
#define BIND(field,id) do{p=GetProcAddress(w->modules[LLAMA],"llama_" #id); \
    if(!p)return ERROR_PROC_NOT_FOUND; \
    memcpy(&a->field,&p,sizeof(p));}while(0)
    BIND(init,backend_init);BIND(stop,backend_free);
    BIND(mp,model_default_params);BIND(cp,context_default_params);
    BIND(load,model_load_from_file);BIND(context,init_from_model);
    BIND(adapter,adapter_lora_init);BIND(set,set_adapters_lora);
    BIND(vocab,model_get_vocab);BIND(count,vocab_n_tokens);BIND(tokens,tokenize);
    BIND(batch,batch_ext_init);BIND(release,batch_ext_free);BIND(clear_batch,batch_ext_clear);
    BIND(add,batch_ext_add_token);BIND(set_pos,batch_ext_set_pos);BIND(set_logits,batch_ext_set_output_logits);
    BIND(process,process);BIND(logits,get_logits_ith);BIND(memory,get_memory);BIND(reset,memory_clear);
    BIND(free_context,free);BIND(free_model,model_free);BIND(log,log_set);
#undef BIND
    return 0;
}
static char *utf8(const wchar_t *path)
{
    int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,path,-1,NULL,0,NULL,NULL);
    if(!n)return NULL;
    char *v=malloc((size_t)n);
    if(v&&!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,path,-1,v,n,NULL,NULL)){free(v);return NULL;}
    return v;
}
static DWORD open_local(Worker *w,bool baseline)
{
    wchar_t *image=calloc(32768,sizeof(wchar_t));if(!image)return ERROR_OUTOFMEMORY;
    DWORD n=GetModuleFileNameW(NULL,image,32768);
    wchar_t *slash=n&&n<32768?wcsrchr(image,L'\\'):NULL;
    if(!slash){free(image);return ERROR_BAD_PATHNAME;}
    *slash=0;
    wchar_t *dir=NULL;
    DWORD error=ds_path(image,&dir);free(image);if(error)return error;
    wchar_t *base=ds_join(dir,L"packs\\lrm");free(dir);
    if(!base)return ERROR_OUTOFMEMORY;
    w->cpu=has_avx2()?AVX2:X64;
    if(use_cuda)error=driver_probe();
    /* Check the optional runtime first. A missing DLL does not force a
       second pass through a gigabyte of common model assets. */
    for(unsigned pos=0;!error&&pos<(unsigned)(use_cuda?N_FILES:CUBLASLT);pos++){
        unsigned k=use_cuda?(pos+MODEL+1u)%N_FILES:pos;
        const ModelItem *item=lrm_files+k;
        w->path[k]=ds_join(base,item->name);
        if(!w->path[k]){error=ERROR_OUTOFMEMORY;break;}
        error=retain_file(&w->locks[k],w->path[k],item->length,item->sha);
        if(error&&k>=CUBLASLT){
            no_cuda(error==ERROR_FILE_NOT_FOUND||error==ERROR_PATH_NOT_FOUND?
                    SEM_GPU_NO_LIBRARY:SEM_GPU_INTEGRITY,error);
        }
    }
    free(base);if(error)return error;
    error=bind_runtime(w);if(error)return error;
    Api *a=&w->api;a->log(silence,NULL);
    char *p=utf8(w->path[w->cpu]);
    bool ok=p&&a->backend_load(p)!=NULL;free(p);
    if(!ok)return ERROR_DLL_INIT_FAILED;
    if(use_cuda){
        error=register_cuda(w);
        if(error)return error;
    }
    a->init();w->active=true;
    struct llama_model_params m=a->mp();m.n_gpu_layers=0;m.load_mode=LLAMA_LOAD_MODE_MMAP;
    if(use_cuda){error=choose_cuda(&m);if(error)return error;}
    p=utf8(w->path[MODEL]);
    w->model=p?a->load(p,m):NULL;free(p);
    if(!w->model)return use_cuda?no_cuda(SEM_GPU_PLACEMENT,ERROR_BAD_FORMAT):ERROR_BAD_FORMAT;
    if(use_cuda){error=placement(w);if(error)return error;}
    else {status.total_layers=29;device_text(w->cpu==AVX2?"CPU AVX2":"CPU x64");}
    if(!baseline){
        p=utf8(w->path[ADAPTER]);
        w->adapter=p?a->adapter(w->model,p):NULL;free(p);
        if(!w->adapter)return use_cuda?no_cuda(SEM_GPU_CONTEXT,ERROR_REVISION_MISMATCH):ERROR_REVISION_MISMATCH;
    }
    struct llama_context_params c=a->cp();
    c.n_ctx=512;c.n_batch=512;c.n_ubatch=256;c.no_perf=true;
    DWORD threads=GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    c.n_threads=c.n_threads_batch=threads>=12?8:threads>=6?4:2;
    w->context=a->context(w->model,c);if(!w->context)return use_cuda?no_cuda(SEM_GPU_CONTEXT,ERROR_NOT_ENOUGH_MEMORY):ERROR_NOT_ENOUGH_MEMORY;
    if(w->adapter){
        float scale=1;
        if(a->set(w->context,&w->adapter,1,&scale))return use_cuda?no_cuda(SEM_GPU_CONTEXT,ERROR_REVISION_MISMATCH):ERROR_REVISION_MISMATCH;
        status.adapter=1;
    }
    w->batch=a->batch(w->context);if(!w->batch)return use_cuda?no_cuda(SEM_GPU_CONTEXT,ERROR_OUTOFMEMORY):ERROR_OUTOFMEMORY;
    w->vocab=a->vocab(w->model);if(!w->vocab)return ERROR_BAD_FORMAT;
    int count=a->count(w->vocab);
    for(unsigned k=0;k<12;k++){
        char letter=(char)('A'+k);
        if(a->tokens(w->vocab,&letter,1,&w->codes[k],1,false,false)!=1||
           w->codes[k]<0||w->codes[k]>=count)return ERROR_INVALID_DATA;
    }
    return 0;
}
static DWORD evaluate(Worker *w,const LrmQuestion *q,LrmAnswer *answer)
{
    const char *end=memchr(q->text,0,sizeof(q->text));
    if(q->protocol!=LRM_PROTOCOL||!end||end==q->text)return ERROR_INVALID_DATA;
    for(const char *p=q->text;p<end;p++)if((*p<32&&*p!='\n')||*p>126)return ERROR_INVALID_DATA;
    Api *a=&w->api;
    llama_token tokens[512];
    int32_t n=a->tokens(w->vocab,q->text,(int32_t)(end-q->text),tokens,512,false,true);
    if(n<1||n>512)return ERROR_BAD_LENGTH;
    answer->tokens=(uint32_t)n;
    a->reset(a->memory(w->context),true);a->clear_batch(w->batch);
    for(int32_t k=0;k<n;k++){
        int32_t index=a->add(w->batch,0,tokens[k]);
        llama_pos pos=k;
        if(index<0||!a->set_pos(w->batch,index,&pos)||!a->set_logits(w->batch,index,k==n-1))
            return ERROR_INVALID_PARAMETER;
    }
    if(a->process(w->context,LLAMA_PROCESS_TYPE_DECODE,w->batch))return ERROR_GEN_FAILURE;
    float *last=a->logits(w->context,-1);
    if(!last)return ERROR_NO_DATA;
    for(unsigned k=0;k<12;k++){
        float value=last[w->codes[k]];
        if(!isfinite(value))return ERROR_INVALID_DATA;
        answer->logits[k]=value;
    }
    return 0;
}
static void finish(Worker *w)
{
    if(w->batch)w->api.release(w->batch);
    if(w->context)w->api.free_context(w->context);
    /* This API transfers the adapter lifetime to its associated model. */
    if(w->model)w->api.free_model(w->model);
    if(w->active)w->api.stop();
    for(unsigned j=0;j<N_FILES;j++){free(w->path[j]);ds_guard_close(&w->locks[j]);}
    /* No unload while registered ggml backends may still have destructors. */
}
static HANDLE wake;
static bool send_bytes(HANDLE h,const void *a,DWORD size)
{
    DWORD sent=0;
    if(!WriteFile(h,a,size,&sent,NULL)||sent!=size)return false;
    return !wake||SetEvent(wake)!=0;
}
int wmain(int argc,wchar_t **argv)
{
    bool baseline=argc==2&&!wcscmp(argv[1],L"--bench-base");
    bool modern=argc==3&&(!wcscmp(argv[1],L"--pipe-cuda")||!wcscmp(argv[1],L"--pipe-cpu"));
    if(modern){
        wchar_t *end=NULL;
        unsigned long long handle=wcstoull(argv[2],&end,10);
        if(!handle||!*argv[2]||!end||*end)return 2;
        wake=(HANDLE)(uintptr_t)handle;
        DWORD flags=0;if(!GetHandleInformation(wake,&flags))return 2;
        use_cuda=!wcscmp(argv[1],L"--pipe-cuda");
    }else if(argc!=2||(!baseline&&wcscmp(argv[1],L"--pipe-v1")))return 2;
    HANDLE in=GetStdHandle(STD_INPUT_HANDLE),out=GetStdHandle(STD_OUTPUT_HANDLE);
    if(GetFileType(in)!=FILE_TYPE_PIPE||GetFileType(out)!=FILE_TYPE_PIPE)return 2;
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
    Worker w={0};
    LrmAnswer ready={0};ready.protocol=LRM_PROTOCOL;
    ULONGLONG now=GetTickCount64();
    ready.error=open_local(&w,baseline);
    ready.elapsed=(DWORD)(GetTickCount64()-now);
    ready.backend=ready.error?0:use_cuda?SEM_DEVICE_CUDA:w.cpu==AVX2?SEM_DEVICE_AVX2:SEM_DEVICE_X64;
    LrmHello hello={ready,status};
    if(!send_bytes(out,&hello,modern?(DWORD)sizeof(hello):(DWORD)sizeof(ready))||ready.error){finish(&w);return 3;}
    for(uint32_t count=1;count<=4096;count++){
        LrmQuestion q={0};DWORD got=0;
        if(!ReadFile(in,&q,sizeof(q),&got,NULL)||!got)break;
        if(got!=sizeof(q)||q.sequence!=count){finish(&w);return 4;}
        LrmAnswer reply={0};reply.sequence=count;reply.protocol=LRM_PROTOCOL;
        now=GetTickCount64();
        reply.error=evaluate(&w,&q,&reply);reply.elapsed=(DWORD)(GetTickCount64()-now);
        reply.backend=ready.backend;
        SecureZeroMemory(&q,sizeof(q));
        if(!send_bytes(out,&reply,(DWORD)sizeof(reply))||reply.error)break;
    }
    finish(&w);return 0;
}
