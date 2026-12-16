#include "private.h"
#include <shlwapi.h>

/* Parse bounded PE metadata without loading, mapping, or executing the image.
   Keep product strings separate from distribution membership. */
typedef struct {uint32_t rva,at,n;} Segment;
static bool locate(const Segment *v,unsigned count,uint32_t rva,uint32_t len,uint64_t *pos)
{
    for(unsigned i=0;i<count;i++){
        if(rva<v[i].rva)continue;
        uint32_t d=rva-v[i].rva;
        if(d<=v[i].n&&len<=v[i].n-d){*pos=(uint64_t)v[i].at+d;return true;}
    }
    return false;
}
static unsigned align4(unsigned x){return (x+3u)&~3u;}
typedef struct {unsigned length,child,bytes,value;const wchar_t *key;} VersionNode;
static bool version_node(const BYTE *p,unsigned cap,VersionNode *out)
{
    if(cap<8)return false;
    unsigned n=le16(p),units=le16(p+2),text=le16(p+4);
    if(n<8||n>cap||text>1)return false;
    unsigned i=6;
    while(i+1<n&&le16(p+i))i+=2;
    if(i+1>=n)return false;
    unsigned pos=align4(i+2),bytes=units*(text?2u:1u);
    if(pos>n||bytes>n-pos)return false;
    *out=(VersionNode){n,align4(pos+bytes),bytes,pos,(const wchar_t *)(const void *)(p+6)};
    return true;
}
static bool product_text(const BYTE *p,unsigned len,unsigned depth,wchar_t label[112])
{
    if(depth>3)return false;
    VersionNode v;
    if(!version_node(p,len,&v))return false;
    if(!depth&&(!eq(v.key,L"VS_VERSION_INFO")||v.bytes<52||le32(p+v.value)!=0xfeef04bdu))return false;
    if(depth==1&&!eq(v.key,L"StringFileInfo"))return false;
    if(depth==3&&eq(v.key,L"ProductName")&&v.bytes>=4&&!(v.bytes&1)&&v.bytes<=224){
        const wchar_t *s=(const wchar_t *)(const void *)(p+v.value);
        if(s[v.bytes/2-1]!=0||wcslen(s)!=v.bytes/2-1)return false;
        memcpy(label,s,v.bytes);return true;
    }
    if(depth==3)return false;
    for(unsigned j=v.child;j+8<=v.length;){
        unsigned k=le16(p+j);
        if(k<8||k>v.length-j)break;
        if(product_text(p+j,k,depth+1,label))return true;
        j+=align4(k);
    }
    return false;
}
/* OriginalFilename and the fixed numeric file version must agree with
   the local leaf and the second, independent deployment record. */
