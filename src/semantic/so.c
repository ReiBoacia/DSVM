#include "so.h"
#include "so_hash.h"
#include <math.h>
#include <xmmintrin.h>

DWORD sem_net(const wchar_t *base,SNet **net)
{
    *net=NULL;
    if(!base)return ERROR_PATH_NOT_FOUND;
    wchar_t *path=ds_join(base,L"packs\\so\\model.bin");if(!path)return ERROR_OUTOFMEMORY;
    BYTE *p=NULL;size_t n=0;DWORD e=sem_blob(path,sizeof(SNet),so_hash,&p,&n);free(path);
    if(e)return e;
    SNet *m=(SNet *)(void *)p;
    if(n!=sizeof(SNet)||memcmp(m->magic,"DSVMSO11",8)||m->version!=1||m->features!=127||
       m->width!=96||m->outputs!=25||m->support!=4370||m->params!=19){
        free(p);return ERROR_INVALID_DATA;
    }
    *net=m;return 0;
}
static BYTE role_bit(BYTE k){return k<8?(BYTE)(1u<<k):0;}
static BYTE suffix_roles(unsigned ext)
{
    /* Same canonical order as sem_ext_word. These are weak model hints,
       never added to product DKB evidence. */
    static const BYTE m[]={0,91,223,1,1,2,4,32,172,128,16,80,32,2,8,64,160,4,0,0};
    return ext<SEM_CAP(m)?m[ext]:0;
}
static bool listed(unsigned code)
{
    return code&&code!=1&&code!=2&&code!=15&&code!=19;
}
static void onehot(float *x,unsigned a,unsigned end,const char *v)
{
    for(unsigned j=a;j<end;j++){
        const char *name=strchr(so_columns[j],'=');
        if(name&&!strcmp(name+1,v)){x[j]=1;break;}
    }
}
void sem_vector(const SView *v,SInput *in)
{
    memset(in,0,sizeof(*in));
    float *x=in->x;
    onehot(x,0,17,sem_path_word(v->ancestor));onehot(x,17,26,sem_app_word(v->app));
    x[26]=v->conflict;onehot(x,27,46,sem_ext_word(v->ext));x[v->kind?47:46]=1;
    x[48]=v->manifest;x[49]=v->mixed;onehot(x,50,71,sem_path_word(v->parent));
    x[v->pattern==1?71:v->pattern==2?72:73]=1;
    onehot(x,74,83,sem_peer_word(v->peer));x[83]=v->reference;x[84]=v->repeat;x[85]=v->sibling;
    onehot(x,86,96,sem_sig_word(v->sig));
    char bucket[8];snprintf(bucket,sizeof(bucket),"%u",(unsigned)v->bucket);onehot(x,96,107,bucket);
    onehot(x,107,119,sem_stem_word(v->stem));
    BYTE *a=in->candidates;
    a[0]=(BYTE)(role_bit(v->parent)|role_bit(v->ancestor));a[1]=role_bit(v->peer);
    a[2]=role_bit(v->stem);a[3]=v->conflict?0:suffix_roles(v->ext);
    static const float weight[]={2,1.5f,1.5f,1.8f};
    for(unsigned j=0;j<4;j++){
        unsigned count=0;
        for(unsigned k=0;k<8;k++)if(a[j]&SBIT(k))count++;
        if(count)for(unsigned k=0;k<8;k++)if(a[j]&SBIT(k))in->votes[k]+=weight[j]/(float)count;
    }
    float best=0;
    for(unsigned k=0;k<8;k++){
        if(in->votes[k]>best)best=in->votes[k];
        x[119+k]=in->votes[k]/6.8f;
    }
    float *e=in->evidence;
    e[0]=v->manifest;e[1]=v->reference;e[2]=v->sibling;e[3]=v->peer<8?1.f:0.f;
    e[4]=best/6.8f;e[5]=v->kind;e[6]=v->conflict;e[7]=v->sig!=0?1.f:0.f;e[8]=listed(v->ext)?1.f:0.f;
    if(!v->conflict&&(!v->kind||v->reference)&&(v->manifest||v->reference||v->sibling)){
        for(unsigned k=0;k<8;k++){
            unsigned count=0;
            for(unsigned j=0;j<4;j++)if(a[j]&SBIT(k))count++;
            if(count>=2&&((a[2]|a[3])&SBIT(k))&&in->votes[k]==best&&
               (!e[7]||!e[8]||(a[3]&SBIT(k))))in->proof|=role_bit((BYTE)k);
        }
    }
}
/* SIMD over the transposed P1 references, omitting zero input dimensions.
   Squared norms and dot products give the same Euclidean metric. Recompute
   the nearest vector directly to avoid cancellation around distance zero. */
