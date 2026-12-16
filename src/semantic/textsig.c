#include "private.h"
/* Require a declared distribution, source pair or corroborated CPython
   installation for every code signature check. Never retain or forward text. */
static bool begins(const BYTE *p,size_t n,const char *marker)
{
    size_t k=strlen(marker);return n>=k&&!memcmp(p,marker,k);
}
static bool ident(BYTE x){return x=='_'||(x>='a'&&x<='z')||(x>='A'&&x<='Z');}
static unsigned symbol(const BYTE *p,unsigned n,unsigned i,bool dots)
{
    if(i>=n||(!ident(p[i])&&!(dots&&p[i]=='.')))return 0;
    for(;i<n;i++){
        BYTE x=p[i];
        if(!ident(x)&&!(x>='0'&&x<='9')&&!(dots&&x=='.'))break;
    }
    return i;
}
static unsigned skip(const BYTE *p,unsigned n,unsigned i)
{
    while(i<n&&(p[i]==' '||p[i]=='\t'))i++;
    return i;
}
static bool source_sign(const BYTE *p,unsigned n,bool js)
{
    if(js){
        const char *words[]={"const ","let ","var ","export ","function ","import ","class "};
        for(unsigned i=0;i<SEM_CAP(words);i++)if(begins(p,n,words[i])){
            unsigned j=(unsigned)strlen(words[i]);
            if(j<n&&ident(p[j])&&(memchr(p,'=',n)||memchr(p,'{',n)||memchr(p,'(',n)))return true;
        }
        return begins(p,n,"'use strict';")||begins(p,n,"\"use strict\";");
    }
    /* A decorator alone is not evidence. Accept a simple identifier
       followed by a real declaration. The grammar below is non-recursive. */
    if(n&&p[0]=='@'){
        unsigned end=symbol(p,n,1,true);
        if(!end)return false;
        end=skip(p,n,end);
        if(end>=n||(p[end]!='\n'&&p[end]!='\r'))return false;
        while(end<n&&(p[end]=='\n'||p[end]=='\r'))end++;
        p+=end;n-=end;
        if(!begins(p,n,"def ")&&!begins(p,n,"class ")&&!begins(p,n,"async def "))return false;
    }
    if(begins(p,n,"try:\n")||begins(p,n,"try:\r\n")){
        unsigned i=p[4]=='\n'?5:6;
        if(i>=n||skip(p,n,i)==i)return false;
        i=skip(p,n,i);
        if(!begins(p+i,n-i,"import ")&&!begins(p+i,n-i,"from "))return false;
        bool handler=false;
        for(unsigned k=i;k+8<n;k++)if(p[k]=='\n'&&begins(p+k+1,n-k-1,"except ")){
            unsigned end=symbol(p,n,skip(p,n,k+8),true);
            if(end&&end<n&&p[end]==':'){handler=true;break;}
        }
        if(!handler)return false;
        p+=i;n-=i;
    }
    if(begins(p,n,"from ")){
        unsigned i=symbol(p,n,skip(p,n,5),true);
        if(!i||i==n)return false;
        i=skip(p,n,i);
        return begins(p+i,n-i,"import ")&&i+7<n&&(ident(p[i+7])||p[i+7]=='('||p[i+7]=='*');
    }
    if(begins(p,n,"import ")){
        unsigned i=symbol(p,n,skip(p,n,7),true);
        if(!i)return false;
        i=skip(p,n,i);
        return i==n||p[i]=='\r'||p[i]=='\n'||p[i]==','||p[i]=='#'||p[i]==';'||begins(p+i,n-i,"as ");
    }
    bool cls=begins(p,n,"class ");
    unsigned j=cls?6:begins(p,n,"def ")?4:begins(p,n,"async def ")?10:0;
    if(j){
        unsigned i=symbol(p,n,skip(p,n,j),false);
        if(!i)return false;
        i=skip(p,n,i);
        return i<n&&(p[i]=='('||(cls&&p[i]==':'));
    }
    if(begins(p,n,"\"\"\"")||begins(p,n,"'''")||begins(p,n,"r\"\"\"")||begins(p,n,"r'''")){
        /* A standalone opening quote is not a valid signature. */
        BYTE q=p[0]=='r'?p[1]:p[0];
        for(unsigned i=p[0]=='r'?4:3;i+2<n;i++)if(p[i]==q&&p[i+1]==q&&p[i+2]==q)return true;
        return false;
    }
    if(begins(p,n,"__")){
        unsigned i=symbol(p,n,0,false);
        if(i<5||p[i-1]!='_'||p[i-2]!='_')return false;
        i=skip(p,n,i);
        return i+1<n&&p[i]=='='&&p[i+1]!='=';
    }
    return false;
}
static bool source_prefix(const BYTE *h,unsigned n,bool js,bool *binary,bool *more)
{
    *binary=begins(h,n,"MZ")||begins(h,n,"%PDF-")||begins(h,n,"GIF89a")||begins(h,n,"GIF87a")||
        begins(h,n,"GGUF")||begins(h,n,"RIFF")||begins(h,n,"\211PNG")||begins(h,n,"\377\330\377");
    for(unsigned j=0;j<n;j++)if(h[j]<32&&h[j]!=9&&h[j]!=10&&h[j]!=12&&h[j]!=13)*binary=true;
    unsigned at=begins(h,n,"\357\273\277")?3:0;
    *more=false;
    if(*binary)return false;
    while(at<n){
        if(h[at]==9||h[at]==10||h[at]==13||h[at]==32){at++;continue;}
        if((!js&&h[at]=='#')||(js&&at+1<n&&h[at]=='/'&&h[at+1]=='/')){
            *more=true;
            while(at<n&&h[at]!='\n'&&h[at]!='\r')at++;
            continue;
        }
        break;
    }
    if(at>=n)return false;
    if(!js&&(begins(h+at,n-at,"\"\"\"")||begins(h+at,n-at,"'''")||
       begins(h+at,n-at,"r\"\"\"")||begins(h+at,n-at,"r'''")))*more=true;
    return source_sign(h+at,n-at,js);
}
/* Read only a bounded declaration prefix. Besides balancing literal and
   grouping state, reject impossible starts of logical statements. If a
   partial file consists of just an introductory statement followed by
   blank lines or comments, there is no second observation to corroborate it. */
