#include "private.h"
/* Bounded wire-format inspection. No protobuf runtime, deserialization,
   tensor materialization, external-data resolution, or archive extraction. */
typedef struct { SReader *rd;uint64_t pos,end;unsigned *budget; } Wire;
typedef struct { unsigned id,type;uint64_t value,length; } Field;
static bool varint(Wire *w,uint64_t *v)
{
    uint64_t n=0;
    for(unsigned i=0;i<10;i++){
        BYTE ch=0;
        if(!*w->budget||w->pos>=w->end||!sem_read(w->rd,w->pos,&ch,1))return false;
        (*w->budget)--;w->pos++;
        if(i==9&&ch>1)return false;
        n|=(uint64_t)(ch&127)<<(i*7);
        if(!(ch&128)){if(i&&!ch)return false;*v=n;return true;}
    }
    return false;
}
static bool next_field(Wire *w,Field *t)
{
    uint64_t k=0;
    if(!varint(w,&k)||k<8||k>UINT32_MAX)return false;
    t->id=(unsigned)(k>>3);t->type=(unsigned)(k&7);t->length=0;
    if(!t->type)return varint(w,&t->value);
    if(t->type==2){if(!varint(w,&t->length))return false;}
    else if(t->type==1)t->length=8;
    else if(t->type==5)t->length=4;
    else return false;
    if(t->length>w->end-w->pos)return false;
    t->value=w->pos;w->pos+=t->length;return true;
}
static Wire section(const Wire *w,Field f)
{
    return (Wire){w->rd,f.value,f.value+f.length,w->budget};
}
static bool is_node(Wire x)
{
    bool op=false,output=false;
    while(x.pos<x.end){
        Field f;if(!next_field(&x,&f))return false;
        if(f.id==4){if(op||f.type!=2||!f.length||f.length>256)return false;op=true;}
        if(f.id==2&&f.type==2&&f.length)output=true;
    }
    return op&&output;
}
static bool output_info(Wire x)
{
    bool name=false,type=false;
    while(x.pos<x.end){
        Field f;if(!next_field(&x,&f))return false;
        if(f.id==1&&f.type==2&&f.length)name=true;
        if(f.id==2&&f.type==2&&f.length>=2)type=true;
    }
    return name&&type;
}
static bool is_graph(Wire x)
{
    bool node=false,name=false,output=false;
    while(x.pos<x.end){
        Field f;if(!next_field(&x,&f))return false;
        if(f.id==1){
            if(f.type!=2||!f.length||(!node&&!is_node(section(&x,f))))return false;
            node=true;
        }else if(f.id==2){if(name||f.type!=2||!f.length)return false;name=true;}
        else if(f.id==12&&!output){
            if(f.type!=2||!output_info(section(&x,f)))return false;
            output=true;
        }
    }
    return node&&name&&output;
}
static bool opset(Wire x)
{
    bool version=false;
    while(x.pos<x.end){
        Field f;if(!next_field(&x,&f))return false;
        if(f.id==2){if(version||f.type||!f.value||f.value>INT_MAX)return false;version=true;}
        else if(f.id!=1||f.type!=2)return false;
    }
    return version;
}
static bool onnx(SReader *rd)
{
    unsigned budget=32768;
    Wire w={rd,0,rd->source->logical_bytes,&budget};
    bool ir=false,graph=false,set=false;
    while(w.pos<w.end){
        Field f;if(!next_field(&w,&f))return false;
        if(f.id==1){if(ir||f.type||f.value<3||f.value>32)return false;ir=true;}
        else if(f.id==7){
            if(graph||f.type!=2||!is_graph(section(&w,f)))return false;
            graph=true;
        }else if(f.id==8){
            if(f.type!=2||!opset(section(&w,f)))return false;
            set=true;
        }
    }
    return ir&&graph&&set;
}
/* PCK: validate the header and a directory record, never read the
   resource name or the payload. Unsupported/encrypted layouts abstain. */
