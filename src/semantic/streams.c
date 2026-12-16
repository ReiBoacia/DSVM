#include "private.h"
/* Project directory and chunk boundaries only. Do not inspect names, identifiers,
   sample data, compression streams or keys inside any archive. */
bool sem_fev(SReader *r,const BYTE *h,DWORD available,uint32_t *flags)
{
    uint64_t n=r->source->logical_bytes;
    if(available<48||n<92||le32(h+4)+8ull!=n||memcmp(h+8,"FEV FMT ",8)||le32(h+16)!=8||
       memcmp(h+28,"LIST",4)||memcmp(h+36,"PROJ",4))return false;
    uint32_t version=le32(h+20),low=le32(h+24);
    if(!version||!low||low>version)return false;
    if(version<40||version>255){*flags|=SE_OPAQUE;return false;}
    uint64_t end=36ull+le32(h+32);
    if(end>n||end<92||memcmp(h+40,"BNKI",4)||le32(h+44)!=32)return false;
    BYTE b[12];
    if(!sem_read(r,80,b,12)||memcmp(b,"LIST",4)||le32(b+4)<4||88ull+le32(b+4)>end)return false;
    for(unsigned j=8;j<12;j++)if(b[j]<'A'||b[j]>'Z')return false;
    /* Metadata-only projects are valid. Each additional sample chunk must
       have its own bounded frame. Other variants are left unresolved. */
    for(unsigned k=0;end<n&&k<16;k++){
        if(n-end<8||!sem_read(r,end,b,8))return false;
        if(memcmp(b,"SND ",4)){*flags|=SE_OPAQUE;return false;}
        if(le32(b+4)<4||le32(b+4)>n-end-8)return false;
        end+=8ull+le32(b+4);
    }
    if(end!=n){*flags|=SE_OPAQUE;return false;}
    *flags|=SE_LAYOUT;return true;
}
/* PGZP uses 32-bit local offsets relative to 64-bit segment starts.
   Validate the group bounds, first and final segments, and end sentinel.
   Bytes between a segment and the next are never read. Directory indices
   remain in the archive. A sampled table cannot prove payload integrity. */
bool sem_pgzp(SReader *r,const BYTE *h,DWORD available,uint32_t *flags)
{
    if(available<36||memcmp(h,"PGZP",4))return false;
    unsigned v=le32(h+4);
    if((v!=100&&v!=101)||le32(h+20)!=512){*flags|=SE_OPAQUE;return false;}
    uint64_t count=le32(h+12),folders=le32(h+16),parts=le32(h+24),size=r->source->logical_bytes;
    if(le32(h+8)!=32||!count||!folders||folders>count||parts!=(count+511)/512||le32(h+32))return false;
    uint64_t last_folder=32+4*folders;
    uint64_t table=(last_folder+4+7)&~7ull,tail=table+8*parts+12*count;
    if(tail+12>=size)return false;
    BYTE a[32],b[24];
    if(!sem_read(r,last_folder-4,a,8)||le32(a)>count||le32(a+4)!=count)return false;
    if(!sem_read(r,table,a,32))return false;
    uint64_t first=le64(a);
    if(first<tail+12||first-(tail+12)>=4096||(first&3)||first>=size||
       le32(a+8)||!le32(a+12)||le16(a+18)>=folders||!le32(a+20)||le32(a+20)>size-first)return false;
    uint64_t last_pos=table+(parts-1)*(8+512*12);
    if(!sem_read(r,last_pos,a,20)||!sem_read(r,tail-12,b,24))return false;
    uint64_t last=le64(a),limit=le32(b+12);
    if(last<first||(parts>1&&last==first)||last>=size||le32(a+8)||
       !le32(a+12)||le16(a+18)>=folders||!le32(b+4)||le16(b+10)>=folders||
       le32(b)>=limit||limit>size-last||le32(b+16)||le32(b+20))return false;
    uint64_t gap=size-last-limit;
    if(gap&&(gap>=4096||(size&4095)))return false;
    *flags|=SE_LAYOUT;return true;
}