static bool py_first(const BYTE *p,unsigned n,bool complete)
{
    if(!n)return true;
    if(strchr("!=%&/:;<=>^|,",p[0]))return false;
    if(p[0]=='+'||p[0]=='-'||p[0]=='~'){
        unsigned at=0;
        while(at<n&&(p[at]=='+'||p[at]=='-'||p[at]=='~'))at=skip(p,n,at+1);
        unsigned end=symbol(p,n,at,false);
        if(end){
            unsigned k=skip(p,n,end);
            if(k<n&&p[k]==':')return false; /* unary result cannot be annotated */
        }
    }
    /* Bare word pairs are not valid statements. Skip soft keywords, keyword
       operators, non-ASCII identifiers and an incomplete second token. */
    unsigned a=symbol(p,n,0,false);
    if(!a||a>=n||skip(p,n,a)==a)return true;
    unsigned b=skip(p,n,a),end=symbol(p,n,b,false);
    if(!end||(end==n&&!complete)||(end<n&&p[end]>=128))return true;
    const char *lead[]={"class","def","from","import","with","if","elif","else","in","for",
        "while","except","raise","return","assert","yield","async","await","not","del",
        "lambda","global","nonlocal","type","match","case"};
    const char *op[]={"is","or","and","in","not","if","as","for","async"};
    for(unsigned i=0;i<SEM_CAP(lead);i++)
        if(a==strlen(lead[i])&&!memcmp(p,lead[i],a))return true;
    for(unsigned i=0;i<SEM_CAP(op);i++)
        if(end-b==strlen(op[i])&&!memcmp(p+b,op[i],end-b))return true;
    return false;
}
/* Detect impossible numeric literal suffixes without running an interpreter.
   A boundary cut by the read budget is undecided. Allow decimal exponents,
   bases 2/8/16, digit separators, imaginary suffixes and attribute access. */
