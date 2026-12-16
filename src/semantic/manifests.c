#include "private.h"
#include <ctype.h>
#include <shlwapi.h>

static bool safe_string(const wchar_t *s)
{
    if(!*s||wcspbrk(s,L"<>\"|/:\\*?")||eq(s,L".")||eq(s,L".."))return false;
    for(;*s;s++)if(*s<32||(*s>=0x202a&&*s<=0x202e)||(*s>=0x2066&&*s<=0x2069))return false;
    return true;
}
uint32_t sem_product(SRun *s,const wchar_t *name,uint32_t source)
{
    DsvmSemantic *o=s->out;
    size_t len=wcslen(name);
    if(!(source>=0x10000u?sem_clean_title(name):safe_string(name))||len>=SEM_CAP(o->products[0].label))return 0;
    for(size_t i=0;i<o->product_count;i++)
        if(o->products[i].source==source&&eq(name,o->products[i].label))return (uint32_t)(i+1);
    if(o->product_count>=SEM_MAX_PRODUCTS){o->limited=true;return 0;}
    SemProduct *p=ds_grow(o->products,o->product_count,&s->cap,sizeof(SemProduct));
    if(!p){o->error=ERROR_OUTOFMEMORY;return 0;}
    o->products=p;
    SemProduct *m=p+o->product_count++;
    *m=(SemProduct){0};
    memcpy(m->label,name,(len+1)*sizeof(*name));m->source=source;
    return (uint32_t)o->product_count;
}
void sem_claim(SemFile *r,uint32_t id,uint32_t source)
{
    if(!id||r->evidence&(SE_OWNER_CLASH|SE_WEAK_ID|SE_CHANGED))return;
    if((r->evidence&SE_ALIAS)&&!(source==SE_WHEEL&&r->cache_copy))return;
    if(r->member&&r->member!=id){
        r->member=0;r->evidence|=SE_OWNER_CLASH;return;
    }
    r->member=id;r->evidence|=source;
}
static bool prefix(SRun *s,uint32_t i,char *buffer,DWORD cap)
{
    if(i==SEM_NO||!cap||!sf(s,i)->logical_bytes)return false;
    SReader rd;
    if(!sem_open(s,i,&rd))return false;
    DWORD len=sf(s,i)->logical_bytes<cap?(DWORD)sf(s,i)->logical_bytes:cap-1;
    bool ok=sem_read(&rd,0,buffer,len);
    buffer[len]=0;
    return sem_close(&rd)&&ok&&!memchr(buffer,0,len);
}
static bool field(const char *text,const char *key,char *out,size_t cap)
{
    size_t k=strlen(key);
    for(const char *p=text;*p;){
        size_t n=strcspn(p,"\r\n");
        if(!n)return false;
        if(n>k&&!memcmp(p,key,k)){
            p+=k;n-=k;
            while(n&&*p==' '){p++;n--;}
            if(!n||n>=cap)return false;
            memcpy(out,p,n);out[n]=0;return true;
        }
        p+=n;if(*p=='\r')p++;if(*p=='\n')p++;
    }
    return false;
}
/* Accept a single CSV record with two unquoted final columns. Reject multiline
   or escaped filenames and every path that could leave the observed package. */
/* Some repackaged distributions contain CRLF copies of LF modules or
   vice versa. Only a matching declared SHA-256 AND declared size after a
   pure newline conversion may explain the size. Never accept size alone
   for a variant. Content is used as a digest stream only, never as a label. */
