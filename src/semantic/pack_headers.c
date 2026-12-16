#include "private.h"

/* Validate only fixed headers and table positions. No message, resource
   text, compressed stream, or sound content is decoded by these readers. */
static bool mo_table(SReader *r,const BYTE *h,uint64_t n)
{
    bool little=le32(h)==0x950412deu;
    if(!little&&be32(h)!=0x950412deu)return false;
    uint32_t (*decode)(const BYTE *)=little?le32:be32;
    uint32_t version=decode(h+4),count=decode(h+8),one=decode(h+12),two=decode(h+16);
    uint64_t span=8ull*count,hash=4ull*decode(h+20),start=decode(h+24);
    if(version||!count||count>4000000||one<28||two<one+span||two+span>n||
       (hash&&(start<two+span||start+hash>n)))return false;
    uint64_t floor=hash?start+hash:two+span;
    for(unsigned i=0;i<2;i++){
        BYTE pair[8];
        uint64_t first=0;
        for(unsigned j=0;j<2;j++){
            uint64_t pos=(i?two:one)+(j?span-8:0);
            if(!sem_read(r,pos,pair,8))return false;
            uint64_t off=decode(pair+4),length=decode(pair);
            if(off<floor||off+length>=n||(j&&off<first))return false;
            if(!j)first=off;
        }
    }
    return true;
}
static bool chromium_header(SReader *r,const BYTE *h,uint64_t n)
{
    uint32_t version=le32(h),count,aliases,header;
    if(version==5&&h[4]<=2&&!h[5]&&!h[6]&&!h[7]){
        header=12;count=le16(h+8);aliases=le16(h+10);
    }else if(version==4&&h[8]<=2){
        header=9;count=le32(h+4);aliases=0;
    }else return false;
    /* Each id is a sorted uint16, followed by an absolute uint32 offset.
       The final entry has id zero and points exactly to EOF. */
    if(!count||count>65535||aliases>65535-count||n>UINT32_MAX)return false;
    DWORD index=6u*(count+1)+4u*aliases;
    if(header+index>=n||index>524288u)return false;
    BYTE *table=malloc(index);
    if(!table)return false;
    bool ok=sem_read(r,header,table,index);
    DWORD last=0,pos=header+index;
    for(DWORD i=0;ok&&i<=count;i++){
        const BYTE *entry=table+6u*i;
        DWORD id=le16(entry),offset=le32(entry+2);
        if((i<count&&(id<=last||offset<pos||offset>n||(!i&&offset!=pos)))||
           (i==count&&(id||offset!=n)))ok=false;
        last=id;pos=offset;
    }
    for(DWORD i=0;ok&&i<aliases;i++){
        const BYTE *p=table+6u*(count+1)+4u*i;
        if(le16(p)<=last||le16(p+2)>=count)ok=false;
        last=le16(p);
    }
    SecureZeroMemory(table,index);free(table);
    return ok;
}
/* Structural subset of ICU's little-endian offset TOC (CmnD v1).
   Check every descriptor, including interior ones. Read bounded child headers
   at the start, midpoint and end, never follow item names or load resources. */
static bool data_header(const BYTE *h,uint64_t available)
{
    unsigned n=le16(h);
    return n>=24&&n<=available&&!(n&7u)&&h[2]==0xda&&h[3]==0x27&&
        le16(h+4)>=20&&le16(h+4)<=n-4&&!h[8]&&!h[9]&&h[10]==2;
}
static bool common_data(SReader *r,const BYTE *h,uint64_t n)
{
    uint32_t base=le16(h);
    if(!data_header(h,n)||base>4096||base+20>=n||memcmp(h+12,"CmnD",4)||h[16]!=1)return false;
    BYTE t[12];
    if(!sem_read(r,base,t,12))return false;
    uint32_t count=le32(t),first=le32(t+4),data=le32(t+8);
    if(!count||count>131072||first<4+8u*count||data<=first||data+24ull>n-base)return false;
    BYTE entries[4096];
    uint32_t last_name=0,last_pos=0;
    for(uint32_t start=0;start<count;){
        DWORD k=count-start>512?512:count-start;
        if(!sem_read(r,base+4+8u*start,entries,8u*k))return false;
        for(DWORD j=0;j<k;j++){
            uint32_t name=le32(entries+8*j),pos=le32(entries+8*j+4),idx=start+j;
            /* Each embedded name needs a nonempty value and a terminator. */
            if(name+2ull>data||name<last_name+2ull||(pos&7u)||pos+24ull>n-base||
               (idx&&pos<last_pos+24ull))return false;
            if(!idx||idx==count/2||idx+1==count){
                if(!sem_read(r,(uint64_t)base+pos,t,12)||!data_header(t,n-base-pos))return false;
                if(idx+1<count){
                    BYTE next[4];
                    if(!sem_read(r,base+4+8u*(idx+1)+4,next,4)||pos+(uint64_t)le16(t)>le32(next))return false;
                }
            }
            last_name=name;last_pos=pos;
        }
        start+=k;
    }
    return true;
}
/* An exact conventional name only selects the parser. It does not select a
   product, assert there is an installation or permit inspecting other .dat. */