static bool py_literal(const BYTE *p,unsigned n,bool complete)
{
    bool zero=p[0]=='0',fraction=false,exponent=false,digits=false;
    unsigned base=10,i=0;bool nonzero=false,imaginary=false;
    if(zero&&n>1){
        BYTE k=p[1]|32;
        if(k=='x'||k=='o'||k=='b'){base=k=='x'?16:k=='o'?8:2;i=2;}
    }
    for(;i<n;i++){
        BYTE c=p[i],l=c|32;
        if((c>='0'&&c<='9'&&(unsigned)(c-'0')<base)||(base==16&&l>='a'&&l<='f')){
            if(c!='0')nonzero=true;
            digits=true;continue;
        }
        if(c=='_'&&(digits||(i==2&&base!=10))){
            if(i+1<n&&p[i+1]=='_')return false;
            digits=false;continue;
        }
        if(base==10&&digits&&c=='.'&&!fraction&&!exponent){fraction=true;continue;}
        if(base==10&&digits&&l=='e'&&!exponent){
            exponent=true;digits=false;
            if(i+1<n&&(p[i+1]=='+'||p[i+1]=='-'))i++;
            continue;
        }
        if(base==10&&digits&&l=='j'){imaginary=true;i++;}
        break;
    }
    if(i==n&&!complete)return true;
    if(base==10&&zero&&nonzero&&!fraction&&!exponent&&!imaginary)return false;
    if(base==10&&fraction&&i+1<n&&p[i]=='.'&&p[i+1]>='0'&&p[i+1]<='9')return false;
    return digits&&(i==n||(!ident(p[i])&&(p[i]<'0'||p[i]>'9')));
}
static bool py_lex(const BYTE *p,unsigned n,bool complete,bool *enough,bool *gap)
{
    unsigned i=begins(p,n,"\357\273\277")?3:0,depth=0,lines=0;
    BYTE quote=0,stack[96],last=0;
    bool triple=false,comment=false,head=true,description=false;
    unsigned active=0,indent=0,previous_indent=0;
    bool literal_start=false;
    while(i<n){
        BYTE c=p[i++];
        if(comment){
            if(c!=10&&c!=13)continue;
            comment=false;
        }
        if(quote){
            if(c=='\\'){
                if(i<n){if(p[i]==13&&i+1<n&&p[i+1]==10)i++;i++;}
                else if(complete)return false;
            }else if(c==quote){
                if(!triple)quote=0;
                else if(i+1<n&&p[i]==quote&&p[i+1]==quote){i+=2;quote=0;}
            }else if(!triple&&(c==10||c==13))return false;
            continue;
        }
        if(c=='#'){comment=true;continue;}
        if(c==' '||c=='\t'||c==12){
            if(head)indent=c==12?0:c=='\t'?(indent+8)&~7u:indent+1;
            continue;
        }
        if(c==10||c==13){
            if(!depth){
                if(last&&strchr("=+-@^&|/%<>~",last))return false;
                head=true;indent=0;
            }
            continue;
        }
        if(c=='\\'){
            if(i>=n){if(complete)return false;break;}
            if(p[i]!='\r'&&p[i]!='\n')return false;
            if(p[i]==13&&i+1<n&&p[i+1]==10)i++;
            i++;continue;
        }
        if(c>='0'&&c<='9'&&(i==1||(p[i-2]<128&&!ident(p[i-2])&&
           (p[i-2]<'0'||p[i-2]>'9')&&p[i-2]!='.'))&&!py_literal(p+i-1,n-i+1,complete))return false;
        /* A decorator begins a statement, matrix multiplication needs a
           left operand, and adjacent colons are legal only in slices. */
        if(c=='@'&&!head&&last&&strchr("([{,=><:+-*/@%!~^&|",last))return false;
        if(c==':'&&last==':'&&!head&&(!depth||stack[depth-1]!='['))return false;
        /* No naked suite, invalid assignment operator, or return annotation
           without a parameter list. Only unquoted, logical-line tokens. */
        if(c=='='&&i>=3&&p[i-2]=='='&&strchr("=!<>",p[i-3]))return false;
        if(c=='='&&!head&&last&&strchr("+-*/^&|%!:<>=",last)&&i>=2&&(p[i-2]==' '||p[i-2]=='\t'))return false;
        if(c=='-'&&i<n&&p[i]=='>'&&last!=')')return false;
        if(!depth&&literal_start&&!head&&c==':'&&(last=='\''||last=='"'))return false;
        if(head){
            if(indent>previous_indent&&last!=':')return false;
            previous_indent=indent;
            literal_start=(c=='\''||c=='"');
            if(!py_first(p+i-1,n-i+1,complete))return false;
            if(!lines)description=c=='\''||c=='"'||
                (c=='r'&&i<n&&(p[i]=='\''||p[i]=='"'));
            head=false;lines++;
        }
        active=i;
        last=c;
        if(c=='\''||c=='"'){
            quote=c;triple=i+1<n&&p[i]==c&&p[i+1]==c;
            if(triple)i+=2;
            continue;
        }
        if(c=='$'||c=='?'||c=='\x60'||c==127)return false;
        if(c=='!'&&((i<n&&p[i]!='=')||(i==n&&complete)))return false;
        if(c=='('||c=='['||c=='{'){
            if(depth>=SEM_CAP(stack))return false;
            stack[depth++]=c;
        }else if(c==')'||c==']'||c=='}'){
            if(!depth||stack[--depth]!=(c==')'?'(':c==']'?'[':'{'))return false;
        }
    }
    /* Check a long run of ignored tokens before accepting earlier syntax.
       This is a bounded prefix decision even after a second read. */
    *gap=!complete&&((lines==1&&description)||(head&&(lines==1||n-active>=96)));
    if((lines==1&&description)||(lines==1&&head&&(!complete||(n>256&&active<=256))))*enough=false;
    if(n>256&&*gap&&head)*enough=false;
    return !complete||(!quote&&!depth&&last&&!strchr("=+-@^&|/%<>~:",last));
}
static void check_source(SRun *s,uint32_t i,bool js,bool runtime)
{
    if(js){sem_script_header(s,i);return;}
    SemFile *r=s->out->rows+i;
    BYTE h[1024]={0};
    uint64_t size=sf(s,i)->logical_bytes;
    if(!size)return;
    SReader rd;
    if(!sem_open(s,i,&rd))return;
    DWORD n=(DWORD)(size<256?size:256);
    bool binary=false,more=false;
    bool read=sem_read(&rd,0,h,n);
    bool signature=read&&source_prefix(h,n,js,&binary,&more);
    bool enough=true,gap=false;
    bool invalid=read&&signature&&!js&&!py_lex(h,n,size==n,&enough,&gap);
    /* Only in a declared or physically corroborated module, request the
       remainder of the same 1 KiB maximum header if the visible code ends
       in an undecided comment, blank gap or module declaration. */
    if(read&&!binary&&!invalid&&!js&&size>n&&((!signature&&more)||gap)&&
        (runtime||((r->evidence&SE_WHEEL)&&r->member))){
        DWORD cap=(DWORD)(size<sizeof(h)?size:sizeof(h));
        read=sem_read(&rd,n,h+n,cap-n);
        n=cap;enough=true;gap=false;
        signature=read&&source_prefix(h,n,js,&binary,&more);
        invalid=read&&signature&&!py_lex(h,n,size==n,&enough,&gap);
    }
    SecureZeroMemory(h,sizeof(h));
    if(!sem_close(&rd)||!read)return;
    if(binary||invalid){
        /* A disguised payload can still be a declared distribution member.
           Suppress role candidates independently of its RECORD claim. */
        r->evidence|=SE_CLASH;r->candidates=0;
    }else if(signature&&enough){
        r->evidence|=SE_LAYOUT;
        if(!js){r->format=SF_PYTHON;r->evidence|=SE_HEADER;}
    }
    else r->evidence|=SE_REVIEW;
}
/* A local runtime is evidence of a package layout, not ownership. Require
   multiple standard-library landmarks PLUS actual bytecode/source pairs or
   a neighboring Python PE. Never walk outside the current inventory. */
