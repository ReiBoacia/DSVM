#include "private.h"
/* Additional fixed format headers. All seeks must fit the pinned object. */
static bool archive_lib(SReader *r)
{
    uint64_t size=r->source->logical_bytes,at=8;
    BYTE header[60];
    for(unsigned member=0;member<2;member++){
        if(!sem_read(r,at,header,60)||header[58]!='\x60'||header[59]!=10)return false;
        if(!header[0]||memchr(header,0,58))return false;
        uint64_t count=0;unsigned p=48;
        for(;p<58&&header[p]>='0'&&header[p]<='9';p++)count=count*10+header[p]-'0';
        if(p==48)return false;
        for(;p<58;p++)if(header[p]!=' ')return false;
        at+=60;if(count>size-at)return false;
        at+=count+(count&1);
        if(at==size)return count!=0;
        if(at>size||size-at<60)return false;
    }
    return true;
}
static bool cfb_name(const BYTE *b,const wchar_t *name)
{
    size_t n=wcslen(name)+1;
    return n<=32&&le16(b+64)==2*n&&!memcmp(b,name,n*2);
}
static unsigned compound(SReader *r,const BYTE *h)
{
    const uint64_t size=r->source->logical_bytes;
    unsigned version=le16(h+26),shift=le16(h+30);
    if(le16(h+28)!=0xfffe||!((version==3&&shift==9)||(version==4&&shift==12))||
       le16(h+32)!=6||!le32(h+44)||le32(h+56)!=4096||size%((uint64_t)1<<shift))return 0;
    uint64_t pos=((uint64_t)le32(h+48)+1)<<shift;
    BYTE page[512];
    if(!sem_read(r,pos,page,sizeof(page))||page[66]!=5||!cfb_name(page,L"Root Entry"))return 0;
    /* Structured storage class identifiers distinguish installer databases.
       A generic compound file under .msi is not proof of installation. */
    static const BYTE tail[]={0,0,0,0,0xc0,0,0,0,0,0,0,0x46};
    if(le32(page+80)==0x000c1084&&!memcmp(page+84,tail,sizeof(tail)))return SF_MSI;
    unsigned fmt=0;
    for(unsigned pos2=128;pos2<512;pos2+=128){
        const BYTE *entry=page+pos2;
        if(entry[66]!=2||!le64(entry+120)||le64(entry+120)>size)continue;
        unsigned t=cfb_name(entry,L"WordDocument")?SF_DOC:
            cfb_name(entry,L"Workbook")||cfb_name(entry,L"Book")?SF_XLS:
            cfb_name(entry,L"PowerPoint Document")?SF_PPT:0;
        if(t&&fmt&&t!=fmt)return SF_CFB;
        if(t)fmt=t;
    }
    return fmt?fmt:SF_CFB;
}
unsigned sem_zip_kind(SReader *r,const BYTE *h)
{
    if(le16(h+6)&9||le16(h+8)||le16(h+26)!=8||le16(h+28)||le32(h+18)!=le32(h+22))return SF_ZIP;
    static const struct {const char *mime;unsigned fmt;} kinds[]={
        {"application/epub+zip",SF_EPUB},
        {"application/vnd.oasis.opendocument.text",SF_ODT},
        {"application/vnd.oasis.opendocument.spreadsheet",SF_ODS},
        {"application/vnd.oasis.opendocument.presentation",SF_ODP}
    };
    BYTE b[80];uint32_t n=le32(h+22);
    if(n>sizeof(b)-8||!sem_read(r,30,b,n+8)||memcmp(b,"mimetype",8))return SF_ZIP;
    for(unsigned i=0;i<SEM_CAP(kinds);i++)if(strlen(kinds[i].mime)==n&&!memcmp(b+8,kinds[i].mime,n))return kinds[i].fmt;
    return SF_ZIP;
}
static bool table_font(SReader *r,const BYTE *h)
{
    uint32_t n=be16(h+4);
    if(!n||n>192||12+16ull*n>r->source->logical_bytes)return false;
    BYTE b[16*192];
    if(!sem_read(r,12,b,n*16))return false;
    unsigned seen=0;
    for(uint32_t i=0;i<n;i++){
        BYTE *p=b+16*i;
        uint64_t off=be32(p+8),size=be32(p+12);
        if(off<12+16*n||off+size>r->source->logical_bytes)return false;
        if(!memcmp(p,"head",4)&&size>=54)seen|=1;
        if(!memcmp(p,"cmap",4)&&size>=4)seen|=2;
        if(!memcmp(p,"maxp",4)&&size>=6)seen|=4;
    }
    return seen==7;
}
static unsigned pict(SReader *r,const BYTE *h,DWORD available,unsigned expected)
{
    uint64_t size=r->source->logical_bytes;
    bool intel=!memcmp(h,"II*\0",4);
    if(intel||!memcmp(h,"MM\0*",4)){
        uint64_t at=intel?le32(h+4):be32(h+4);
        BYTE items[2];
        if(at<8||at%2||!sem_read(r,at,items,2))return 0;
        uint32_t n=intel?le16(items):be16(items);
        return n&&n<4096&&at+6+12ull*n<=size?SF_TIFF:0;
    }
    if(available>=22&&!le16(h)&&(le16(h+2)==1||le16(h+2)==2)&&le16(h+4)&&le16(h+4)<=512){
        uint32_t offset=le32(h+18),bytes=le32(h+14);
        BYTE b[8];
        if(offset>=6+le16(h+4)*16u&&bytes>=12&&offset+(uint64_t)bytes<=size&&
           sem_read(r,offset,b,8)&&(!memcmp(b,"\211PNG\r\n\032\n",8)||le32(b)==40||le32(b)==108||le32(b)==124))return SF_ICO;
    }
    if(available>=26&&!memcmp(h,"8BPS",4)&&(be16(h+4)==1||be16(h+4)==2)&&
       !memcmp(h+6,"\0\0\0\0\0\0",6)&&be16(h+12)&&be16(h+12)<=56&&be32(h+14)&&be32(h+18)&&
       be16(h+22)&&be16(h+22)<=32&&be16(h+24)<=9&&size>=40)return SF_PSD;
    if(expected==SF_TGA&&available>=18&&size>=44&&h[1]<=1&&(h[2]==1||h[2]==2||h[2]==3||
       h[2]==9||h[2]==10||h[2]==11)&&le16(h+12)&&le16(h+14)&&h[16]>=8&&h[16]<=32){
        BYTE b[18];
        if(sem_read(r,size-18,b,18)&&!memcmp(b,"TRUEVISION-XFILE.\0",18))return SF_TGA;
        uint64_t bytes=(uint64_t)le16(h+12)*le16(h+14)*((h[16]+7u)/8);
        if(!h[1]&&(h[2]==2||h[2]==3)&&!(h[16]&7)&&size==18+h[0]+bytes)return SF_TGA;
    }
    return 0;
}
static unsigned disk_extra(SReader *r,const BYTE *h,DWORD want,unsigned expected)
{
    uint64_t n=r->source->logical_bytes;
    if(n>=512&&expected==SF_VHD&&!(n%512)){
        BYTE b[512];
        if(sem_read(r,n-512,b,512)&&!memcmp(b,"conectix",8)&&be32(b+12)==0x10000u&&
           be32(b+60)>=2&&be32(b+60)<=4&&(be32(b+48)||be32(b+52))){
            uint32_t sum=0;
            for(unsigned j=0;j<512;j++)if(j<64||j>=68)sum+=b[j];
            if(~sum==be32(b+64)&&(be32(b+60)!=2||(((uint64_t)be32(b+48)<<32)|be32(b+52))==n-512))return SF_VHD;
        }
    }
    if(expected==SF_VDI&&n>=512){
        BYTE p[32];
        if(sem_read(r,64,p,sizeof(p))&&le32(p)==0xbeda107fu&&le16(p+6)==1&&le32(p+8)>=320&&
           le32(p+8)<=n-72&&le32(p+12)>=1&&le32(p+12)<=4)return SF_VDI;
    }
    if(want>=32&&!memcmp(h,"QFI\xfb",4)&&(be32(h+4)==2||be32(h+4)==3)&&
       be32(h+20)>=9&&be32(h+20)<=21&&(be32(h+24)||be32(h+28))&&n>=(1ull<<be32(h+20)))return SF_QCOW;
    if(expected==SF_ISO&&n>=32768+2048){
        BYTE b[8];if(sem_read(r,32768,b,8)&&b[0]==1&&!memcmp(b+1,"CD001\1",6))return SF_ISO;
    }
    return 0;
}
static unsigned assets(const BYTE *h,DWORD want,unsigned expected,uint64_t n)
{
    if(want>=16&&!memcmp(h,"7FPR",4)&&le32(h+4)&&le32(h+8)&&
       (le32(h+12)==0||le32(h+12)==0x4e45504fu||le32(h+12)==0x0ffffff9u||le32(h+12)==0x0fefffffu)&&
       16+16ull*le32(h+4)+le32(h+8)<=n)return SF_RPF;
    if(expected==SF_BHD&&want>=24&&!memcmp(h,"BHD5",4)&&(h[4]==0||h[4]==255)&&
       h[5]<=1&&!h[6]&&!h[7]&&le32(h+16)&&le32(h+20)>=24&&
       le32(h+20)+8ull*le32(h+16)<=n)return SF_BHD;
    if(expected==SF_DCX&&want>=44&&!memcmp(h,"DCX\0",4)&&!memcmp(h+24,"DCS\0",4)&&
       !memcmp(h+36,"DCP\0",4)&&be32(h+28)&&be32(h+32)&&be32(h+32)<=n-44)return SF_DCX;
    if(want>=20&&!memcmp(h,"glTF",4)&&le32(h+4)==2&&le32(h+8)==n&&le32(h+12)&&
       le32(h+12)<=n-20&&!memcmp(h+16,"JSON",4))return SF_GLTF;
    return 0;
}
/* RFC 8878 frames. Read descriptors and three-byte block headers only.
   Skip payloads, optional checksums and skippable frames by bounded size.
   For raw or RLE-only frames we can verify the full expanded length.
   Compressed block content and checksums are not verified here. */
