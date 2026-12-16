#include "private.h"
/* A stream is not identified by its suffix. The serialized companion must
   carry a checked table of typed objects and explicit local resource extents.
   No texture, sound or mesh is decoded. No external path is dereferenced. */
typedef struct {uint64_t begin,end;} StreamSlice;
typedef struct {
    DWORD version,stride,objects,types;
    uint64_t data;
    const BYTE *index;
    DWORD classes[1024];
} ObjectTable;
static int order_span(const void *left,const void *right)
{
    const StreamSlice *a=left,*b=right;
    return a->begin==b->begin?0:a->begin<b->begin?-1:1;
}
static size_t padded(size_t n){return (n+3u)&~(size_t)3u;}
static bool index_info(ObjectTable *t,const BYTE *p,size_t n)
{
    size_t at=0;
    while(at<n&&p[at])at++;
    if(at<6||at>32||n-at<10)return false;
    /* Windows players, modern layouts without an embedded type tree. */
    DWORD target=le32(p+at+1);
    if((target!=19&&target!=5)||p[at+5])return false;
    t->types=le32(p+at+6);at+=10;
    if(!t->types||t->types>SEM_CAP(t->classes))return false;
    for(DWORD j=0;j<t->types;j++){
        if(n-at<23||p[at+4]>1)return false;
        DWORD kind=le32(p+at);
        t->classes[j]=kind;
        at+=23;
        if(kind==114){if(n-at<16)return false;at+=16;}
    }
    if(n-at<4)return false;
    t->objects=le32(p+at);at=padded(at+4);
    t->stride=t->version>=22?24:20;
    if(!t->objects||at>n||n-at<8||t->objects>(n-at-8)/t->stride)return false;
    t->index=p+at;
    return true;
}
static bool index_header(SReader *r,ObjectTable *table,BYTE **buf,DWORD *size)
{
    BYTE h[128]={0};uint32_t f=0;
    if(!sem_read(r,0,h,sizeof(h))||!sem_unity(h,sizeof(h),r->source->logical_bytes,true,&f)||h[16])return false;
    table->version=be32(h+8);
    if(table->version<17||table->version>23)return false;
    bool newer=table->version>=22;
    DWORD start=newer?48:20;
    table->data=newer?((uint64_t)be32(h+32)<<32)|be32(h+36):be32(h+12);
    *size=be32(h+(newer?20:0));
    if(*size<48||*size>SEM_META_MAX||*size+start>table->data)return false;
    *buf=malloc(*size);
    return *buf&&sem_read(r,start,*buf,*size)&&index_info(table,*buf,*size);
}
/* Return 1 on a matching typed external descriptor, 0 on a non-external
   or unsupported object, -1 on a contradictory range or failed read. */
static int stream_shape(SReader *r,uint64_t off,DWORD sz,bool audio,bool newer,
                        const char *name,DWORD namelen,uint64_t length,StreamSlice *out)
{
    BYTE b[320]={0};
    /* Name is an aligned string. Read its length only. This reader does not
       copy object names, array bodies or the source's internal asset graph. */
    if(sz<64||sz>16384||(sz&3))return 0;
    if(!sem_read(r,off,b,4))return -1;
    DWORD namesize=le32(b);
    if(namesize>4096)return 0;
    DWORD front=(DWORD)padded(namesize)+4u;
    DWORD text=(DWORD)padded(namelen);
    DWORD tail=text+(audio?24u:newer?20u:16u);
    if(tail>sizeof(b)||front+tail>sz)return 0;
    DWORD structure=sz-front-tail;
    DWORD compact=0;
    if(audio){
        if(structure!=32)return 0;
        if(!sem_read(r,off+front,b,16))return -1;
        if(le32(b)>2||!le32(b+4)||le32(b+4)>32||le32(b+8)<1000||le32(b+8)>768000)return 0;
    }else{
        /* Width and height following Texture settings. Accept aligned
           differences in platform metadata but not a trailing pixel array. */
        if(structure<(newer?80u:72u)||structure>(newer?160u:80u))return 0;
        if(!sem_read(r,off+front+4,b,16))return -1;
        bool regular=le32(b+4)&&le32(b+4)<=131072&&le32(b+8)&&le32(b+8)<=131072&&le32(b+12);
        if(!regular){
            /* Some Windows release players have a four-byte settings
               field before the dimensions. Require the compact layout's
               declared image size to equal its referenced byte count. */
            if(!newer||!le32(b)||le32(b)>131072||!le32(b+4)||le32(b+4)>131072||!le32(b+8))return 0;
            compact=le32(b+8);
        }
    }
    DWORD pos=audio?0:(newer?16u:12u);
    if(!sem_read(r,off+sz-tail,b,pos+4))return -1;
    if((!audio&&le32(b))||le32(b+pos)!=namelen)return 0;
    if(!sem_read(r,off+sz-tail+pos+4,b+pos+4,tail-pos-4))return -1;
    /* Only a literal file in this inventory; never honor a reference with
       a path separator, case conversion, a prefix or traversal components. */
    if(memcmp(name,b+pos+4,namelen))return 0;
    uint64_t start,count;
    if(audio){
        start=le64(b+4+text);count=le64(b+12+text);
        if(le32(b+20+text)>32)return 0;
    }else{
        start=newer?le64(b+4):le32(b+4);
        count=le32(b+pos-4);
        if(compact&&compact!=count)return 0;
    }
    if(!count||start>length||count>length-start)return -1;
    out->begin=start;out->end=start+count;
    return 1;
}