static bool original_match(const BYTE *p,unsigned len,unsigned depth,const wchar_t *name,bool *seen)
{
    VersionNode v;
    if(!version_node(p,len,&v)||depth>3)return false;
    if(depth==1&&!eq(v.key,L"StringFileInfo"))return true;
    if(depth==3){
        if(!eq(v.key,L"OriginalFilename"))return true;
        if(v.bytes<4||(v.bytes&1)||v.bytes>512)return false;
        const wchar_t *q=(const wchar_t *)(const void *)(p+v.value);
        if(q[v.bytes/2-1]||wcslen(q)!=v.bytes/2-1||!eq(q,name))return false;
        *seen=true;
        return true;
    }
    for(unsigned j=v.child;j+8<=v.length;){
        unsigned k=le16(p+j);
        if(k<8||k>v.length-j||!original_match(p+j,k,depth+1,name,seen))return false;
        j+=align4(k);
    }
    return true;
}
static void origin_properties(SReader *r,const BYTE *p,unsigned len,unsigned depth)
{
    VersionNode v;
    if(depth>3||!version_node(p,len,&v))return;
    if(!depth&&(!eq(v.key,L"VS_VERSION_INFO")||v.bytes<52||le32(p+v.value)!=0xfeef04bdu))return;
    if(depth==1&&!eq(v.key,L"StringFileInfo"))return;
    if(depth==3){
        if(v.bytes<4||v.bytes>512||(v.bytes&1))return;
        const wchar_t *q=(const wchar_t *)(const void *)(p+v.value);
        if(q[v.bytes/2-1]||wcslen(q)!=v.bytes/2-1)return;
        SemFile *f=&r->run->out->rows[r->id];
        if(eq(v.key,L"CompanyName")){
            uint32_t id=sem_product(r->run,q,SE_PE_PRODUCT);
            if(id&&!f->publisher)f->publisher=id;
        }else if(eq(v.key,L"FileDescription")||eq(v.key,L"OriginalFilename")||eq(v.key,L"ProductName")){
            if(eq(v.key,L"OriginalFilename")&&eq(q,r->source->name))f->extra|=SX_ORIGINAL;
            if((StrStrIW(q,L"setup")||StrStrIW(q,L"installer")||StrStrIW(q,L"安装程序")||
                StrStrIW(q,L"installation wizard"))&&!StrStrIW(q,L"uninstall")&&!StrStrIW(q,L"卸载"))
                f->extra|=SX_SETUP;
            if(StrStrIW(q,L"runtime")||StrStrIW(q,L"run-time"))f->extra|=SX_RUNTIME;
        }
        return;
    }
    for(unsigned j=v.child;j+8<=v.length;){
        unsigned k=le16(p+j);
        if(k<8||k>v.length-j)break;
        origin_properties(r,p+j,k,depth+1);j+=align4(k);
    }
}
static void version_info(SReader *r,const BYTE *p,unsigned len)
{
    VersionNode v;bool seen=false;
    if(!version_node(p,len,&v)||!eq(v.key,L"VS_VERSION_INFO")||v.bytes<52||
       le32(p+v.value)!=0xfeef04bdu||le32(p+v.value+4)!=0x10000u||
       !original_match(p,len,0,r->source->name,&seen)||!seen)return;
    SemFile *m=r->run->out->rows+r->id;
    m->file_ms=le32(p+v.value+8);m->file_ls=le32(p+v.value+12);
    m->versioned=m->file_ms||m->file_ls;
}
static void product_name(SReader *r,const Segment *map,unsigned n,uint32_t rva,uint32_t size,wchar_t label[112])
{
    uint64_t start;
    if(!rva||size<24||!locate(map,n,rva,size,&start))return;
    uint32_t at=0;BYTE page[16+128*8];
    for(unsigned depth=0;depth<3;++depth){
        if(at>size-16||!sem_read(r,start+at,page,16))return;
        unsigned k=(unsigned)le16(page+12)+le16(page+14);
        if(!k||k>128||k*8>size-at-16||!sem_read(r,start+at+16,page,(DWORD)(k*8)))return;
        unsigned j=0;
        if(!depth)while(j<k&&le32(page+j*8)!=16)j++;
        if(j==k)return;
        uint32_t next=le32(page+j*8+4);
        if((next>>31)!=(depth<2?1u:0u))return;
        at=next&0x7fffffffu;
    }
    if(at>size-16||!sem_read(r,start+at,page,16))return;
    uint32_t len=le32(page+4);
    uint64_t pos;
    if(len<64||len>65535||!locate(map,n,le32(page),len,&pos))return;
    BYTE *data=malloc(len);
    if(data&&sem_read(r,pos,data,len)){
        product_text(data,len,0,label);origin_properties(r,data,len,0);version_info(r,data,len);
    }
    free(data);
}
/* NSIS firstheader at the PE overlay. No extraction or execution. Signed
   installers may append an aligned certificate beyond the package. */
