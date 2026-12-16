#include "private.h"
#include <bcrypt.h>

static uint32_t crc32_bytes(const BYTE *p,size_t n)
{
    uint32_t v=UINT32_MAX;
    for(size_t i=0;i<n;++i){
        v^=p[i];
        for(unsigned j=0;j<8;j++)v=(v>>1)^((0u-(v&1u))&0xedb88320u);
    }
    return ~v;
}
static bool ends(SReader *r,const char *magic,DWORD k)
{
    BYTE tail[24];
    return k<=sizeof(tail)&&k<=r->source->logical_bytes&&
        sem_read(r,r->source->logical_bytes-k,tail,k)&&!memcmp(tail,magic,k);
}
/* ZIP64 fields are useful only if the single-disk locator, 64-bit quantities
   and all non-sentinel fields in the legacy directory agree. No extraction. */
static bool zip_extra(SReader *r,uint64_t at,unsigned bytes,uint64_t *plain,uint64_t *stored,uint64_t *offset)
{
    bool a=*plain==UINT32_MAX,b=*stored==UINT32_MAX,c=offset&&*offset==UINT32_MAX;
    if(!a&&!b&&!c)return true;
    unsigned need=8u*((unsigned)a+(unsigned)b+(unsigned)c);
    BYTE tag[4],values[24];
    for(unsigned i=0;i<16&&bytes>=4;i++){
        if(!sem_read(r,at,tag,4))return false;
        unsigned length=le16(tag+2);
        if(length>bytes-4)return false;
        if(le16(tag)==1){
            if(length!=need||!sem_read(r,at+4,values,need))return false;
            unsigned k=0;
            if(a){*plain=le64(values+k);k+=8;}
            if(b){*stored=le64(values+k);k+=8;}
            if(c)*offset=le64(values+k);
            return true;
        }
        bytes-=4+length;at+=4+length;
    }
    return false;
}
static bool zip_member(SReader *r,uint64_t start,uint64_t end,uint64_t *next,uint64_t *bound,uint32_t *flags)
{
    BYTE entry[46],first[30];
    uint64_t at=*next;
    if(at>end||end-at<46||!sem_read(r,at,entry,46)||memcmp(entry,"PK\001\002",4))return false;
    uint64_t head=le32(entry+42),plain=le32(entry+24),stored=le32(entry+20);
    unsigned name=le16(entry+28),extra=le16(entry+30);
    if(!name||46ull+name+extra+le16(entry+32)>end-at||le16(entry+34)||
       !zip_extra(r,at+46+name,extra,&plain,&stored,&head)||head>start-30||head<*bound||
       !sem_read(r,head,first,30)||memcmp(first,"PK\003\004",4)||
       le16(first+26)!=name||le16(first+6)!=le16(entry+8)||le16(first+8)!=le16(entry+10))return false;
    uint64_t data=head+30+name+le16(first+28);
    if(data>start||stored>start-data)return false;
    /* Equal-size duplicate entries can share a CRC. Bind the sampled
       directory entry to its own local header by direct byte comparison.
       No name enters a result, path operation, cache, or learned feature. */
    BYTE a[1024],b[1024];
    if(name>sizeof(a)){*flags|=SE_OPAQUE;return false;}
    bool same=sem_read(r,at+46,a,name)&&sem_read(r,head+30,b,name)&&
              !memchr(a,0,name)&&!memcmp(a,b,name);
    SecureZeroMemory(a,sizeof(a));SecureZeroMemory(b,sizeof(b));
    if(!same)return false;
    *next=at+46+name+extra+le16(entry+32);*bound=data+stored;
    if(le16(first+6)&8)return true;
    uint64_t raw=le32(first+22),local=le32(first+18);
    return le32(first+14)==le32(entry+16)&&zip_extra(r,head+30+name,le16(first+28),&raw,&local,NULL)&&
           local==stored&&raw==plain;
}
static bool zip_file(SReader *r,const BYTE *h,uint64_t n,uint32_t *flags)
{
    BYTE tail[22];bool legacy=false;
    if(n<22||!sem_read(r,n-22,tail,22))return false;
    if(memcmp(tail,"PK\005\006",4)||le16(tail+20)!=0){*flags|=SE_OPAQUE;return false;}
    if(le16(tail+4)||le16(tail+6)||le16(tail+8)!=le16(tail+10))return false;
    uint64_t start=le32(tail+16),size=le32(tail+12),count=le16(tail+10),end=n-22;
    if(!count)return n==22&&!start&&!size;
    if(start==UINT32_MAX||size==UINT32_MAX||count==65535||start+size!=end){
        BYTE loc[20],rec[56];
        if(n<98||!sem_read(r,n-42,loc,20)||memcmp(loc,"PK\006\007",4)||le32(loc+4)||le32(loc+16)!=1)return false;
        uint64_t pos=le64(loc+8);
        if(pos>n-98||pos<30||!sem_read(r,pos,rec,56)||memcmp(rec,"PK\006\006",4)||
           le64(rec+4)!=n-42-pos-12||le32(rec+16)||le32(rec+20)||
           le64(rec+24)!=le64(rec+32))return false;
        if(le64(rec+4)!=44){*flags|=SE_OPAQUE;return false;}
        if((count!=65535&&count!=le64(rec+32))||(size!=UINT32_MAX&&size!=le64(rec+40))||
           (start!=UINT32_MAX&&start!=le64(rec+48)))return false;
        /* A legacy compatibility version is not sufficient for ZIP64.
           Require the offset escape plus two consecutive, independent
           central/local pairs. Report this variant separately for review. */
        legacy=le16(rec+14)<45;
        if(legacy&&(start!=UINT32_MAX||le64(rec+32)<2))return false;
        count=le64(rec+32);size=le64(rec+40);start=le64(rec+48);end=pos;
    }
    if(memcmp(h,"PK\003\004",4)||n<98||!count||count>size/46||start<30||start>end||size!=end-start)return false;
    uint64_t next=start,bound=0;
    if(!zip_member(r,start,end,&next,&bound,flags))return false;
    if(legacy){
        if(!zip_member(r,start,end,&next,&bound,flags))return false;
        *flags|=SE_REVIEW|SE_LAYOUT;
    }
    uint64_t remain=count-(legacy?2:1);
    return remain?remain<=(end-next)/46:next==end;
}

