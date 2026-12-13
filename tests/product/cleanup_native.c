#ifdef __MINGW32__
#define __USE_MINGW_ANSI_STDIO 1
#endif
#include "private.h"
#include <aclapi.h>
#include <stdio.h>

static bool cancel_early(size_t rows,uint64_t files,void *ctx)
{(void)rows;(void)ctx;return files<1;}
static int catalogue(void)
{
    unsigned system=0,apps=0;
    for(size_t i=0;i<cu_builtin_count;i++){
        const CuRule *r=cu_builtin+i;
        if(!r->enabled || !*r->name || !*r->name_zh || !*r->purpose || !*r->purpose_zh ||
           !*r->match || !*r->impact || !*r->impact_zh || r->version!=2)return 1;
        for(size_t j=0;j<i;j++)if(!wcscmp(r->id,cu_builtin[j].id))return 2;
        const wchar_t *uri=cu_management_uri(r);
        if(r->category==CU_SYSTEM){
            if(!uri || wcscmp(uri,L"ms-settings:storagesense") || r->group!=CU_WINDOWS)return 3;
            system++;
        }else if(r->category==CU_APPLICATIONS){
            if(uri || r->group<CU_EDGE || r->group>CU_FIREFOX)return 4;
            apps++;
        }else return 5;
    }
    return system==6 && apps==7?0:6;
}
int wmain(int argc,wchar_t **argv)
{
    if(argc==2 && !wcscmp(argv[1],L"catalogue"))return catalogue();
    if(argc<3)return 2;
    const wchar_t *names[]={L"Temp",L"Windows",L"Local"};
    const wchar_t *roots[ROOT_COUNT];
    for(size_t i=0;i<ROOT_COUNT;i++)if(!(roots[i]=ds_join(argv[1],names[i])))return 1;
    CuOptions o={CU_ALL,argc>=4?argv[3]:NULL,NULL,NULL};
    CuObservation apps[4]={CU_NO,CU_NO,CU_NO,CU_NO};
    if(!wcscmp(argv[2],L"running"))apps[0]=CU_YES;
    if(!wcscmp(argv[2],L"cancel"))o.progress=cancel_early;
    HANDLE lock=INVALID_HANDLE_VALUE;
    if(!wcscmp(argv[2],L"locked")){
        wchar_t *file=ds_join(roots[0],L"one.tmp");
        lock=CreateFileW(file,GENERIC_READ,0,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);free(file);
        if(lock==INVALID_HANDLE_VALUE)return 1;
    }
    if(!wcscmp(argv[2],L"denied")){
        SECURITY_DESCRIPTOR desc;ACL acl;SECURITY_ATTRIBUTES sa={sizeof(sa),&desc,FALSE};
        wchar_t *dir=ds_join(roots[2],L"Google\\Chrome\\User Data\\Default\\GPUCache");
        bool ok=InitializeAcl(&acl,sizeof(acl),ACL_REVISION) && InitializeSecurityDescriptor(&desc,SECURITY_DESCRIPTOR_REVISION) &&
                SetSecurityDescriptorDacl(&desc,TRUE,&acl,FALSE) && CreateDirectoryW(dir,&sa);
        free(dir);if(!ok)return 1;
    }
    CuResult r={0};DWORD e=cu_detect_at(&o,&r,roots,apps);
    if(lock!=INVALID_HANDLE_VALUE)CloseHandle(lock);
    printf("result %lu %llu %d %d\n",e,(unsigned long long)r.error_line,r.partial,r.cancelled);
    if(!e)for(size_t i=0;i<r.count;i++){
        CuCandidate *v=r.items+i;
        printf("row %ls %ls %llu %llu %llu %llu %u %llu %d %lu %d %llu\n",v->rule.id,
            cu_status_name(v->status),v->totals.files,v->totals.logical,v->totals.allocated,v->totals.unknown,
            v->rule.risk,v->protected_entries,v->running,v->error,v->totals.incomplete,v->unrecognized);
    }
    if(!e){
        CuTotals sum;
        if(cu_summary(&r,CU_ALL,CU_GROUPS,&sum))return 3;
        printf("union %llu %llu %llu\n",sum.files,sum.logical,sum.allocated);
    }
    cu_dispose(&r);for(size_t i=0;i<ROOT_COUNT;i++)free((void *)roots[i]);return 0;
}
