/* In-memory provider boundary. Do not call registry or enumerate paths. */
#include "private.h"
#include "dkl/anchors.h"
#define ASSERT(c) do{if(!(c)){fprintf(stderr,"registration check %d failed\n",__LINE__);return 1;}}while(0)
static void executable(SRun *s,unsigned i,const wchar_t *name,const wchar_t *title,unsigned ms)
{
    DsvmEntry *e=&s->a->entries[i];
    e->file.name=name;e->file.logical_bytes=100;
    SemFile *r=s->out->rows+i;
    r->format=SF_PE;r->versioned=true;
    r->product=sem_product(s,title,SE_PE_PRODUCT);r->publisher=1;
    r->file_ms=ms;r->evidence=SE_BINARY_EXE|SE_LAYOUT|SE_HEADER;
}
int main(void)
{
    /* Synthetic wide strings only. No drive, registry or file queries. */
    const wchar_t *base=L"Q:\\Pack",*moved=L"Z:\\Studio\\移动 后";
    const wchar_t *old_item=L"q:\\PACK\\Lib\\abc.py",*new_item=L"Z:\\Studio\\移动 后\\Lib\\abc.py";
    const wchar_t *old_rel=sem_layout_relative(base,old_item),*new_rel=sem_layout_relative(moved,new_item);
    ASSERT(old_rel&&new_rel&&!wcscmp(old_rel,new_rel)&&!wcscmp(new_rel,L"Lib\\abc.py"));
    ASSERT(!sem_layout_relative(base,new_item));
    ASSERT(!sem_layout_relative(moved,old_item));
    ASSERT(!sem_layout_relative(base,L"Z:\\Pack\\Lib\\abc.py"));
    ASSERT(!sem_layout_relative(base,L"Q:\\Pack-old\\Lib\\abc.py"));
    ASSERT(!sem_layout_relative(base,L"Q:\\Pack\\"));
    ASSERT(!sem_layout_relative(base,base));
    ASSERT(!sem_layout_relative(base,L"Q:\\Pack\\\\Lib\\abc.py"));
    ASSERT(!sem_layout_relative(moved,L"Z:\\Studio\\移动 后2\\Lib\\abc.py"));
    ASSERT(!sem_layout_relative(NULL,new_item)&&!sem_layout_relative(base,NULL));
    const wchar_t *nested=sem_layout_relative(L"Q:\\Pack\\Lib\\",old_item);
    ASSERT(nested&&!wcscmp(nested,L"abc.py"));
    SRun s={0};DsvmSemantic o={0};DsvmAnalysis a={0};
    s.out=&o;s.a=&a;s.opt.inventory_only=true;
    uint32_t order[6]={0,1,2,3,4,5},offset[5]={0,0,2,5,6};
    uint32_t child[4]={1,SEM_NO,3,SEM_NO},next[4]={SEM_NO,2,SEM_NO,SEM_NO};
    s.order=order;s.offset=offset;s.child=child;s.next=next;
    o.dirs=calloc(4,sizeof(*o.dirs));o.rows=calloc(6,sizeof(*o.rows));
    a.dirs=calloc(4,sizeof(*a.dirs));a.entries=calloc(6,sizeof(*a.entries));
    ASSERT(o.dirs&&o.rows&&a.dirs&&a.entries);
    a.count=o.count=6;a.dir_count=o.dir_count=4;
    wchar_t root[]=L"Fixture",vm[]=L"Fixture\\Studio",py[]=L"Fixture\\Interpreter",lib[]=L"Fixture\\Interpreter\\Lib";
    a.dirs[0].directory.path=root;a.dirs[1].directory.path=vm;
    a.dirs[2].directory.path=py;a.dirs[3].directory.path=lib;
    a.dirs[0].directory.parent=SIZE_MAX;a.dirs[3].directory.parent=2;
    executable(&s,0,L"vmplayer.exe",L"VMware Player",0x00110005);
    executable(&s,1,L"vmware.exe",L"VMware Workstation",0x00110005);
    executable(&s,2,L"python.exe",L"Python",0x0003000d);
    executable(&s,3,L"pythonw.exe",L"Python",0x0003000d);
    executable(&s,4,L"tool.exe",L"Example Tool",0x00010001);
    a.entries[5].file.name=L"abc.py";a.entries[5].file.logical_bytes=100;
    for(unsigned i=0;i<6;i++)a.entries[i].directory=i<2?1:i<5?2:3;
    const wchar_t *work=L"VMware Workstation 17.5",*runtime=L"Python 3.13.1 (64-bit)";
    for(unsigned trial=0;trial<2;trial++){
        const wchar_t *name=trial?work:L"VMware";
        sem_attach(&s,0,name,SG_APP,SP_NONE,SB_REGISTERED,ST_LIKELY,SD_INSTALL);
        o.dirs[0].loc.specificity=(uint16_t)wcslen(root);
        ASSERT(o.dirs[0].loc.scope);
        sem_vendor_resolve(&s,0);
        ASSERT(!o.dirs[0].loc.scope&&!o.dirs[0].app_layout);
    }
    unsigned cases=0;
    for(unsigned kind=1;kind<=2;kind++){
        const wchar_t *name=kind==1?work:runtime,*old=kind==1?L"VMware Workstation 16.3":L"Python 3.12.4 (64-bit)";
        unsigned peer=kind==1?0:3;
        size_t n=wcslen(a.dirs[kind].directory.path);
        for(unsigned trial=0;trial<10;trial++){
            bool second=trial==4||trial==5||trial==6||trial==8;
            SemDir *t=o.dirs+kind;*t=(SemDir){0};t->verified_pe=second?2:1;
            o.rows[peer].versioned=second;
            o.rows[peer].publisher=trial==8?2:1;
            if(trial==9)o.rows[kind==1?1:2].extra|=SX_SETUP;
            if(trial!=3&&trial!=4&&trial!=8){
                const wchar_t *label=trial==1||trial==5?old:trial==7?(kind==1?runtime:work):name;
                sem_attach(&s,kind,label,SG_APP,SP_NONE,SB_REGISTERED,ST_LIKELY,SD_INSTALL);
                t->loc.specificity=(uint16_t)((trial==2||trial==6)?2:n);
            }
            sem_vendor_resolve(&s,kind);
            bool wanted=trial==0||trial==4||trial==5||trial==6;
            ASSERT((t->loc.trust==ST_CHECKED)==wanted);
            ASSERT(!wanted||t->app_layout==kind);
            ASSERT(trial!=0||t->loc.basis==SB_REGISTERED);
            ASSERT(trial==0||!wanted||t->loc.basis==SB_APP_LAYOUT);
            ASSERT(trial!=5||!eq(sem_scope_title(&o,t->loc.scope),old));
            ASSERT(wanted||!t->loc.scope);cases++;
            o.rows[kind==1?1:2].extra=0;
        }
    }
    free(o.dirs);free(o.rows);free(o.products);free(a.dirs);free(a.entries);
    printf("11 relocation assertions, in-memory parent checks 2 and version/peer checks %u\n",cases);
    return 0;
}