static bool b64digest(const BYTE *bytes,size_t n,const char *encoded)
{
    static const char chars[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    BYTE sha[32];if(strlen(encoded)!=43||!sem_digest(bytes,n,sha))return false;
    unsigned bucket=0,len=0,k=0;
    for(unsigned j=0;j<32;j++){
        bucket=(bucket<<8)|sha[j];len+=8;
        while(len>=6){
            len-=6;
            if(chars[(bucket>>len)&63]!=encoded[k++])return false;
        }
    }
    return k==42&&len==4&&chars[(bucket<<2)&63]==encoded[k];
}
static bool normalized_module(SRun *s,uint32_t i,uint64_t expected,const char *digest)
{
    const DsvmFile *f=sf(s,i);
    uint64_t n=f->logical_bytes;
    if(s->opt.mode==SEM_BASIC||!digest||n<8||n>262144||n==expected||!expected||expected>262144||
       (n>expected?n-expected:expected-n)>n/5+2||
       (!eq(f->extension,L"py")&&!eq(f->extension,L"pyi")&&!eq(f->extension,L"pyx")&&
        !eq(f->extension,L"c")&&!eq(f->extension,L"cpp")&&!eq(f->extension,L"h")&&!eq(f->extension,L"pxd")&&
        !eq(f->name,L"METADATA")&&!eq(f->name,L"WHEEL")&&!eq(f->name,L"entry_points.txt")&&
        !eq(f->name,L"top_level.txt"))||
       !StrStrIW(f->path,L"\\site-packages\\")||s->out->wheel_hash_bytes+n>(32ull<<20))return false;
    SReader src;
    if(!sem_open(s,i,&src))return false;
    BYTE *p=malloc((size_t)(n+expected));bool ok=false;
    bool read=p&&sem_read(&src,0,p,(DWORD)n);s->out->wheel_hash_bytes+=n;
    if(sem_close(&src)&&read&&!memchr(p,0,(size_t)n)){
        BYTE *v=p+n;size_t k=0;
        for(size_t j=0;j<n;j++){
            if(n>expected&&p[j]=='\r'&&j+1<n&&p[j+1]=='\n')continue;
            if(n<expected&&p[j]=='\n'&&(!j||p[j-1]!='\r')){
                if(k>=expected)goto done;
                v[k++]='\r';
            }
            if(k>=expected)goto done;
            v[k++]=p[j];
        }
        ok=k==expected&&b64digest(v,k,digest);
    }
done:
    if(p){SecureZeroMemory(p,(size_t)(n+expected));free(p);}
    return ok;
}
static uint32_t record_item(const SRun *s,uint32_t root,char *line,uint64_t *bytes,const char **digest)
{
    char *last=strrchr(line,',');
    if(!last||!last[1])return SEM_NO;
    *last++=0;
    uint64_t size=0;
    for(const char *v=last;*v;v++){
        if(*v<'0'||*v>'9'||size>(UINT64_MAX-(unsigned)(*v-'0'))/10)return SEM_NO;
        size=size*10+(unsigned)(*v-'0');
    }
    *bytes=size;
    char *hash=strrchr(line,',');
    if(!hash)return SEM_NO;
    *hash++=0;
    if(strncmp(hash,"sha256=",7)||strlen(hash)!=50||
       strspn(hash+7,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")!=43)return SEM_NO;
    if(!size&&strcmp(hash+7,"47DEQpj8HBSa-_TImW-5JCeuQeRkm5NMpJWZG3hSuFU"))return SEM_NO;
    *digest=hash+7;
    size_t len=strlen(line);
    if(len>1&&line[0]=='"'&&line[len-1]=='"'){line[len-1]=0;line++;}
    if(!*line||strpbrk(line,"\\:\"")||strlen(line)>1023)return SEM_NO;
    wchar_t path[1024];
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,line,-1,path,SEM_CAP(path)))return SEM_NO;
    wchar_t *part=path;
    for(unsigned depth=0;depth<48;depth++){
        wchar_t *end=wcschr(part,L'/');
        if(end)*end=0;
        if(!safe_string(part))return SEM_NO;
        if(!end)return sem_find(s,root,part);
        /* An installed wheel cannot cross into a nested environment. */
        if(eq(part,L"site-packages")||eq(part,L"dist-packages"))return SEM_NO;
        root=sem_child(s,root,part);if(root==SEM_NO||sem_find(s,root,L"pyvenv.cfg")!=SEM_NO)return SEM_NO;
        part=end+1;
    }
    return SEM_NO;
}
static int verified_bytes(SRun *s,uint32_t i,const char *digest)
{
    const DsvmFile *f=sf(s,i);
    if(s->opt.mode==SEM_BASIC||s->opt.legacy_layers||!digest||!f->logical_bytes||
       f->logical_bytes>131072||f->links!=1||s->out->wheel_hash_bytes>=24u*1024u*1024u||
       s->out->bytes_read+f->logical_bytes>s->opt.max_read_bytes/3||
       !StrStrIW(f->path,L"\\site-packages\\")||sem_skip_row(s,i))return 0;
    SReader rd;if(!sem_open(s,i,&rd))return 0;
    DWORD n=(DWORD)f->logical_bytes;
    BYTE *p=malloc(n);
    bool ok=p&&sem_read(&rd,0,p,n);ok=sem_close(&rd)&&ok;
    int result=ok?(b64digest(p,n,digest)?1:-1):0;
    if(ok)s->out->wheel_hash_bytes+=n;
    if(p){SecureZeroMemory(p,n);free(p);}
    return result;
}
static int row_order(const void *x,const void *y)
{
    uint32_t a=*(const uint32_t *)x,b=*(const uint32_t *)y;
    return (a>b)-(a<b);
}
static void distribution(SRun *s,uint32_t d,uint32_t parent)
{
    uint32_t wheel=sem_find(s,d,L"WHEEL"),meta=sem_find(s,d,L"METADATA"),rec=sem_find(s,d,L"RECORD");
    if(wheel==SEM_NO||meta==SEM_NO||rec==SEM_NO)return;
    char b[2048],name[96],version[72];
    if(!prefix(s,wheel,b,sizeof(b))||strncmp(b,"Wheel-Version: 1.",17))return;
    if(!prefix(s,meta,b,sizeof(b))||strncmp(b,"Metadata-Version: ",18)||
       !field(b,"Name:",name,sizeof(name))||!field(b,"Version:",version,sizeof(version)))return;
    if(strspn(name,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-")!=strlen(name)||
       strspn(version,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.+-!")!=strlen(version))return;
    wchar_t label[112],expected[200];
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name,-1,label,SEM_CAP(label)))return;
    for(char *p=name;*p;p++)if(*p=='-')*p='_';
    char header[200];int nr=snprintf(header,sizeof(header),"%s-%s.dist-info",name,version);
    if(nr<0||nr>=(int)sizeof(header)||!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,header,-1,expected,SEM_CAP(expected))||
       !eq(expected,dname(s,d)))return;
    size_t len;char *record=sem_metadata(s,rec,SEM_META_MAX,&len);
    if(!record)return;
    uint32_t id=sem_product(s,label,SE_WHEEL);
    if(id){
        char self[224];
        int length=snprintf(self,sizeof(self),"%s/RECORD,,",header);
        char *line=record;
        unsigned lines=0,self_seen=0,seen_count=0;bool complete=true,meta_ok=false,wheel_ok=false;
        size_t capacity=len/50+1;if(capacity>60000)capacity=60000;
        uint32_t *seen=s->out->layout_index?malloc(capacity*sizeof(*seen)):NULL;
        while(*line&&lines++<60000){
            if(!(lines%256)&&(!sem_tick(s,SEM_MANIFESTS,d,s->out->dir_count)||!sem_time(s))){complete=false;break;}
            char *end=strpbrk(line,"\r\n");
            if(end)*end=0;
            bool match=length>0&&length<(int)sizeof(self)&&!strcmp(line,self);
            if(match){self_seen++;sem_claim(s->out->rows+rec,id,SE_WHEEL);}
            uint64_t n=0;const char *digest=NULL;uint32_t i=record_item(s,parent,line,&n,&digest);
            if(i!=SEM_NO){
                SemFile *r=&s->out->rows[i];
                if(seen&&seen_count<capacity)seen[seen_count++]=i;
                else complete=false;
                if(i==wheel)wheel_ok=true;
                if(i==meta)meta_ok=true;
                if(n==sf(s,i)->logical_bytes){
                    int verified=verified_bytes(s,i,digest);
                    if(n&&!verified)complete=false;
                    if(verified<0){
                        r->member=0;r->evidence|=SE_OWNER_CLASH;
                        s->out->wheel_digest_mismatch++;complete=false;
                    }else{
                        sem_claim(r,id,SE_WHEEL);
                        if(verified>0&&r->member==id){r->checks|=SV_HASH;s->out->wheel_hash_checked++;}
                    }
                }
                else if(normalized_module(s,i,n,digest)){
                    sem_claim(r,id,SE_WHEEL);
                    if(r->member==id){r->extra|=SX_TEXT;s->out->wheel_equivalent++;}
                }else{r->member=0;r->evidence|=SE_OWNER_CLASH;s->out->wheel_mismatch++;complete=false;}
                if(r->evidence&SE_OWNER_CLASH)complete=false;
            }else if(!match)complete=false;
            if(!end)break;
            line=end+1;
            if(*line=='\n')line++;
        }
        if(complete&&seen&&seen_count>1){
            qsort(seen,seen_count,sizeof(*seen),row_order);
            for(unsigned j=1;j<seen_count;j++)if(seen[j]==seen[j-1]){complete=false;break;}
        }
        free(seen);
        s->out->dirs[d].wheel_complete=complete&&self_seen==1&&lines<=60000&&wheel_ok&&meta_ok;
    }
    SecureZeroMemory(record,len);free(record);
}
/* Recognize only direct AppState fields. Skip unreadable/ambiguous records,
   nested fields and unrelated values. No registry or network lookup. */
typedef struct {const char *p;size_t len;} AcfText;
static void acf_space(const char **cursor)
{
    *cursor+=strspn(*cursor," \t\r\n");
}
static bool acf_string(const char **cursor,AcfText *out)
{
    const char *p=*cursor;
    if(*p!='"')return false;
    out->p=++p;
    while(*p&&*p!='"'){
        if((unsigned char)*p<32)return false;
        if(*p=='\\'){
            p++;
            if(!*p||(unsigned char)*p<32)return false;
        }
        p++;
    }
    if(*p!='"')return false;
    out->len=(size_t)(p-out->p);*cursor=p+1;
    return true;
}
static bool acf_key(AcfText key,const char *word)
{
    return key.len==strlen(word)&&!memcmp(key.p,word,key.len);
}
bool sem_steam_fields(const char *text,char id[16],char dir[512],wchar_t title[112],bool *installed)
{
    const char *p=text;
    if(!strncmp(p,"\357\273\277",3))p+=3;
    AcfText key,val;
    acf_space(&p);
    if(!acf_string(&p,&key)||!acf_key(key,"AppState"))return false;
    acf_space(&p);if(*p!='{')return false;
    p++;unsigned depth=1,used=0;
    while(depth){
        acf_space(&p);
        if(*p=='}'){p++;depth--;continue;}
        if(!acf_string(&p,&key))return false;
        acf_space(&p);
        unsigned tag=depth!=1?0:acf_key(key,"appid")?1:acf_key(key,"installdir")?2:acf_key(key,"name")?4:acf_key(key,"StateFlags")?8:0;
        if(*p=='{'){
            if(tag||depth>=16)return false;
            depth++;p++;continue;
        }
        if(!acf_string(&p,&val)||(tag&used))return false;
        used|=tag;
        if(tag==1||tag==2){
            if(!val.len||val.len>=(tag==1?16u:512u)||memchr(val.p,'\\',val.len))return false;
            char *dest=tag==1?id:dir;
            memcpy(dest,val.p,val.len);dest[val.len]=0;
        }else if(tag==8){
            uint32_t state=0;
            if(!val.len||val.len>9)return false;
            for(size_t j=0;j<val.len;j++){
                if(val.p[j]<'0'||val.p[j]>'9')return false;
                state=10*state+(unsigned)(val.p[j]-'0');
            }
            if(!(state&4u)||(state&1u))return false;
            *installed=true;
        }else if(tag==4&&val.len&&val.len<336&&!memchr(val.p,'\\',val.len)){
            int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,val.p,(int)val.len,title,111);
            if(n<=0)n=0;
            title[n]=0;
            for(int k=0;k<n;k++){
                wchar_t c=title[k];
                if(c<32||(c>=0x7f&&c<=0x9f)||(c>=0x2028&&c<=0x202e)||(c>=0x2066&&c<=0x2069)){
                    title[0]=0;break;
                }
            }
        }
    }
    acf_space(&p);
    return !*p&&(used&3)==3;
}
/* Called only after the whole ACF has passed sem_steam_fields. Limit to
   direct children of AppState.InstalledDepots. Unknown or duplicated
   records cannot grant evidence for a release. No user fields retained. */
