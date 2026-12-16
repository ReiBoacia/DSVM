#include "private.h"
/* Parse boundaries, not samples. No stream decoding, external references,
   user properties, artwork, codecs or encrypted archive data are accessed. */
typedef struct { uint64_t body,end; BYTE kind[4]; } Box;
static uint64_t be64s(const BYTE *p){return (uint64_t)be32(p)<<32|be32(p+4);}
static bool atom(SReader *rd,uint64_t offset,uint64_t bound,Box *a,unsigned *left)
{
    BYTE h[8];unsigned header=8;
    if(!*left||offset>bound||bound-offset<8||!sem_read(rd,offset,h,8))return false;
    --*left;memcpy(a->kind,h+4,4);
    uint64_t len=be32(h);
    if(len==1){
        if(bound-offset<16||!sem_read(rd,offset+8,h,8))return false;
        len=be64s(h);header=16;
    }else if(!len)len=bound-offset;
    if(len<header||len>bound-offset)return false;
    a->body=offset+header;a->end=offset+len;
    return true;
}
static bool tag(const Box *a,const char *name){return !memcmp(a->kind,name,4);}
static bool tracks(SReader *r,const Box *a,unsigned depth,unsigned *left,unsigned *mask)
{
    bool handler=false,mdhd=false,minf=false,mdia=false,trak=false;
    for(uint64_t pos=a->body;pos<a->end;){
        Box b;
        if(!atom(r,pos,a->end,&b,left))return false;
        pos=b.end;
        if((depth==0&&tag(&b,"trak"))||(depth==1&&tag(&b,"mdia"))){
            if((depth&&mdia)||!tracks(r,&b,depth+1,left,mask))return false;
            if(depth)mdia=true;else trak=true;
        }else if(depth==2&&tag(&b,"hdlr")){
            BYTE h[12];
            if(handler||b.end-b.body<24||!sem_read(r,b.body,h,12)||h[0])return false;
            handler=true;
            if(!memcmp(h+8,"vide",4))*mask|=SX_VIDEO;
            if(!memcmp(h+8,"soun",4))*mask|=SX_AUDIO;
        }else if(depth==2&&tag(&b,"mdhd")&&b.end-b.body>=24)mdhd=true;
        else if(depth==2&&tag(&b,"minf")&&b.end-b.body>=8)minf=true;
    }
    return depth==2?(handler&&mdhd&&minf):depth==1?mdia:trak;
}
static bool brand(const BYTE *p,const char *names)
{
    for(const char *q=names;*q;q+=4)if(!memcmp(p,q,4))return true;
    return false;
}
unsigned sem_iso_media(SReader *r,const BYTE *h,DWORD want,uint32_t *flags)
{
    uint64_t length=r->source->logical_bytes;
    if(length<24||want<12||memcmp(h+4,"ftyp",4))return 0;
    uint32_t ft=be32(h);
    if(ft<16||ft>length-8||(ft&3)||ft>4096)return 0;
    bool avif=brand(h+8,"avifavis"),still=avif||brand(h+8,"mif1msf1heicheixhevcavciheimheis");
    bool movie=brand(h+8,"isomiso2iso3iso4iso5iso6iso7iso8iso9mp41mp42avc1dashM4V M4A M4B M4P qt  MSNVF4V 3gp43gp53gp63gp73g2aavc3");
    SemFile *row=r->run->out->rows+r->id;
    if(still&&ft>=20){
        BYTE brands[128];DWORD sz=ft-16>128?128:ft-16;
        if(sem_read(r,16,brands,sz))for(DWORD k=0;k<sz;k+=4)
            if(brand(brands+k,"avifavis"))avif=true;
    }
    Box moov={0};bool payload=false,meta=false;
    unsigned left=224;uint64_t at=ft;
    for(unsigned n=0;at<length&&n<96;n++){
        Box b;
        if(!atom(r,at,length,&b,&left))return 0;
        at=b.end;
        if(tag(&b,"mdat")&&b.end>b.body)payload=true;
        if(tag(&b,"meta")&&b.end-b.body>=20)meta=true;
        if(tag(&b,"moov")&&b.end-b.body>=8){
            if(moov.end)return 0;
            moov=b;
        }
        if(payload&&(still?meta:moov.end!=0))break;
    }
    if(still&&meta&&payload)return avif?SF_AVIF:SF_HEIF;
    if(!moov.end||!payload){
        if(!movie||(!moov.end&&!payload)||at!=length){*flags|=SE_OPAQUE;return 0;}
        /* A partial container never confirms the presence of a track. */
        *flags|=SE_OPAQUE;return 0;
    }
    unsigned mask=0;
    if(r->run->opt.mode>SEM_BASIC&&tracks(r,&moov,0,&left,&mask)){
        row->extra|=(uint16_t)mask;
        if(mask)*flags|=SE_LAYOUT;
    }
    if(!movie&&!mask){*flags|=SE_OPAQUE;return 0;}
    row->extra|=SX_BMFF;
    return SF_MP4;
}

