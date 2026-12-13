#include "console.h"
#include "dsvm/cleanup.h"
#include <wchar.h>

static void string(const wchar_t *s)
{
    print(STD_OUTPUT_HANDLE,L"\"");
    const wchar_t *start=s;
    for(const wchar_t *p=s;;p++){
        if(*p && *p>=32 && *p!=L'"' && *p!=L'\\')continue;
        if(p>start)print(STD_OUTPUT_HANDLE,L"%.*ls",(int)(p-start),start);
        if(!*p)break;
        if(*p<32)print(STD_OUTPUT_HANDLE,L"\\u%04x",(unsigned)*p);
        else print(STD_OUTPUT_HANDLE,L"\\%lc",*p);
        start=p+1;
    }
    print(STD_OUTPUT_HANDLE,L"\"");
}
static bool tick(size_t rows,uint64_t files,void *ctx)
{(void)rows;(void)files;(void)ctx;return !cli_stopped();}
static void totals(const CuTotals *s,bool observed)
{
    print(STD_OUTPUT_HANDLE,L"\"files\":%llu,\"logical\":%llu,\"known_allocated\":%llu,\"unknown_allocation_files\":%llu,"
          L"\"incomplete\":%ls,\"allocation_total\":",s->files,s->logical,s->allocated,s->unknown,s->incomplete?L"true":L"false");
    if(!observed || s->unknown || s->incomplete)print(STD_OUTPUT_HANDLE,L"null");
    else print(STD_OUTPUT_HANDLE,L"%llu",s->allocated);
    print(STD_OUTPUT_HANDLE,L",\"logical_total\":");
    if(!observed || s->incomplete)print(STD_OUTPUT_HANDLE,L"null");
    else print(STD_OUTPUT_HANDLE,L"%llu",s->logical);
}
int cleanup_cli(int argc,wchar_t **argv)
{
    if(argc==3 && !wcscmp(argv[2],L"--help")){
        print(STD_OUTPUT_HANDLE,L"cleanup detect (--category system|applications | --all-categories) [--rules FILE.rules] [--dry-run]\n"
            L"Read-only cache inventory. UTF-8 JSON v2. Exit 0 complete, 1 error, 2 arguments, 3 partial, 130 cancelled.\n"
            L"只读检测系统或应用缓存。统计结果不代表可释放空间。\n");
        return 0;
    }
    CuOptions o={0};o.progress=tick;
    bool valid=argc>=4 && !wcscmp(argv[2],L"detect");
    for(int i=3;i<argc && valid;i++){
        if(!wcscmp(argv[i],L"--category") && !o.categories && i+1<argc){
            ++i;
            for(unsigned c=1;c<=CU_APPLICATIONS;c*=2)if(!wcscmp(argv[i],cu_category_name(c)))o.categories=c;
            valid=o.categories!=0;
        }else if(!wcscmp(argv[i],L"--all-categories") && !o.categories)o.categories=CU_ALL;
        else if(!wcscmp(argv[i],L"--rules") && !o.rules_file && i+1<argc && wcsncmp(argv[i+1],L"--",2))o.rules_file=argv[++i];
        else if(wcscmp(argv[i],L"--dry-run"))valid=false;
    }
    if(!valid || !o.categories){print(STD_ERROR_HANDLE,L"Invalid cleanup command or arguments. For read-only detection, use cleanup detect. See cleanup --help.\n");return 2;}
    CuResult r={0};DWORD e=cu_detect(&o,&r);
    if(e){print(STD_ERROR_HANDLE,L"Cleanup detection failed: code=%lu config_line=%zu\n",e,r.error_line);cu_dispose(&r);return 1;}
    CuTotals sum;
    if(cu_summary(&r,CU_ALL,CU_GROUPS,&sum)){cu_dispose(&r);return 1;}
    print(STD_OUTPUT_HANDLE,L"{\"schema\":2,\"read_only\":true,\"state\":\"%ls\",\"items\":[",
          r.cancelled?L"cancelled":r.partial?L"partial":L"complete");
    static const wchar_t *const obs[]={L"no",L"yes",L"unknown"};
    for(size_t i=0;i<r.count;i++){
        const CuCandidate *c=r.items+i;
        const CuRule *rule=&c->rule;
        print(STD_OUTPUT_HANDLE,L"%ls{\"candidate\":%zu,\"rule\":",i?L",":L"",c->id);string(rule->id);
        print(STD_OUTPUT_HANDLE,L",\"category\":");string(cu_category_name(rule->category));
        print(STD_OUTPUT_HANDLE,L",\"group\":");string(cu_group_name(rule->group));
        print(STD_OUTPUT_HANDLE,L",\"name\":");string(rule->name);
        print(STD_OUTPUT_HANDLE,L",\"name_zh\":");string(rule->name_zh);
        print(STD_OUTPUT_HANDLE,L",\"path\":");string(c->path);
        print(STD_OUTPUT_HANDLE,L",\"purpose\":");string(rule->purpose);
        print(STD_OUTPUT_HANDLE,L",\"purpose_zh\":");string(rule->purpose_zh);
        print(STD_OUTPUT_HANDLE,L",\"match\":");string(rule->match);
        print(STD_OUTPUT_HANDLE,L",\"impact\":");string(rule->impact);
        print(STD_OUTPUT_HANDLE,L",\"impact_zh\":");string(rule->impact_zh);
        print(STD_OUTPUT_HANDLE,L",\"management_uri\":");
        const wchar_t *uri=cu_management_uri(rule);
        if(uri)string(uri);else print(STD_OUTPUT_HANDLE,L"null");
        print(STD_OUTPUT_HANDLE,L",\"risk\":\"R%u\",\"state\":\"%ls\",\"code\":%lu,\"app_running\":\"%ls\","
              L"\"protected_entries\":%llu,\"unrecognized_entries\":%llu,\"rule_version\":%u,\"access\":\"%ls\",",
              rule->risk,cu_status_name(c->status),c->error,obs[c->running],c->protected_entries,c->unrecognized,
              rule->version,c->status==CU_DENIED?L"denied":c->target_exists?L"metadata-read":L"unknown");
        ULARGE_INTEGER at,mtime;
        at.LowPart=c->detected.dwLowDateTime;at.HighPart=c->detected.dwHighDateTime;
        mtime.LowPart=c->modified.dwLowDateTime;mtime.HighPart=c->modified.dwHighDateTime;
        print(STD_OUTPUT_HANDLE,L"\"detected_filetime\":%llu,\"latest_modified_filetime\":",at.QuadPart);
        if(mtime.QuadPart)print(STD_OUTPUT_HANDLE,L"%llu",mtime.QuadPart);else print(STD_OUTPUT_HANDLE,L"null");
        print(STD_OUTPUT_HANDLE,L",");totals(&c->totals,c->target_exists);print(STD_OUTPUT_HANDLE,L"}");
    }
    print(STD_OUTPUT_HANDLE,L"],\"union\":{");totals(&sum,true);print(STD_OUTPUT_HANDLE,L"}}\n");
    int rc=r.cancelled?130:r.partial?3:0;
    cu_dispose(&r);return rc;
}
