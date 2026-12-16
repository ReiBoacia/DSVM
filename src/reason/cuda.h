/* Optional CUDA support for the isolated reason process. Do not read PATH,
   unverified extension directories or any device configuration file. */
#ifndef DSVM_CUDA_H
#define DSVM_CUDA_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dsvm/acceleration.h"

typedef struct {
    HMODULE driver;
    int count;
    int (WINAPI *get)(int *,int);
    int (WINAPI *attr)(int *,int,int);
    int (WINAPI *total)(size_t *,int);
    bool (*can_offload)(void);
    int32_t (*layer_count)(const Model *);
    size_t (*num)(void);
    ggml_backend_dev_t (*getdev)(size_t);
    enum ggml_backend_dev_type (*type)(ggml_backend_dev_t);
    const char *(*name)(ggml_backend_dev_t);
    const char *(*description)(ggml_backend_dev_t);
    void (*mem)(ggml_backend_dev_t,size_t *,size_t *);
    ggml_backend_dev_t chosen[2];
    LONG layers,maximum;
} GpuApi;
static GpuApi gpu_api;
static SemDeviceInfo status;
static bool use_cuda;
static DWORD no_cuda(SemGpuIssue issue,DWORD e)
{
    status.reason=issue;
    status.error=e?e:ERROR_DEVICE_NOT_AVAILABLE;
    return status.error;
}
static void observe_layers(const char *msg)
{
    if(!msg||!use_cuda)return;
    const char *p=strstr(msg,"offloaded ");
    int num=0,den=0;
    if(p&&sscanf_s(p,"offloaded %d/%d",&num,&den)==2&&num>0&&num<=den&&den<4096){
        InterlockedExchange(&gpu_api.layers,(LONG)num);
        InterlockedExchange(&gpu_api.maximum,(LONG)den);
    }
}
static void device_text(const char *s)
{
    size_t i=0;
    for(;s&&s[i]&&i+1<sizeof(status.device);i++){
        unsigned char x=(unsigned char)s[i];
        status.device[i]=(char)((x>=32&&x<=126&&x!='"'&&x!='\\')?x:' ');
    }
    status.device[i]=0;
}
static uint32_t capability(int ordinal)
{
    /* Public CUDA driver ABI: CU_DEVICE_ATTRIBUTE_COMPUTE_CAPABILITY_MAJOR / MINOR. */
    int id=0,major=0,minor=0;size_t bytes=0;
    if(ordinal<0||ordinal>=gpu_api.count||gpu_api.get(&id,ordinal)||
       gpu_api.attr(&major,75,id)||gpu_api.attr(&minor,76,id)||gpu_api.total(&bytes,id)||!bytes||
       major<1||major>99||minor<0||minor>9)return 0;
    return (uint32_t)(major*10+minor);
}
#define REQUIRE_PROC(module,dest,key,reason_code) do{ \
    FARPROC fn_=GetProcAddress((module),key); \
    if(!fn_)return no_cuda(reason_code,ERROR_PROC_NOT_FOUND); \
    memcpy(&(dest),&fn_,sizeof(fn_)); \
}while(0)
static DWORD check_driver(int code,int version)
{
    if(code||version<=0)return no_cuda(SEM_GPU_DRIVER_VERSION,ERROR_REVISION_MISMATCH);
    status.driver=(uint32_t)version;
    return status.driver<DSVM_GPU_MIN_DRIVER_API?no_cuda(SEM_GPU_DRIVER_VERSION,ERROR_REVISION_MISMATCH):ERROR_SUCCESS;
}
static DWORD driver_probe(void)
{
    if(!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32))return no_cuda(SEM_GPU_NO_DRIVER,GetLastError());
    GpuApi *g=&gpu_api;
    g->driver=LoadLibraryExW(L"nvcuda.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!g->driver)return no_cuda(SEM_GPU_NO_DRIVER,GetLastError());
    int(WINAPI *init)(unsigned);
    int(WINAPI *version)(int *), (WINAPI *count)(int *);
    REQUIRE_PROC(g->driver,init,"cuInit",SEM_GPU_DRIVER_VERSION);
    REQUIRE_PROC(g->driver,version,"cuDriverGetVersion",SEM_GPU_DRIVER_VERSION);
    REQUIRE_PROC(g->driver,count,"cuDeviceGetCount",SEM_GPU_DRIVER_VERSION);
    REQUIRE_PROC(g->driver,g->get,"cuDeviceGet",SEM_GPU_DRIVER_VERSION);
    REQUIRE_PROC(g->driver,g->attr,"cuDeviceGetAttribute",SEM_GPU_DRIVER_VERSION);
    REQUIRE_PROC(g->driver,g->total,"cuDeviceTotalMem_v2",SEM_GPU_DRIVER_VERSION);
    int ver=0;
    int queried=version(&ver);
    DWORD err=check_driver(queried,ver);if(err)return err;
    if(init(0)||count(&g->count)||g->count<1||g->count>128)return no_cuda(SEM_GPU_NO_DEVICE,ERROR_DEVICE_NOT_AVAILABLE);
    for(int i=0;i<g->count;i++){
        uint32_t v=capability(i);
        if(v>status.cc)status.cc=v;
    }
    if(status.cc<DSVM_GPU_MIN_CC)return no_cuda(SEM_GPU_ARCH,ERROR_NOT_SUPPORTED);
    return 0;
}
static DWORD register_cuda(Worker *w)
{
    for(unsigned j=CUBLASLT;j<=CUDA;j++){
        w->modules[j]=LoadLibraryExW(w->path[j],NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!w->modules[j])return no_cuda(SEM_GPU_LOAD,GetLastError());
    }
    GpuApi *g=&gpu_api;
    REQUIRE_PROC(w->modules[LLAMA],g->layer_count,"llama_model_n_layer",SEM_GPU_REGISTER);
    REQUIRE_PROC(w->modules[LLAMA],g->can_offload,"llama_supports_gpu_offload",SEM_GPU_REGISTER);
    REQUIRE_PROC(w->modules[GGML],g->num,"ggml_backend_dev_count",SEM_GPU_REGISTER);
    REQUIRE_PROC(w->modules[GGML],g->getdev,"ggml_backend_dev_get",SEM_GPU_REGISTER);
    REQUIRE_PROC(w->modules[BASE],g->type,"ggml_backend_dev_type",SEM_GPU_REGISTER);
    REQUIRE_PROC(w->modules[BASE],g->name,"ggml_backend_dev_name",SEM_GPU_REGISTER);
    REQUIRE_PROC(w->modules[BASE],g->description,"ggml_backend_dev_description",SEM_GPU_REGISTER);
    REQUIRE_PROC(w->modules[BASE],g->mem,"ggml_backend_dev_memory",SEM_GPU_REGISTER);
    char *path=utf8(w->path[CUDA]);
    bool ok=path&&w->api.backend_load(path)!=NULL;
    free(path);
    return ok?0:no_cuda(SEM_GPU_REGISTER,ERROR_DLL_INIT_FAILED);
}
#undef REQUIRE_PROC
static DWORD choose_cuda(struct llama_model_params *params)
{
    GpuApi *g=&gpu_api;
    if(!g->can_offload())return no_cuda(SEM_GPU_REGISTER,ERROR_DEVICE_NOT_AVAILABLE);
    bool found=false;
    size_t most=0;
    for(size_t i=0;i<g->num();++i){
        ggml_backend_dev_t dev=g->getdev(i);
        if(!dev||g->type(dev)!=GGML_BACKEND_DEVICE_TYPE_GPU)continue;
        const char *name=g->name(dev);
        if(!name||strncmp(name,"CUDA",4)||name[4]<'0'||name[4]>'9')continue;
        char *end=NULL;long ord=strtol(name+4,&end,10);
        if(!end||*end||ord<0||ord>=g->count)continue;
        uint32_t cc=capability((int)ord);
        if(cc<DSVM_GPU_MIN_CC)continue;
        size_t avail=0,total=0;
        g->mem(dev,&avail,&total);
        if(total<avail||!total||(found&&avail<=most))continue;
        g->chosen[0]=dev;most=avail;found=true;
        status.free_mib=(uint32_t)(avail>>20);status.total_mib=(uint32_t)(total>>20);
        status.cc=cc;
        device_text(g->description(dev));
    }
    if(!found)return no_cuda(SEM_GPU_REGISTER,ERROR_DEVICE_NOT_AVAILABLE);
    if(status.free_mib<DSVM_GPU_MIN_FREE_MIB)return no_cuda(SEM_GPU_MEMORY,ERROR_NOT_ENOUGH_MEMORY);
    params->devices=g->chosen;
    params->n_gpu_layers=-1;
    params->split_mode=LLAMA_SPLIT_MODE_NONE;
    params->main_gpu=0;
    return 0;
}
static DWORD placement(Worker *w)
{
    int n=gpu_api.layer_count(w->model);
    if(n!=28||gpu_api.layers!=n+1||gpu_api.maximum!=n+1)
        return no_cuda(SEM_GPU_PLACEMENT,ERROR_DEVICE_NOT_AVAILABLE);
    status.layers=status.total_layers=(uint32_t)(n+1);
    return 0;
}
#endif