/* ZIP layout, not pickle semantics. Validate offsets, local headers,
   a single prefix, storage numbering and version metadata. No body read. */
static bool torch_table(SReader *r,uint64_t pos,unsigned count,uint64_t bytes,uint32_t *flags)
{
    if(count<3||count>2048||bytes>524288||bytes<46ull*count)return false;
    uint64_t next=pos,bound=0,end=pos+bytes;
    BYTE *dir=malloc((size_t)bytes);
    if(!dir)return false;
    bool ok=sem_read(r,pos,dir,(DWORD)bytes);
    const BYTE *prefix=NULL;unsigned width=0,seen=0;
    BYTE stores[2048]={0};
    for(unsigned j=0;j<count&&ok;j++){
        if(next>end||end-next<46){ok=false;break;}
        const BYTE *ent=dir+(size_t)(next-pos);
        unsigned len=le16(ent+28),extra=le16(ent+30);
        if(memcmp(ent,"PK\001\002",4)||!len||len>256||46ull+len+extra>end-next||le16(ent+10)||
           (le16(ent+8)&~(8u|2048u))||le16(ent+32)||le16(ent+34)||((le32(ent+38)>>16)&0xf000)==0xa000){
            ok=false;break;
        }
        const BYTE *name=ent+46,*slash=memchr(name,'/',len);
        if(!slash||slash==name||slash==name+len-1||memchr(name,0,len)||memchr(name,'\\',len)||memchr(name,':',len)){
            ok=false;break;
        }
        if(!prefix){
            width=(unsigned)(slash-name)+1;prefix=name;
            if((width==2&&*prefix=='.')||(width==3&&!memcmp(prefix,"..",2))){ok=false;break;}
        }
        if((unsigned)(slash-name)+1!=width||memcmp(name,prefix,width)){ok=false;break;}
        unsigned n=len-width;const BYTE *word=name+width;
        uint64_t plain=le32(ent+24),stored=le32(ent+20),head=le32(ent+42);
        if(!zip_extra(r,next+46+len,extra,&plain,&stored,&head)||!plain||stored!=plain){ok=false;break;}
        unsigned bit=0;
        if(n==8&&!memcmp(word,"data.pkl",8)&&plain>=2)bit=1;
        else if(n==7&&!memcmp(word,"version",7)&&plain<=16)bit=2;
        else if(n>5&&n<=9&&!memcmp(word,"data/",5)){
            unsigned k=0;
            if(n>6&&word[5]=='0'){ok=false;break;}
            for(unsigned a=5;a<n;a++){
                if(word[a]<'0'||word[a]>'9'){ok=false;break;}
                k=10*k+(unsigned)(word[a]-'0');
            }
            if(!ok||k>=SEM_CAP(stores)||stores[k]){ok=false;break;}
            stores[k]=1;if(!k)bit=4;
        }else if(n==9&&!memcmp(word,"byteorder",9))bit=8;
        else if(n==22&&!memcmp(word,".data/serialization_id",22))bit=16;
        else if(n==15&&!memcmp(word,".format_version",15))bit=32;
        else if(n==18&&!memcmp(word,".storage_alignment",18))bit=64;
        else{ok=false;break;}
        if((seen&bit)||!zip_member(r,pos,end,&next,&bound,flags)){ok=false;break;}
        seen|=bit;
    }
    SecureZeroMemory(dir,(size_t)bytes);free(dir);
    return ok&&next==end&&(seen&7)==7;
}
unsigned sem_torch(SReader *r,const BYTE *h,uint32_t *flags)
{
    BYTE tail[22];uint64_t n=r->source->logical_bytes;
    if(!zip_file(r,h,n,flags)||!sem_read(r,n-22,tail,22))return 0;
    uint64_t count=le16(tail+10),start=le32(tail+16),size=le32(tail+12);
    if(start+size!=n-22||count==65535||start==UINT32_MAX||size==UINT32_MAX){
        BYTE loc[20],rec[56];
        if(n<98||!sem_read(r,n-42,loc,20)||memcmp(loc,"PK\006\007",4)||le64(loc+8)>n-98||
           !sem_read(r,le64(loc+8),rec,56)||memcmp(rec,"PK\006\006",4))return 0;
        count=le64(rec+32);size=le64(rec+40);start=le64(rec+48);
    }
    if(count<=2048&&start<n&&size<=n-start&&torch_table(r,start,(unsigned)count,size,flags))return SF_TORCH;
    return (*flags&SE_OPAQUE)?0:SF_ZIP;
}

/* Inspect only the ZIP directory and three fixed local headers. No part
   data, traversal, relationship resolution, XML, macro, or decompression. */
static unsigned office_kind(SReader *r,uint32_t *flags)
{
    const char *parts[]={"[Content_Types].xml","_rels/.rels","word/document.xml","xl/workbook.xml","ppt/presentation.xml"};
    BYTE end[22];uint64_t n=r->source->logical_bytes;
    if(n<98||!sem_read(r,n-22,end,22))return SF_ZIP;
    unsigned count=le16(end+10);uint32_t size=le32(end+12);
    uint64_t start=le32(end+16);
    if(count<3||count>4096||size>1024*1024||start+size!=n-22||size<46ull*count||start<30)return SF_ZIP;
    BYTE *table=malloc(size);
    if(!table)return SF_ZIP;
    bool ok=sem_read(r,start,table,size);
    unsigned seen=0;uint32_t cursor=0;
    for(unsigned j=0;ok&&j<count;j++){
        if(size-cursor<46){ok=false;break;}
        const BYTE *item=table+cursor;
        unsigned name=le16(item+28),length=46+name+le16(item+30)+le16(item+32);
        if(memcmp(item,"PK\001\002",4)||length>size-cursor||!name||le16(item+34)){ok=false;break;}
        for(unsigned id=0;id<SEM_CAP(parts);id++){
            if(strlen(parts[id])!=name||memcmp(item+46,parts[id],name))continue;
            uint64_t next=start+cursor,bound=0;
            if((seen&(1u<<id))||(le16(item+8)&1)||!le32(item+20)||!le32(item+24)||
               (le16(item+10)!=0&&le16(item+10)!=8)||!zip_member(r,start,n-22,&next,&bound,flags)){ok=false;break;}
            seen|=1u<<id;
        }
        cursor+=length;
    }
    SecureZeroMemory(table,size);free(table);
    if(!ok||cursor!=size||(seen!=7&&seen!=11&&seen!=19))return SF_ZIP;
    *flags|=SE_LAYOUT;
    return seen==7?SF_WORD:seen==11?SF_EXCEL:SF_SLIDES;
}
static uint32_t same_stem(SRun *s,uint32_t i,const wchar_t *ext)
{
    const wchar_t *name=sf(s,i)->name,*dot=wcsrchr(name,L'.');
    wchar_t buf[320];
    if(!dot||dot==name||(size_t)(dot-name)+wcslen(ext)>=SEM_CAP(buf))return SEM_NO;
    size_t len=(size_t)(dot-name);memcpy(buf,name,len*sizeof(wchar_t));
    memcpy(buf+len,ext,(wcslen(ext)+1)*sizeof(wchar_t));
    return sem_find(s,sd(s,i),buf);
}
/* Single-part IoStore only. Validate header layout plus first/last compressed
   block bounds against the adjacent data file. Do not claim content integrity. */
