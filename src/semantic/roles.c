#include "private.h"
/* Restrict dump detection to the 32-byte header and fixed-size stream
   directory. Never open an actual memory stream, module or exception record. */
bool sem_minidump(SReader *r,const BYTE *p,DWORD n,uint32_t *flags)
{
    if(n<32||memcmp(p,"MDMP",4)||le16(p+4)!=42899)return false;
    uint32_t count=le32(p+8),start=le32(p+12);
    uint64_t length=r->source->logical_bytes,end=start+12ull*count;
    if(!count||count>128||start<32||(start&3)||end>length)return false;
    BYTE table[128*12];
    if(!sem_read(r,start,table,12*count))return false;
    unsigned system=0;bool detail=false;
    for(unsigned k=0;k<count;k++){
        const BYTE *q=table+12*k;
        unsigned type=le32(q);
        uint64_t size=le32(q+4),at=le32(q+8);
        if(!type&&!size&&!at)continue;
        if(!size||at<32||at>=length||size>length-at||
           (at<end&&at+size>start))return false;
        if(type==7){
            if(size<56||system)return false;
            system++;
        }else if(((type==3||type==4||type==5)&&size>=4)||(type==6&&size>=168)||
                 (type==9&&size>=16)||(type==15&&size>=8))detail=true;
    }
    if(!system||!detail){*flags|=SE_OPAQUE;return false;}
    *flags|=SE_LAYOUT;return true;
}
/* FString sizes include the terminator. Skip the branch and class names,
   check their bounds and terminators, never read the player's data. */
static bool name_end(SReader *r,uint64_t *pos,uint32_t maxchars,bool empty)
{
    BYTE field[4];
    if(!sem_read(r,*pos,field,4))return false;
    *pos+=4;uint32_t raw=le32(field);
    unsigned width=raw>INT32_MAX?2:1;
    uint32_t chars=width==2?0u-raw:raw;
    if(!chars)return empty;
    if(chars>maxchars||(!empty&&chars<2))return false;
    *pos+=(uint64_t)chars*width;
    return sem_read(r,*pos-width,field,width)&&!field[0]&&(width==1||!field[1]);
}
bool sem_gvas(SReader *r,const BYTE *p,DWORD n,uint32_t *flags)
{
    if(n<24||memcmp(p,"GVAS",4)||!le32(p+8))return false;
    uint32_t v=le32(p+4);
    if(v!=2&&v!=3){*flags|=SE_OPAQUE;return false;}
    uint64_t version=v==2?12:16;
    if(v==3&&(!le32(p+12)||n<26))return false;
    unsigned major=le16(p+version);
    if((major!=4&&major!=5)||le16(p+version+2)>99||le16(p+version+4)>999)return false;
    uint64_t pos=version+10;
    if(!name_end(r,&pos,256,true))return false;
    BYTE q[8];
    if(!sem_read(r,pos,q,8)||le32(q)!=3||le32(q+4)>8192)return false;
    pos+=8ull+20ull*le32(q+4);
    if(!name_end(r,&pos,1024,false)||pos+4>r->source->logical_bytes)return false;
    *flags|=SE_LAYOUT;return true;
}
/* Only runtime deployment metadata next to its checked PE. The SQL result
   is a single Boolean. Never retain values or evaluate runtime options. */
static bool runtime_options(SRun *s,uint32_t index)
{
    size_t length=0;
    char *data=sem_metadata(s,index,16384,&length);
    if(!data)return false;
    bool bom=length>=3&&!memcmp(data,"\357\273\277",3);
    const char *schema=
        "SELECT json_valid(?1) AND json_type(?1)='object' AND "
        "(SELECT count(*) FROM json_each(?1) WHERE key='runtimeOptions')=1 AND "
        "json_type(?1,'$.runtimeOptions')='object' AND "
        "json_type(?1,'$.runtimeOptions.tfm')='text' AND "
        "json_extract(?1,'$.runtimeOptions.tfm') GLOB 'net*[0-9]*' AND "
        "NOT EXISTS(SELECT 1 FROM json_each(?1,'$.runtimeOptions') GROUP BY key HAVING count(*)>1) AND "
        "((json_type(?1,'$.runtimeOptions.framework.name')='text' AND "
        "json_extract(?1,'$.runtimeOptions.framework.name') LIKE 'Microsoft.%.App' AND "
        "json_extract(?1,'$.runtimeOptions.framework.version') GLOB '[0-9]*.[0-9]*') OR "
        "(json_type(?1,'$.runtimeOptions.includedFrameworks')='array' AND "
        "json_extract(?1,'$.runtimeOptions.includedFrameworks[0].name') LIKE 'Microsoft.%.App' AND "
        "json_extract(?1,'$.runtimeOptions.includedFrameworks[0].version') GLOB '[0-9]*.[0-9]*'))";
    sqlite3_stmt *st=NULL;
    bool ok=sqlite3_prepare_v2(s->json,schema,-1,&st,NULL)==SQLITE_OK&&
        sqlite3_bind_text(st,1,data+(bom?3:0),-1,SQLITE_STATIC)==SQLITE_OK&&
        sqlite3_step(st)==SQLITE_ROW&&sqlite3_column_int(st,0)==1;
    sqlite3_finalize(st);
    SecureZeroMemory(data,length);free(data);
    return ok;
}
void sem_dotnet(SRun *s)
{
    const wchar_t ending[]=L".runtimeconfig.json";size_t z=SEM_CAP(ending)-1;
    for(uint32_t i=0;i<s->out->count;i++){
        if(!(i%512)&&(!sem_tick(s,SEM_HEADERS,s->out->count,s->out->count+1)||!sem_time(s)))return;
        SemFile *r=s->out->rows+i;
        if(!r->rule||r->format||sem_bad(r)||!eq(sf(s,i)->extension,L"json"))continue;
        const wchar_t *name=sf(s,i)->name;size_t len=wcslen(name);
        if(len<=z||len>255||!suffix(name,ending))continue;
        wchar_t dll[260];
        memcpy(dll,name,(len-z)*sizeof(*dll));
        memcpy(dll+len-z,L".dll",5*sizeof(*dll));
        uint32_t j=sem_find(s,sd(s,i),dll);
        if(j==SEM_NO)continue;
        const SemFile *p=s->out->rows+j;
        if(p->format!=SF_PE||!p->managed||!(p->evidence&SE_BINARY_DLL)||sem_bad(p))continue;
        if(runtime_options(s,i)){
            r->peer=j+1;r->format=SF_RUNTIME_CONFIG;r->evidence|=SE_HEADER|SE_LAYOUT|SE_NEIGHBOR;
        }
    }
}