uint64_t sem_installed_releases(const SRun *s,const char *text,const char *app)
{
    const SKnowledge *k=s->kb;
    if(!k||!k->versions)return 0;
    uint64_t eligible=0,seen=0,matched=0,active=0;
    for(unsigned n=0;n<k->versions;n++)if(!strcmp(k->releases[n].app,app))eligible|=1ull<<n;
    if(!eligible)return 0;
    const char *p=text;
    if(!strncmp(p,"\357\273\277",3))p+=3;
    AcfText name,val;acf_space(&p);
    if(!acf_string(&p,&name)||!acf_key(name,"AppState"))return 0;
    acf_space(&p);if(*p!='{')return 0;
    p++;unsigned depth=1;bool inside=false,once=false,version=false;
    while(depth){
        acf_space(&p);
        if(*p=='}'){
            if(depth==2)inside=false;
            if(depth==3){active=0;version=false;}
            p++;depth--;continue;
        }
        if(!acf_string(&p,&name))return 0;
        acf_space(&p);
        if(*p=='{'){
            if(depth==1&&acf_key(name,"InstalledDepots")){
                if(once)return 0;
                inside=true;once=true;
            }else if(depth==2&&inside){
                active=0;
                for(unsigned n=0;n<k->versions;n++){
                    if((eligible&(1ull<<n))&&acf_key(name,k->releases[n].depot))active|=1ull<<n;
                }
                if(seen&active)return 0;
                seen|=active;
            }else if(depth==3&&active&&acf_key(name,"manifest"))return 0;
            if(depth>=16)return 0;
            depth++;p++;continue;
        }
        if(!acf_string(&p,&val))return 0;
        if(depth==3&&inside&&active&&acf_key(name,"manifest")){
            if(version)return 0;
            version=true;
            for(unsigned n=0;n<k->versions;n++)
                if((active&(1ull<<n))&&acf_key(val,k->releases[n].revision))matched|=1ull<<n;
        }
    }
    return matched;
}
static bool unsigned_field(AcfText text)
{
    return text.len>0&&text.len<=20&&strspn(text.p,"0123456789")==text.len;
}
/* Cross-check only public installation metadata. No path in the catalogue
   is opened. A pasted ACF alone cannot validate a distribution record. */