static bool iostore(SReader *r,const BYTE *h,uint32_t *peer)
{
    uint32_t count=le32(h+24),blocks=le32(h+28),span=le32(h+44);
    if(h[16]<1||h[16]>11||le32(h+20)!=144||!count||!blocks||le32(h+32)!=12||
       !span||span>64*1024*1024||(span&(span-1)))return false;
    uint64_t first=144+(uint64_t)count*22;
    if(h[16]>=4)first+=(uint64_t)le32(h+84)*4;
    if(h[16]>=5)first+=(uint64_t)le32(h+96)*4;
    uint64_t total=first+(uint64_t)blocks*12;
    if(total>r->source->logical_bytes)return false;
    if(h[16]>=3&&le32(h+52)!=1)return true;
    uint32_t j=same_stem(r->run,r->id,L".ucas");
    if(j==SEM_NO)return true;
    uint64_t length=sf(r->run,j)->logical_bytes;
    if(!length)return true;
    uint64_t last_end=0;
    for(unsigned sample=0;sample<2;sample++){
        BYTE block[12];uint64_t off=sample?total-12:first;
        if(!sem_read(r,off,block,12))return false;
        uint64_t at=le32(block)|((uint64_t)block[4]<<32);
        uint32_t compressed=le32(block+5)&0xffffffu,plain=le32(block+8)&0xffffffu;
        if(!compressed||!plain||plain>span||block[11]>le32(h+36)||(!block[11]&&compressed!=plain))return false;
        if(at>=length||compressed>length-at)return true;
        if(sample&&blocks>1&&at<last_end)return true;
        last_end=at+compressed;
    }
    if(length-last_end<65536)*peer=j;
    return true;
}
static bool python_code(SReader *r,const BYTE *h,uint32_t *peer)
{
    if(le16(h)<3390||le16(h)>3999||h[2]!=13||h[3]!=10||(le32(h+4)&~3u)||
       (h[16]&127u)!='c')return false;
    uint32_t d=sd(r->run,r->id);
    size_t parent=r->run->a->dirs[d].directory.parent;
    if(parent==SIZE_MAX||!eq(dname(r->run,d),L"__pycache__")||le32(h+4))return true;
    const wchar_t *n=r->source->name,*marker=wcsstr(n,L".cpython-");
    if(!marker||marker<=n||marker-n>250)return true;
    wchar_t name[260];size_t k=(size_t)(marker-n);
    memcpy(name,n,k*2);memcpy(name+k,L".py",8);
    uint32_t src=sem_find(r->run,(uint32_t)parent,name);
    if(src!=SEM_NO){
        const DsvmFile *f=sf(r->run,src);
        uint64_t t=(uint64_t)f->modified.dwLowDateTime|((uint64_t)f->modified.dwHighDateTime<<32);
        t=t/10000000u;
        if(t>=11644473600ull&&t-11644473600ull==le32(h+8)&&f->logical_bytes==le32(h+12))*peer=src;
    }
    return true;
}
/* Only the standard Unreal trailer is used. Do not parse archive payloads,
   encrypted indices, publisher-specific layouts or extraction instructions. */
