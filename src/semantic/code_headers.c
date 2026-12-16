#include "private.h"
#include <shlwapi.h>
/* A deliberately small, non-evaluating lexer for shipped script modules.
   Never parse a user project from a bare suffix. Only lexical categories
   and balanced punctuation leave the temporary prefix buffer. */
enum { JT_WORD=256,JT_LITERAL,JT_VAR,JT_FUNCTION,JT_RETURN,JT_REQUIRE,JT_EXPORT,JT_ARROW,JT_VALUE };
static bool alpha(BYTE c)
{
    return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'||c=='$';
}
static bool space(BYTE c){return c==9||c==10||c==12||c==13||c==32;}
static int jsword(const BYTE *p,unsigned n)
{
    if((n==3&&(!memcmp(p,"var",3)||!memcmp(p,"let",3)))||(n==5&&!memcmp(p,"const",5)))return JT_VAR;
    if(n==8&&!memcmp(p,"function",8))return JT_FUNCTION;
    if(n==6&&!memcmp(p,"return",6))return JT_RETURN;
    if(n==7&&!memcmp(p,"require",7))return JT_REQUIRE;
    if(n==7&&!memcmp(p,"exports",7))return JT_EXPORT;
    return JT_WORD;
}
static bool jsheader(const BYTE *p,unsigned n,bool complete)
{
    int tokens[4]={0};int stack[96];unsigned depth=0,items=0;
    unsigned declarations=0,bodies=0,returns=0,exports=0,arrows=0,requires=0,ends=0,members=0,calls=0;
    unsigned i=n>=3&&!memcmp(p,"\357\273\277",3)?3:0;
    bool function=false;int paren=-1;
    while(i<n){
        BYTE c=p[i++];
        if(space(c))continue;
        if(c=='/'&&i<n&&p[i]=='/'){
            while(i<n&&p[i]!=10&&p[i]!=13)i++;
            continue;
        }
        if(c=='/'&&i<n&&p[i]=='*'){
            i++;
            while(i+1<n&&(p[i]!='*'||p[i+1]!='/'))i++;
            if(i+1==n||i==n){if(complete)return false;break;}
            i+=2;continue;
        }
        int t=c;
        if(c=='"'||c=='\''||c=='\x60'){
            bool closed=false;
            while(i<n){
                BYTE ch=p[i++];
                if(ch=='\\'){if(i<n)i++;continue;}
                if((ch==10||ch==13)&&c!='\x60')return false;
                if(ch==c){closed=true;break;}
            }
            if(!closed){if(complete)return false;break;}
            t=JT_LITERAL;
        }else if(alpha(c)){
            unsigned start=i-1;
            while(i<n&&(alpha(p[i])||(p[i]>='0'&&p[i]<='9')))i++;
            t=jsword(p+start,i-start);
        }else if(c=='='&&i<n&&p[i]=='>'){
            t=JT_ARROW;i++;
        }else if(c>='0'&&c<='9'){
            while(i<n&&((p[i]>='0'&&p[i]<='9')||p[i]=='.'))i++;
            t=JT_VALUE;
        }else if(c>=128||c=='#'||c=='\\')return false;
        int prev=tokens[0],before=tokens[1],third=tokens[2],fourth=tokens[3];
        if(!items&&t!=JT_WORD&&t!=JT_VAR&&t!=JT_LITERAL&&t!=JT_FUNCTION&&t!=JT_EXPORT&&
           t!=JT_REQUIRE&&t!='('&&t!='!'&&t!='+'&&t!='-'&&t!='~'&&t!=';')return false;
        /* A quoted string or a literal assignment in isolation is not a program. */
        if((t==';'||t==')'||t=='}'||t==',')&&(prev=='='||prev==JT_ARROW||prev=='.'))return false;
        if((prev==JT_VAR&&t!=JT_WORD&&t!='{'&&t!='[')||
           (prev==JT_WORD&&t==JT_WORD&&before==JT_VAR))return false;
        if(t=='('||t=='{'||t=='['){
            if(depth>=SEM_CAP(stack))return false;
            if(t=='('&&(prev==JT_FUNCTION||(prev==JT_WORD&&before==JT_FUNCTION))){
                function=true;paren=(int)depth;
            }
            if(t=='{'&&prev==')'&&function&&paren==(int)depth){bodies++;function=false;}
            if(t=='('&&(prev==JT_WORD||prev==JT_REQUIRE))calls++;
            stack[depth++]=t;
        }else if(t==')'||t=='}'||t==']'){
            if(!depth||stack[--depth]!=(t==')'?'(':t=='}'?'{':'['))return false;
        }
        if(t=='='&&prev==JT_WORD&&before==JT_VAR)declarations++;
        if(t==JT_RETURN&&depth)returns++;
        if(t==JT_ARROW&&(prev==')'||prev==JT_WORD))arrows++;
        if((t=='='&&(prev==JT_EXPORT||(prev==JT_WORD&&before=='.'&&third==JT_EXPORT)))||
           (t=='('&&prev==JT_WORD&&before=='.'&&third==JT_WORD&&fourth==JT_EXPORT))exports++;
        if(t==')'&&prev==JT_LITERAL&&before=='('&&third==JT_REQUIRE)requires++;
        if(t=='.'&&(prev==JT_WORD||prev==')'||prev==JT_EXPORT||prev==']'))members++;
        if(t==';')ends++;
        tokens[3]=third;tokens[2]=before;tokens[1]=prev;tokens[0]=t;items++;
    }
    if(complete&&(depth||!items||tokens[0]=='='||tokens[0]==JT_ARROW||tokens[0]=='.'))return false;
    if(items<12)return false;
    if((bodies||arrows)&&(returns||declarations||exports||requires||bodies+arrows>=2))return true;
    if((declarations||exports)&&(requires||((declarations+exports)>=2&&ends&&members)))return true;
    return (bodies||arrows||exports||declarations)&&calls>=2&&members>=2&&ends>=1;
}
void sem_script_header(SRun *s,uint32_t i)
{
    const DsvmFile *f=sf(s,i);
    SemFile *r=s->out->rows+i;
    if(f->logical_bytes<16||sem_bad(r)||(r->extra&SX_TYPED))return;
    BYTE b[2048];SReader file;
    if(!sem_open(s,i,&file))return;
    DWORD want=(DWORD)(f->logical_bytes>sizeof(b)?sizeof(b):f->logical_bytes);
    bool read=sem_read(&file,0,b,want);
    bool binary=read&&(!memcmp(b,"MZ",2)||!memcmp(b,"%PDF",4)||!memcmp(b,"GIF8",4)||
        !memcmp(b,"\211PNG",4)||!memcmp(b,"PK\003\004",4));
    for(unsigned k=0;read&&k<want;k++)if(b[k]<32&&!space(b[k]))binary=true;
    bool code=read&&!binary&&jsheader(b,want,want==f->logical_bytes);
    SecureZeroMemory(b,sizeof(b));
    if(!sem_close(&file)||!read)return;
    if(binary){r->evidence|=SE_CLASH;r->candidates=0;}
    else if(code){r->extra|=SX_TYPED;r->evidence|=SE_LAYOUT;}
    else r->evidence|=SE_REVIEW;
}
static bool prefix(const BYTE *p,unsigned n,const char *word)
{
    unsigned k=(unsigned)strlen(word);
    return n>=k&&!_strnicmp((const char *)p,word,k);
}
/* The declaration and first opening tags only. Stop before the title or
   body. Neither URLs nor elements are resolved. Shipped documentation only. */
