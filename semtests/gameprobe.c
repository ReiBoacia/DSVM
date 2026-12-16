#ifdef __MINGW32__
#define __USE_MINGW_ANSI_STDIO 1
#endif
#include "private.h"
/* Bounded header diagnostics for two asset formats only. The output is
   numerical structure counts. No user path, unrecognized bytes or names. */
int wmain(int argc,wchar_t **argv)
{
    if(argc!=2)return 2;
    DsvmTaskOptions opt={0};DsvmAnalysis a={0};opt.deep=true;
    const wchar_t *path=argv[1];
    if(dsvm_analyze(&path,1,&opt,&a)!=DSVM_DONE)return 1;
    DsvmSemantic o={0};o.rows=calloc(a.count+1,sizeof(*o.rows));if(!o.rows)return 1;
    SRun s={0};s.a=&a;s.out=&o;s.kb=calloc(1,sizeof(*s.kb));
    s.opt.mode=SEM_SMART;s.opt.max_read_bytes=2u<<20;s.opt.max_probes=500;
    s.opt.deadline=GetTickCount64()+30000;
    unsigned revision[27]={0},errors[8]={0},dirs[8]={0},versions[18]={0},offset[257]={0},fields[8]={0};
    for(uint32_t i=0;i<a.count;i++){
        const DsvmFile *f=sf(&s,i);uint64_t n=f->logical_bytes;
        bool bk=eq(f->extension,L"bk2");
        if(!bk&&!eq(f->extension,L"pak"))continue;
        SReader rd;
        if(n<64||!sem_open(&s,i,&rd))continue;
        BYTE h[256]={0};
        DWORD k=bk?44:n>256?256:(DWORD)n;
        bool read=sem_read(&rd,bk?0:n-k,h,k);
        if(!sem_close(&rd)||!read)continue;
        if(bk){
            if(memcmp(h,"KB2",3))continue;
            revision[h[3]>='a'&&h[3]<='z'?h[3]-'a':26]++;
            if((uint64_t)le32(h+4)+8!=n)errors[0]++;
            if(le32(h+8)>1000000||!le32(h+8))errors[1]++;
            if(le32(h+12)>n)errors[2]++;
            if(le32(h+20)>16384||le32(h+24)>16384)errors[3]++;
            if(le32(h+40)>256)errors[4]++;
            if(44ull+12ull*le32(h+40)+4ull*le32(h+8)>=n)errors[5]++;
            unsigned mask=0;
            size_t d=sd(&s,i);
            for(int j=0;d!=SIZE_MAX&&j<6;j++,d=a.dirs[d].directory.parent){
                const wchar_t *name=dname(&s,(uint32_t)d);
                if(eq(name,L"Movies")||eq(name,L"Cinematics")||eq(name,L"Cutscenes"))mask|=1;
                if(eq(name,L"Content"))mask|=2;
                if(eq(name,L"Movies")&&j==0)mask|=4;
            }
            dirs[mask]++;
        }else{
            unsigned at=0;
            for(unsigned j=0;j+44<=k;j++)if(le32(h+j)==0x5a6f12e1u){at=k-j;break;}
            offset[at]++;
            if(at){
                const BYTE *p=h+k-at;
                uint32_t v=le32(p+4);versions[v<=16?v:17]++;
                uint64_t x=le64(p+8),y=le64(p+16);
                if(y<8)fields[0]++;
                if(x>n||y>n-x)fields[1]++;
                else if(x+y>n-at-17)fields[2]++;
                if(at+1<=k&&p[-1]>1)fields[3]++;
                unsigned check=0;for(unsigned j=24;j<44;j++)check|=p[j];
                if(!check)fields[4]++;
                bool nonascii=false;
                for(unsigned j=44;j<at;j++)if(p[j]>126||(p[j]&&p[j]<32))nonascii=true;
                if(nonascii)fields[5]++;
            }
        }
    }
    printf("{\"files\":%llu,\"probes\":%llu,\"bytes\":%llu",(uint64_t)a.count,o.probes,o.bytes_read);
#define WRITE(name) do{printf(",\"" #name "\":{");unsigned count=0;for(unsigned i=0;i<SEM_CAP(name);i++){ \
    if(name[i])printf("%s\"%u\":%u",count++?",":"",i,name[i]);}printf("}");}while(0)
    WRITE(revision);WRITE(errors);WRITE(dirs);WRITE(versions);WRITE(offset);WRITE(fields);printf("}\n");
    free(s.kb);dsvm_semantic_free(&o);dsvm_analysis_free(&a);return 0;
}
