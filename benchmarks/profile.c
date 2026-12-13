/* Single-threaded diagnostic build. Include only these production units to time
 * specific API calls without changing or instrumenting the shipping library. */
#ifdef __MINGW32__
#define __USE_MINGW_ANSI_STDIO 1
#endif
#include "analysis_internal.h"
#include <stdio.h>
static struct {unsigned long long calls;LONGLONG ticks;} counters[11];
static LONGLONG tick(void){LARGE_INTEGER t;QueryPerformanceCounter(&t);return t.QuadPart;}
#define MEASURE(id,type,expr) do {LONGLONG t=tick();type result=(expr);DWORD err=GetLastError(); \
    counters[id].ticks+=tick()-t;counters[id].calls++;SetLastError(err);return result;} while(0)
static HANDLE opened(LPCWSTR p,DWORD a,DWORD s,LPSECURITY_ATTRIBUTES sa,DWORD d,DWORD f,HANDLE h){
    MEASURE(0,HANDLE,CreateFileW(p,a,s,sa,d,f,h));
}
static BOOL closed(HANDLE h){MEASURE(1,BOOL,CloseHandle(h));}
static BOOL standard(HANDLE h,BY_HANDLE_FILE_INFORMATION *p){MEASURE(2,BOOL,GetFileInformationByHandle(h,p));}
static BOOL extra(HANDLE h,FILE_INFO_BY_HANDLE_CLASS c,LPVOID p,DWORD n){
    int j=c==FileIdInfo?3:c==FileStandardInfo?4:c==FileBasicInfo?5:6;
    MEASURE(j,BOOL,GetFileInformationByHandleEx(h,c,p,n));
}
static BOOL next_file(HANDLE h,WIN32_FIND_DATAW *d){MEASURE(7,BOOL,FindNextFileW(h,d));}
static wchar_t *joined(const wchar_t *p,const wchar_t *n){MEASURE(8,wchar_t *,ds_join(p,n));}
static void *profile_growth(void *p,size_t n,size_t *cap,size_t width){
    if(n<*cap)return ds_grow(p,n,cap,width);
    MEASURE(9,void *,ds_grow(p,n,cap,width));
}
static const wchar_t *classified(const DsRules *rules,const DsvmFile *f,bool usage){
    MEASURE(10,const wchar_t *,ds_class(rules,f,usage));
}
#define CreateFileW opened
#define CloseHandle closed
#define GetFileInformationByHandle standard
#define GetFileInformationByHandleEx extra
#define FindNextFileW next_file
#define ds_join joined
#define ds_grow profile_growth
#define ds_class classified
#include "../src/scanner/scan.c"
#include "../src/platform/windows/metadata.c"
#include "../src/analyzer/inventory.c"
int wmain(int argc,wchar_t **argv){
    if(argc!=3)return 2;
    DsvmAnalysis a;DsvmTaskOptions o={0};o.deep=true;o.rules_file=argv[2];const wchar_t *p=argv[1];
    LARGE_INTEGER f;QueryPerformanceFrequency(&f);double ms=1000./f.QuadPart;
    const char *names[]={"open","close","info","id","standard","basic","other","next","path","grow","class"};
    LONGLONG start=tick();DsvmPhase state=dsvm_analyze(&p,1,&o,&a);
    printf("call,count,ms\ntotal,%zu,%.4f\n",a.count,(tick()-start)*ms);
    for(int i=0;i<11;i++)printf("%s,%llu,%.4f\n",names[i],counters[i].calls,counters[i].ticks*ms);
    dsvm_analysis_free(&a);return state!=DSVM_DONE;
}