static bool head(SReader *r)
{
    BYTE h[32];
    if(!sem_read(r,0,h,24))return false;
    unsigned pos=0;
    if(!memcmp(h,"\357\273\277",3))pos+=3;
    while(pos<24&&space(h[pos]))pos++;
    if(!prefix(h+pos,24-pos,"<!doctype html"))return false;
    pos+=14;
    if(pos>=24||(!space(h[pos])&&h[pos]!='>'))return false;
    for(unsigned j=0;j<2;j++){
        BYTE quoted=0;
        for(;;){
            if(pos>=512||!sem_read(r,pos++,h,1)||!*h)return false;
            if(quoted){if(*h==quoted)quoted=0;continue;}
            if(*h=='\''||*h=='"')quoted=*h;
            if(*h=='>')break;
            if(*h=='<')return false;
        }
        do{
            if(pos>=512||!sem_read(r,pos++,h,1))return false;
        }while(space(*h));
        if(*h!='<'||!sem_read(r,pos,h,5)||!prefix(h,5,j?"head":"html")||
           (!space(h[4])&&h[4]!='>'))return false;
        pos+=4;
    }
    return true;
}
void sem_help_header(SRun *s,uint32_t i)
{
    SemFile *r=s->out->rows+i;
    if(sf(s,i)->logical_bytes<48||sem_bad(r))return;
    SReader file;
    if(!sem_open(s,i,&file))return;
    bool ok=head(&file);
    if(sem_close(&file)&&ok){r->evidence|=SE_HEADER;r->format=SF_HTML;}
}

/* A top-level typed function, parameter list, body, and a statement in
   that body. No preprocessing of includes, expression execution or lookup.
   For truncated probes the function prefix must already be present. */