static bool unreal_pak(SReader *r)
{
    BYTE bytes[230]={0};
    uint64_t size=r->source->logical_bytes;
    if(size<45)return false;
    DWORD n=size>sizeof(bytes)?(DWORD)sizeof(bytes):(DWORD)size;
    if(!sem_read(r,size-n,bytes,n))return false;
    const unsigned ends[]={44,172,204,205,212};
    for(unsigned i=0;i<SEM_CAP(ends);i++){
        unsigned tail=ends[i];if(n<tail)continue;
        const BYTE *p=bytes+n-tail;
        if(le32(p)!=0x5a6f12e1u)continue;
        unsigned v=le32(p+4);
        if(!v||v>13||(v<8&&tail!=44)||(v==8&&tail!=172&&tail!=204)||
           (v==9&&tail!=205)||(v>=10&&tail!=204&&!(v==12&&tail==212)))continue;
        unsigned before=v>=7?17:v>=4?1:0;
        if(n<tail+before||(before&&p[-1]>1)||(v==9&&p[44]>1))continue;
        uint64_t max=size-tail-before,offset=le64(p+8),index=le64(p+16);
        if(index<8||offset>max||index>max-offset)continue;
        unsigned hash=0;
        for(unsigned j=24;j<44;j++)hash|=p[j];
        if(!hash)continue;
        if(tail==212){
            /* A v12 extended trailer is not sufficient by itself. Require
               an independently checked adjacent IoStore pair with this stem.
               No assumptions about its eight extra bytes or pack contents. */
            uint32_t peer=same_stem(r->run,r->id,L".utoc");
            if(peer==SEM_NO)continue;
            const SemFile *toc=r->run->out->rows+peer;
            if(toc->format==SF_UTOC&&toc->peer&&(toc->evidence&SE_INDEX)&&!sem_bad(toc)
               &&!sem_bad(r->run->out->rows+toc->peer-1))return true;
            continue;
        }
        bool ok=true;
        for(unsigned j=44+(v==9?1u:0u);j<tail;j+=32){
            size_t k=0;
            while(k<32&&p[j+k]){
                if(p[j+k]<32||p[j+k]>126)ok=false;
                k++;
            }
            if(k==32)ok=false;
        }
        if(ok)return true;
    }
    return false;
}
static bool bink(const BYTE *h,uint64_t n,DWORD want)
{
    if(want<44||n<52||!h[3]||(uint64_t)le32(h+4)+8!=n)return false;
    bool v1=!memcmp(h,"BIK",3)&&strchr("bfghik",h[3]);
    bool v2=!memcmp(h,"KB2",3)&&strchr("adfghijkn",h[3]);
    if(!v1&&!v2)return false;
    uint32_t frames=le32(h+8),w=le32(h+20),height=le32(h+24),tracks=le32(h+40);
    uint64_t first=44+(uint64_t)tracks*12+(uint64_t)frames*4;
    if((v1&&h[3]=='k')||(v2&&h[3]>='i'))first+=4;
    return frames&&frames<=1000000&&le32(h+12)<=n&&w&&height&&w<=16384&&height<=16384&&
        le32(h+28)&&le32(h+32)&&tracks<=256&&n>first;
}
static bool vpk_header(SReader *r,const BYTE *h,DWORD want)
{
    uint64_t n=r->source->logical_bytes;
    if(want<12||le32(h)!=0x55aa1234u||le32(h+8)<5)return false;
    uint64_t tree=le32(h+8);
    if(le32(h+4)==1){
        if(12+tree>n)return false;
    }else if(le32(h+4)==2){
        if(want<28||le32(h+16)%28||(le32(h+20)!=0&&le32(h+20)!=48))return false;
        uint64_t last=28+tree+le32(h+12)+le32(h+16)+le32(h+20);
        uint32_t trailer=le32(h+24);
        if(last>n||trailer>n-last)return false;
        if(trailer==20){
            /* Source 2 counts the fixed descriptor separately. Read only
               length fields, never a public key or signature. */
            BYTE meta[16];
            if(!sem_read(r,last,meta,16)||le32(meta)!=0x55aa1234u||le32(meta+4)!=1||
               !le32(meta+8)||!le32(meta+12)||le32(meta+8)>65536||le32(meta+12)>65536||
               last+20+le32(meta+8)+le32(meta+12)!=n)return false;
        }else if(last+trailer!=n)return false;
    }else return false;
    BYTE stop;
    uint64_t end=(le32(h+4)==1?12:28)+tree;
    return sem_read(r,end-1,&stop,1)&&!stop;
}
/* This legacy format defines an MD5 checksum of the range table. It
   verifies internal consistency only, never origin or authenticity. */
static bool range_table(SReader *r,uint64_t at,BYTE *map,DWORD n)
{
    BYTE stored[16],got[16];BCRYPT_ALG_HANDLE provider=NULL;BCRYPT_HASH_HANDLE hash=NULL;
    if(!sem_read(r,at+n+16,stored,16)||
       BCryptOpenAlgorithmProvider(&provider,BCRYPT_MD5_ALGORITHM,NULL,0)<0)return false;
    NTSTATUS rc=BCryptCreateHash(provider,&hash,NULL,0,NULL,0,0);
    if(rc>=0)rc=BCryptHashData(hash,map,n,0);
    if(rc>=0)rc=BCryptFinishHash(hash,got,sizeof(got),0);
    if(hash)BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(provider,0);
    return rc>=0&&!memcmp(stored,got,16);
}
typedef struct {uint64_t end;bool invalid;} ArchiveSpan;
/* VPK v2's optional block table is sufficient to bind a sidecar only
   when all indexed ranges abut, start at zero, and cover its exact length.
   We do not read package member names, payloads or compute content hashes. */
static void vpk_members(SRun *s,uint32_t i)
{
    const wchar_t *name=sf(s,i)->name;
    if(!suffix(name,L"_dir.vpk")||wcslen(name)<=8||wcslen(name)>255)return;
    SReader r;
    if(!sem_open(s,i,&r))return;
    BYTE h[28];
    if(!sem_read(&r,0,h,28)||le32(h+4)!=2||!le32(h+16)||le32(h+16)>SEM_META_MAX){
        sem_close(&r);return;
    }
    uint64_t off=28ull+le32(h+8)+le32(h+12);DWORD len=le32(h+16);
    BYTE *map=malloc(len);
    bool read=map&&le32(h+20)==48&&sem_read(&r,off,map,len)&&range_table(&r,off,map,len);
    if(!sem_close(&r)||!read){free(map);return;}
    ArchiveSpan *spans=calloc(4096,sizeof(*spans));if(!spans){free(map);return;}
    bool ok=true;
    for(DWORD k=0;k+28<=len;k+=28){
        const BYTE *entry=map+k;
        uint32_t id=le16(entry),algorithm=le16(entry+2),start=le32(entry+4),bytes=le32(entry+8);
        if(id==0x7fffu||(id==0&&algorithm==0x8000u))continue;
        if(id>=4096||algorithm>1){ok=false;break;}
        unsigned check=0;
        for(unsigned j=12;j<28;j++)check|=entry[j];
        if(!bytes||!check||start!=spans[id].end)spans[id].invalid=true;
        spans[id].end=(uint64_t)start+bytes;
    }
    free(map);
    for(unsigned id=0;ok&&id<4096;id++){
        if(spans[id].invalid||!spans[id].end)continue;
        if(!sem_time(s)||!sem_tick(s,SEM_HEADERS,i,s->out->count))break;
        wchar_t member[272];
        size_t n=wcslen(name)-8;
        memcpy(member,name,n*sizeof(wchar_t));
        if(swprintf(member+n,SEM_CAP(member)-n,L"_%03u.vpk",id)<0)continue;
        uint32_t j=sem_find(s,sd(s,i),member);
        if(j==SEM_NO||j==i||sf(s,j)->logical_bytes!=spans[id].end)continue;
        SemFile *item=s->out->rows+j;
        if(sem_bad(item)||item->format||item->hint!=SF_VPK)continue;
        SReader file;
        if(!sem_open(s,j,&file))continue;
        BYTE head[8]={0};
        bool match=sem_read(&file,0,head,8);
        if(!sem_close(&file)||!match)continue;
        if(!memcmp(head,"MZ",2)||!memcmp(head,"PK\003\004",4)||!memcmp(head,"\211PNG",4)||
           !memcmp(head,"%PDF-",5)||le32(head)==0x55aa1234u)continue;
        item->format=SF_VPK_DATA;item->peer=i+1;item->evidence|=SE_INDEX;
        s->out->rows[i].evidence|=SE_INDEX;
    }
    free(spans);
}
/* A restricted UE4 summary. Inspect only the table count and offsets,
   skipping folder names, custom IDs, exports and object bodies entirely. */