static bool installer(SReader *r,uint64_t start,uint64_t certificate)
{
    uint64_t size=r->source->logical_bytes;
    if(start<512||start>=size||size-start<28)return false;
    uint64_t at=(start+511)&~511ull;
    if(at>size||size-at<28)return false;
    BYTE b[28];
    if(!sem_read(r,at,b,sizeof(b))||le32(b)>15||(le32(b)&1u)||le32(b+4)!=0xdeadbeefu||
       memcmp(b+8,"NullsoftInst",12)||le32(b+20)<64||le32(b+20)>(128u<<20)||le32(b+24)<=28)return false;
    uint64_t end=at+le32(b+24);
    return end==size||(certificate&&certificate>=end&&certificate-end<8&&certificate<size);
}
bool sem_pe(SReader *r,const BYTE *h,uint32_t *flags,wchar_t product[112])
{
    uint32_t pe=le32(h+60);
    uint64_t size=r->source->logical_bytes;
    BYTE p[264];Segment map[96];
    if(pe<64||pe>(1u<<20)||!sem_read(r,pe,p,24)||memcmp(p,"PE\0\0",4))return false;
    uint16_t machine=le16(p+4),n=le16(p+6),header=le16(p+20),ch=le16(p+22);
    if(!n||n>96||!machine||!(ch&2)||header<96||header>1024||
       (uint64_t)pe+24+header+40*n>size)return false;
    unsigned want=header>sizeof(p)?(unsigned)sizeof(p):header;
    if(!sem_read(r,pe+24,p,want))return false;
    unsigned magic=le16(p),base=magic==0x20b?112:96;
    if((magic!=0x10b&&magic!=0x20b)||base>want||!le32(p+56)||!le32(p+60)||le32(p+60)>size)return false;
    uint32_t rva=0,bytes=0;
    if(want>=base+24&&le32(p+base-4)>=3){rva=le32(p+base+16);bytes=le32(p+base+20);}
    uint32_t entry=le32(p+16),image_size=le32(p+56);
    unsigned subsystem=le16(p+68);
    bool entry_code=false;
    BYTE sections[40*96];
    if(!sem_read(r,pe+24+header,sections,40*n))return false;
    bool raw=false;uint64_t overlay=le32(p+60);
    for(unsigned i=0;i<n;i++){
        const BYTE *a=sections+i*40;
        map[i]=(Segment){le32(a+12),le32(a+20),le32(a+16)};
        if(!map[i].n)continue;
        if(!map[i].at||(uint64_t)map[i].at+map[i].n>size)return false;
        if(overlay<(uint64_t)map[i].at+map[i].n)overlay=(uint64_t)map[i].at+map[i].n;
        /* Classify a launchable component independently of its product name.
           Check the entry RVA against actual code, never map or call it. */
        uint32_t flags32=le32(a+36);
        if(entry&&entry<image_size&&entry>=map[i].rva&&entry-map[i].rva<map[i].n&&
           entry-map[i].rva<le32(a+8)&&(flags32&0x20000020u)==0x20000020u)entry_code=true;
        raw=true;
    }
    if(!raw)return false;
    *flags|=(ch&0x2000)?SE_BINARY_DLL:SE_BINARY_EXE;
    if(entry_code&&(subsystem==2||subsystem==3)&&
       ((machine==0x014c&&magic==0x10b)||((machine==0x8664||machine==0xaa64)&&magic==0x20b)))
        *flags|=SE_LAYOUT;
    /* A matching .runtimeconfig.json is evidence only next to a managed
       DLL. Check the CLI data directory and physical metadata root without
       loading the DLL or reading any managed method bodies. */
    if((ch&0x2000)&&want>=base+120&&le32(p+base-4)>=15&&le32(p+base+116)>=72){
        BYTE cli[16],metadata[16];uint64_t at;
        if(locate(map,n,le32(p+base+112),72,&at)&&sem_read(r,at,cli,16)&&
           le32(cli)==72&&le16(cli+4)>=2&&le32(cli+12)>=24&&
           locate(map,n,le32(cli+8),le32(cli+12),&at)&&sem_read(r,at,metadata,16)&&
           !memcmp(metadata,"BSJB",4)&&le16(metadata+4)&&le32(metadata+12)&&
           le32(metadata+12)<=le32(cli+12)-20)
            r->run->out->rows[r->id].managed=true;
    }
    product_name(r,map,n,rva,bytes,product);
    if(!(ch&0x2000)&&entry_code&&overlay<size&&size-overlay>4096){
        uint64_t cert=0;
        if(want>=base+40&&le32(p+base-4)>=5&&le32(p+base+36)>=8&&
           (uint64_t)le32(p+base+32)+le32(p+base+36)==size)cert=le32(p+base+32);
        if(overlay!=cert&&installer(r,overlay,cert))r->run->out->rows[r->id].extra|=SX_ARCHIVE|SX_SETUP;
    }
    return true;
}
