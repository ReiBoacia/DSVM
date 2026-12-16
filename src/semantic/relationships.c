#include "relationship.h"
#include <shlwapi.h>
/* Each classification needs evidence for the object. Branches transport
   hypotheses only and boundaries reset state. Never open a path from JSON. */
static bool prefix(const char *a,const char *b){return !strncmp(a,b,strlen(b));}
static bool dll(SRun *s,uint32_t i)
{
    return i!=SEM_NO&&s->out->rows[i].format==SF_PE&&(s->out->rows[i].evidence&SE_BINARY_DLL)&&!sem_bad(s->out->rows+i);
}
static bool pair_at(const SRun *s,uint32_t i)
{
    if(i==SEM_NO)return false;
    const SemFile *r=s->out->rows+i;
    if((r->format!=SF_UTOC&&r->format!=SF_UCAS)||!r->peer||r->peer>s->out->count||sem_bad(r))return false;
    const SemFile *p=s->out->rows+r->peer-1;
    return p->peer==i+1&&p->format==(r->format==SF_UTOC?SF_UCAS:SF_UTOC)&&
           sd(s,i)==sd(s,r->peer-1)&&!sem_bad(p);
}
static bool has_payload(const SRun *s,uint32_t d)
{
    if(d==SEM_NO)return false;
    for(uint32_t j=s->offset[d];j<s->offset[d+1];j++){
        uint32_t i=s->order[j];const SemFile *r=s->out->rows+i;
        if(!sem_bad(r)&&(pair_at(s,i)||r->format==SF_PAK))return true;
    }
    return false;
}
static bool archive_set(const SRun *s,uint32_t d)
{
    uint32_t files=sem_child(s,sem_child(s,d,L"Content"),L"Paks");
    if(files==SEM_NO)return false;
    if(has_payload(s,files))return true;
    for(uint32_t u=s->child[files];u!=SEM_NO;u=s->next[u])
        if((eq(dname(s,u),L"Windows")||eq(dname(s,u),L"WindowsNoEditor")||eq(dname(s,u),L"Win64"))&&has_payload(s,u))return true;
    return false;
}
static bool installed(const SemLocation *l)
{
    return l->scope&&l->trust==ST_CHECKED&&(l->group==SG_GAME||l->group==SG_APP||l->group==SG_PLATFORM)&&
           !(l->attributes&(SD_EXCLUDE|SD_PROTECTED));
}
static bool engine_set(SRun *s,uint32_t d)
{
    if(sem_child(s,d,L"Engine")==SEM_NO)return false;
    for(uint32_t j=s->child[d];j!=SEM_NO;j=s->next[j]){
        if(eq(dname(s,j),L"Engine")||sem_child(s,j,L"Binaries")==SEM_NO)continue;
        if(archive_set(s,j))return true;
    }
    return false;
}
static void unity_set(SRun *s,SBranch *tree,uint32_t d)
{
    uint32_t library=sem_find(s,d,L"UnityPlayer.dll");
    if(!dll(s,library))return;
    uint32_t player=SEM_NO,folder=SEM_NO;
    for(uint32_t j=s->offset[d];j<s->offset[d+1];j++){
        uint32_t i=s->order[j];SemFile *f=s->out->rows+i;
        if(f->format!=SF_PE||!(f->evidence&SE_BINARY_EXE)||sem_bad(f)||!eq(sf(s,i)->extension,L"exe"))continue;
        const wchar_t *name=sf(s,i)->name;
        size_t len=wcslen(name);if(len<=4||len>242)continue;
        wchar_t base[256];memcpy(base,name,(len-4)*sizeof(wchar_t));memcpy(base+len-4,L"_Data",sizeof(L"_Data"));
        uint32_t child=sem_child(s,d,base);
        if(child==SEM_NO||sem_find(s,child,L"globalgamemanagers")==SEM_NO||
           (sem_child(s,child,L"Managed")==SEM_NO&&!dll(s,sem_find(s,d,L"GameAssembly.dll"))))continue;
        if(s->out->dirs[d].loc.scope_root!=s->out->dirs[child].loc.scope_root)return;
        if(player!=SEM_NO)return; /* ambiguous pairs, do not pick a launcher */
        player=i;folder=child;
    }
    if(player==SEM_NO)return;
    s->out->unity_sets++;tree[d].unity_data=folder+1;tree[d].player=player+1;
    s->out->rows[library].checks|=SV_UNITY|SV_PEER;
    s->out->rows[library].artifact=SDETAIL_UNITY_LIB;
    s->out->rows[player].checks|=SV_UNITY|SV_PEER;
}
static bool descriptor(SRun *s,uint32_t i,wchar_t name[112],bool content)
{
    size_t n;name[0]=0;
    char *a=sem_metadata(s,i,256u<<10,&n);if(!a)return false;
    const char *p=a;if(!strncmp(p,"\xef\xbb\xbf",3))p+=3;
    /* No duplicate option may shadow an earlier flag or title. */
    const char *sql="SELECT json_type(?1)='object',json_type(?1,'$.FileVersion')='integer',"
        "json_extract(?1,'$.FileVersion'),json_type(?1,'$.Version')='integer',json_extract(?1,'$.Version'),"
        "json_type(?1,'$.CanContainContent'),json_type(?1,'$.FriendlyName'),json_extract(?1,'$.FriendlyName'),"
        "NOT EXISTS(SELECT 1 FROM json_each(?1) GROUP BY lower(key) HAVING count(*)>1 AND "
        "(lower(key) IN ('fileversion','version','versionname','friendlyname','cancontaincontent','modules','plugins') "
        "OR count(DISTINCT type||':'||quote(value))<>1 OR min(type) IN ('array','object'))) WHERE json_valid(?1)";
    sqlite3_stmt *st=NULL;bool ok=false;
    if(sqlite3_prepare_v2(s->json,sql,-1,&st,NULL)==SQLITE_OK){
        sqlite3_bind_text(st,1,p,-1,SQLITE_STATIC);
        if(sqlite3_step(st)==SQLITE_ROW){
            const char *enabled=(const char *)sqlite3_column_text(st,5);
            const char *type=(const char *)sqlite3_column_text(st,6);
            int64_t ver=sqlite3_column_int64(st,2);
            ok=sqlite3_column_int(st,0)&&sqlite3_column_int(st,1)&&ver>=1&&ver<=3&&sqlite3_column_int(st,3)&&
                sqlite3_column_int64(st,4)>=0&&sqlite3_column_int(st,8)&&(!content||(enabled&&!strcmp(enabled,"true")));
            if(ok&&type&&!strcmp(type,"text")){
                const wchar_t *v=sqlite3_column_text16(st,7);
                int bytes=sqlite3_column_bytes16(st,7);
                if(v&&bytes>=4&&bytes<=220&&(int)(2*wcslen(v))==bytes&&sem_clean_title(v)&&
                   !wcspbrk(v,L"<>|*?\r\n")&&v[0]!=' '&&v[wcslen(v)-1]!=' ')
                    memcpy(name,v,(size_t)bytes+sizeof(wchar_t));
            }
        }
    }
    if(st)sqlite3_finalize(st);
    SecureZeroMemory(a,n);free(a);return ok;
}
static void plugin_root(SRun *s,SBranch *tree,uint32_t d)
{
    SBranch *b=tree+d;
    bool mod=(b->flags&B_MODS)!=0;
    if(!mod&&!(b->flags&B_PLUGIN))return;
    if(mod&&(b->mod||!archive_set(s,d)))return;
    if(!mod&&(!b->engine||(!archive_set(s,d)&&sem_child(s,d,L"Binaries")==SEM_NO)))return;
    if(wcslen(dname(s,d))>=210)return;
    wchar_t self[256],title[112];swprintf(self,SEM_CAP(self),L"%ls.uplugin",dname(s,d));
    uint32_t i=sem_find(s,d,self);
    if(!b3_usable(s,i)||!descriptor(s,i,title,mod))return;
    b->descriptor=i+1;
    if(mod){b->mod=d+1;s->out->mod_checked++;}
    b->module=*title?sem_product(s,title,0x10000u+SB_PLUGIN):0;
    SemFile *f=s->out->rows+i;
    f->checks|=SV_DESCRIPTOR|SV_PEER|SV_CHECKED|(mod?SV_MOD:SV_PLUGIN);
    f->artifact=mod?SDETAIL_MOD_DEF:SDETAIL_PLUGIN_DEF;f->encoding=SF_UPLUGIN;
    if(mod)b3_stage(s,tree,d);
}
static void branch(SRun *s,SBranch *tree,uint32_t d)
{
    SemDir *sd0=s->out->dirs+d;SemLocation *l=&sd0->loc;uint32_t p=sem_parent(s,d);
    SBranch *b=tree+d;
    bool active=installed(l);
    const wchar_t *term=dname(s,d);
    if(p!=SEM_NO&&l->scope_root==s->out->dirs[p].loc.scope_root&&l->scope==s->out->dirs[p].loc.scope&&
        !(l->attributes&(SD_EXCLUDE|SD_PROTECTED))&&!(sd0->flags&SE_OWNER_CLASH)){
        *b=tree[p];b->descriptor=0;b->stage=0;b->unity_data=0;b->player=0;
        if(tree[p].unity_data==d+1)b->flags|=B_UNITY;
    }
    if(l->scope_root==d+1&&active&&engine_set(s,d)){
        b->engine=d+1;
        if(s->opt.mode!=SEM_BASIC)b3_stage(s,tree,d);
    }
    if(!active&&l->group!=SG_USER&&l->group!=SG_APPDATA&&!(l->attributes&SD_DEV))return;
    if(eq(term,L"Engine")&&p!=SEM_NO&&b->engine==p+1)b->flags|=B_ENGINE;
    if(eq(term,L"mods")||eq(term,L"workshop")){b->flags|=B_MODS;b->module=0;b->mod=0;}
    if(l->attributes&SD_VENDOR)b->flags|=B_THIRD;
    if(l->attributes&SD_PLUGIN)b->flags|=B_PLUGIN;
    if(eq(term,L"Libraries")&&p!=SEM_NO&&eq(dname(s,p),L"MaterialX")&&
       (b->flags&(B_ENGINE|B_THIRD))==(B_ENGINE|B_THIRD)&&
       sem_child(s,d,L"stdlib")!=SEM_NO&&
       (sem_child(s,d,L"pbrlib")!=SEM_NO||sem_child(s,d,L"targets")!=SEM_NO))b->flags|=B_MATERIAL;
    if(eq(term,L"content")||eq(term,L"resources")||eq(term,L"assets"))b->flags|=B_ASSETS;
    if(l->attributes&SD_DEV)b->flags|=B_DEV;
    if(active){
        if(!(b->flags&(B_THIRD|B_MODS|B_PLUGIN)))unity_set(s,tree,d);
        if(s->opt.mode!=SEM_BASIC&&l->group==SG_GAME&&(b->engine||b->flags&B_MODS))plugin_root(s,tree,d);
    }
}
static bool has_text(const char *x,size_t n)
{
    if(n<3||!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,x,(int)n,NULL,0))return false;
    for(size_t j=0;j<n;j++)if((unsigned char)x[j]<32&&x[j]!='\t'&&x[j]!='\n'&&x[j]!='\r'&&x[j]!='\f')return false;
    return true;
}
/* Only a bounded structural prefix is examined. Do not return a source
   path or symbol from a map. A debug list does not prove that an arbitrarily
   named text file really is a symbol file. */