/* Unity's mesh and array objects can have a terminal StreamingInfo record.
   Admit only a typed explicit reference, never inspect geometry or images. */
static int external_range(SReader *r,uint64_t at,DWORD bytes,const char *name,DWORD length,
                          uint64_t limit,StreamSlice *span)
{
    DWORD end=(DWORD)padded(length)+16;
    BYTE scalar[16],literal[256];
    if(bytes<end+64||(bytes&3)||length>=sizeof(literal))return 0;
    if(!sem_read(r,at+bytes-end,scalar,sizeof(scalar)))return -1;
    if(le32(scalar+12)!=length)return 0;
    if(!sem_read(r,at+bytes-end+16,literal,length))return -1;
    if(memcmp(name,literal,length))return 0;
    uint64_t first=le64(scalar),count=le32(scalar+8);
    if(!count||first>limit||count>limit-first)return -1;
    span->begin=first;span->end=first+count;
    return 1;
}
static bool validate_spans(SReader *r,const ObjectTable *t,SReader *part,bool audio,const char *name,DWORD namelen,bool *partial)
{
    SRun *s=r->run;
    const uint64_t bytes=r->source->logical_bytes,limit=part->source->logical_bytes;
    if(!limit||t->data>=bytes)return false;
    DWORD capacity=t->objects>8192?8192:t->objects;
    StreamSlice *spans=calloc(capacity,sizeof(*spans));
    if(!spans)return false;
    DWORD count=0,examined=0,typed=0;
    bool ok=false;
    for(DWORD i=0;i<t->objects;i++){
        const BYTE *p=t->index+(size_t)t->stride*i;
        uint64_t rel=t->version>=22?le64(p+8):le32(p+8);
        DWORD size=le32(p+t->stride-8),type=le32(p+t->stride-4);
        if(!(i%64)&&(!sem_tick(s,SEM_HEADERS,s->out->count,s->out->count+1)||!sem_time(s)))goto end;
        if(type>=t->types||!le64(p)||rel>bytes-t->data||size>bytes-t->data-rel)goto end;
        DWORD kind=t->classes[type];
        bool extra=!audio&&t->version>=22&&(kind==43||kind==89||kind==117||kind==187||kind==188);
        if(!extra&&kind!=(audio?83u:28u))continue;
        if(++examined>capacity)goto end;
        int state=extra?external_range(r,t->data+rel,size,name,namelen,limit,&spans[count]):
            stream_shape(r,t->data+rel,size,audio,t->version>=22,name,namelen,limit,&spans[count]);
        if(state<0)goto end;
        if(state>0){if(!extra)typed++;count++;}
    }
    if(!count)goto end;
    qsort(spans,count,sizeof(*spans),order_span);
    if(spans[0].begin||spans[count-1].end>limit||(!typed&&count<2))goto end;
    bool full=spans[count-1].end==limit;
    uint64_t referenced=spans[0].end;
    for(DWORD i=1;i<count;i++){
        uint64_t prev=spans[i-1].end;
        if(prev>spans[i].begin||spans[i].begin-prev>15)goto end;
        if(!full&&spans[i].begin>prev&&spans[i].begin!=((prev+15u)&~15ull))goto end;
        referenced+=spans[i].end-spans[i].begin;
    }
    /* Incomplete extent coverage cannot assign an external stream format.
       Retain a narrower location-dependent usage relation only when the
       index contains multiple, independently bounded, explicit references.
       The resolver still requires an installed Unity player. */
    if(!full&&(audio||t->version<22||typed<3||limit<1048576||referenced<limit-limit/10))goto end;
    /* Reject independent, conflicting structures. Only this tiny signature
       is ever read from the external stream. */
    BYTE b[16];
    if(!sem_read(part,0,b,sizeof(b)))goto end;
    if(!memcmp(b,"MZ",2)||!memcmp(b,"PK\003\004",4)||!memcmp(b,"PK\005\006",4)||
       !memcmp(b,"\211PNG\r\n\032\n",8)||!memcmp(b,"%PDF-",5)||!memcmp(b,"GGUF",4)||
       !memcmp(b,"SQLite format 3\0",16)||!memcmp(b,"UnityFS\0",8)||!memcmp(b,"KDMV",4)||
       !memcmp(b,"-==--==--==--==-",16)||!memcmp(b,"vhdxfile",8))goto end;
    if(audio&&memcmp(b,"FSB5",4)&&memcmp(b,"OggS",4)&&memcmp(b,"RIFF",4))goto end;
    *partial=!full;ok=true;
end:
    free(spans);
    return ok;
}
static void connect_one(SRun *s,uint32_t index,bool audio)
{
    SemFile *source=s->out->rows+index;
    const wchar_t *filename=sf(s,index)->name;
    size_t units=wcslen(filename);
    if(units<=7||units>215||!suffix(filename,L".assets")||sem_bad(source))return;
    wchar_t file[240];
    if(audio)units-=7;
    memcpy(file,filename,units*sizeof(wchar_t));
    if(audio)memcpy(file+units,L".resource",sizeof(L".resource"));
    else memcpy(file+units,L".resS",sizeof(L".resS"));
    uint32_t i=sem_find(s,sd(s,index),file);
    if(i==SEM_NO||i==index)return;
    SemFile *row=s->out->rows+i;
    if(sem_bad(row)||row->format||!row->rule||sf(s,i)->logical_bytes<16)return;
    /* This is optional corroboration. Do not charge failure to the
       already verified primary when only the extra read runs out of room. */
    if(s->opt.max_probes-s->out->probes<2||s->opt.max_read_bytes-s->out->bytes_read<192){
        row->evidence|=SE_LIMIT;s->out->limited=true;return;
    }
    char name[256];
    int length=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,sf(s,i)->name,-1,name,sizeof(name),NULL,NULL);
    if(length<=1||strpbrk(name,"\\/:"))return;
    SReader rd;
    if(!sem_open(s,index,&rd))return;
    ObjectTable table={0};
    BYTE *buf=NULL;DWORD n=0;
    bool good=false,partial=false;
    if(index_header(&rd,&table,&buf,&n)){
        SReader part;
        if(sem_open(s,i,&part)){
            good=validate_spans(&rd,&table,&part,audio,name,(DWORD)(length-1),&partial);
            if(!sem_close(&part))good=false;
        }
    }
    if(buf){SecureZeroMemory(buf,n);free(buf);}
    if(!sem_close(&rd))return;
    if(source->evidence&SE_LIMIT){
        row->evidence|=SE_LIMIT;source->evidence&=~(uint32_t)SE_LIMIT;
    }
    if(!good||sem_bad(row)||sem_bad(source))return;
    row->peer=index+1;
    if(partial){
        row->partial_stream=true;row->evidence|=SE_NEIGHBOR;
    }else{row->evidence|=SE_INDEX|SE_LAYOUT;row->format=SF_UNITY_STREAM;}
}
void sem_unity_streams(SRun *s)
{
    if(s->opt.metadata_only||s->opt.mode==SEM_BASIC)return;
    for(uint32_t i=0;i<s->out->count;i++){
        if(!(i%256)&&(!sem_tick(s,SEM_HEADERS,s->out->count,s->out->count+1)||!sem_time(s)))return;
        if(s->out->rows[i].format!=SF_SERIALIZED||sem_bad(s->out->rows+i))continue;
        connect_one(s,i,false);
        if(!sem_time(s))return;
        connect_one(s,i,true);
    }
}