void sem_named_icu(SRun *s,uint32_t i)
{
    SemFile *r=s->out->rows+i;
    const DsvmFile *f=sf(s,i);
    if(r->hint||r->format||sem_bad(r)||f->logical_bytes<64||!eq(f->name,L"icudtl.dat"))return;
    SReader rd;BYTE head[24];
    if(!sem_open(s,i,&rd))return;
    bool valid=sem_read(&rd,0,head,sizeof(head))&&common_data(&rd,head,f->logical_bytes);
    SecureZeroMemory(head,sizeof(head));
    if(!sem_close(&rd)||!valid)return;
    r->format=SF_ICU;r->evidence|=SE_HEADER;
}
static bool soundbank(SReader *r,const BYTE *h,uint64_t n)
{
    if(memcmp(h,"FSB5",4))return false;
    DWORD v=le32(h+4),count=le32(h+8),index=le32(h+12),names=le32(h+16),data=le32(h+20);
    DWORD codec=le32(h+24),header=v?60u:64u;
    if(v>1||!count||count>1000000||index<8u*count||(names&&names<=4u*count)||
       !data||!codec||codec>17||header+(uint64_t)index+names+data!=n)return false;
    BYTE first[8];
    if(!sem_read(r,header,first,8)||!(le32(first+4)>>2))return false;
    if(names&&(!sem_read(r,header+(uint64_t)index,first,4)||le32(first)<4u*count||le32(first)>=names))return false;
    return true;
}
unsigned sem_pack_header(SReader *r,const BYTE *h,DWORD want,unsigned expected)
{
    uint64_t n=r->source->logical_bytes;
    if(expected==SF_PAK&&want>=12&&chromium_header(r,h,n))return SF_CHROME_PACK;
    if(expected==SF_MO&&want>=28&&mo_table(r,h,n))return SF_MO;
    if((!expected||expected==SF_FSB)&&want>=28&&soundbank(r,h,n))return SF_FSB;
    if(!expected&&want>=24&&common_data(r,h,n))return SF_ICU;
    return 0;
}

typedef struct { uint64_t begin,end; } CachePages;
static int page_order(const void *a,const void *b)
{
    const CachePages *x=a,*y=b;
    return x->begin<y->begin?-1:x->begin!=y->begin;
}
/* A type-1 KAPI index has a double-buffered record directory. Only
   interpret the designated active table of v23. The sibling is opened
   for FILE_READ_ATTRIBUTES and never read. No recovery of stale slots. */
bool sem_cache_index(SReader *r,uint32_t *peer)
{
    const DsvmFile *f=r->source;
    const wchar_t *name=f->name;
    SRun *s=r->run;
    uint32_t d=sd(s,r->id);
    if(!eq(dname(s,d),L"xpak_cache")||_wcsnicmp(name,L"cache_",6)||
       f->logical_bytes<65536||f->logical_bytes>4u*1024u*1024u)return false;
    size_t digits=wcsspn(name+6,L"0123456789");
    if(!digits||digits>2||!eq(name+6+digits,L"_2.xpak"))return false;
    wchar_t data[32];
    if(swprintf(data,SEM_CAP(data),L"%lsdata",name)<0)return false;
    uint32_t j=sem_find(s,d,data);
    if(j==SEM_NO||j==r->id||sem_bad(s->out->rows+j)||s->out->rows[j].peer)return false;
    uint64_t size=sf(s,j)->logical_bytes;
    if(size<65536||size>0x100000000ull||size%4096)return false;
    BYTE h[24];
    if(!sem_read(r,1952,h,sizeof(h)))return false;
    uint64_t count=le64(h),offset=le64(h+8),bytes=le64(h+16);
    uint64_t room=(f->logical_bytes-32768)/2;
    if(count<16||count>65536||room%4096||f->logical_bytes!=32768+2*room||
       (offset!=32768&&offset!=32768+room)||bytes!=count*20||bytes>room)return false;
    BYTE *table=malloc((size_t)bytes);
    CachePages *pages=malloc((size_t)count*sizeof(*pages));
    bool good=false;
    if(!table||!pages||!sem_read(r,offset,table,(DWORD)bytes))goto finish;
    uint64_t last=0,covered=0;
    for(DWORD k=0;k<count;k++){
        const BYTE *p=table+k*20;
        uint64_t id=le64(p),start=(uint64_t)le32(p+12)<<7;
        uint64_t length=(le32(p+8)>>1)&0x3fffffffu;
        if(!id||id<=last||!length||start%4096||start>=size||length>size-start)goto finish;
        last=id;
        pages[k].begin=start;pages[k].end=(start+length+4095)&~4095ull;
        covered+=pages[k].end-start;
    }
    qsort(pages,(size_t)count,sizeof(*pages),page_order);
    for(DWORD k=1;k<count;k++)if(pages[k].begin<pages[k-1].end)goto finish;
    if(covered<size-size/10||pages[count-1].end<size-size/100)goto finish;
    SReader sibling;
    if(sem_open_attributes(s,j,&sibling)&&sem_close(&sibling)){
        good=true;*peer=j;
    }
finish:
    if(table){SecureZeroMemory(table,(size_t)bytes);free(table);}
    free(pages);return good;
}
bool sem_cache_pair(const SRun *s,uint32_t i)
{
    const SemFile *r=s->out->rows+i;
    if(!r->peer||r->peer>s->out->count||!(r->evidence&SE_INDEX)||sem_bad(r))return false;
    uint32_t j=r->peer-1;
    const SemFile *other=s->out->rows+j;
    if(i==j||other->peer!=i+1||sem_bad(other)||!(other->evidence&SE_INDEX)||sd(s,i)!=sd(s,j))return false;
    if(!((r->format==SF_CACHE_INDEX&&!other->format&&eq(sf(s,j)->extension,L"xpakdata"))||
         (other->format==SF_CACHE_INDEX&&!r->format&&eq(sf(s,i)->extension,L"xpakdata"))))return false;
    const SemLocation *l=&s->out->dirs[sd(s,i)].loc;
    return l->scope&&l->trust==ST_CHECKED&&(l->group==SG_GAME||l->group==SG_PLATFORM)&&
        !(l->attributes&(SD_MOD|SD_VENDOR|SD_SAVE|SD_EXCLUDE));
}
