#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>
#include <stdlib.h>
#include <string.h>
#include "dkl.h"
#define DKL_LIMIT 8
#define DKL_STEPS 8192u
_Static_assert(sizeof(wchar_t)==2 && DKL_GATE_COUNT<=128,"Requires UTF-16 Windows and ABI 1");
struct DklIndex {
    DklRule rules[DKL_RULE_COUNT+1];
    uint16_t first[DKL_ROOT_COUNT+1],next[DKL_RULE_COUNT+1];
};
static bool verified(const unsigned char *p)
{
    static const unsigned char sha[32]=DKL_SHA_BYTES;
    BCRYPT_ALG_HANDLE alg=NULL;
    BCRYPT_HASH_HANDLE h=NULL;
    BYTE digest[32];
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,NULL,0)<0)return false;
    NTSTATUS status=BCryptCreateHash(alg,&h,NULL,0,NULL,0,0);
    if(status>=0)status=BCryptHashData(h,(PUCHAR)p,DKL_BYTES,0);
    if(status>=0)status=BCryptFinishHash(h,digest,sizeof digest,0);
    if(h)BCryptDestroyHash(h);
    BCryptCloseAlgorithmProvider(alg,0);
    return status>=0 && !memcmp(digest,sha,sizeof sha);
}
static unsigned word(const BYTE *p){return (unsigned)p[0]+((unsigned)p[1]<<8);}
static bool fill(DklIndex *t,const BYTE *p)
{
    if(!verified(p)||memcmp(p,"DKL0001",8)||word(p+8)!=DKL_RULE_COUNT||word(p+10)!=DKL_ROOT_COUNT||
        word(p+12)!=DKL_GATE_COUNT||word(p+14)!=600u||DKL_BYTES!=16u+600u*DKL_RULE_COUNT)return false;
    p+=16;
    for(unsigned i=1;i<=DKL_RULE_COUNT;i++,p+=600){
        DklRule *r=&t->rules[i];
        r->id=(uint16_t)word(p);r->root=p[2];r->kind=p[3];r->family=p[4];
        r->category=p[5];r->ceiling=p[6];r->depth=p[7];
        if(r->id!=i||!r->root||r->root>DKL_ROOT_COUNT||!r->kind||r->kind>DKL_TREE||
           !r->family||r->family>DKL_FAMILY_COUNT||!r->category||r->category>DKL_CATEGORY_COUNT||
           !r->ceiling||r->ceiling>DKL_SUPPORTED||!r->depth||r->depth>DKL_LIMIT)return false;
        memcpy(&r->required,p+8,16);
        memcpy(r->name,p+24,64);
        for(unsigned j=0;j<128;j++)r->relative[j]=(wchar_t)p[88+j];
        memcpy(r->zh,p+216,192);memcpy(r->en,p+408,192);
        if(!r->name[0]||r->name[63]||!r->relative[0]||r->relative[127]||r->en[95]||r->zh[95]||
           !r->zh[0]||!r->en[0]||!(r->required.w[0]|r->required.w[1]))return false;
        t->next[i]=t->first[r->root];t->first[r->root]=(uint16_t)i;
    }
    return true;
}
DklIndex *dkl_load(const void *data,size_t length)
{
    if(!data||length!=DKL_BYTES)return NULL;
    BYTE *copy=malloc(length);
    if(!copy)return NULL;
    memcpy(copy,data,length);
    DklIndex *idx=calloc(1,sizeof *idx);
    if(idx&&!fill(idx,copy)){free(idx);idx=NULL;}
    free(copy);
    return idx;
}
void dkl_free(DklIndex *idx){free(idx);}
const DklRule *dkl_rule(const DklIndex *t,unsigned id)
{
    return t&&id&&id<=DKL_RULE_COUNT?&t->rules[id]:NULL;
}