bool sem_library_member(const char *text,const wchar_t *root,const wchar_t *label)
{
    if(!text||!root||!label||wcsncmp(label,L"Steam #",7)||wcsncmp(root,L"\\\\?\\",4))return false;
    char app[16]={0};
    if(!WideCharToMultiByte(CP_UTF8,0,label+7,-1,app,sizeof(app),NULL,NULL)||
        !*app||*app=='0'||strspn(app,"0123456789")!=strlen(app))return false;
    const char *p=text;
    if(!strncmp(p,"\357\273\277",3))p+=3;
    AcfText key,val;acf_space(&p);
    if(!acf_string(&p,&key)||!acf_key(key,"libraryfolders"))return false;
    acf_space(&p);if(*p!='{')return false;
    p++;unsigned depth=1,found=0,where=0,apps=0;
    bool path=false,group=false,member=false;
    while(depth){
        acf_space(&p);
        if(*p=='}'){
            if(depth==3)group=false;
            if(depth==2&&path&&member)found++;
            p++;depth--;continue;
        }
        if(!acf_string(&p,&key))return false;
        acf_space(&p);
        if(*p=='{'){
            if(depth==1){
                if(!unsigned_field(key))return false;
                path=group=member=false;where=apps=0;
            }else if(depth==2&&acf_key(key,"apps")){
                if(++apps!=1)return false;
                group=true;
            }else if((depth==2&&acf_key(key,"path"))||group)return false;
            if(depth>=12)return false;
            depth++;p++;continue;
        }
        if(!acf_string(&p,&val))return false;
        if(depth==2&&acf_key(key,"path")){
            if(++where!=1||!val.len||val.len>4095)return false;
            char clean[4096];int n=0;
            for(size_t i=0;i<val.len;i++){
                char c=val.p[i];
                if(c=='\\'&&i+1<val.len&&val.p[i+1]=='\\')i++;
                clean[n++]=c=='/'?'\\':c;
            }
            wchar_t wide[4096];
            int len=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,clean,n,wide,4095);
            if(len<3||wide[1]!=':'||wide[2]!='\\')return false;
            if(wide[len-1]=='\\')len--;
            wide[len]=0;
            size_t k=(size_t)len;
            path=!_wcsnicmp(root+4,wide,k)&&!_wcsnicmp(root+4+k,L"\\steamapps\\common\\",18)&&root[4+k+18]&&
                !wcschr(root+4+k+18,L'\\')&&!wcschr(root+4+k+18,L'/')&&
                wcscmp(root+4+k+18,L".")&&wcscmp(root+4+k+18,L"..");
        }else if(depth==3&&group&&acf_key(key,app)){
            if(member||!unsigned_field(val)||val.p[0]=='0')return false;
            member=true;
        }
    }
    acf_space(&p);return !*p&&found==1;
}
static void steam(SRun *s,uint32_t d)
{
    uint32_t common=sem_child(s,d,L"common");
    if(common==SEM_NO)return;
    for(uint32_t j=s->offset[d];j<s->offset[d+1];j++){
        if(!(j%64)&&(!sem_time(s)||!sem_tick(s,SEM_MANIFESTS,d,s->out->dir_count)))return;
        uint32_t i=s->order[j];const wchar_t *n=sf(s,i)->name;
        if(wcsncmp(n,L"appmanifest_",12)||!suffix(n,L".acf")||wcslen(n)>26||wcslen(n)<17)continue;
        char id[16]={0},dir[512]={0};wchar_t title[112]={0};
        size_t size=0;char *text=sem_metadata(s,i,131072,&size);
        if(!text)continue;
        bool installed=false,match=sem_steam_fields(text,id,dir,title,&installed);
        uint64_t versions=installed&&match?sem_installed_releases(s,text,id):0;
        SecureZeroMemory(text,size);free(text);
        if(!match||strspn(id,"0123456789")!=strlen(id)||strlen(id)>10||*id=='0')continue;
        uint64_t number=0;
        for(const char *key=id;*key;key++)number=number*10+(unsigned)(*key-'0');
        if(number>UINT32_MAX)continue;
        wchar_t target[256],wid[16],expected[40],label[48];
        if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,dir,-1,target,SEM_CAP(target))||
           !safe_string(target)||!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,id,-1,wid,SEM_CAP(wid)))continue;
        swprintf(expected,SEM_CAP(expected),L"appmanifest_%ls.acf",wid);
        if(!eq(expected,n))continue;
        uint32_t root=sem_child(s,common,target);if(root==SEM_NO)continue;
        swprintf(label,SEM_CAP(label),L"Steam #%ls",wid);
        uint32_t app=sem_product(s,label,SE_STEAM);
        if(!app)continue;
        SemProduct *m=s->out->products+app-1;
        if(title[0]&&!m->ambiguous){
            if(m->title[0]&&!eq(m->title,title)){m->title[0]=0;m->ambiguous=true;}
            else memcpy(m->title,title,sizeof(title));
        }
        SemDir *t=&s->out->dirs[root];
        if(installed){t->loc.attributes|=SD_STEAM_LIVE;t->distributions=versions;t->manifest_row=i+1;}
        if(t->context&&t->context!=app){t->context=0;t->flags|=SE_OWNER_CLASH;}
        else if(!(t->flags&SE_OWNER_CLASH)){t->context=app;t->flags|=SE_STEAM;}
    }
}
/* An index may refer to non-numbered shards. For the canonical model-N-of-M
   scheme require one fixed-width, complete, bijective sequence. No arbitrary
   path declared by the index is ever opened. */
