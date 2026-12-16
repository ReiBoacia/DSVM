#include "private.h"
/* Only bounded structural data is examined. No decompression or object bodies.
   A disallowed variant is distinct from an observed malformed structure. */
static uint64_t big64(const BYTE *p){return ((uint64_t)be32(p)<<32)|be32(p+4);}
static bool unknown(uint32_t *flags){*flags|=SE_OPAQUE;return false;}
bool sem_unity(const BYTE *h,DWORD n,uint64_t size,bool serialized,uint32_t *flags)
{
    if(serialized){
        if(n<40||h[16]>1||h[17]||h[18]||h[19])return false;
        uint32_t version=be32(h+8);
        if(version<13||version>23)return unknown(flags);
        unsigned start=version>=22?48:20;
        if(n<start+16)return false;
        uint64_t meta=start==48?be32(h+20):be32(h);
        uint64_t declared=start==48?big64(h+24):be32(h+4);
        uint64_t at=start==48?big64(h+32):be32(h+12);
        if(declared!=size||meta<16||meta+start>at||at>declared||at%4)return false;
        unsigned end=start,dots=0;
        while(end<n&&h[end]){
            BYTE c=h[end++];
            if(c=='.')dots++;
            else if((c<'0'||c>'9')&&(c<'a'||c>'z'))return false;
        }
        if(end<start+5||end>start+32||dots<2||h[start]<'0'||h[start]>'9'||
           end+10>n||end+10>start+meta||h[end+5]>1)return false;
        uint32_t types=h[16]?be32(h+end+6):le32(h+end+6);
        if(version==23&&(!types||h[16]||be32(h)||be32(h+4)||be32(h+12)||
                types*23ull+end+10-start+4>meta))return false;
        return types<=100000&&types*4ull<=meta;
    }
    if(n<40||memcmp(h,"UnityFS\0",8))return false;
    uint32_t v=be32(h+8);
    if(v<6||v>9)return unknown(flags);
    unsigned p=12;
    for(unsigned j=0;j<2;j++){
        unsigned start=p;
        while(p<n&&h[p]>=32&&h[p]<=126)p++;
        if(p>=n||h[p]||p==start||p-start>40)return false;
        p++;
    }
    if(p+20>n||size!=big64(h+p))return false;
    uint32_t stored=be32(h+p+8),raw=be32(h+p+12),mode=be32(h+p+16)&63;
    unsigned at=v>=7?(p+35)&~15u:p+20;
    if(mode>3)return unknown(flags);
    return raw>=24&&stored&&size>at&&stored<=size-at&&(mode||stored==raw);
}
bool sem_png_chunks(SReader *r,const BYTE *head,uint32_t *flags)
{
    unsigned depth=head[24],kind=head[25];
    if(depth!=1&&depth!=2&&depth!=4&&depth!=8&&depth!=16)return false;
    if(kind==1||kind==5||(kind!=0&&kind!=3&&depth<8)||(kind==3&&depth==16))return false;
    uint64_t end=r->source->logical_bytes-12,at=33;
    bool palette=false;
    for(unsigned k=0;k<48;k++){
        BYTE chunk[8];
        if(at>end||end-at<12||!sem_read(r,at,chunk,sizeof(chunk)))return false;
        uint32_t n=be32(chunk);
        if(n>0x7fffffffu||n>end-at-12)return false;
        if(!memcmp(chunk+4,"IDAT",4)&&n){
            if(kind==3&&!palette)return false;
            if(r->run->out->rows[r->id].hint==SF_JPEG&&!r->run->opt.legacy_layers&&n>=6){
                BYTE z[2];
                if(sem_read(r,at+8,z,2)&&(z[0]&15)==8&&(z[0]>>4)<=7&&!(z[1]&32)&&be16(z)%31==0)
                    *flags|=SE_LAYOUT;
            }
            return true;
        }
        if(!memcmp(chunk+4,"IHDR",4)||!memcmp(chunk+4,"IEND",4))return false;
        if(!memcmp(chunk+4,"PLTE",4)){
            if(palette||!n||n>768||n%3)return false;
            palette=true;
        }
        at+=n+12ull;
    }
    return unknown(flags);
}
bool sem_jpeg_markers(SReader *r,uint32_t *flags)
{
    uint64_t end=r->source->logical_bytes-2,at=2;
    bool frame=false,quant=false,huff=false,ordinary=false;
    unsigned channels=0;
    bool cross=r->run->out->rows[r->id].hint==SF_PNG&&!r->run->opt.legacy_layers;
    for(unsigned i=0;i<64;i++){
        BYTE m[10];
        if(at>end||end-at<4||!sem_read(r,at,m,4)||m[0]!=255)return false;
        if(m[1]==255){at++;continue;}
        unsigned n=be16(m+2),id=m[1];
        if(n<2||2ull+n>end-at||id<192||id==216||id==217)return false;
        if(id>=192&&id<=207&&id!=196&&id!=200&&id!=204){
            if(n<11||!sem_read(r,at+4,m+4,6)||!be16(m+5)||!be16(m+7)||!m[9]||n!=8+3u*m[9])return false;
            ordinary=!frame&&m[4]==8&&(id==192||id==193||id==194)&&m[9]<=4;
            frame=true;channels=m[9];
        }
        if(id==219&&n>=67)quant=true;
        if(id==196&&n>=20)huff=true;
        if(id==218){
            if(!frame||n<8||at+n+2>=end)return false;
            if(cross&&ordinary&&huff&&quant&&sem_read(r,at+4,m,1)&&m[0]&&
               m[0]<=channels&&n==6+2u*m[0])*flags|=SE_LAYOUT;
            return true;
        }
        at+=2ull+n;
    }
    return unknown(flags);
}
bool sem_ogg_page(SReader *r,const BYTE *h)
{
    BYTE lacing[255];
    if(h[4]||h[5]>7||!h[26]||!sem_read(r,27,lacing,h[26]))return false;
    uint32_t n=0;
    for(unsigned k=0;k<h[26];k++)n+=lacing[k];
    return n&&27u+h[26]+n<=r->source->logical_bytes;
}
bool sem_gzip(const BYTE *h,DWORD n,uint64_t size,uint32_t *flags)
{
    if(size<20||n<12||h[2]!=8||(h[3]&0xe0))return false;
    unsigned p=10;
    if(h[3]&4){p+=2u+le16(h+p);if(p>=n)return unknown(flags);}
    for(unsigned bit=8;bit<=16;bit*=2){
        if(h[3]&bit){
            while(p<n&&h[p])p++;
            if(p>=n)return unknown(flags);
            p++;
        }
    }
    if(h[3]&2)p+=2;
    if(p+10>size)return false;
    if(p+5>n)return unknown(flags);
    unsigned type=(h[p]>>1)&3;
    if(type==3)return false;
    if(!type)return (unsigned)le16(h+p+1)+le16(h+p+3)==65535&&
        p+5ull+le16(h+p+1)<=size-8;
    return true;
}