static bool zstandard_frames(SReader *r,uint32_t *flags)
{
    const uint64_t n=r->source->logical_bytes;
    uint64_t pos=0;unsigned frames=0,blocks=0;bool seen=false;
    while(pos<n){
        BYTE h[16];
        if(++frames>256){*flags|=SE_OPAQUE|SE_REVIEW;return false;}
        if(!sem_read(r,pos,h,4))return false;
        pos+=4;
        uint32_t magic=le32(h);
        if((magic&0xfffffff0u)==0x184d2a50u){
            if(!sem_read(r,pos,h,4))return false;
            pos+=4;
            if(le32(h)>n-pos)return false;
            pos+=le32(h);continue;
        }
        if(magic!=0xfd2fb528u||!sem_read(r,pos,h,1))return false;
        pos++;seen=true;
        unsigned desc=h[0],single=(desc>>5)&1u;
        if(desc&8u)return false;
        unsigned did=desc&3u,dictionary=did?1u<<(did-1u):0u;
        unsigned fcs=desc>>6,len=fcs?1u<<fcs:single;
        unsigned offset=(1u-single)+dictionary;
        if(!sem_read(r,pos,h,offset+len))return false;
        pos+=offset+len;
        uint64_t advertised=len==2?256:0;
        for(unsigned j=0;j<len;j++)advertised+=(uint64_t)h[offset+j]<<(8*j);
        uint64_t window=advertised;
        if(!single){
            uint64_t base=1ull<<(10u+(h[0]>>3));
            window=base+(base/8)*(h[0]&7u);
        }
        uint64_t limit=window<131072?window:131072;
        bool done=false;uint64_t low=0,high=0;
        do{
            if(++blocks>2048){*flags|=SE_OPAQUE|SE_REVIEW;return false;}
            if(!sem_read(r,pos,h,3))return false;
            pos+=3;
            done=(h[0]&1u)!=0;
            unsigned kind=(h[0]>>1)&3u;
            uint32_t count=((uint32_t)le16(h+1)<<5)|(h[0]>>3);
            if(kind==3||count>limit||(kind==2&&count<2))return false;
            uint64_t stored=kind==1?1u:count;
            if(stored>n-pos)return false;
            pos+=stored;
            if(kind==2)high+=limit;
            else{low+=count;high+=count;}
        }while(!done);
        if(len&&(advertised<low||advertised>high))return false;
        if(desc&4u){
            if(n-pos<4)return false;
            pos+=4;
        }
    }
    return seen;
}
static unsigned package(SReader *r,const BYTE *h,DWORD want,unsigned expected)
{
    uint64_t n=r->source->logical_bytes;
    if(want>=36&&!memcmp(h,"MSCF",4)&&!le32(h+4)&&le32(h+8)==n&&le32(h+16)>=36&&le32(h+16)<n&&
       h[24]==3&&h[25]==1&&le16(h+26)&&le16(h+28))return SF_CAB;
    if(want>=12&&!memcmp(h,"BZh",3)&&h[3]>='1'&&h[3]<='9'&&!memcmp(h+4,"1AY&SY",6))return SF_BZIP2;
    if(expected==SF_TAR&&n>=1024&&!(n%512)){
        BYTE b[512];
        if(sem_read(r,0,b,512)&&!memcmp(b+257,"ustar",5)){
            unsigned v=0,sum=0;
            for(unsigned i=148;i<155&&b[i]>='0'&&b[i]<='7';i++)v=v*8+b[i]-'0';
            for(unsigned i=0;i<512;i++)sum+=i>=148&&i<156?32:b[i];
            if(v==sum)return SF_TAR;
        }
    }
    return 0;
}
unsigned sem_extended(SReader *r,const BYTE *h,DWORD want,unsigned expected,uint32_t *flags)
{
    uint64_t n=r->source->logical_bytes;
    if(want<8)return 0;
    if(le32(h)==0xfd2fb528u||(expected==SF_ZSTD&&(le32(h)&0xfffffff0u)==0x184d2a50u))
        return zstandard_frames(r,flags)?SF_ZSTD:0;
    if(!memcmp(h,"!<arch>\n",8))return archive_lib(r)?SF_AR:0;
    if(want>=64&&!memcmp(h,"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1",8))return compound(r,h);
    if(want>=12&&(be32(h)==65536||!memcmp(h,"OTTO",4)||!memcmp(h,"true",4))&&table_font(r,h))return SF_OPENTYPE;
    if(want>=16&&(!memcmp(h,"wOFF",4)||!memcmp(h,"wOF2",4))&&n>=48&&be32(h+8)==n&&be16(h+12)&&
       !be16(h+14)&&be16(h+12)<256)return h[3]=='2'?SF_WOFF2:SF_WOFF;
    if(want>=16&&!memcmp(h,"ttcf",4)&&(be16(h+4)==1||be16(h+4)==2)&&be32(h+8)&&
       be32(h+8)<=256&&be32(h+12)>=12+be32(h+8)*4&&be32(h+12)+12ull<n)return SF_FONTSET;
    if(expected==SF_EOT&&want>=36&&le32(h)==n&&le32(h+4)<n&&le16(h+34)==0x504c)return SF_EOT;
    if(want>=20&&n>=76&&le32(h)==76&&!memcmp(h+4,"\x01\x14\x02\0\0\0\0\0\xc0\0\0\0\0\0\0\x46",16))return SF_LINK;
    if(!memcmp(h,"\0asm\1\0\0\0",8)&&n>8)return SF_WASM;
    if(n>=52&&!memcmp(h,"\x7f" "ELF",4)&&(h[4]==1||h[4]==2)&&(h[5]==1||h[5]==2)&&h[6]==1)return SF_ELF;
    if(want>=44&&!memcmp(h,"Microsoft C/C++ MSF 7.00\r\n\x1a" "DS\0\0\0",32)&&
        le32(h+32)>=512&&le32(h+32)<=65536&&(uint64_t)le32(h+32)*le32(h+40)==n)return SF_PDB;
    if((expected==SF_COFF||eq(r->source->extension,L"obj"))&&want>=20&&
       (le16(h)==0x8664||le16(h)==0x14c||le16(h)==0xaa64)&&le16(h+2)&&le16(h+2)<8192&&!le16(h+16)&&
       20+40ull*le16(h+2)<=n&&le32(h+8)<n&&le32(h+8)+18ull*le32(h+12)<=n)return SF_COFF;
    if(expected==SF_RTF&&want>=7&&!memcmp(h,"{\\rtf",5)&&h[5]>='1'&&h[5]<='9'&&n>=12)return SF_RTF;
    unsigned fmt=pict(r,h,want,expected);
    if(!fmt)fmt=assets(h,want,expected,n);
    if(!fmt)fmt=sem_media_more(r,h,want,expected,flags);
    if(!fmt)fmt=package(r,h,want,expected);
    if(!fmt)fmt=disk_extra(r,h,want,expected);
    return fmt;
}