static bool word_eq(const BYTE *word,unsigned n,const char *literal)
{
    return n==strlen(literal)&&!memcmp(word,literal,n);
}
static bool type_word(const BYTE *p,unsigned n,bool osl)
{
    static const char *const types[]={
        "void","float","int","bool","uint","vec2","vec3","vec4","ivec2","ivec3","ivec4",
        "uvec2","uvec3","uvec4","bvec2","bvec3","bvec4","mat2","mat3","mat4","double",
        "float2","float3","float4","float3x3","float4x4"
    };
    static const char *const extra[]={"shader","surface","displacement","volume","color","point","vector","normal","matrix"};
    if(n<3||n>16)return false;
    for(unsigned i=0;i<SEM_CAP(types);i++)if(word_eq(p,n,types[i]))return true;
    if(osl)for(unsigned i=0;i<SEM_CAP(extra);i++)if(word_eq(p,n,extra[i]))return true;
    return false;
}
static bool shader_prefix(const BYTE *data,unsigned n,bool end,bool osl)
{
    BYTE stack[96];unsigned level=0,phase=0,tokens=0;
    bool statement=false,active=false,body=false;
    unsigned pos=n>2&&!memcmp(data,"\357\273\277",3)?3:0;
    BYTE prev=0;
    while(pos<n){
        BYTE ch=data[pos++];
        if(space(ch))continue;
        if(ch=='#'||(ch=='/'&&pos<n&&data[pos]=='/')){
            while(pos<n&&data[pos]!=10&&data[pos]!=13)pos++;
            continue;
        }
        if(ch=='/'&&pos<n&&data[pos]=='*'){
            pos++;
            while(pos+1<n&&(data[pos]!='*'||data[pos+1]!='/'))pos++;
            if(pos+1>=n){if(end)return false;break;}
            pos+=2;continue;
        }
        if(ch>=127||ch=='$'||ch=='\x60'||ch=='\\'||ch=='@')return false;
        if(ch=='"'){
            bool closed=false;
            while(pos<n){
                BYTE v=data[pos++];
                if(v=='\r'||v=='\n')return false;
                if(v=='\\'&&pos<n)pos++;
                else if(v=='"'){closed=true;break;}
            }
            if(!closed){if(end)return false;break;}
            prev='"';continue;
        }
        tokens++;
        if(alpha(ch)){
            unsigned start=pos-1;
            while(pos<n&&data[pos]!='$'&&(alpha(data[pos])||(data[pos]>='0'&&data[pos]<='9')))pos++;
            if(!level)phase=phase==1?2:type_word(data+start,pos-start,osl)?1:0;
            else if(active&&word_eq(data+start,pos-start,"return"))statement=true;
            prev='a';continue;
        }
        if(ch=='('||ch=='{'||ch=='['){
            if(level>=SEM_CAP(stack))return false;
            if(!level){
                if(ch=='('&&phase==2)phase=3;
                else if(ch=='{'&&phase==4){active=true;statement=false;phase=0;}
                else if(!(osl&&phase==4&&ch=='['))phase=0;
            }else if(active&&ch=='('&&prev=='a')statement=true;
            stack[level++]=ch;
        }else if(ch==')'||ch=='}'||ch==']'){
            if(!level||stack[--level]!=(ch==')'?'(':ch=='}'?'{':'['))return false;
            if(!level){
                if(ch==')'&&phase==3)phase=4;
                else if(ch=='}'){phase=0;active=false;}
            }
        }else if(!level)phase=0;
        else if(active){
            if(ch=='='&&prev!='='&&prev!='!'&&prev!='>'&&prev!='<')statement=true;
            if(ch==';'){
                if(prev=='='||prev=='+'||prev=='*'||prev=='/'||prev=='-')return false;
                if(statement)body=true;
                statement=false;
            }
        }
        prev=ch;
    }
    return body&&tokens>=10&&(!end||!level);
}
void sem_shader_header(SRun *s,uint32_t i,bool osl)
{
    const DsvmFile *f=sf(s,i);SemFile *r=s->out->rows+i;
    if(f->logical_bytes<24||r->hint||sem_bad(r))return;
    BYTE h[4096];SReader rd;
    if(!sem_open(s,i,&rd))return;
    DWORD want=(DWORD)(f->logical_bytes>sizeof(h)?sizeof(h):f->logical_bytes);
    bool ok=sem_read(&rd,0,h,want);
    bool binary=ok&&(!memcmp(h,"MZ",2)||!memcmp(h,"%PDF",4)||!memcmp(h,"PK\003\004",4)||
        !memcmp(h,"\211PNG",4));
    for(DWORD j=0;ok&&j<want;j++)if(h[j]<32&&!space(h[j]))binary=true;
    bool code=ok&&!binary&&shader_prefix(h,want,want==f->logical_bytes,osl);
    SecureZeroMemory(h,sizeof(h));
    if(!sem_close(&rd)||!ok)return;
    if(binary){r->evidence|=SE_CLASH;r->candidates=0;}
    else if(code){r->extra|=SX_SOURCE;r->evidence|=SE_LAYOUT;}
    else r->evidence|=SE_REVIEW;
}
