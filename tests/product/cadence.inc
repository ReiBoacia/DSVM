/* Explicit visible test run only. No instrumentation linked in DSVM. */
#include <dwmapi.h>
#include "present.inc"
#include "product.h"
static double cpu_time(void)
{
    FILETIME birth,exitTime,k,u;
    if(!GetProcessTimes(GetCurrentProcess(),&birth,&exitTime,&k,&u))return 0;
    return ((double)ex_time(k)+(double)ex_time(u))/10000.;
}
static bool sample_frames(App *a,int mode,const char *tag)
{
    HWND h=a->hwnd;Browser *b=a->browser;
    ShowWindow(h,SW_SHOWNOACTIVATE);SetWindowPos(h,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);UpdateWindow(h);
    if(!IsWindowVisible(h) || IsIconic(h) || FAILED(DwmFlush()))return false;
    double visible[1024],previous=0;int hits=0,combined=0;
    if(mode){observe_monitor(h);present_stamp(&combined);}
    DWM_TIMING_INFO before={0},after={0};before.cbSize=after.cbSize=sizeof(before);
    HRESULT info=DwmGetCompositionTimingInfo(NULL,&before);
    double frames[1024],last=q_ms(),t0=last,cpu=cpu_time(),draw=0,maximum=0;int n=0,miss=0,steps=0;
    for(int i=0;i<(mode==0?200:mode==1 || mode==4?10:160);i++){
        if(mode==1 || mode==4){
            rail_to(a,!(i%2));
            last=0;previous=0;
            while(a->product->rail!=a->product->railTarget && q_ms()-t0<12000){
                MSG m;
                if(gui_next(a,&m)<=0)return false;
                TranslateMessage(&m);double tick=q_ms();DispatchMessageW(&m);
                if(m.message!=WM_PAINT || m.hwnd!=h)continue;
                draw+=q_ms()-tick;steps++;
                if(FAILED(DwmFlush()))return false;
                double stamp=present_stamp(&combined);
                if(stamp && previous && hits<1024)visible[hits++]=stamp-previous;
                if(stamp)previous=stamp;
                double now=q_ms();
                if(last && n<1024)frames[n++]=now-last;
                last=now;
            }
            if(mode==4 && !b->thread)return false;
            continue;
        }
        MSG msg;
        while(PeekMessageW(&msg,NULL,0,0,PM_REMOVE)){
            if(msg.message==WM_QUIT)return false;
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
        if(!mode){Sleep(10);continue;}
        double tick=q_ms();
        if(mode==2){
            int tile=EX_TILE+i%10;bool sent=false;
            for(size_t j=0;j<a->hitCount;j++)if(a->hits[j].id==tile){
                RECT t=a->hits[j].rect;
                SendMessageW(h,WM_MOUSEMOVE,0,MAKELPARAM((t.left+t.right)/2,(t.top+t.bottom)/2));sent=true;break;
            }
            if(!sent)return false;
        }else ex_action(a,EX_NEXT);
        UpdateWindow(h);draw+=q_ms()-tick;steps++;
        if(FAILED(DwmFlush()))return false;
        double stamp=present_stamp(&combined);
        if(stamp && previous && hits<1024)visible[hits++]=stamp-previous;
        if(stamp)previous=stamp;
        double now=q_ms();frames[n++]=now-last;last=now;
    }
    double elapsed=q_ms()-t0,spent=cpu_time()-cpu,sum=0;
    stop_observation();
    printf("{\"desktop\":\"%s\",\"combined\":%d,\"intervals\":[",tag,combined);
    for(int j=0;j<hits;j++)printf("%s%.3f",j?",":"",visible[j]);
    printf("]}\n");
    bool valid=SUCCEEDED(info) && SUCCEEDED(DwmGetCompositionTimingInfo(NULL,&after));
    if(mode && !n)return false;
    printf("{\"frames\":\"%s\",\"ms\":%.3f,\"cpu_one_core\":%.3f,\"steps\":%d,\"paint_ms\":%.3f,"
        "\"hz\":%.2f,\"refresh\":%llu,\"displayed\":%llu,\"intervals\":[",tag,elapsed,spent*100./elapsed,steps,steps?draw/steps:0.,
        valid && before.rateRefresh.uiDenominator?(double)before.rateRefresh.uiNumerator/before.rateRefresh.uiDenominator:0.,
        valid?(unsigned long long)(after.cRefresh-before.cRefresh):0ull,valid?(unsigned long long)(after.cFrameDisplayed-before.cFrameDisplayed):0ull);
    for(int j=0;j<n;j++){
        printf("%s%.3f",j?",":"",frames[j]);sum+=frames[j];if(frames[j]>16.67)miss++;
        if(frames[j]>maximum)maximum=frames[j];
    }
    printf("],\"fps\":%.3f,\"max\":%.3f,\"slow\":%d}\n",sum>0?n*1000./sum:0.,maximum,miss);
    q_stats(tag,n);return true;
}
static int profile_window(App *a)
{
    Browser *b=a->browser;ViewRequest *v=b->views;
    SetWindowPos(a->hwnd,NULL,0,0,gui_scale(a,1010),gui_scale(a,700),SWP_NOZORDER|SWP_NOMOVE|SWP_NOACTIVATE);
    theme_apply(a);
    CHECK(sample_frames(a,0,"idle") && sample_frames(a,1,"navigation"));
    size_t largest=0,dir=SIZE_MAX;
    for(size_t i=0;i<b->cache.data.dir_count;i++){
        Branch *d=b->cache.branches+i;
        if(d->end-d->begin>largest){largest=d->end-d->begin;dir=i;}
    }
    CHECK(largest>=1000);
    ex_projection_free(b->pages);v->directory=dir;v->map=true;v->mixed=false;v->allocationMap=false;
    ex_query(a);CHECK(ix_drain(a) && paint(a) && b->pages->tilesCount==EX_TILES);
    gui_scroll(a,a->scrollMax);UpdateWindow(a->hwnd);
    CHECK(sample_frames(a,2,"treemap"));
    CHECK(!render(a,L"readable.bmp"));ex_action(a,EX_PRECISE);CHECK(!render(a,L"exact.bmp"));
    gui_action(a,NAV+2);ViewFilter *f=&b->views[1].filter;
    CHECK(ix_drain(a));f->minimum=0;f->top=0;*f->limit=0;*f->search=0;ex_projection_free(b->pages+1);
    ex_query(a);CHECK(ix_drain(a) && b->pages[1].count==1000000);theme_apply(a);
    CHECK(sample_frames(a,3,"million"));
    ShowWindow(a->hwnd,SW_HIDE);return 0;
}