static bool space(BYTE x){return x==' '||x=='\t'||x=='\r'||x=='\n'||x==12;}
static bool decimal(BYTE b){return b>='0'&&b<='9';}
bool sem_pdf(SReader *r)
{
    uint64_t file=r->source->logical_bytes;
    BYTE tail[96],xref[96];
    if(file<sizeof(tail)||!sem_read(r,file-sizeof(tail),tail,sizeof(tail)))return false;
    unsigned k=sizeof(tail);
    while(k&&space(tail[k-1]))k--;
    if(k<18||memcmp(tail+k-5,"%%EOF",5))return false;
    k-=5;
    if(!space(tail[k-1]))return false;
    while(k&&space(tail[k-1]))k--;
    unsigned end=k;
    while(k&&decimal(tail[k-1]))k--;
    if(k==end||end-k>20||k<10||!space(tail[k-1]))return false;
    uint64_t at=0;
    for(unsigned j=k;j<end;j++){
        unsigned digit=tail[j]-'0';
        if(at>(file-digit)/10)return false;
        at=at*10+digit;
    }
    while(k&&space(tail[k-1]))k--;
    if(k<9||memcmp(tail+k-9,"startxref",9)||at<9||at>=file-sizeof(tail)+k-9)return false;
    uint64_t room=file-sizeof(tail)+k-9-at;
    unsigned n=room>sizeof(xref)?(unsigned)sizeof(xref):(unsigned)room;
    if(n<16||!sem_read(r,at,xref,n))return false;
    if(!memcmp(xref,"xref",4)&&space(xref[4])){
        unsigned i=5;
        while(i<n&&space(xref[i]))i++;
        if(i>=n||!decimal(xref[i]))return false;
        while(i<n&&decimal(xref[i]))i++;
        if(i>=n||!space(xref[i]))return false;
        while(i<n&&space(xref[i]))i++;
        return i<n&&decimal(xref[i]);
    }
    /* Cross-reference streams have an indirect object header. Restrict
       this variant to a short explicit Type entry, never decode streams. */
    if(!decimal(xref[0]))return false;
    bool obj=false,type=false;
    for(unsigned j=1;j+5<=n;j++){
        if(!memcmp(xref+j," obj",4))obj=true;
        if(obj&&!memcmp(xref+j,"/Type",5)){
            unsigned a=j+5;while(a<n&&space(xref[a]))a++;
            if(a+5<=n&&!memcmp(xref+a,"/XRef",5))type=true;
        }
    }
    return type;
}
bool sem_disk(const BYTE *h,DWORD n,uint64_t file,uint32_t *flags)
{
    if(n<79||file<1024||file%512||le32(h+4)<1||le32(h+4)>3||!le64(h+12))return false;
    uint64_t grain=le64(h+20),descriptor=le64(h+28),span=le64(h+36),sectors=file/512;
    uint64_t copy=le64(h+48),directory=le64(h+56),overhead=le64(h+64);
    if(directory==UINT64_MAX)return unknown(flags);
    if(grain<=8||(grain&(grain-1))||!le32(h+44)||directory==0||directory>=sectors||
       overhead<=directory||overhead>sectors||copy>=sectors||descriptor>=sectors||
       (descriptor==0)!=(span==0)||span>sectors-descriptor)return false;
    if((le32(h+8)&1)&&(h[73]!=10||h[74]!=32||h[75]!=13||h[76]!=10))return false;
    return true;
}
bool sem_wave(SReader *r,uint32_t *flags)
{
    BYTE h[24];
    uint64_t at=12,size=r->source->logical_bytes;
    bool fmt=false;
    for(unsigned i=0;i<32;i++){
        if(at>size||size-at<8||!sem_read(r,at,h,8))return false;
        uint32_t n=le32(h+4);
        if(size-at-8<n)return false;
        if(!memcmp(h,"fmt ",4)){
            if(n<16||fmt||!sem_read(r,at+8,h+8,16))return false;
            if(!le16(h+8)||!le16(h+10)||!le32(h+12)||!le16(h+20))return false;
            fmt=true;
        }else if(!memcmp(h,"data",4))return fmt;
        at+=8ull+n+(n&1);
    }
    return unknown(flags);
}
bool sem_gif(SReader *r,const BYTE *h,uint32_t *flags)
{
    uint64_t off=13,end=r->source->logical_bytes-1;
    if(h[10]&128)off+=6u<<(h[10]&7);
    bool sub=false;
    for(unsigned i=0;i<64;i++){
        BYTE b[11];
        if(off>=end||!sem_read(r,off,b,1))return false;
        off++;
        if(sub){
            if(!*b)sub=false;
            off+=*b;continue;
        }
        if(*b==0x21){off++;sub=true;continue;}
        if(*b!=0x2c||end-off<11||!sem_read(r,off,b,9)||!le16(b+4)||!le16(b+6))return false;
        off+=9;
        if(b[8]&128)off+=6u<<(b[8]&7);
        return off+2<=end&&sem_read(r,off,b,2)&&b[0]>=2&&b[0]<=8&&b[1]&&off+2+b[1]<end;
    }
    return unknown(flags);
}