static bool unreal_asset(SReader *r,const BYTE *h,uint64_t length)
{
    if(length<128||le32(h)!=0x9e2a83c1u||le32(h+4)!=0xfffffff9u)return false;
    DWORD v3=le32(h+8),v4=le32(h+12),license=le32(h+16),custom=le32(h+20);
    if(!((!v3&&!v4&&!license)||(v3==864&&v4>=400&&v4<=600&&license<=65535))||custom>256)return false;
    uint64_t at=24ull+20ull*custom;
    BYTE summary[12];
    if(!sem_read(r,at,summary,8))return false;
    uint64_t header=le32(summary);
    DWORD chars=le32(summary+4);
    if(header<96||header>length||header>0x40000000u)return false;
    at+=8;
    unsigned unit=1;
    if(chars>0x7fffffffu){chars=0u-chars;unit=2;}
    if(chars>512)return false;
    at+=chars*unit;
    if(at+24>=header)return false;
    if(chars&&(!sem_read(r,at-unit,summary,unit)||summary[0]||(unit==2&&summary[1])))return false;
    if(!sem_read(r,at,summary,sizeof(summary)))return false;
    DWORD names=le32(summary+4),pos=le32(summary+8);
    return names&&names<=10000000&&pos>at+12&&pos<header&&names<=(header-pos)/4;
}
static unsigned recognize(SReader *r,uint32_t *flags,uint32_t *peer,wchar_t product[112])
{
    BYTE h[144]={0};
    uint64_t n=r->source->logical_bytes;
    unsigned expected=r->run->out->rows[r->id].hint;
    if(expected==SF_MDMP||expected==SF_GVAS){
        if(n<4||!sem_read(r,0,h,4))return 0;
        if(!memcmp(h,"MDMP",4)){
            if(!sem_read(r,4,h+4,28))return 0;
            return sem_minidump(r,h,32,flags)?SF_MDMP:0;
        }
        if(!memcmp(h,"GVAS",4)){
            if(!sem_read(r,4,h+4,22))return 0;
            return sem_gvas(r,h,26,flags)?SF_GVAS:0;
        }
        if(!memcmp(h,"MZ",2)||!memcmp(h,"PK\003\004",4)||!memcmp(h,"\211PNG",4)||
           !memcmp(h,"%PDF",4)||!memcmp(h,"RIFF",4))*flags|=SE_CLASH;
        else *flags|=SE_OPAQUE;
        return 0;
    }
    /* Probe only the declared fixed header for media and opaque assets.
       A mismatched signature can request its own larger structural header. */
    DWORD want=expected==SF_MP4||expected==SF_AVIF||expected==SF_HEIF||expected==SF_FLV?16:
        expected==SF_GIF?13:expected==SF_PNG?33:expected==SF_JPEG?8:expected==SF_WEBP?16:
        expected==SF_TGA?18:expected==SF_TIFF?8:expected==SF_ICO?22:expected==SF_PSD?26:
        expected==SF_RTF?8:expected==SF_PDF?8:expected==SF_BMP?30:
        expected==SF_MATROSKA||expected==SF_WEBM||expected==SF_MP3||expected==SF_ADTS?10:
        expected==SF_WAVE||expected==SF_AIFF||expected==SF_AVI?12:expected==SF_RPF?16:
        expected==SF_FASTFILE?12:expected==SF_UASSET?24:expected==SF_MO||expected==SF_FSB?28:
        expected==SF_PAK?16:
        expected==SF_KAPI?32:expected==SF_BHD?24:expected==SF_DCX?44:expected==SF_OGG?27:expected==SF_MIDI?14:
        expected==SF_UTOC?144:expected==SF_SQLITE?100:expected==SF_VMDK?80:
        expected==SF_UNITY||expected==SF_SERIALIZED?128:
        expected==SF_PYC?17:expected==SF_TENSOR?9:expected==SF_GGUF?24:64;
    if(n<want)want=(DWORD)n;
    if(n<8||!sem_read(r,0,h,want))return 0;
    if(want<64&&(!memcmp(h,"MZ",2)||!memcmp(h,"\211PNG",4)||!memcmp(h,"PK\003\004",4)||
       !memcmp(h,"GIF8",4)||!memcmp(h,"RIFF",4)||!memcmp(h,"ftyp",4)||!memcmp(h+4,"ftyp",4))){
        DWORD need=!memcmp(h,"MZ",2)?64:!memcmp(h,"\211PNG",4)?33:!memcmp(h,"PK",2)?30:
            !memcmp(h,"GIF8",4)?13:16;
        if(need>want&&n>=need){
            if(!sem_read(r,want,h+want,need-want))return 0;
            want=need;
        }
    }
    if(want>=64&&!memcmp(h,"MZ",2))return sem_pe(r,h,flags,product)?SF_PE:0;
    if(n>=45&&want>=33&&!memcmp(h,"\211PNG\r\n\032\n",8)&&be32(h+8)==13&&
       !memcmp(h+12,"IHDR",4)&&be32(h+16)&&be32(h+20)&&h[24]&&h[24]<=16&&h[25]<=6&&
       h[26]==0&&!h[27]&&h[28]<=1&&crc32_bytes(h+12,17)==be32(h+29)&&
       ends(r,"\0\0\0\0IEND\256B\140\202",12)&&sem_png_chunks(r,h,flags))return SF_PNG;
    if(n>=20&&h[0]==255&&h[1]==216&&h[2]==255&&h[3]>=192&&h[3]!=255&&
       be16(h+4)>=2&&be16(h+4)+4u<n&&ends(r,"\377\331",2)&&sem_jpeg_markers(r,flags))return SF_JPEG;
    if(n>=14&&(!memcmp(h,"GIF87a",6)||!memcmp(h,"GIF89a",6))&&le16(h+6)&&le16(h+8)&&ends(r,";",1)&&sem_gif(r,h,flags))return SF_GIF;
    if(n>=54&&!memcmp(h,"BM",2)&&le32(h+2)==n&&le32(h+10)>=26&&le32(h+10)<n&&
       le32(h+14)>=12&&le32(h+18)&&le32(h+22)&&le16(h+26)==1)return SF_BMP;
    if(n>=128&&!memcmp(h,"DDS ",4)&&le32(h+4)==124&&le32(h+12)&&le32(h+16))return SF_DDS;
    if(n>=32&&!memcmp(h,"%PDF-",5)&&(h[5]=='1'||h[5]=='2')&&h[6]=='.'&&h[7]>='0'&&h[7]<='9'){
        if(sem_pdf(r))return SF_PDF;
    }
    if(!memcmp(h,"PK\003\004",4)||!memcmp(h,"PK\005\006",4)){
        if(!zip_file(r,h,n,flags))return 0;
        if(expected==SF_WORD||expected==SF_EXCEL||expected==SF_SLIDES)return office_kind(r,flags);
        return sem_zip_kind(r,h);
    }
    if(n>=32&&want>=32&&!memcmp(h,"7z\274\257\047\034",6)&&crc32_bytes(h+12,20)==le32(h+8)&&
       le64(h+12)<=n-32&&le64(h+20)<=n-32-le64(h+12))return SF_7Z;
    if(n>=20&&h[0]==31&&h[1]==139&&sem_gzip(h,want,n,flags))return SF_GZIP;
    if(n>=20&&!memcmp(h,"Rar!\032\007",6)&&(!h[6]||(h[6]==1&&!h[7])))return SF_RAR;
    if(n>=32&&!memcmp(h,"\xfd" "7zXZ\0",6)&&crc32_bytes(h+6,2)==le32(h+8)&&ends(r,"YZ",2))return SF_XZ;
    if(n>=512&&want>=64&&!memcmp(h,"SQLite format 3\0",16)){
        unsigned page=be16(h+16);if(page==1)page=65536;
        if(page>=512&&page<=65536&&!(page&(page-1))&&!(n%page)&&h[18]>=1&&h[18]<=2&&
           h[19]>=1&&h[19]<=2&&h[21]==64&&h[22]==32&&h[23]==32&&
           (!be32(h+28)||be32(h+24)!=be32(h+92)||be32(h+28)==n/page)&&
           be32(h+44)>=1&&be32(h+44)<=4&&be32(h+56)>=1&&be32(h+56)<=3)return SF_SQLITE;
    }
    if(n>42&&!memcmp(h,"fLaC",4)&&!(h[4]&127)&&!h[5]&&!h[6]&&h[7]==34)return SF_FLAC;
    if(n>=28&&want>=27&&!memcmp(h,"OggS",4)&&sem_ogg_page(r,h))return SF_OGG;
    if(!memcmp(h,"PGZP",4))return sem_pgzp(r,h,want,flags)?SF_PGZP:0;
    if(want>=12&&!memcmp(h,"RIFF",4)&&!memcmp(h+8,"FEV ",4))
        return sem_fev(r,h,want,flags)?SF_FEV:0;
    if(n>=20&&!memcmp(h,"RIFF",4)&&(uint64_t)le32(h+4)+8==n){
        if(!memcmp(h+8,"WAVE",4)&&sem_wave(r,flags))return SF_WAVE;
        if(!memcmp(h+8,"AVI ",4))return SF_AVI;
        if(!memcmp(h+8,"WEBPVP8",7))return SF_WEBP;
    }
    if(n>=24&&!memcmp(h+4,"ftyp",4))return sem_iso_media(r,h,want,flags);
    if(expected==SF_PYC&&n>20&&python_code(r,h,peer))return SF_PYC;
    if(n>=48&&want>=24&&!memcmp(h,"GGUF",4)&&sem_gguf(r,h,flags))return SF_GGUF;
    if(expected==SF_TENSOR&&n>=32&&sem_tensor(r,h,flags))return SF_TENSOR;
    if(want>=144&&!memcmp(h,"-==--==--==--==-",16)&&iostore(r,h,peer))return SF_UTOC;
    if(vpk_header(r,h,want))return SF_VPK;
    unsigned pack=sem_pack_header(r,h,want,expected);
    if(pack)return pack;
    if(expected==SF_UASSET&&want>=24&&unreal_asset(r,h,n))return SF_UASSET;
    /* Fixed public container prefix only. Do not walk blocks, read the
       payload or attribute an engine package to a particular title. */
    if(expected==SF_FASTFILE&&want>=12&&n>=256&&!memcmp(h,"IWffa100",8)&&
       (le32(h+8)==24||le32(h+8)==25))return SF_FASTFILE;
    /* A cache pair is a different structure from a type-3 data package. */
    if(expected==SF_KAPI&&want>=32&&!memcmp(h,"KAPI",4)&&le16(h+4)==3&&
       le16(h+6)==23&&le64(h+16)==1&&le64(h+24)==n){
        if(sem_cache_index(r,peer))return SF_CACHE_INDEX;
        *flags|=SE_OPAQUE;return 0;
    }
    /* Type-3 packages only. No external data or resource body reads. */
    if(expected==SF_KAPI&&want>=32&&n>=4096&&!(n%128)&&!memcmp(h,"KAPI",4)&&
       le16(h+4)==3&&le16(h+6)==23&&le64(h+16)==3&&le64(h+24)==n)return SF_KAPI;
    if(!memcmp(h,"UnityFS\0",8)&&sem_unity(h,want,n,false,flags))return SF_UNITY;
    if(expected==SF_SERIALIZED&&sem_unity(h,want,n,true,flags))return SF_SERIALIZED;
    if(bink(h,n,want))return SF_BINK;
    if(expected==SF_PAK){
        if(unreal_pak(r))return SF_PAK;
        *flags|=SE_OPAQUE;return 0;
    }
    if(n>=512&&!memcmp(h,"KDMV",4)&&sem_disk(h,want,n,flags))return SF_VMDK;
    if(n>=1048576&&!memcmp(h,"vhdxfile",8)){
        BYTE magic[4];
        if((sem_read(r,65536,magic,4)&&!memcmp(magic,"head",4))||
           (sem_read(r,131072,magic,4)&&!memcmp(magic,"head",4)))return SF_VHDX;
    }
    if(n>=32&&!memcmp(h,"BLENDER",7)&&(h[7]=='-'||h[7]=='_')&&(h[8]=='v'||h[8]=='V')&&
       h[9]>='2'&&h[9]<='9'&&h[10]>='0'&&h[10]<='9'&&h[11]>='0'&&h[11]<='9')return SF_BLEND;
    if(n>=48&&want>=17&&!memcmp(h,"BLENDER17-01v",13)&&
       h[13]>='0'&&h[13]<='9'&&h[14]>='0'&&h[14]<='9'&&h[15]>='0'&&h[15]<='9'&&
       h[16]>='0'&&h[16]<='9')return SF_BLEND;
    if(n>=96&&!memcmp(h,"GDPC",4)&&sem_pck(r,flags))return SF_GODOT;
    return sem_extended(r,h,want,expected,flags);
}
typedef struct {uint32_t id,priority;uint64_t size;} Probe;
static int compare_probe(const void *a,const void *b)
{
    const Probe *x=a,*y=b;
    if(x->priority!=y->priority)return x->priority>y->priority?-1:1;
    if(x->size!=y->size)return x->size>y->size?-1:1;
    return (x->id>y->id)-(x->id<y->id);
}
static void check_header(SRun *s,uint32_t i)
{
    SemFile *r=s->out->rows+i;
    SReader rd;
    if(!sem_open(s,i,&rd))return;
    wchar_t product[112]={0};uint32_t bits=0,peer=SEM_NO;
    unsigned fmt=recognize(&rd,&bits,&peer,product);
    if(!sem_close(&rd))return;
    r->evidence|=bits;
    if(!fmt){
        if(!(r->evidence&(SE_LIMIT|SE_DENIED|SE_CHANGED|SE_OPAQUE)))r->evidence|=SE_INVALID;
        return;
    }
    r->format=(uint8_t)fmt;r->evidence|=SE_HEADER;
    const SRule *rule=&s->kb->rules[r->rule-1];
    bool variant=(fmt==SF_CFB&&(r->hint==SF_DOC||r->hint==SF_XLS||r->hint==SF_PPT))||
        (r->hint==SF_BLEND&&(fmt==SF_GZIP||fmt==SF_ZSTD))||
        (r->hint==SF_MATROSKA&&fmt==SF_WEBM);
    if(variant)r->evidence|=SE_REVIEW;
    if((r->hint!=fmt&&!variant&&!(fmt==SF_CHROME_PACK&&r->hint==SF_PAK)&&
        !(fmt==SF_CACHE_INDEX&&r->hint==SF_KAPI))||(rule->kind==SK_LIB&&(bits&SE_BINARY_EXE))||
       (rule->kind==SK_EXE&&(bits&SE_BINARY_DLL))){
        r->evidence|=SE_CLASH;r->candidates=0;return;
    }
    if(product[0]){
        uint32_t id=sem_product(s,product,SE_PE_PRODUCT);
        if(id){
            r->product=id;r->evidence|=SE_PE_PRODUCT;
            /* A resource string is not an installation record. */
        }
    }
    if(fmt==SF_VPK)vpk_members(s,i);
    if(peer==SEM_NO||peer==i)return;
    SemFile *other=&s->out->rows[peer];
    if(other->evidence&(SE_WEAK_ID|SE_ALIAS|SE_CHANGED|SE_OWNER_CLASH))return;
    if(fmt==SF_UTOC&&other->hint==SF_UCAS){
        SReader second;
        if(!sem_open(s,peer,&second))return;
        BYTE h[16]={0};
        bool ok=sem_read(&second,0,h,sizeof(h));
        if(!sem_close(&second)||!ok)return;
        /* A companion with a competing standalone signature cannot be
           evidence for either its index or a neighbouring movie subtree. */
        if(!memcmp(h,"MZ",2)||!memcmp(h,"PK\003\004",4)||!memcmp(h,"PK\005\006",4)||
           !memcmp(h,"\211PNG\r\n\032\n",8)||!memcmp(h,"%PDF-",5)||!memcmp(h,"-==--==--==--==-",16)||
           !memcmp(h,"GGUF",4)||!memcmp(h,"SQLite format 3\0",16)||!memcmp(h,"vhdxfile",8)){
            r->evidence|=SE_CLASH;other->evidence|=SE_CLASH;
            r->candidates=0;other->candidates=0;return;
        }
        r->evidence|=SE_INDEX;other->evidence|=SE_INDEX;
        other->format=SF_UCAS;
    }else if(fmt==SF_CACHE_INDEX&&eq(sf(s,peer)->extension,L"xpakdata")){
        r->evidence|=SE_INDEX|SE_NEIGHBOR;other->evidence|=SE_INDEX|SE_NEIGHBOR;
    }else if(fmt==SF_PYC){
        r->evidence|=SE_SOURCE;other->evidence|=SE_SOURCE;
    }else return;
    r->peer=peer+1;other->peer=i+1;
}
void sem_headers(SRun *s)
{
    DsvmSemantic *o=s->out;
    if(!sem_tick(s,SEM_HEADERS,0,o->count))return;
    Probe *list=malloc((o->count+1)*sizeof(*list));
    if(!list){o->error=ERROR_OUTOFMEMORY;return;}
    size_t n=0;
    for(uint32_t i=0;i<o->count;i++){
        SemFile *r=o->rows+i;
        /* A cache name is never a second independent probe. Only the installed
           member may open a pinned, complete pair. */
        if(s->review&&!s->review[i])continue;
        if((r->evidence&SE_ALIAS)&&!r->cache_copy)continue;
        /* Text is inspected only by the distribution / bytecode path. */
        if((r->extra&SX_CACHED)||(!r->hint&&(s->opt.legacy_layers||s->opt.mode==SEM_BASIC||!sem_more_candidate(sf(s,i))))||r->hint==SF_PYTHON||r->hint==SF_UCAS||!sf(s,i)->logical_bytes)continue;
        uint32_t priority=(r->hint==SF_UTOC||(r->hint==SF_VPK&&suffix(sf(s,i)->name,L"_dir.vpk"))||(r->evidence&SE_INDEX))?3:
            (r->hint==SF_TENSOR||r->hint==SF_GGUF||r->hint==SF_VMDK||r->hint==SF_VHDX||
             r->hint==SF_MP4||r->hint==SF_MATROSKA||r->hint==SF_WORD||r->hint==SF_EXCEL||
             r->hint==SF_SLIDES||r->hint==SF_GIF||r->hint==SF_PDF||sem_program_target(s,i))?2:1;
        uint64_t size=sf(s,i)->logical_bytes;
        /* Preserve large-file priority. Once the file count fits comfortably
           in the probe budget, visit small siblings in inventory order. */
        if(o->count<=s->opt.max_probes/2&&size<(16ull<<20))size>>=20;
        list[n++]=(Probe){i,priority,size};
    }
    qsort(list,n,sizeof(*list),compare_probe);
    for(size_t j=0;j<n;j++){
        if(!sem_tick(s,SEM_HEADERS,j,n))break;
        if(!sem_time(s)||o->probes>=s->opt.max_probes||o->bytes_read>=s->opt.max_read_bytes){
            o->limited=true;
            for(;j<n;j++)o->rows[list[j].id].evidence|=SE_LIMIT;
            break;
        }
        if(!o->rows[list[j].id].hint)sem_more_container(s,list[j].id);
        else if(o->rows[list[j].id].format!=SF_VPK_DATA)check_header(s,list[j].id);
    }
    free(list);
}