static bool sequence(const SRun *s,const uint32_t *ids,unsigned k)
{
    unsigned numbered=0;
    for(unsigned j=0;j<k;j++){
        const wchar_t *n=sf(s,ids[j])->name;
        if(!_wcsnicmp(n,L"model-",6)&&n[6]>='0'&&n[6]<='9'&&StrStrIW(n+6,L"-of-")){
            wchar_t expected[72];
            swprintf(expected,SEM_CAP(expected),L"model-%05u-of-%05u.safetensors",j+1,k);
            if(!eq(n,expected))return false;
            numbered++;
        }
        for(unsigned i=0;i<j;i++)if(ids[i]==ids[j])return false;
    }
    return numbered==0||numbered==k;
}
/* Revisit the complete set after header validation, before scopes, SO and
   candidate hints. If any member failed, withdraw all links in this group. */
void sem_shards_finish(SRun *s)
{
    if(s->opt.legacy_layers)return;
    DsvmSemantic *o=s->out;
    for(uint32_t d=0;d<o->dir_count;d++){
        if(!(d%1024)&&!sem_time(s))return;
        SemDir *t=o->dirs+d;
        if(!t->shard_count)continue;
        uint32_t index=sem_find(s,d,L"model.safetensors.index.json");
        if(index==SEM_NO)continue;
        unsigned count=0;
        for(uint32_t j=s->offset[d];j<s->offset[d+1];j++){
            SemFile *r=o->rows+s->order[j];
            if(r->peer==index+1&&(r->evidence&SE_INDEX)&&!sem_bad(r)&&r->format==SF_TENSOR&&
               (r->evidence&SE_HEADER))count++;
        }
        if(count==t->shard_count&&!sem_bad(o->rows+index)){
            t->shard_table_bound=true;
            continue;
        }
        for(uint32_t j=s->offset[d];j<s->offset[d+1];j++){
            SemFile *r=o->rows+s->order[j];
            if(r->peer==index+1&&(r->evidence&SE_INDEX)){
                r->peer=0;r->evidence&=~SE_INDEX;
            }
        }
        t->shard_count=0;
    }
}
static void model_index(SRun *s,uint32_t d,uint32_t idx)
{
    size_t n;char *data=sem_metadata(s,idx,SEM_META_MAX,&n);
    if(!data)return;
    sqlite3_stmt *q=NULL,*insert=NULL;
    const char *sql="SELECT key,value,type FROM json_each(?1,'$.weight_map') WHERE json_type(?1,'$.weight_map')='object' ORDER BY value,key LIMIT 32769";
    bool ok=sqlite3_exec(s->json,"CREATE TABLE IF NOT EXISTS coordinates(i INTEGER,k TEXT,PRIMARY KEY(i,k)) WITHOUT ROWID; SAVEPOINT model",NULL,NULL,NULL)==SQLITE_OK&&
        sqlite3_prepare_v2(s->json,sql,-1,&q,NULL)==SQLITE_OK&&sqlite3_bind_text(q,1,data,(int)n,SQLITE_STATIC)==SQLITE_OK&&
        sqlite3_prepare_v2(s->json,"INSERT INTO coordinates VALUES(?1,?2)",-1,&insert,NULL)==SQLITE_OK;
    uint32_t ids[2048];unsigned k=0,keys=0;
    while(ok){
        int rc=sqlite3_step(q);
        if(rc==SQLITE_DONE)break;
        if(rc!=SQLITE_ROW||++keys>32768||sqlite3_column_type(q,1)!=SQLITE_TEXT||
           sqlite3_column_bytes(q,0)<1||sqlite3_column_bytes(q,0)>1024){ok=false;break;}
        const wchar_t *name=sqlite3_column_text16(q,1);
        if(!name||wcslen(name)>240||wcslen(name)*2!=(size_t)sqlite3_column_bytes16(q,1)||
           !suffix(name,L".safetensors")||!safe_string(name)){ok=false;break;}
        uint32_t i=sem_find(s,d,name);
        if(i==SEM_NO){ok=false;break;}
        if(!k||ids[k-1]!=i){
            if(k>=SEM_CAP(ids)){ok=false;break;}
            ids[k++]=i;
        }
        sqlite3_reset(insert);
        if(sqlite3_bind_int64(insert,1,i)!=SQLITE_OK||sqlite3_bind_value(insert,2,sqlite3_column_value(q,0))!=SQLITE_OK||
           sqlite3_step(insert)!=SQLITE_DONE){ok=false;break;}
    }
    sqlite3_finalize(q);sqlite3_finalize(insert);
    if(ok&&k&&!s->opt.legacy_layers){
        sqlite3_stmt *check=NULL;
        const char *verify="SELECT CASE WHEN json_valid(?1) THEN json_type(?1)='object' "
            "AND (SELECT count(*) FROM json_each(?1) WHERE key='weight_map' COLLATE NOCASE)=1 "
            "AND NOT EXISTS(SELECT key FROM json_each(?1,'$.weight_map') GROUP BY key HAVING count(*)>1) ELSE 0 END";
        ok=sequence(s,ids,k)&&MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,data,(int)n,NULL,0)>0&&
            !strstr(data,"\\u0000")&&sqlite3_prepare_v2(s->json,verify,-1,&check,NULL)==SQLITE_OK&&
            sqlite3_bind_text(check,1,data,(int)n,SQLITE_STATIC)==SQLITE_OK&&
            sqlite3_step(check)==SQLITE_ROW&&sqlite3_column_int(check,0)==1;
        sqlite3_finalize(check);
    }
    if(!ok||!k)sqlite3_exec(s->json,"ROLLBACK TO model",NULL,NULL,NULL);
    if(sqlite3_exec(s->json,"RELEASE model",NULL,NULL,NULL)!=SQLITE_OK)ok=false;
    if(ok&&k)s->out->dirs[d].shard_count=(uint16_t)k;
    if(ok&&k)for(unsigned j=0;j<k;j++){
        SemFile *r=s->out->rows+ids[j];r->peer=idx+1;r->evidence|=SE_INDEX;
    }
    free(data);
}
void sem_manifests(SRun *s)
{
    for(uint32_t d=0;d<s->out->dir_count;d++){
        if(!sem_tick(s,SEM_MANIFESTS,d,s->out->dir_count)||!sem_time(s))break;
        const wchar_t *name=dname(s,d);
        size_t parent=s->a->dirs[d].directory.parent;
        if(parent!=SIZE_MAX&&suffix(name,L".dist-info"))distribution(s,d,(uint32_t)parent);
        if(eq(name,L"steamapps"))steam(s,d);
        if(s->out->dirs[d].direct>=2){
            uint32_t i=sem_find(s,d,L"model.safetensors.index.json");
            if(i!=SEM_NO)model_index(s,d,i);
        }
    }
    /* Only root declarations are attached here. descend() propagates
       the final location after all child overrides and barriers are known. */
}
