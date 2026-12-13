#include <psapi.h>
#include <tlhelp32.h>
static double q_ms(void){
    LARGE_INTEGER f,n;QueryPerformanceFrequency(&f);QueryPerformanceCounter(&n);
    return n.QuadPart*1000./f.QuadPart;
}
static void q_stats(const char *point,int round){
    PROCESS_MEMORY_COUNTERS_EX mem={0};HANDLE h=GetCurrentProcess();DWORD handles=0,threads=0;
    HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD,0);
    THREADENTRY32 t={0};t.dwSize=sizeof(t);
    if(snap!=INVALID_HANDLE_VALUE){
        if(Thread32First(snap,&t))do{if(t.th32OwnerProcessID==GetCurrentProcessId())++threads;}while(Thread32Next(snap,&t));
        CloseHandle(snap);
    }
    GetProcessHandleCount(h,&handles);
    GetProcessMemoryInfo(h,(PROCESS_MEMORY_COUNTERS *)&mem,sizeof(mem));
    printf("{\"point\":\"%s\",\"round\":%d,\"ws\":%llu,\"peak\":%llu,\"private\":%llu,"
        "\"threads\":%lu,\"handles\":%lu,\"gdi\":%lu,\"user\":%lu}\n",
        point,round,(unsigned long long)mem.WorkingSetSize,(unsigned long long)mem.PeakWorkingSetSize,
        (unsigned long long)mem.PrivateUsage,threads,handles,GetGuiResources(h,0),GetGuiResources(h,1));
    fflush(stdout);
}