bool sem_pck(SReader *rd,uint32_t *flags)
{
    BYTE head[40],piece[8],entry[36];
    uint64_t n=rd->source->logical_bytes;
    if(n<96||!sem_read(rd,0,head,40)||memcmp(head,"GDPC",4))return false;
    uint32_t version=le32(head+4),major=le32(head+8);
    if(!version||version>3||major<2||major>4||le32(head+12)>100)return false;
    uint64_t base=0,dir=84;
    if(version>=2){
        if(major!=4)return false;
        uint32_t features=le32(head+20);
        if(features&~2u){*flags|=SE_OPAQUE;return false;}
        base=le64(head+24);
        dir=version==3?le64(head+32):96;
        if(base<40||base>=n||dir<40||dir>n-8)return false;
    }else if(major>3)return false;
    if(!sem_read(rd,dir,piece,8))return false;
    uint32_t files=le32(piece),len=le32(piece+4),size=version==1?32:36;
    if(!files||!len||len>4096||len%4||files>(n-dir-4)/(size+8)||n-dir<8ull+len+size)return false;
    if(!sem_read(rd,dir+8+len,entry,size))return false;
    uint64_t raw=le64(entry),bytes=le64(entry+8);
    if(size==36&&(le32(entry+32)&~3u))return false;
    if(!bytes||raw>n-base||bytes>n-base-raw)return false;
    uint64_t off=base+raw;
    if(version==3)return off>=40&&off<dir&&bytes<=dir-off;
    return off>=dir+8+len+size;
}
/* Source 2 compiled resources v12. Validate local block indices and
   non-overlap against declared and physical boundaries. Never decompress. */
static bool compiled(SReader *rd,const BYTE *h)
{
    const uint64_t n=rd->source->logical_bytes,size=le32(h),start=8ull+le32(h+8);
    const uint32_t count=le32(h+12);
    if(le16(h+4)!=12||size<40||size>n||start<16||!count||count>64||start+count*12ull>size)return false;
    BYTE table[64*12];uint64_t lo[64],hi[64];bool data=false,layout=false;
    if(!sem_read(rd,start,table,count*12))return false;
    for(unsigned j=0;j<count;j++){
        const BYTE *p=table+j*12;
        for(int k=0;k<4;k++)if((p[k]<'A'||p[k]>'Z')&&(p[k]<'0'||p[k]>'9'))return false;
        uint32_t len=le32(p+8);lo[j]=start+j*12+4+le32(p+4);hi[j]=lo[j]+len;
        if(!len)continue;
        if(lo[j]<start+count*12ull||hi[j]>size)return false;
        for(unsigned k=0;k<j;k++)if(hi[k]>lo[k]&&lo[j]<hi[k]&&lo[k]<hi[j])return false;
        if(!memcmp(p,"DATA",4)){if(data)return false;data=true;}
        if(!memcmp(p,"REDI",4)||!memcmp(p,"RED2",4)||!memcmp(p,"RERL",4)||!memcmp(p,"NTRO",4))layout=true;
    }
    return data&&layout;
}
static bool tensor_suffix(const wchar_t *ext)
{
    return eq(ext,L"pt")||eq(ext,L"pth")||eq(ext,L"ckpt");
}
bool sem_more_candidate(const DsvmFile *f)
{
    const wchar_t *e=f->extension;
    if(!e||!*e||f->logical_bytes<24)return false;
    if(tensor_suffix(e)||eq(e,L"onnx"))return true;
    size_t n=wcslen(e);
    return n>=5&&n<=21&&(e[0]=='v'||e[0]=='V')&&suffix(e,L"_c");
}
void sem_more_container(SRun *s,uint32_t i)
{
    const DsvmFile *f=sf(s,i);SemFile *r=s->out->rows+i;
    if(r->format||r->hint||sem_bad(r)||!sem_more_candidate(f))return;
    SReader rd;
    if(!sem_open(s,i,&rd))return;
    const wchar_t *e=f->extension;
    BYTE h[16];uint32_t flags=0;unsigned format=0;
    if(sem_read(&rd,0,h,sizeof(h))){
        if(tensor_suffix(e)&&!memcmp(h,"PK\003\004",4)){
            format=sem_torch(&rd,h,&flags);
        }else if(eq(e,L"onnx")){
            if(onnx(&rd))format=SF_ONNX;
        }else if(suffix(e,L"_c")&&compiled(&rd,h))format=SF_SOURCE2;
        if(!format&&(!memcmp(h,"MZ",2)||!memcmp(h,"%PDF-",5)||!memcmp(h,"\211PNG\r\n\032\n",8)||
                     !memcmp(h,"GGUF",4)||!memcmp(h,"SQLite format 3\0",16)))flags|=SE_CLASH;
    }
    if(!sem_close(&rd))return;
    r->evidence|=flags;
    if(format){
        r->format=(uint8_t)format;r->evidence|=SE_HEADER;
        if(format==SF_TORCH||format==SF_ONNX)r->checks|=SV_MODEL_LAYOUT;
        if(format==SF_ZIP&&tensor_suffix(e))r->checks|=SV_ARCHIVE_ONLY;
        if(format==SF_SOURCE2)r->checks|=SV_COMPILED;
    }else if(flags&SE_CLASH)r->candidates=0;
}
