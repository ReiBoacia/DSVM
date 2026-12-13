#include "console.h"
#include "dsvm/history.h"
#include <stdlib.h>
#include <wchar.h>
HANDLE cli_history_cancel(void);
static bool keep(const DsvmTaskProgress *p,const wchar_t *path,void *ctx){(void)p;(void)path;(void)ctx;return !cli_stopped();}
static bool number(const wchar_t *s,int64_t *v)
{
    size_t n;if(!positive_size(s,&n)||n>INT64_MAX)return false;*v=(int64_t)n;return true;
}
static bool output_row(void *context,const wchar_t *const *names,const wchar_t *const *row,size_t n)
{
    if(cli_stopped())return false;
    if(row)++*(size_t *)context;
    for(size_t i=0;i<n;i++){
        const wchar_t *v=row?row[i]:names[i];
        if(i)print(STD_OUTPUT_HANDLE,L"\t");
        if(!v){print(STD_OUTPUT_HANDLE,L"unknown");continue;}
        for(const wchar_t *p;(p=wcspbrk(v,L"\t\r\n"))!=NULL;v=p+1)
            print(STD_OUTPUT_HANDLE,L"%.*ls%ls",(int)(p-v),v,*p==L'\t'?L"\\t":*p==L'\r'?L"\\r":L"\\n");
        print(STD_OUTPUT_HANDLE,L"%ls",v);
    }
    print(STD_OUTPUT_HANDLE,L"\n");return true;
}
static int table(History *h,HistTable type,HistQuery *q,HistError *e)
{
    size_t rows=0;int rc=hist_stream(h,type,q,output_row,&rows,e);if(rc)return rc;
    if(type==H_INSPECT && !rows){if(!lstrcpynW(e->text,L"Snapshot not found",512))e->text[0]=0;return 12;}return 0;
}
static wchar_t *scope_text(const wchar_t **roots,int n)
{
    size_t len=1;for(int i=0;i<n;i++){size_t m=wcslen(roots[i])+1;if(m>SIZE_MAX/sizeof(wchar_t)-len)return NULL;len+=m;}
    wchar_t *s=calloc(len,sizeof(*s));if(!s)return NULL;
    size_t off=0;for(int i=0;i<n;i++){if(i)s[off++]=L'\n';size_t m=wcslen(roots[i]);memcpy(s+off,roots[i],m*sizeof(*s));off+=m;}
    return s;
}
int history_cli(int argc,wchar_t **argv)
{
    int pos=2;const wchar_t *db=NULL;
    if(pos+1<argc && !wcscmp(argv[pos],L"--db")){db=argv[pos+1];pos+=2;}
    if(pos==argc)return 2;
    const wchar_t *cmd=argv[pos++];bool save=!wcscmp(cmd,L"save"),integrity=!wcscmp(cmd,L"integrity"),list=!wcscmp(cmd,L"list"),
        inspect=!wcscmp(cmd,L"inspect"),compare=!wcscmp(cmd,L"compare");
    HistQuery q={0};if((inspect||compare)&&(pos==argc||!number(argv[pos++],&q.a)))return 2;
    if(compare&&(pos==argc||!number(argv[pos++],&q.b)))return 2;
    if(!(save||integrity||list||inspect||compare)||(!save && pos!=argc))return 2;
    const wchar_t **roots=calloc((size_t)argc,sizeof(*roots));if(!roots)return 1;
    int nr=0;bool confirmed=false,partial=false;const wchar_t *rules=NULL;
    for(;pos<argc;pos++){
        if(!wcscmp(argv[pos],L"--confirm-save"))confirmed=true;
        else if(!wcscmp(argv[pos],L"--include-partial"))partial=true;
        else if(!wcscmp(argv[pos],L"--rules")&&pos+1<argc)rules=argv[++pos];
        else if(!wcsncmp(argv[pos],L"--",2)){free(roots);return 2;}
        else roots[nr++]=argv[pos];
    }
    if(save && (!confirmed || !nr)){free(roots);return 2;}
    wchar_t *nearby=NULL;
    if(save && !rules){
        nearby=calloc(32768,sizeof(*nearby));
        if(!nearby){free(roots);return 1;}
        DWORD n=GetModuleFileNameW(NULL,nearby,32768);
        wchar_t *end=n && n<32768?wcsrchr(nearby,L'\\'):NULL;
        const wchar_t suffix[]=L"\\config\\classification.rules";
        if(!end || (size_t)(end-nearby)+sizeof(suffix)/sizeof(*suffix)>32768){free(nearby);free(roots);return 1;}
        memcpy(end,suffix,sizeof(suffix));
        DWORD attr=GetFileAttributesW(nearby);
        if(attr!=INVALID_FILE_ATTRIBUTES)rules=nearby;
        else if(GetLastError()!=ERROR_FILE_NOT_FOUND && GetLastError()!=ERROR_PATH_NOT_FOUND){free(nearby);free(roots);return 1;}
    }
    History *h=NULL;HistError e={0};int rc=hist_open(db,save,cli_history_cancel(),&h,&e),status=0;
    if(!rc && save){
        wchar_t *label=scope_text(roots,nr);DsvmAnalysis data={0};DsvmTaskOptions opts={0};opts.deep=true;opts.rules_file=rules;opts.progress=keep;
        if(!label)rc=7;
        else{
            DsvmPhase phase=dsvm_analyze(roots,(size_t)nr,&opts,&data);
            bool complete=hist_complete(&data);
            if(cli_stopped())status=130;
            else if(!complete&&!partial){print(STD_ERROR_HANDLE,L"Incomplete scan; snapshot was not saved.\n");status=3;}
            else{int64_t id;rc=hist_save(h,&data,label,&id,&e);
                if(!rc)print(STD_OUTPUT_HANDLE,L"snapshot_id=%lld complete=%d phase=%d files=%zu\n",(long long)id,complete,(int)phase,data.count);}
        }
        free(label);dsvm_analysis_free(&data);
    }
    if(!rc && integrity){rc=hist_integrity(h,&e);if(!rc)print(STD_OUTPUT_HANDLE,L"integrity=ok foreign_keys=ok\n");}
    if(!rc && list)rc=table(h,H_LIST,&q,&e);
    if(!rc && inspect){rc=table(h,H_INSPECT,&q,&e);if(!rc)rc=table(h,H_ROOTS,&q,&e);}
    if(!rc && compare){rc=hist_compare(h,q.a,q.b,&e);if(!rc)rc=table(h,H_SUMMARY,&q,&e);if(!rc)rc=table(h,H_EVENTS,&q,&e);if(!rc)rc=table(h,H_DIRS,&q,&e);}
    free(nearby);free(roots);hist_close(h);if(rc){print(STD_ERROR_HANDLE,L"history_error=%d %ls\n",rc,e.text);return cli_stopped()?130:1;}return status;
}