/* The model can request a signature, never a path. This separate probe
   recognizes a limited set of strong structures under generic binary suffixes.
   A genuine signature and a contradictory specific suffix stay in conflict. */
bool sem_supplement(SRun *s,uint32_t i)
{
    SemFile *r=s->out->rows+i;
    const DsvmFile *f=sf(s,i);
    if(s->opt.mode!=SEM_DEEP||s->opt.metadata_only||r->format||r->hint||sem_bad(r)||
       !(eq(f->extension,L"bin")||eq(f->extension,L"pak")||eq(f->extension,L"bundle"))||
       f->logical_bytes<64)return false;
    SReader rd;
    if(!sem_open(s,i,&rd))return false;
    wchar_t product[112]={0};uint32_t bits=0,peer=SEM_NO;
    unsigned fmt=recognize(&rd,&bits,&peer,product);
    if(!sem_close(&rd))return true;
    switch(fmt){
    case SF_PE:case SF_PNG:case SF_ZIP:case SF_PDF:case SF_SQLITE:
    case SF_GGUF:case SF_UNITY:case SF_VPK:case SF_GODOT:
        r->format=(uint8_t)fmt;r->evidence|=SE_HEADER|bits;
        if(!eq(f->extension,L"bin")&&fmt!=SF_UNITY&&fmt!=SF_VPK&&fmt!=SF_GODOT)
            r->evidence|=SE_CLASH;
        break;
    default:break;
    }
    return true;
}