static float nearest(const SNet *net,const float *x)
{
    float scratch[4370];
    memcpy(scratch,net->norm,sizeof(scratch));
    for(unsigned j=0;j<127;j++)if(x[j]!=0){
        const float *col=net->reference[j];float factor=2*x[j];__m128 a=_mm_set1_ps(factor);
        unsigned k=0;
        for(;k+4<=4370;k+=4){
            __m128 b=_mm_loadu_ps(col+k),c=_mm_loadu_ps(scratch+k);
            _mm_storeu_ps(scratch+k,_mm_sub_ps(c,_mm_mul_ps(b,a)));
        }
        for(;k<4370;k++)scratch[k]-=factor*col[k];
    }
    unsigned id=0;
    for(unsigned k=1;k<4370;k++)if(scratch[k]<scratch[id])id=k;
    float sum=0;
    for(unsigned j=0;j<127;j++){float d=net->reference[j][id]-x[j];sum+=d*d;}
    return sqrtf(sum);
}
SScore sem_forward(const SNet *m,const SInput *in,float z[25])
{
    const float *x=in->x,*par=m->par;
    float h[96];
    memcpy(h,m->b0,sizeof(h));
    for(unsigned j=0;j<127;j++)if(x[j]!=0){
        __m128 a=_mm_set1_ps(x[j]);
        for(unsigned k=0;k<96;k+=4){
            _mm_storeu_ps(h+k,_mm_add_ps(_mm_loadu_ps(h+k),_mm_mul_ps(a,_mm_loadu_ps(m->w0[j]+k))));
        }
    }
    memcpy(z,m->b2,25*sizeof(float));
    for(unsigned j=0;j<96;j++)if(h[j]>0){
        for(unsigned k=0;k<25;k++)z[k]+=h[j]*m->w2[j][k];
    }
    double t=par[9];for(unsigned k=0;k<9;k++)t+=par[k]*in->evidence[k];
    double gate=1/(1+exp(-t)),max=z[8],sum=0,q[9];
    for(unsigned j=0;j<8;j++)if(z[j]>max)max=z[j];
    for(unsigned j=0;j<9;j++){q[j]=exp((z[j]-max)/par[10]);sum+=q[j];}
    unsigned first=0;
    for(unsigned j=1;j<8;j++)if(q[j]>q[first])first=j;
    double next=0;
    for(unsigned j=0;j<8;j++)if(j!=first&&next<q[j])next=q[j];
    double top=q[first]/sum,margin=top-next/sum;
    float dist=nearest(m,x);
    double rank=top*(.15+.85*gate)*(.7+.3*margin)*exp(-.18*dist)*
                ((in->proof&SBIT(first))?1:.8)*(in->evidence[6]?.3:1);
    double calibrated=1/(1+exp(-(par[15]*rank+par[16])));
    SScore out={(uint8_t)first,rank>=par[14],(float)calibrated,(float)rank,dist,(float)gate};
    return out;
}
/* Cache pure math within a run only. Downstream evidence gates never read
   a neighbor's decision, owner or confidence without recomputing eligibility. */
typedef struct {SView view;SScore y;bool used;} SCache;
static SScore score_one(const SNet *m,const SView *v,SCache *cache,size_t len,DsvmSemantic *o)
{
    SCache *entry=NULL;
    if(cache){
        uint32_t h=2166136261u;
        const BYTE *data=(const BYTE *)v;
        for(unsigned i=0;i<sizeof(*v);i++)h=(h^data[i])*16777619u;
        size_t p=h&(len-1);
        for(unsigned j=0;j<16;j++,p=(p+1)&(len-1)){
            if(!cache[p].used){entry=cache+p;break;}
            if(!memcmp(&cache[p].view,v,sizeof(*v)))return cache[p].y;
        }
    }
    SInput in;sem_vector(v,&in);
    float logits[25];SScore y=sem_forward(m,&in,logits);
    if(entry)*entry=(SCache){*v,y,true};
    o->so_calls++;return y;
}
static bool eligible(const SRun *s,uint32_t i)
{
    const SemFile *r=&s->out->rows[i];
    if(!sem_focused(s,i)||!r->rule||sem_bad(r)||sem_resolved_basic(s,i)||!sf(s,i)->logical_bytes||(r->evidence&SE_VENDOR&&!r->member))return false;
    if(!(r->candidates&255u)||sem_direct(s,i)!=SEM_UNKNOWN||sem_supported(s,i)!=SEM_UNKNOWN)return false;
    /* No evidence-bearing context at all: the only fact would be a suffix. */
    const SView *v=s->views+i;
    return v->parent<8||v->ancestor<8||v->stem<8||v->peer<8||v->sig||v->manifest||v->reference||v->sibling;
}
void sem_predict(SRun *s)
{
    DsvmSemantic *o=s->out;
    if(!sem_tick(s,SEM_FIRST_PASS,0,o->count)||!sem_time(s))return;
    SNet *net=NULL;
    o->so_error=sem_net(s->base,&net);
    if(o->so_error)return;
    o->so=true;
    size_t len=128;
    while(len<o->count&&len<262144)len*=2;
    SCache *cache=s->opt.no_cache?NULL:calloc(len,sizeof(*cache));
    for(uint32_t i=0;i<o->count;i++){
        if(!(i%64)&&!sem_tick(s,SEM_FIRST_PASS,i,o->count))break;
        if(!eligible(s,i))continue;
        o->so_candidates++;
        SemFile *r=o->rows+i;
        if(!sem_time(s)){r->evidence|=SE_LIMIT;continue;}
        SScore y=score_one(net,&s->views[i],cache,len,o);
        r->evidence|=SE_SO;r->proposal=y.choice;
        r->score=(uint16_t)(1000*y.score+.5f);
        if(y.accept)r->evidence|=SE_SO_PASS;
    }
    free(cache);free(net);
}
