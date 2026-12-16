/* Test-only boundary inputs to the actual worker policy, without a GPU. */
#define wmain unused_reason_entry
#include "../src/reason/worker.c"
#undef wmain
#define VERIFY(test) do {if(!(test)){fprintf(stderr,"policy assertion %d\n",__LINE__);return 1;}++checks;}while(0)
typedef struct {const char *name;int cc;size_t free,total;bool usable;} Example;
static Example cards[4];
static bool allow;
static bool test_can(void){return allow;}
static size_t test_count(void){return ARRAYSIZE(cards);}
static ggml_backend_dev_t test_dev(size_t i){return (ggml_backend_dev_t)(void *)(cards+i);}
static Example *row(ggml_backend_dev_t d){return (Example *)(void *)d;}
static enum ggml_backend_dev_type test_type(ggml_backend_dev_t d)
{return row(d)->usable?GGML_BACKEND_DEVICE_TYPE_GPU:GGML_BACKEND_DEVICE_TYPE_CPU;}
static const char *test_name(ggml_backend_dev_t d){return row(d)->name;}
static void test_mem(ggml_backend_dev_t d,size_t *n,size_t *t){*n=row(d)->free<<20;*t=row(d)->total<<20;}
static int WINAPI test_get(int *d,int i){*d=i;return i<0||i>=4;}
static int WINAPI test_attr(int *a,int key,int d)
{
    *a=key==75?cards[d].cc/10:cards[d].cc%10;return (key!=75&&key!=76);
}
static int WINAPI test_total(size_t *a,int d){*a=cards[d].total<<20;return 0;}
static int32_t test_layers(const Model *unused){(void)unused;return 28;}
static void setup(void)
{
    status=(SemDeviceInfo){0};use_cuda=allow=true;
    gpu_api=(GpuApi){0};
    gpu_api.can_offload=test_can;gpu_api.num=test_count;gpu_api.getdev=test_dev;
    gpu_api.count=4;gpu_api.get=test_get;gpu_api.attr=test_attr;gpu_api.total=test_total;
    gpu_api.type=test_type;gpu_api.name=test_name;gpu_api.description=test_name;
    gpu_api.mem=test_mem;gpu_api.layer_count=test_layers;
    cards[0]=(Example){"CUDA0",75,2304,6144,true};
    cards[1]=(Example){"CUDA1",74,4096,6144,true};
    cards[2]=(Example){"CPU",90,4096,6144,false};
    cards[3]=(Example){"CUDA3-alt",89,8192,16384,true};
}
int main(void)
{
    unsigned checks=0;
    VERIFY(check_driver(1,13050)&&status.reason==SEM_GPU_DRIVER_VERSION);
    VERIFY(check_driver(0,12999)&&status.driver==12999);
    VERIFY(check_driver(0,0)&&status.reason==SEM_GPU_DRIVER_VERSION);
    setup();VERIFY(!check_driver(0,13000)&&status.driver==13000);
    struct llama_model_params opt={0};
    allow=false;VERIFY(choose_cuda(&opt)&&status.reason==SEM_GPU_REGISTER&&opt.n_gpu_layers==0);
    setup();cards[0].free=2303;
    VERIFY(choose_cuda(&opt)&&status.reason==SEM_GPU_MEMORY&&status.free_mib==2303&&opt.n_gpu_layers==0);
    setup();cards[0].cc=74;VERIFY(choose_cuda(&opt)&&status.reason==SEM_GPU_REGISTER);
    setup();cards[0].total=2303;VERIFY(choose_cuda(&opt)&&status.reason==SEM_GPU_REGISTER);
    setup();cards[0].total=0;VERIFY(!capability(0)&&!capability(-1)&&!capability(4));
    setup();VERIFY(!choose_cuda(&opt)&&status.cc==75&&status.free_mib==2304);
    VERIFY(opt.n_gpu_layers==-1&&opt.split_mode==LLAMA_SPLIT_MODE_NONE&&opt.main_gpu==0);
    VERIFY(opt.devices&&opt.devices[0]==test_dev(0)&&!opt.devices[1]);
    setup();cards[1].cc=120;
    VERIFY(!choose_cuda(&opt)&&opt.devices[0]==test_dev(1)&&status.cc==120&&!strcmp(status.device,"CUDA1"));
    setup();cards[1].cc=120;cards[1].free=2304;VERIFY(!choose_cuda(&opt)&&opt.devices[0]==test_dev(0));
    Worker proc={0};
    setup();VERIFY(placement(&proc)&&status.reason==SEM_GPU_PLACEMENT);
    setup();observe_layers("test: offloaded 28/29 layers to GPU");VERIFY(placement(&proc)&&status.reason==SEM_GPU_PLACEMENT);
    setup();observe_layers("offloaded 40/40 layers");VERIFY(placement(&proc)&&status.reason==SEM_GPU_PLACEMENT);
    setup();observe_layers("offloaded 29/28 layers");VERIFY(placement(&proc)&&!gpu_api.maximum);
    setup();use_cuda=false;observe_layers("offloaded 29/29 layers to GPU");VERIFY(!gpu_api.maximum);
    setup();observe_layers("llama: offloaded 29/29 layers to GPU");VERIFY(!placement(&proc)&&status.layers==29&&status.total_layers==29);
    device_text("GPU\001\"\\\n");VERIFY(!strpbrk(status.device,"\001\"\\\n"));
    printf("{\"checks\":%u,\"synthetic\":true,\"boundaries_mib\":[2303,2304],\"multi_gpu\":true}\n",checks);
    return 0;
}