static bool runtime_image(SRun *s,uint32_t parent)
{
    if(parent==SEM_NO)return false;
    for(uint32_t k=s->offset[parent];k<s->offset[parent+1];k++){
        uint32_t id=s->order[k];
        const SemFile *r=s->out->rows+id;
        if(r->format!=SF_PE||sem_bad(r)||!(r->evidence&SE_LAYOUT)||!r->product)continue;
        const wchar_t *name=sf(s,id)->name;
        if(!eq(name,L"python.exe")&& !eq(name,L"pythonw.exe")){
            if(_wcsnicmp(name,L"python3",7))continue;
            size_t digits=wcsspn(name+7,L"0123456789");
            if(digits>2||!eq(name+7+digits,L".dll"))continue;
        }
        const wchar_t *product=sem_product_name(s->out,r->product);
        if(!_wcsnicmp(product,L"Python",6)&&(!product[6]||product[6]==' '))return true;
    }
    return false;
}
static bool module_init(SRun *s,uint32_t d)
{
    if(d==SEM_NO)return false;
    uint32_t f=sem_find(s,d,L"__init__.py");
    return f!=SEM_NO&&!sem_bad(&s->out->rows[f]);
}
static bool runtime_root(SRun *s,uint32_t d,uint32_t parent)
{
    static const wchar_t *needs[]={L"abc.py",L"site.py",L"os.py",L"codecs.py"};
    unsigned pairs=0;
    if(!eq(dname(s,d),L"Lib"))return false;
    for(unsigned j=0;j<SEM_CAP(needs);j++){
        uint32_t i=sem_find(s,d,needs[j]);
        if(i==SEM_NO||sem_bad(s->out->rows+i)||!sf(s,i)->logical_bytes)return false;
        const SemFile *r=s->out->rows+i;
        if(r->peer&&(r->evidence&SE_SOURCE)&&r->format==SF_PYTHON&&!sem_bad(s->out->rows+r->peer-1))pairs++;
    }
    if(!module_init(s,sem_child(s,d,L"encodings"))||!module_init(s,sem_child(s,d,L"json")))return false;
    if(pairs>=2||runtime_image(s,parent))return true;
    /* Embedded distributions sometimes have no launcher beside Lib.
       Require the rest of the standard layout and three independent,
       valid source/bytecode pairs in Lib itself. */
    if(!module_init(s,sem_child(s,d,L"importlib"))||!module_init(s,sem_child(s,d,L"email"))||
       !module_init(s,sem_child(s,d,L"collections")))return false;
    unsigned confirmed=0;
    for(uint32_t k=s->offset[d];k<s->offset[d+1];k++){
        const SemFile *r=s->out->rows+s->order[k];
        if(r->format==SF_PYTHON&&r->peer&&(r->evidence&SE_SOURCE)&&!sem_bad(r)&&
           !sem_bad(s->out->rows+r->peer-1)&&++confirmed==3)return true;
    }
    return false;
}
static void library_members(SRun *s)
{
    DsvmSemantic *o=s->out;
    for(uint32_t d=0;d<o->dir_count;d++){
        if(!sem_tick(s,SEM_HEADERS,o->count,o->count+1)||!sem_time(s))return;
        size_t par=s->a->dirs[d].directory.parent;
        uint32_t parent=par==SIZE_MAX?SEM_NO:(uint32_t)par;
        unsigned depth=parent==SEM_NO?0:o->dirs[parent].python_level;
        bool root=runtime_root(s,d,parent);
        if(!root){
            if(!depth||depth>6)continue;
            const wchar_t *folder=dname(s,d);
            if(depth==1&&eq(folder,L"site-packages")){
                o->dirs[d].python_level=2;continue;
            }
            const SPath *path=sem_path(s->kb,folder);
            if((path&&path->stop)||!module_init(s,d))continue;
        }
        unsigned total=0;
        for(uint32_t k=s->offset[d];k<s->offset[d+1];k++){
            uint32_t i=s->order[k];
            if(!sem_bad(o->rows+i)&&eq(sf(s,i)->extension,L"py"))total++;
        }
        if(!root&&total<3)continue;
        unsigned seen=0;
        for(uint32_t k=s->offset[d];k<s->offset[d+1];k++){
            if(!(k%64)&&(!sem_tick(s,SEM_HEADERS,o->count,o->count+1)||!sem_time(s)))return;
            uint32_t i=s->order[k];SemFile *r=o->rows+i;
            if(sem_bad(r)||!eq(sf(s,i)->extension,L"py"))continue;
            if(!r->format&&!(r->evidence&(SE_SOURCE|SE_WHEEL)))check_source(s,i,false,true);
            if(!sem_bad(r)&&r->format==SF_PYTHON)seen++;
        }
        if(seen<2||(!root&&!module_init(s,d)))continue;
        o->dirs[d].python_level=root?1:(uint8_t)(depth+1);
        for(uint32_t k=s->offset[d];k<s->offset[d+1];k++){
            SemFile *r=o->rows+s->order[k];
            if(r->format==SF_PYTHON&&!sem_bad(r))r->evidence|=SE_NEIGHBOR;
        }
    }
}
void sem_sources(SRun *s)
{
    DsvmSemantic *o=s->out;
    for(uint32_t i=0;i<o->count;i++){
        if(!(i%256)&&!sem_tick(s,SEM_HEADERS,o->count,o->count+1))break;
        SemFile *r=o->rows+i;
        if(!(r->evidence&(SE_WHEEL|SE_SOURCE))||r->format||sem_bad(r))continue;
        const wchar_t *ext=sf(s,i)->extension;
        if(eq(ext,L"py")||eq(ext,L"pyi")||eq(ext,L"js"))check_source(s,i,eq(ext,L"js"),false);
    }
    if(!o->cancelled&&!o->error&&sem_time(s))library_members(s);
}


void sem_package_text(SRun *s,uint32_t i,bool js)
{
    check_source(s,i,js,false);
}
bool sem_source_evidence(SRun *s,uint32_t i)
{
    check_source(s,i,false,true);
    return s->out->rows[i].format==SF_PYTHON;
}
