#include "private.h"
/* A constrained XML signature for sidecar metadata. No XML library, URI,
   DTD, entity expansion, attribute values or embedded scripts. Require the
   known directory layout and a verified, nonempty ZIP with the same stem
   before opening anything. The signature is not an XML well-formedness test. */
static bool xml_space(BYTE c){return c==' '||c=='\r'||c=='\n'||c=='\t';}
static bool name_token(BYTE c){return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'||c=='-';}
static bool family_match(const BYTE *name,unsigned len)
{
    const char token[]="enginesynth";
    if(len<sizeof(token)-1)return false;
    for(unsigned j=0;j<sizeof(token)-1;j++){
        BYTE c=name[j];
        if(c>='A'&&c<='Z')c+=32;
        if(c!=(BYTE)token[j])return false;
    }
    return true;
}
static bool match_tags(SReader *r,const BYTE *p,DWORD n)
{
    if(n<48||memchr(p,0,n))return false;
    unsigned start=!memcmp(p,"\357\273\277",3)?3:0;
    if(memcmp(p+start,"<?xml ",6))return false;
    unsigned i=start+6;
    while(i<n&&xml_space(p[i]))i++;
    if(i+13>=n||memcmp(p+i,"version=",8)||(p[i+8]!='"'&&p[i+8]!='\'')||
       p[i+12]!=p[i+8]||memcmp(p+i+9,"1.0",3))return false;
    i+=13;
    while(i+1<n&&(p[i]!='?'||p[i+1]!='>')){
        if(p[i]=='<'||p[i]=='>'||p[i]=='&')return false;
        i++;
    }
    if(i+1>=n)return false;
    i+=2;
    while(i<n&&xml_space(p[i]))i++;
    if(i>=n||p[i++]!='<')return false;
    unsigned at=i;
    while(i<n&&name_token(p[i]))i++;
    unsigned len=i-at;
    if(i>=n||len>40||!family_match(p+at,len)||(p[i]!='>'&&!xml_space(p[i])))return false;
    while(i<n&&p[i]!='>'){
        if(p[i]=='<'||p[i]=='&')return false;
        i++;
    }
    if(i>=n||p[i-1]=='/')return false;
    BYTE b[48]={0};
    unsigned tail=len+7;
    uint64_t total=r->source->logical_bytes;
    if(total<=i+tail||!sem_read(r,total-tail,b,tail))return false;
    while(tail&&xml_space(b[tail-1]))tail--;
    bool ok=tail>=len+3&&b[tail-1]=='>'&&b[tail-len-3]=='<'&&b[tail-len-2]=='/'&&
        !memcmp(b+tail-len-1,p+at,len);
    SecureZeroMemory(b,sizeof(b));
    return ok;
}
static uint32_t paired_archive(const SRun *s,uint32_t i)
{
    const wchar_t *name=sf(s,i)->name;
    wchar_t key[260];size_t n=wcslen(name);
    if(n<=4||n>=SEM_CAP(key)||!suffix(name,L".xml"))return SEM_NO;
    memcpy(key,name,(n-4)*sizeof(*key));memcpy(key+n-4,L".zip",5*sizeof(*key));
    uint32_t j=sem_find(s,sd(s,i),key);
    if(j==SEM_NO)return SEM_NO;
    const SemFile *z=s->out->rows+j;
    return z->format==SF_ZIP&&!sem_bad(z)&&sf(s,j)->logical_bytes>=98?j:SEM_NO;
}
void sem_audio_metadata(SRun *s)
{
    DsvmSemantic *o=s->out;
    for(uint32_t d=0;d<o->dir_count;d++){
        if(!(d%512)&&(!sem_tick(s,SEM_HEADERS,o->count,o->count+1)||!sem_time(s)))return;
        if(!eq(dname(s,d),L"EngineSynth"))continue;
        size_t audio=s->a->dirs[d].directory.parent;
        if(audio==SIZE_MAX||!eq(dname(s,(uint32_t)audio),L"Audio"))continue;
        size_t media=s->a->dirs[audio].directory.parent;
        if(media==SIZE_MAX||!eq(dname(s,(uint32_t)media),L"Media"))continue;
        unsigned matches=0;
        for(uint32_t k=s->offset[d];k<s->offset[d+1]&&matches<2;k++){
            uint32_t i=s->order[k];
            if(!sem_bad(o->rows+i)&&paired_archive(s,i)!=SEM_NO)matches++;
        }
        if(matches<2)continue;
        for(uint32_t k=s->offset[d];k<s->offset[d+1];k++){
            if(!(k%32)&&(!sem_tick(s,SEM_HEADERS,o->count,o->count+1)||!sem_time(s)))return;
            uint32_t i=s->order[k];SemFile *row=o->rows+i;
            if(row->format||sem_bad(row)||!row->rule)continue;
            uint32_t j=paired_archive(s,i);
            if(j==SEM_NO)continue;
            SReader file;BYTE h[160];
            if(!sem_open(s,i,&file))continue;
            uint64_t size=sf(s,i)->logical_bytes;
            DWORD amount=(DWORD)(size<sizeof(h)?size:sizeof(h));
            bool match=amount>=48&&sem_read(&file,0,h,amount)&&match_tags(&file,h,amount);
            SecureZeroMemory(h,sizeof(h));
            if(!sem_close(&file)||!match)continue;
            row->format=SF_XML;row->candidates|=SBIT(SEM_ASSETS);
            row->evidence|=SE_HEADER|SE_LAYOUT|SE_NEIGHBOR|SE_PATH;
            row->peer=j+1;
        }
    }
}