typedef struct {const wchar_t *s;int n;} Span;
typedef struct {Span key,value;} Binding;
typedef struct {
    Span part[DKL_LIMIT];
    Binding bound[DKL_LIMIT];
    unsigned depth,count,steps;
    bool overflow;
} Trial;
static bool same(Span a,Span b)
{
    return a.n==b.n && a.n>0 && CompareStringOrdinal(a.s,a.n,b.s,b.n,TRUE)==CSTR_EQUAL;
}
static bool isword(Span a,const wchar_t *key)
{
    return same(a,(Span){key,(int)wcslen(key)});
}
static bool reserved(Span a)
{
    int n=0;
    while(n<a.n && a.s[n]!='.')n++;
    while(n&&a.s[n-1]==' ')n--;
    Span b={a.s,n};
    if(n==3)return isword(b,L"CON")||isword(b,L"PRN")||isword(b,L"AUX")||isword(b,L"NUL");
    if(n==4){
        wchar_t c=a.s[3];
        b.n=3;
        return ((c>='0'&&c<='9')||c==0xb9||c==0xb2||c==0xb3)&&(isword(b,L"COM")||isword(b,L"LPT"));
    }
    return (n==6&&isword(b,L"CONIN$"))||(n==7&&isword(b,L"CONOUT$"));
}
static bool split(Trial *a,const wchar_t *rel,size_t len)
{
    if(!rel||!len||len>32767u)return false;
    size_t start=0;
    for(size_t i=0;i<=len;i++){
        wchar_t c=i==len?L'/':rel[i];
        if(c==L'/'||c==L'\\'){
            if(i==start||i-start>255||rel[i-1]=='.'||rel[i-1]==' ')return false;
            Span p={rel+start,(int)(i-start)};
            if(reserved(p))return false;
            if(a->depth<DKL_LIMIT)a->part[a->depth]=p;
            a->depth++;start=i+1;
        }else if(c<32||c==127||wcschr(L":*?\"<>|",c)||(c>=0x202a&&c<=0x202e)||(c>=0x2066&&c<=0x2069))return false;
        else if(c>=0xd800&&c<=0xdbff){
            if(i+1>=len||rel[i+1]<0xdc00||rel[i+1]>0xdfff)return false;
            i++;
        }else if(c>=0xdc00&&c<=0xdfff)return false;
    }
    return true;
}
static bool digits(Span v,bool dotted)
{
    bool dot=false,last=false;
    for(int n=0;n<v.n;n++){
        if(v.s[n]>='0'&&v.s[n]<='9')last=true;
        else if(dotted&&v.s[n]=='.'&&last){last=false;dot=true;}
        else return false;
    }
    return last&&dot==dotted;
}
static bool has_digit(Span k){return isword(k,L"digits")||isword(k,L"total");}
static bool step(Trial *t)
{
    if(t->steps>=DKL_STEPS){t->overflow=true;return false;}
    t->steps++;return true;
}
/* Backtracking is over the bounded compiled template, never over the file tree.
   Placeholders are confined to one validated segment. Do not return captures. */
static bool test(Trial *t,const wchar_t *p,unsigned level,int pos)
{
    if(!step(t)||level>=DKL_LIMIT||level>=t->depth)return false;
    Span part=t->part[level];
    const wchar_t *start=p;
    while(*p&&*p!='/'&&*p!='{')p++;
    if(p!=start){
        int n=(int)(p-start);
        if(pos+n>part.n||!same((Span){start,n},(Span){part.s+pos,n}))return false;
        pos+=n;
    }
    if(!*p)return pos==part.n;
    if(*p=='/')return pos==part.n&&test(t,p+1,level+1,0);
    const wchar_t *end=wcschr(p,L'}');
    if(!end||pos==part.n)return false;
    Span key={p+1,(int)(end-p-1)};
    for(unsigned j=0;j<t->count;j++){
        const Binding *b=&t->bound[j];
        if(!same(key,b->key))continue;
        return pos+b->value.n<=part.n&&same(b->value,(Span){part.s+pos,b->value.n})&&test(t,end+1,level,pos+b->value.n);
    }
    if(t->count>=DKL_LIMIT)return false;
    bool v=isword(key,L"version"),num=has_digit(key);
    int tail=part.n-pos;
    int last=(!end[1]||end[1]=='/')?tail:1;
    for(int n=tail;n>=last;n--){
        if(!step(t))return false;
        Span value={part.s+pos,n};
        if(value.s[n-1]>=0xd800&&value.s[n-1]<=0xdbff)continue;
        if(end[1]&&end[1]!='/'&&n==tail)continue;
        if((num||v)&&!digits(value,v))continue;
        t->bound[t->count++]=(Binding){key,value};
        if(test(t,end+1,level,pos+n))return true;
        t->count--;
        if(t->overflow)return false;
    }
    return false;
}
DklResult dkl_match(const DklIndex *idx,const DklRequest *q)
{
    const DklResult none={0};
    const unsigned allow=DKL_ROOT_BOUND|DKL_AUTHORIZED;
    if(!idx||!q||!q->root||q->root>DKL_ROOT_COUNT||
       (q->flags!=allow&&q->flags!=(allow|DKL_IS_DIR)))return none;
    /* No future/tombstone evidence is accepted under this vocabulary. */
    for(unsigned i=DKL_GATE_COUNT;i<128;i++)
        if(q->evidence.w[i>>6]&(UINT64_C(1)<<(i&63u)))return none;
    Trial t={0};
    if(!split(&t,q->relative,q->length))return none;
    DklResult out=none;
    unsigned depth=0,rank=0;
    bool directory=(q->flags&DKL_IS_DIR)!=0;
    for(unsigned i=idx->first[q->root];i;i=idx->next[i]){
        const DklRule *r=&idx->rules[i];
        if(r->depth<depth||t.depth<r->depth)continue;
        bool through=t.depth>r->depth;
        if(through?r->kind!=DKL_TREE:directory!=(r->kind!=DKL_FILE))continue;
        t.count=0;t.steps=0;
        if(!test(&t,r->relative,0,0)){
            if(t.overflow)return none;
            continue;
        }
        DklMask need={{r->required.w[0]&~q->evidence.w[0],r->required.w[1]&~q->evidence.w[1]}};
        unsigned state=(need.w[0]||need.w[1])?DKL_PATTERN:r->ceiling;
        if(r->depth==depth&&state<rank)continue;
        if(r->depth==depth&&state==rank){
            out=none;out.state=DKL_TIE;continue;
        }
        depth=r->depth;rank=state;
        out.missing=need;out.state=(uint8_t)state;out.rule=r->id;
        out.scope=(uint8_t)(through?DKL_LOCATION:r->kind);
    }
    return out;
}