/* A generic binary filename says nothing about the container. Restrict the
   extended check to a few signatures with independent structural checks.
   Never inspect an executable disguised as an application data file. */
unsigned sem_generic_header(SRun *s,uint32_t i)
{
    SemFile *row=s->out->rows+i;const DsvmFile *f=sf(s,i);
    if(f->logical_bytes<16||row->format||row->hint||sem_bad(row))return 0;
    SReader rd;BYTE h[16];
    if(!sem_open(s,i,&rd))return 0;
    bool ok=sem_read(&rd,0,h,sizeof(h));
    uint32_t flags=0,peer=SEM_NO;
    unsigned fmt=0;wchar_t unused[112]={0};
    bool exe=ok&&!memcmp(h,"MZ",2);
    if(ok&&!exe&&(!memcmp(h,"PK\003\004",4)||!memcmp(h,"PK\005\006",4)||
       !memcmp(h,"SQLite format 3\0",16)||!memcmp(h,"\211PNG\r\n\032\n",8)||
       !memcmp(h,"7z\274\257\047\034",6)||!memcmp(h,"UnityFS\0",8)||
       !memcmp(h,"GGUF",4)||!memcmp(h,"GDPC",4)||!memcmp(h,"!<arch>\n",8)||
       !memcmp(h,"FSB5",4)||!memcmp(h,"BIK",3)||!memcmp(h,"KB2",3)||(h[0]==31&&h[1]==139)||
       (h[2]==0xda&&h[3]==0x27&&!memcmp(h+12,"CmnD",4))||
       !memcmp(h,"7FPR",4)||!memcmp(h+4,"ftyp",4)||!memcmp(h,"%PDF-",5)||
       (eq(f->extension,L"obj")&&(le16(h)==0x8664||le16(h)==0x14c||le16(h)==0xaa64)))){
        fmt=recognize(&rd,&flags,&peer,unused);
    }
    SecureZeroMemory(h,sizeof(h));
    if(!sem_close(&rd)||!ok)return 0;
    row->extra|=SX_GENERIC;
    if(exe){row->evidence|=SE_REVIEW|SE_CLASH;row->candidates=0;return 0;}
    if(fmt&&(flags&(SE_CLASH|SE_INVALID|SE_OPAQUE))==0){
        row->format=(BYTE)fmt;row->evidence|=SE_HEADER|flags;
        if(eq(f->extension,L"obj")&&fmt!=SF_COFF)row->evidence|=SE_CLASH;
    }
    return fmt;
}