static bool symbol_prefix(SRun *s,uint32_t i)
{
    const DsvmFile *f=sf(s,i);
    SemFile *r=s->out->rows+i;
    if(r->format==SF_PDB||r->format==SF_MDMP)return true;
    bool map=eq(f->extension,L"map");
    if(s->opt.mode==SEM_BASIC||r->format||f->logical_bytes<48||(!map&&!eq(f->extension,L"sym")))return false;
    BYTE raw[8193];
    DWORD want=f->logical_bytes<8192?(DWORD)f->logical_bytes:8192;
    SReader reader;if(!sem_open(s,i,&reader))return false;
    bool ok=sem_read(&reader,0,raw,want);
    raw[want]=0;
    if(!sem_close(&reader)||!ok)return false;
    char *x=(char *)raw;
    if(want<f->logical_bytes){
        char *end=strrchr(x,'\n');
        if(!end)return false;
        *end=0;want=(DWORD)(end-x);
    }
    if(!has_text(x,want))return false;
    if(prefix(x,"\xef\xbb\xbf"))x+=3;
    if(map){
        const char *address=strstr(x,"Preferred load address is ");
        if(!address||!strstr(x,"Timestamp is "))return false;
        address+=strlen("Preferred load address is ");
        size_t len=strspn(address,"0123456789abcdefABCDEF");
        return (len==8||len==16)&&strstr(address,"Start")&&strstr(address,"Length")&&
               strstr(address,"Class")&&(strstr(address," CODE")||strstr(address," DATA"))&&
               strstr(address,"0001:");
    }
    if(!prefix(x,"MODULE "))return false;
    x+=7;
    for(unsigned j=0;j<2;j++){
        size_t n=strspn(x,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-");
        if(!n||n>40||x[n]!=' ')return false;
        x+=n+1;
    }
    size_t key=strspn(x,"0123456789abcdefABCDEF");
    if(key<32||key>48||x[key]!=' ')return false;
    x+=key+1;
    if(!*x||*x=='\n'||*x=='\r')return false;
    while((x=strchr(x,'\n'))!=NULL){
        x++;
        bool file=prefix(x,"FILE "),pub=prefix(x,"PUBLIC ");
        if(!file&&!pub&&!prefix(x,"FUNC "))continue;
        x+=pub?7:5;
        if(!file&&prefix(x,"m "))x+=2;
        unsigned fields=file?1u:pub?2u:3u;
        for(unsigned j=0;j<fields;j++){
            size_t n=strspn(x,file?"0123456789":"0123456789abcdefABCDEF");
            if(!n||n>16||x[n]!=' ')return false;
            x+=n+1;
        }
        return *x&&*x!='\n'&&*x!='\r'&&*x!=' ';
    }
    return false;
}
static bool material(SRun *s,uint32_t i)
{
    const DsvmFile *f=sf(s,i);SemFile *r=s->out->rows+i;const wchar_t *e=f->extension;
    unsigned kind=eq(e,L"mtlx")?SF_MTLX:eq(e,L"glsl")?SF_GLSL:eq(e,L"osl")?SF_OSL:eq(e,L"metal")?SF_METAL:eq(e,L"mdl")?SF_MDL:0;
    if(!kind||f->logical_bytes<40||f->logical_bytes>(2u<<20)||!(r->checks&SV_DECLARED)||
       (r->checks&SV_STAGED_CONFLICT))return false;
    BYTE data[8193];DWORD n=f->logical_bytes<8192?(DWORD)f->logical_bytes:8192;
    SReader rd;if(!sem_open(s,i,&rd))return false;
    bool read=sem_read(&rd,0,data,n);data[n]=0;
    const char *x=(const char *)data;
    if(!sem_close(&rd)||!read||!has_text(x,n))return false;
    bool ok=false;
    if(kind==SF_MTLX){
        const char *tag=strstr(x,"<materialx ");
        ok=tag&&strstr(tag,"version=")&&strchr(tag,'>')&&
           (strstr(tag,"<node")||strstr(tag,"<implementation")||strstr(tag,"<targetdef")||
            strstr(tag,"<typedef")||strstr(tag,"<xi:include")||strstr(tag,"<unit")||strstr(tag,"<geompropdef"));
    }else if(kind==SF_MDL){
        ok=(prefix(x,"mdl 1.")||strstr(x,"\nmdl 1."))&&strstr(x,"::")&&strchr(x,';')&&
           (strstr(x,"import ")||strstr(x,"export "));
    }else{
        bool shaped=strchr(x,'(')&&strchr(x,')')&&(strchr(x,'{')||strstr(x,"#define ")||strstr(x,"#include "));
        bool token=strstr(x,"mx_")||strstr(x,"MX_")||strstr(x,"materialx")||strstr(x,"MaterialX");
        if(kind==SF_METAL)token=token||strstr(x,"metal::")||strstr(x,"<metal_stdlib>")||strstr(x,"float3")||
            strstr(x,"float2")||strstr(x,"float4")||strstr(x,"#include");
        const wchar_t *expected=kind==SF_GLSL?L"genglsl":kind==SF_OSL?L"genosl":L"genmsl";
        uint32_t at=sd(s,i);bool language=false;
        for(unsigned k=0;k<4&&at!=SEM_NO;k++,at=sem_parent(s,at)){
            if(eq(dname(s,at),expected)){language=true;break;}
            if(eq(dname(s,at),L"Libraries"))break;
        }
        ok=shaped&&token&&language;
    }
    if(!ok)return false;
    r->checks|=SV_MATERIAL|SV_THIRD|SV_CHECKED;
    r->artifact=kind==SF_MTLX?SDETAIL_MATERIAL:SDETAIL_SHADER;
    r->encoding=(uint8_t)kind;s->out->material_checked++;return true;
}
static bool config_syntax(const char *p)
{
    unsigned count=0,sections=0;
    while(*p&&count<12){
        size_t n=strcspn(p,"\r\n");
        if(n>=3&&*p=='['&&p[n-1]==']')sections++;
        else if(n>=3&&*p!=';'&&*p!='#'){
            const char *e=memchr(p,'=',n);
            if(e&&e!=p&&e<p+n-1)count++;
        }
        p+=n;p+=strspn(p,"\r\n");
    }
    return sections&&count;
}
static bool json_object(SRun *s,const char *p)
{
    if(*p!='{')return false;
    sqlite3_stmt *q=NULL;
    bool ok=sqlite3_prepare_v2(s->json,"SELECT count(*),count(DISTINCT key) FROM json_each(?1) WHERE json_valid(?1)",-1,&q,NULL)==SQLITE_OK;
    if(ok){
        sqlite3_bind_text(q,1,p,-1,SQLITE_STATIC);
        ok=sqlite3_step(q)==SQLITE_ROW&&sqlite3_column_int(q,0)>0&&
            sqlite3_column_int(q,0)==sqlite3_column_int(q,1);
    }
    if(q)sqlite3_finalize(q);
    return ok;
}
static bool timed_caption(const char *p)
{
    unsigned spans=0;
    while((p=strstr(p," --> "))!=NULL){
        const char *q=p+5;size_t n=strcspn(q,"\r\n");
        if(n>=12&&strspn(q,"0123456789:,")==12&&q[2]==':'&&q[5]==':'&&q[8]==',')spans++;
        if(spans>=2)return true;
        p=q;
    }
    return false;
}
static void text_candidate(SRun *s,const SBranch *b,uint32_t i,const SemLocation *l)
{
    SemFile *r=s->out->rows+i;const DsvmFile *f=sf(s,i);
    if(r->format||r->artifact||f->logical_bytes>131072||f->logical_bytes<4||r->member)return;
    const wchar_t *suffix0=f->extension;
    bool ini=eq(suffix0,L"ini")||eq(suffix0,L"cfg");
    bool json=eq(suffix0,L"json");
    bool config=(l->attributes&SD_CONFIG)!=0;
    bool app=installed(l)&&!(l->attributes&(SD_DEV|SD_SAVE|SD_CACHE|SD_VENDOR|SD_MOD));
    bool declared=(r->checks&SV_DECLARED)&&!(r->checks&SV_STAGED_CONFLICT);
    bool exact=eq(f->name,L"settings.json")||eq(f->name,L"config.ini")||
        eq(f->name,L"preferences.ini")||eq(f->name,L"GameUserSettings.ini");
    bool mod=b->mod&&config&&ini&&!wcsncmp(f->name,L"Default",7);
    bool proj=(l->attributes&SD_DEV)&&(eq(f->name,L"settings.json")&&
               eq(dname(s,sd(s,i)),L".vscode"));
    bool setting=(ini||json)&&(mod||proj||(app&&(config||exact))||(declared&&config)||
          (l->group==SG_APPDATA&&config&&exact));
    bool docs=l->group==SG_USER&&l->known_folder==SUF_DOCUMENTS&&
        !(l->attributes&(SD_DEV|SD_CONFIG|SD_SAVE|SD_CACHE|SD_LOG|SD_RUNTIME|SD_MOD|SD_PLUGIN));
    bool sub=eq(suffix0,L"srt")&&(docs||l->known_folder==SUF_VIDEOS);
    bool prose=(docs&&(eq(suffix0,L"txt")||eq(suffix0,L"md"))&&wcsncmp(f->name,L"Manifest_",9)!=0);
    bool readme=(app||declared||b->mod)&&(eq(f->name,L"Readme.md")||eq(f->name,L"Readme.txt")||
                eq(f->name,L"License.txt")||eq(f->name,L"Changelog.txt"));
    if(!setting&&!sub&&!prose&&!readme)return;
    size_t n;char *doc=sem_metadata(s,i,131072,&n);
    if(!doc)return;
    if(has_text(doc,n)){
        const char *p=doc;
        if(prefix(p,"\xef\xbb\xbf"))p+=3;
        p+=strspn(p," \r\n\t");
        if(setting&&((ini&&config_syntax(p))||(json&&json_object(s,p)))){
            r->checks|=SV_CONF|SV_CHECKED;
            if(proj)r->checks|=SV_PROJECT;
            r->artifact=mod?SDETAIL_MOD_INI:proj?SDETAIL_PROJECT_CONFIG:
                (b->flags&B_ENGINE)?SDETAIL_ENGINE_INI:SDETAIL_APP_SETTINGS;
            r->encoding=ini?SF_INI:SF_JSON;
        }else if(sub&&timed_caption(p)){
            r->checks|=SV_CHECKED;r->artifact=SDETAIL_CAPTION;r->encoding=SF_SRT;
        }else if((prose||readme)&&strlen(p)>=50&&strlen(p)<131072&&
              !strchr("{<[#!",*p)&&!strstr(p," --> ")&&!strstr(p,"<?xml")&&!strstr(p,"://")&&
              !strchr(p,'=')&&!strchr(p,'{')&&!strchr(p,'}')&&!strstr(p,"#include")&&
              (strstr(p,"\n")||strstr(p,". ")||strstr(p,"。"))){
            r->checks|=SV_CHECKED;r->artifact=readme?SDETAIL_README:SDETAIL_TEXT;r->encoding=SF_UTF8;
        }
    }
    SecureZeroMemory(doc,n);free(doc);
}
static SemFact link_fact(uint32_t ref,unsigned basis,unsigned trust)
{
    return (SemFact){(uint16_t)ref,(uint8_t)basis,(uint8_t)(trust|(trust==ST_CHECKED?0:ST_REVIEW))};
}
/* Match only an inventoried sibling, never follow a path from the pack.
   A secondary relationship has no authority over a product or an entry point. */
static void godot_pair(SRun *s,uint32_t i)
{
    SemFile *r=s->out->rows+i;
    if(r->format!=SF_GODOT||r->peer||!b3_usable(s,i))return;
    const wchar_t *name=sf(s,i)->name;
    size_t n=wcslen(name);
    if(n<=4||n>240||!suffix(name,L".pck"))return;
    wchar_t mate[256];
    memcpy(mate,name,(n-4)*sizeof(*name));memcpy(mate+n-4,L".exe",sizeof(L".exe"));
    uint32_t j=sem_find(s,sd(s,i),mate);
    if(!b3_usable(s,j))return;
    const SemFile *exe=s->out->rows+j;
    if(exe->format!=SF_PE||!(exe->evidence&SE_BINARY_EXE)||!exe->product||!exe->versioned)return;
    r->peer=j+1;r->checks|=SV_PACK_PAIR|SV_PEER;
}
static void file_links(SRun *s,SBranch *tree,uint32_t i)
{
    uint32_t d=sd(s,i);SBranch *b=tree+d;
    SemFile *r=s->out->rows+i;const DsvmFile *f=sf(s,i);
    const SemLocation *l=&s->out->dirs[d].loc;
    const wchar_t *name=f->name;
    if(s->review&&!s->review[i])return;
    if(l->scope&&l->scope<=s->out->product_count){
        const SemProduct *m=s->out->products+l->scope-1;
        if(l->platform==SP_STEAM&&l->trust==ST_CHECKED)r->store_kind=m->store_kind;
        if(l->basis==SB_REGISTERED&&m->catalog==SCAT_ALTERNATE)r->checks|=SV_APP_HINT;
        if(l->trust==ST_CHECKED&&(m->catalog==SCAT_TITLE||m->catalog==SCAT_CODE))
            r->checks|=l->platform==SP_STEAM?SV_STEAM:SV_WINGET;
    }
    godot_pair(s,i);
    if(!installed(l)&&l->group!=SG_USER&&l->group!=SG_APPDATA&&!(l->attributes&SD_DEV)&&!(r->checks&SV_HASH))return;
    if(b->engine)r->checks|=SV_UE_FAMILY;
    if((b->flags&B_ENGINE)&&b->engine)r->checks|=SV_UE;
    if(b->flags&B_THIRD)r->checks|=SV_THIRD;
    if(b->flags&B_PLUGIN)r->checks|=SV_PLUGIN;
    if(b->mod)r->checks|=SV_MOD;
    if(!b3_usable(s,i))return;
    if(installed(l)&&l->scope_root&&s->out->dirs[l->scope_root-1].layout_kind==SLY_SOURCE&&
       s->out->dirs[d].local_source&&!(r->checks&(SV_THIRD|SV_MOD))&&
       (r->format==SF_VPK||r->format==SF_SOURCE2||(r->format==SF_VPK_DATA&&r->peer&&(r->evidence&SE_INDEX))))r->checks|=SV_SOURCE;
    if((b->flags&B_MATERIAL)&&s->opt.mode!=SEM_BASIC&&material(s,i))return;
    if((b->flags&B_UNITY)&&(r->format==SF_SERIALIZED||r->format==SF_UNITY||
        (r->format==SF_UNITY_STREAM&&r->peer))){
        r->checks|=SV_UNITY|SV_PEER;r->artifact=SDETAIL_UNITY_DATA;
    }
    /* Only compare actual engine artifacts inside a verified scope. A
       public match never changes identity, format or purpose on its own. */
    if(l->scope&&l->scope_root&&l->platform==SP_STEAM&&l->trust==ST_CHECKED&&
       !(r->checks&(SV_MOD|SV_THIRD))&&(r->checks&(SV_UNITY|SV_SOURCE|SV_CONFIRMED_ROOT|SV_DECLARED)||
         ((r->checks&SV_UE_FAMILY)&&pair_at(s,i)))){
        unsigned installed_type=s->out->dirs[l->scope_root-1].layout_kind;
        unsigned pub=s->out->products[l->scope-1].public_engine;
        if(pub&&installed_type)r->checks|=installed_type==pub?SV_ENGINE_MATCH:SV_ENGINE_REVIEW;
    }
    if(b->mod&&(b->flags&B_ASSETS)&&!r->artifact){
        if(pair_at(s,i)){
            r->artifact=r->format==SF_UTOC?SDETAIL_MOD_INDEX:SDETAIL_MOD_DATA;
            r->checks|=SV_PEER|SV_CHECKED;
        }else if(r->format==SF_PAK&&has_payload(s,d)){
            r->artifact=SDETAIL_MOD_PACK;r->checks|=SV_PEER|SV_CHECKED;
        }
    }
    if(b->mod&&r->format==SF_PNG&&eq(dname(s,d),L"Resources")&&
       (eq(name,L"Icon128.png")||eq(name,L"ModIcon.png")))r->artifact=SDETAIL_MOD_ICON;
    if(s->opt.mode!=SEM_BASIC&&!r->artifact)text_candidate(s,b,i,l);
    if(b->module&&r->artifact&&((r->checks&SV_MOD)||r->artifact==SDETAIL_PLUGIN_DEF))
        r->module_fact=link_fact(b->module,SB_PLUGIN,ST_CHECKED);
    if((r->checks&SV_DECLARED)&&!(r->checks&SV_STAGED_CONFLICT)){
        if((r->checks&SV_DEBUG)&&symbol_prefix(s,i))r->artifact=SDETAIL_DEBUGFILE;
        else if(!r->artifact&&r->format==SF_PE&&(r->evidence&SE_BINARY_DLL))
            r->artifact=(b->flags&B_THIRD)?SDETAIL_BUNDLED:(b->flags&B_PLUGIN)?SDETAIL_PLUGIN:
                (b->flags&B_ENGINE)?SDETAIL_ENGINE:SDETAIL_APP_COMPONENT;
        else if(!r->artifact&&(b->flags&B_ASSETS)&&(r->format==SF_PNG||r->format==SF_ICO||
                r->format==SF_OPENTYPE||r->format==SF_UASSET||r->format==SF_BINK||r->format==SF_UTOC||
                r->format==SF_UCAS||r->format==SF_PAK||r->format==SF_DDS))r->artifact=SDETAIL_BUNDLE;
    }
}
void sem_relationships(SRun *s)
{
    size_t n=s->out->dir_count;
    SBranch *tree=calloc(n+1,sizeof(*tree));if(!tree){s->out->limited=true;return;}
    for(uint32_t d=0;d<n;d++){
        if(!(d%256)&&(!sem_tick(s,SEM_HEADERS,d,n)||!sem_time(s)))break;
        branch(s,tree,d);
    }
    for(uint32_t i=0;i<s->out->count;i++){
        if(!(i%1024)&&(!sem_tick(s,SEM_HEADERS,i,s->out->count)||!sem_time(s)))break;
        file_links(s,tree,i);
    }
    sem_layout_pass(s,tree);
    free(tree);
}
void b3_role(SemFile *r,unsigned kind,unsigned use,unsigned detail,unsigned format,unsigned basis)
{
    if(kind)r->facts[SL_TYPE]=link_fact(kind,basis,ST_CHECKED);
    /* Context specializes a verified primary role without overwriting it:
       e.g. extension DLL, mod image, or build output in a debug manifest. */
    if(use&&!sem_known(r->facts[SL_USE]))r->facts[SL_USE]=link_fact(use,basis,ST_CHECKED);
    if(detail)r->facts[SL_DETAIL]=link_fact(detail,basis,ST_CHECKED);
    if(format){
        r->facts[SL_FORMAT]=link_fact(format,basis,ST_CHECKED);
        if(!r->format)r->format=(BYTE)format;
    }
}
static bool matching_binary(const DsvmSemantic *s,const SemFile *r)
{
    if(r->format!=SF_PE||!r->product||!r->versioned||!r->scope||r->checks&(SV_THIRD|SV_MOD))return false;
    const wchar_t *label=sem_product_name(s,r->product),*name=sem_scope_title(s,r->scope);
    if(wcslen(label)<3)return false;
    if(eq(label,name))return true;
    size_t n=wcslen(label);
    return n>=5&&!_wcsnicmp(name,label,n)&&name[n]==' '&&name[n+1]>='0'&&name[n+1]<='9';
}
static void identity(SRun *s,uint32_t i,SemFile *r)
{
    const SemLocation *l=&s->out->dirs[sd(s,i)].loc;
    if(r->evidence&(SE_OWNER_CLASH|SE_CHANGED)||r->checks&SV_STAGED_CONFLICT){
        r->owner_fact=link_fact(0,SB_INCOMPATIBLE,ST_CONFLICT);return;
    }
    if((r->evidence&SE_WHEEL)&&r->member){
        r->owner_fact=link_fact(r->member,r->checks&SV_HASH?SB_RECORD_HASH:SB_DECLARATION,
            r->checks&SV_HASH?ST_CHECKED:ST_LIKELY);
        if(r->checks&SV_HASH)r->module_fact=r->owner_fact;
        return;
    }
    if(!installed(l)||!sem_known(r->facts[SL_SCOPE]))return;
    /* A public name or type discrepancy belongs to the catalog match.
       It supplies no owner, and cannot contradict the local stage list.
       Scope trust, per-file clashes and staging collisions were checked above.
       All membership paths below require separate local evidence. */
    if(r->checks&SV_MOD){
        /* Mods are add-ons targeting a game, never a shipped game component. */
        if(r->artifact&&r->module_fact.value)r->owner_fact=r->module_fact;
        return;
    }
    if(l->attributes&SD_MOD)return;
    if(r->checks&SV_PROJECT)return;
    unsigned basis=0;
    if((r->checks&(SV_DECLARED|SV_LIST))&&!(r->checks&SV_STAGED_CONFLICT))basis=SB_STAGE;
    else if(r->distribution)basis=SB_DISTRIBUTION;
    else if(r->checks&SV_UNITY)basis=SB_UNITY_SET;
    else if((r->checks&SV_SOURCE)&&(r->format==SF_VPK_DATA||r->format==SF_VPK)&&(r->evidence&SE_INDEX))basis=SB_ASSET_SET;
    else if((r->checks&SV_UE_FAMILY)&&pair_at(s,i)&&(l->attributes&SD_ASSETS)&&!(r->checks&SV_THIRD))basis=SB_ASSET_SET;
    else if((r->checks&SV_PACK_PAIR)&&r->peer&&r->peer<=s->out->count&&
        !(r->checks&(SV_MOD|SV_THIRD))&&l->scope_root==sd(s,i)+1&&
        matching_binary(s->out,s->out->rows+r->peer-1))basis=SB_ASSET_SET;
    else if(matching_binary(s->out,r))basis=SB_IDENTITY;
    else if(r->dependency&&r->peer&&!(r->checks&SV_THIRD))basis=SB_PAIR;
    if((r->checks&SV_ENGINE_REVIEW)&&(basis==SB_ASSET_SET||basis==SB_UNITY_SET))
        r->owner_fact=link_fact(l->scope,basis,ST_LIKELY);
    else if(basis)r->owner_fact=link_fact(l->scope,basis,ST_CHECKED);
    else if((r->checks&SV_CONF)&&!(r->checks&SV_THIRD))r->owner_fact=link_fact(l->scope,SB_SETTINGS,ST_LIKELY);
    else if(r->product&&(r->checks&SV_THIRD)&&r->format==SF_PE)
        r->owner_fact=link_fact(r->product,SB_PE,ST_LIKELY);
}
void sem_relation_result(SRun *s,uint32_t i,SemFile *r)
{
    if(r->evidence&SE_OWNER_CLASH)r->owner_fact=link_fact(0,SB_INCOMPATIBLE,ST_CONFLICT);
    if(r->evidence&(SE_CHANGED|SE_WEAK_ID|SE_DENIED|SE_OWNER_CLASH|SE_ALIAS)||
       !sf(s,i)->logical_bytes){
        r->module_fact=(SemFact){0};return;
    }
    if(r->evidence&(SE_CLASH|SE_INVALID|SE_OPAQUE)||r->extra&SX_MISMATCH){
        /* A digest is independent of the claimed file format. Neither a
           directory hint nor a staging-path match can rescue a clashing file. */
        r->module_fact=(SemFact){0};
        if((r->checks&SV_HASH)&&(r->evidence&SE_WHEEL)&&r->member)identity(s,i,r);
        return;
    }
    identity(s,i,r);
    if(sem_conflict(r->facts[SL_USE]))return;
    if(!r->artifact&&sem_known(r->facts[SL_USE])){
        unsigned ft=r->format;
        if(ft==SF_VPK&&(r->evidence&SE_INDEX))r->artifact=SDETAIL_VPK_DIR;
        if(ft==SF_VPK_DATA&&(r->evidence&SE_INDEX)&&r->peer)r->artifact=SDETAIL_VPK_CHUNK;
        if(ft==SF_C_HEADER)r->artifact=SDETAIL_HEADER;
        if(ft==SF_JS_SOURCE)r->artifact=SDETAIL_JS;
        if(ft==SF_TORCH)r->artifact=SDETAIL_TORCH;
        if(ft==SF_ONNX)r->artifact=SDETAIL_ONNX;
        if(ft==SF_SOURCE2)r->artifact=SDETAIL_COMPILED;
        if(ft==SF_GODOT)r->artifact=SDETAIL_GODOT;
        if(ft==SF_BINK)r->artifact=SDETAIL_BINK_VIDEO;
    }
    /* A JSON index needs a complete checked tensor table. Independent from
       public hints, installation scope and the presence of the optional pack. */
    if(!r->artifact&&s->out->dirs[sd(s,i)].shard_table_bound&&eq(sf(s,i)->name,L"model.safetensors.index.json")&&
       sem_find(s,sd(s,i),sf(s,i)->name)==i&&!sem_bad(r)&&(!r->format||r->format==SF_JSON))
        r->artifact=SDETAIL_SHARD_MAP;
    unsigned a=r->artifact;
    switch(a){
    case SDETAIL_SHARD_MAP:b3_role(r,STY_MANIFEST,SU_MANIFEST,a,SF_JSON,SB_PAIR);break;
    case SDETAIL_HEADER:b3_role(r,0,0,a,0,SB_COMPILER);break;
    case SDETAIL_JS:b3_role(r,0,0,a,0,SB_SOURCE);break;
    case SDETAIL_VPK_DIR:case SDETAIL_VPK_CHUNK:b3_role(r,0,0,a,0,SB_PAIR);break;
    case SDETAIL_ONNX:case SDETAIL_TORCH:case SDETAIL_COMPILED:case SDETAIL_GODOT:case SDETAIL_BINK_VIDEO:
        b3_role(r,0,0,a,0,SB_SHAPE);break;
    case SDETAIL_MOD_LIST:case SDETAIL_MOD_ASSETS:case SDETAIL_NONUFS:case SDETAIL_UFS:case SDETAIL_DEBUGLIST:
        b3_role(r,STY_MANIFEST,SU_MANIFEST,a,SF_STAGE,SB_STAGE);break;
    case SDETAIL_MOD_DEF:case SDETAIL_PLUGIN_DEF:
        b3_role(r,STY_MANIFEST,a==SDETAIL_MOD_DEF?SU_MOD:SU_EXTENSION,a,SF_UPLUGIN,SB_PLUGIN);break;
    case SDETAIL_MATERIAL:case SDETAIL_SHADER:
        b3_role(r,a==SDETAIL_SHADER?STY_CODE:STY_RESOURCE,a==SDETAIL_SHADER?SU_CODE:SU_ASSET,a,r->encoding,SB_MATERIAL);break;
    case SDETAIL_MOD_DATA:case SDETAIL_MOD_PACK:case SDETAIL_MOD_INDEX:case SDETAIL_MOD_ICON:
        b3_role(r,0,SU_MOD,a,0,SB_PLUGIN);break;
    case SDETAIL_BUNDLED:case SDETAIL_ENGINE:case SDETAIL_PLUGIN:case SDETAIL_APP_COMPONENT:
        b3_role(r,0,a==SDETAIL_ENGINE?SU_RUNTIME:a==SDETAIL_PLUGIN?SU_EXTENSION:0,a,0,SB_STAGE);break;
    case SDETAIL_BUNDLE:b3_role(r,0,0,a,0,SB_STAGE);break;
    case SDETAIL_UNITY_LIB:case SDETAIL_UNITY_DATA:
        b3_role(r,0,a==SDETAIL_UNITY_LIB?SU_RUNTIME:SU_ASSET,a,0,SB_UNITY_SET);break;
    case SDETAIL_DEBUGFILE:b3_role(r,0,SU_DIAGNOSTICS,a,0,SB_STAGE);break;
    case SDETAIL_ENGINE_INI:case SDETAIL_MOD_INI:case SDETAIL_PROJECT_CONFIG:case SDETAIL_APP_SETTINGS:
        b3_role(r,STY_CONFIG,SU_SETTINGS,a,r->encoding,SB_SETTINGS);break;
    case SDETAIL_TEXT:case SDETAIL_README:case SDETAIL_CAPTION:
        b3_role(r,STY_TEXT,a==SDETAIL_CAPTION?SU_MEDIA:SU_DOCUMENT,a,r->encoding,SB_TEXT_SHAPE);break;
    default:
        if(r->checks&SV_HASH){
            if(!sem_known(r->facts[SL_DETAIL])||r->facts[SL_DETAIL].value==SDETAIL_DECLARED)
                r->facts[SL_DETAIL]=link_fact(SDETAIL_WHEEL,SB_RECORD_HASH,ST_CHECKED);
        }else if(sem_known(r->owner_fact)&&r->format==SF_PE&&(r->evidence&SE_BINARY_DLL)&&!sem_known(r->facts[SL_DETAIL])){
            bool plugin=(r->checks&SV_PLUGIN)!=0;
            b3_role(r,0,plugin?SU_EXTENSION:0,plugin?SDETAIL_APP_PLUGIN:SDETAIL_APP_COMPONENT,0,r->owner_fact.basis);
        }
        break;
    }
}