/* EBML unknown-length is accepted only on Segment. VINT width is always
   limited before a fetch. Seek over payloads, cluster data and text. */
typedef struct {uint32_t id;uint64_t body,end;} Element;
static bool vint(SReader *r,uint64_t *at,uint64_t end,unsigned max,uint64_t *v,bool id)
{
    BYTE b[8];
    if(*at>=end||!sem_read(r,*at,b,1)||!b[0])return false;
    unsigned n=1,bit=128;
    while(bit&&!(b[0]&bit)){n++;bit>>=1;}
    if(n>max||n>end-*at||(n>1&&!sem_read(r,*at+1,b+1,n-1)))return false;
    uint64_t x=id?(unsigned)b[0]:b[0]&(bit-1);
    for(unsigned i=1;i<n;i++)x=(x<<8)|b[i];
    *at+=n;
    *v=!id&&x==((1ull<<(n*7))-1)?UINT64_MAX:x;
    return true;
}
static bool element(SReader *r,uint64_t at,uint64_t end,Element *e,unsigned *left)
{
    uint64_t id,k;
    if(!*left||!vint(r,&at,end,4,&id,true)||!vint(r,&at,end,8,&k,false))return false;
    --*left;
    if(k==UINT64_MAX&&id==0x18538067u)k=end-at;
    if(k>end-at)return false;
    *e=(Element){(uint32_t)id,at,at+k};return true;
}
static bool ebml_tracks(SReader *r,Element tracks_box,unsigned *left,unsigned *mask)
{
    for(uint64_t at=tracks_box.body;at<tracks_box.end;){
        Element track;
        if(!element(r,at,tracks_box.end,&track,left))return false;
        at=track.end;
        if(track.id!=0xae)continue;
        unsigned type=0;bool codec=false,num=false;
        for(uint64_t p=track.body;p<track.end;){
            Element item;
            if(!element(r,p,track.end,&item,left))return false;
            p=item.end;
            if(item.id==0x83){
                BYTE b;
                if(type||p-item.body!=1||!sem_read(r,item.body,&b,1))return false;
                type=b;
            }else if(item.id==0x86&&p-item.body>2)codec=true;
            else if(item.id==0xd7&&p>item.body)num=true;
        }
        if(!num||!type||!codec)return false;
        if(type==1)*mask|=SX_VIDEO;
        if(type==2)*mask|=SX_AUDIO;
    }
    return *mask!=0;
}
static unsigned matroska(SReader *r,uint32_t *flags)
{
    Element a,b;unsigned left=256,fmt=0;
    uint64_t end=r->source->logical_bytes;
    if(!element(r,0,end,&a,&left)||a.id!=0x1a45dfa3||a.end>4096)return 0;
    for(uint64_t at=a.body;at<a.end;){
        if(!element(r,at,a.end,&b,&left))return 0;
        at=b.end;
        if(b.id==0x4282){
            BYTE id[8];
            if(fmt||b.end-b.body>8||!sem_read(r,b.body,id,(DWORD)(b.end-b.body)))return 0;
            if(b.end-b.body==4&&!memcmp(id,"webm",4))fmt=SF_WEBM;
            if(b.end-b.body==8&&!memcmp(id,"matroska",8))fmt=SF_MATROSKA;
        }
    }
    if(!fmt||!element(r,a.end,end,&b,&left)||b.id!=0x18538067||b.end-b.body<20)return 0;
    if(r->run->opt.mode>SEM_BASIC)for(uint64_t at=b.body;at<b.end;){
        Element child;
        if(!element(r,at,b.end,&child,&left)||child.id==0x1f43b675)break;
        at=child.end;
        if(child.id==0x1654ae6b){
            unsigned mask=0;
            if(ebml_tracks(r,child,&left,&mask)){
                r->run->out->rows[r->id].extra|=(uint16_t)mask;
                *flags|=SE_LAYOUT;
            }
            break;
        }
    }
    return fmt;
}
static unsigned audio_frames(SReader *r,bool adts)
{
    BYTE h[10];uint64_t pos=0,end=r->source->logical_bytes;unsigned stream=0;
    if(!sem_read(r,pos,h,10))return 0;
    if(!memcmp(h,"ID3",3)){
        if(h[3]<2||h[3]>4||((h[6]|h[7]|h[8]|h[9])&0x80))return 0;
        pos=10u+(h[3]==4&&(h[5]&16)?10:0)+((uint32_t)h[6]<<21)+((uint32_t)h[7]<<14)+(h[8]<<7)+h[9];
    }
    for(unsigned i=0;i<3;i++){
        if(!sem_read(r,pos,h,7)||h[0]!=255)return 0;
        unsigned len,key;
        if(adts){
            if((h[1]&0xf6)!=0xf0||((h[2]>>2)&15)>12)return 0;
            len=((h[3]&3)<<11)|(h[4]<<3)|(h[5]>>5);key=(h[2]&0xfc)+256;
        }else{
            static const unsigned bit[2][15]={{0,8,16,24,32,40,48,56,64,80,96,112,128,144,160},
                                              {0,32,40,48,56,64,80,96,112,128,160,192,224,256,320}};
            static const unsigned hz[]={44100,48000,32000};
            unsigned v=(h[1]>>3)&3,rate=h[2]>>4,sfIndex=(h[2]>>2)&3;
            if((h[1]&0xe6)!=0xe2||v==1||!rate||rate>=15||sfIndex==3)return 0;
            unsigned sr=hz[sfIndex]>>(v==3?0:v==2?1:2);
            len=(v==3?144000u:72000u)*bit[v==3][rate]/sr+((h[2]>>1)&1);
            key=1+v*4+sfIndex;
        }
        if((stream&&stream!=key)||len<=7||len>end-pos)return 0;
        stream=key;pos+=len;
    }
    return adts?SF_ADTS:SF_MP3;
}
unsigned sem_media_more(SReader *r,const BYTE *h,DWORD want,unsigned expected,uint32_t *flags)
{
    if(want>=8&&be32(h)==0x1a45dfa3)return matroska(r,flags);
    if(expected==SF_MP3||expected==SF_ADTS)return audio_frames(r,expected==SF_ADTS);
    if(want>=11&&!memcmp(h,"FLV\1",4)&&!(h[4]&~5u)&&be32(h+5)==9&&r->source->logical_bytes>24){
        BYTE p[4];if(!sem_read(r,9,p,4)||be32(p))return 0;
        return SF_FLV;
    }
    if(want>=14&&!memcmp(h,"MThd",4)&&be32(h+4)==6&&be16(h+8)<3&&be16(h+10)&&be16(h+12)){
        BYTE p[8];if(!sem_read(r,14,p,8)||memcmp(p,"MTrk",4)||be32(p+4)>r->source->logical_bytes-22)return 0;
        return SF_MIDI;
    }
    if(want>=12&&!memcmp(h,"FORM",4)&&be32(h+4)+8ull==r->source->logical_bytes&&
       (!memcmp(h+8,"AIFF",4)||!memcmp(h+8,"AIFC",4)))return SF_AIFF;
    if(want>=30&&!memcmp(h,"\x30\x26\xb2\x75\x8e\x66\xcf\x11\xa6\xd9\x00\xaa\x00\x62\xce\x6c",16)&&
       le64(h+16)>=30&&le64(h+16)<=r->source->logical_bytes&&le32(h+24)&&h[28]==1&&h[29]==2)return SF_ASF;
    return 0;
}
