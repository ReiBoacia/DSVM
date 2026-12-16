#ifdef __MINGW32__
#define __USE_MINGW_ANSI_STDIO 1
#endif
#define COBJMACROS
#include "semantic_ui.h"
#include <commctrl.h>
#include <wincodec.h>
#include <objbase.h>
#include <psapi.h>
#include <string.h>
#define CHECK(expr) do{if(!(expr)){fprintf(stderr,"GUI assertion line %d (%lu)\n",__LINE__,GetLastError());return 1;}}while(0)
static void pump(void)
{
    MSG m;
    while(PeekMessageW(&m,NULL,0,0,PM_REMOVE)){
        if(m.message!=WM_QUIT){TranslateMessage(&m);DispatchMessageW(&m);}
    }
}
static bool settle(App *a,DWORD ms)
{
    ULONGLONG until=GetTickCount64()+ms;
    do{
        pump();
        SendMessageW(a->hwnd,WM_TIMER,1,0);
        if(!sm_busy(a)&&!a->enumeration.thread&&!recent_busy(a)&&!ex_busy(a))return true;
        Sleep(5);
    }while(GetTickCount64()<until);
    return false;
}
static bool paint(App *a)
{
    HDC dc=GetDC(a->hwnd);
    if(!dc)return false;
    gui_paint(a,dc);ReleaseDC(a->hwnd,dc);return true;
}
/* Wall time to first result includes scan, ranking and native GDI paint.
   Test-only input-to-GdiFlush intervals, never DWM presentation estimates.
   No per-file detail leaves this process. */
typedef struct {uint64_t samples[4096],count,total,worst,over16,over50,over100;} UiTimes;
static UiTimes busy_frames,interactions,reference_frames;
static unsigned partial_frames;
static bool display_wheel(App *a,bool full)
{
    HDC dc=GetDC(a->hwnd);
    if(!dc)return false;
    int saved=SaveDC(dc);
    RECT r={0};
    /* A hidden window never presents. Replay the production invalidation
       band explicitly. Full bounds are measured separately as well. */
    bool band=saved&&!full&&sm_scroll_band(a,&r);
    if(band){
        IntersectClipRect(dc,r.left,r.top,r.right,r.bottom);
        partial_frames++;
    }
    gui_paint_region(a,dc,band?&r:NULL,full);
    if(saved)RestoreDC(dc,saved);
    ReleaseDC(a->hwnd,dc);
    return true;
}
static uint64_t tick_us(void)
{
    LARGE_INTEGER q,f;QueryPerformanceCounter(&q);QueryPerformanceFrequency(&f);
    return (uint64_t)(q.QuadPart/f.QuadPart)*1000000ull+
        (uint64_t)((q.QuadPart%f.QuadPart)*1000000/f.QuadPart);
}
static void sample_us(UiTimes *v,uint64_t x)
{
    v->samples[v->count%4096]=x;v->count++;v->total+=x;
    if(x>v->worst)v->worst=x;
    v->over16+=x>16667;v->over50+=x>50000;v->over100+=x>100000;
}
static int compare_us(const void *a,const void *b)
{
    uint64_t x=*(const uint64_t*)a,y=*(const uint64_t*)b;
    return x<y?-1:x>y;
}
static void stats_us(UiTimes *v,const char *key)
{
    size_t n=v->count<4096?(size_t)v->count:4096;
    if(!n)return;
    qsort(v->samples,n,sizeof(v->samples[0]),compare_us);
    printf(",\"%s\":{\"frames\":%llu,\"p50_us\":%llu,\"p95_us\":%llu,\"p99_us\":%llu,"
           "\"max_us\":%llu,\"mean_us\":%llu,\"over_16667_us\":%llu,\"over_50ms\":%llu,"
           "\"over_100ms\":%llu,\"percentile_window\":%zu}",key,v->count,v->samples[(n*50-1)/100],
           v->samples[(n*95-1)/100],v->samples[(n*99-1)/100],v->worst,v->total/v->count,
           v->over16,v->over50,v->over100,n);
}
static bool while_loading(App *a,uint64_t start,uint64_t *first)
{
    uint64_t next=0;
    do{
        uint64_t t=tick_us();
        pump();SendMessageW(a->hwnd,WM_TIMER,1,0);
        bool idle=!sm_busy(a)&&!a->enumeration.thread&&!recent_busy(a)&&!ex_busy(a);
        if(t>=next||idle||tick_us()-t>16667){
            if(!paint(a)||!GdiFlush())return false;
            uint64_t now=tick_us();
            if(!*first)*first=now-start;
            sample_us(&busy_frames,now-t);next=t+100000;
        }
        if(idle)return true;
        Sleep(5);
    }while(tick_us()-start<900000000ull);
    return false;
}
static bool respond(App *a)
{
    for(unsigned cycle=0;cycle<4;cycle++)for(unsigned step=0;step<48;step++){
        bool full=cycle==0||cycle==3;
        int delta=step<24?-WHEEL_DELTA:WHEEL_DELTA;
        uint64_t t=tick_us();
        SendMessageW(a->hwnd,WM_MOUSEWHEEL,MAKEWPARAM(0,(WORD)delta),0);
        pump();
        if(!display_wheel(a,full)||!GdiFlush())return false;
        sample_us(full?&reference_frames:&interactions,tick_us()-t);
    }
    return true;
}
/* Compare all pixels, including the alpha plane, against the original
   double paint. No window capture or disk output. */
static bool same_pixels(App *a,bool scroll)
{
    RECT rc,band={0};
    if(!GetClientRect(a->hwnd,&rc))return false;
    BITMAPINFO bi={0};
    bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=rc.right;
    bi.bmiHeader.biHeight=-rc.bottom;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
    HDC dc=CreateCompatibleDC(NULL);if(!dc)return false;
    DWORD *pixels=NULL;size_t bytes=(size_t)rc.right*rc.bottom*4;
    HBITMAP image=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,(void**)&pixels,NULL,0);
    if(!image||!pixels){if(image)DeleteObject(image);DeleteDC(dc);return false;}
    HGDIOBJ prev=SelectObject(dc,image);
    DWORD *copy=malloc(bytes);bool ok=copy!=NULL;
    if(ok){
        size_t offset=a->sem->offset,picked=a->sem->picked;
        int focus=a->focus,hot=a->hot,wheel=a->sem->wheel;
        gui_paint_region(a,dc,NULL,true);
        bool moved=false;
        if(scroll){
            moved=sm_wheel(a,-WHEEL_DELTA);
            ok=moved&&sm_scroll_band(a,&band);
        }
        if(ok){
            gui_paint_region(a,dc,scroll?&band:NULL,false);GdiFlush();
            memcpy(copy,pixels,bytes);
            gui_paint_region(a,dc,NULL,true);GdiFlush();
            ok=!memcmp(copy,pixels,bytes);
        }
        if(moved)sm_wheel(a,WHEEL_DELTA);
        a->sem->offset=offset;a->sem->picked=picked;a->sem->wheel=wheel;a->focus=focus;a->hot=hot;
        free(copy);
    }
    SelectObject(dc,prev);DeleteObject(image);DeleteDC(dc);
    return ok;
}
static bool hit_id(App *a,int id,RECT *out)
{
    for(size_t i=0;i<a->hitCount;i++)if(a->hits[i].id==id&&a->hits[i].enabled){
        *out=a->hits[i].rect;return true;
    }
    return false;
}
static bool click(App *a,int id)
{
    RECT r;
    if(!paint(a)||!hit_id(a,id,&r)){fprintf(stderr,"no hit %d\n",id);return false;}
    if(r.bottom>gui_scale(a,a->height-24)||r.top<0){
        if(a->hub.drawer)a->hub.drawerScroll=a->hub.drawerMax;
        else gui_scroll(a,a->scroll+MulDiv(r.top,96,a->dpi)-80);
        if(!paint(a)||!hit_id(a,id,&r))return false;
    }
    LPARAM pos=MAKELPARAM((r.left+r.right)/2,(r.top+r.bottom)/2);
    SendMessageW(a->hwnd,WM_LBUTTONDOWN,MK_LBUTTON,pos);
    SendMessageW(a->hwnd,WM_LBUTTONUP,0,pos);return true;
}
/* The hidden fixture may be larger than a hosted runner's virtual monitor.
   Keep the production minimum and require the exact requested frame, even
   for the 200% DPI passes. Only subclass this window during SetWindowPos. */
static LRESULT CALLBACK fixture_frame(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data)
{
    (void)id;
    LRESULT result=DefSubclassProc(hwnd,msg,wp,lp);
    if(msg==WM_GETMINMAXINFO){
        MINMAXINFO *mm=(MINMAXINFO*)lp;
        const SIZE *frame=(const SIZE*)data;
        if(mm->ptMaxTrackSize.x<frame->cx)mm->ptMaxTrackSize.x=frame->cx;
        if(mm->ptMaxTrackSize.y<frame->cy)mm->ptMaxTrackSize.y=frame->cy;
    }
    return result;
}
static void resize(App *a,int w,int h)
{
    SIZE frame={gui_scale(a,w),gui_scale(a,h)};
    RECT box={0};
    if(!SetWindowSubclass(a->hwnd,fixture_frame,1,(DWORD_PTR)&frame))exit(1);
    BOOL ok=SetWindowPos(a->hwnd,NULL,0,0,frame.cx,frame.cy,SWP_NOMOVE|SWP_NOACTIVATE|SWP_NOZORDER);
    if(!RemoveWindowSubclass(a->hwnd,fixture_frame,1)||!ok||!GetWindowRect(a->hwnd,&box)||
       box.right-box.left!=frame.cx||box.bottom-box.top!=frame.cy){
        fprintf(stderr,"Fixture requested %ld x %ld, got %ld x %ld at %u DPI\n",
                frame.cx,frame.cy,box.right-box.left,box.bottom-box.top,(unsigned)a->dpi);
        exit(1);
    }
    a->scroll=0;paint(a);
}
/* Capture the app's own off-screen paint, never any pixels from the desktop.
   Use its built-in opaque fallback for reproducible PNG backgrounds. */
static bool do_report(App *a,const wchar_t *base,bool json,bool filtered,bool hidden)
{
    wchar_t file[2048];
    if(swprintf(file,2048,L"%ls-%ls.%ls",base,!hidden?L"fixture":filtered?L"subset":L"insights",json?L"json":L"csv")<0)return false;
    if(!rp_available(a,RP_SEMANTIC)||!rp_start(a,RP_SEMANTIC,json,filtered,hidden,file,false))return false;
    Report *r=a->report;size_t n=filtered?a->sem->view.count:a->sem->display.result.count;
    sm_action(a,SM_CLEAR);
    if(!a->sem->display.ready||WaitForSingleObject(r->thread,25000)!=WAIT_OBJECT_0)return false;
    bool ok=!r->error&&r->semantic_count==n&&(size_t)r->rows==n;
    return rp_collect(a)&&!a->scanGate&&ok;
}
static bool saved_report(App *a,const wchar_t *base,bool json,bool filtered)
{
    return do_report(a,base,json,filtered,true);
}
/* Synthetic screens use the actual UI with a neutral display location. No
   file contents or measurements change. Restore all pointers after painting. */
static bool show_fixture_drives;
static void demo_paint(App *a,HDC dc)
{
    SemPanel *p=a->sem;Browser *b=a->browser;
    wchar_t *previous[4]={p->scope,p->display.scope,b->scope,b->cache.scope};
    const wchar_t *file_saved=NULL;
    wchar_t demo[80],selected[512];
    swprintf(demo,80,L"%ls",a->prefs.language==1?L"演示目录  ·  已隐藏位置":L"Example folder  ·  Location hidden");
    if(p->scope)p->scope=demo;
    if(p->display.scope)p->display.scope=demo;
    if(b->scope)b->scope=demo;
    if(b->cache.scope)b->cache.scope=demo;
    DsvmFile *f=NULL;uint32_t i=p->view.ids?sm_id(p,p->picked):UINT32_MAX;
    if(i<p->display.inventory.count){
        f=&p->display.inventory.entries[i].file;file_saved=f->path;
        swprintf(selected,512,L"%ls  ·  %.360ls",demo,f->name);
        f->path=selected;
    }
    DsvmDirectory *d=NULL;wchar_t *dir=NULL;
    if(a->page==1&&b->views[0].directory<b->cache.data.dir_count){
        d=&b->cache.data.dirs[b->views[0].directory].directory;
        dir=d->path;d->path=demo;
    }
    bool snapshot[26];memcpy(snapshot,a->present,sizeof(snapshot));
    if(!show_fixture_drives&&!a->page&&!a->product->panel)memset(a->present,0,sizeof(a->present));
    gui_paint(a,dc);GdiFlush();memcpy(a->present,snapshot,sizeof(snapshot));
    if(d)d->path=dir;
    if(f)f->path=file_saved;
    p->scope=previous[0];p->display.scope=previous[1];b->scope=previous[2];b->cache.scope=previous[3];
}
static HWND isolated_dialog;
static const wchar_t *test_output;
static App *test_owner;
static bool png(App *a,const wchar_t *dir,const wchar_t *name)
{
    wchar_t path[2048];
    if(swprintf(path,2048,L"%ls\\%ls.png",dir,name)<0)return false;
    HWND surface=isolated_dialog?isolated_dialog:a->hwnd;
    RECT r;GetClientRect(surface,&r);
    int w=r.right,h=r.bottom;
    BITMAPINFO bi={0};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=w;
    bi.bmiHeader.biHeight=-h;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
    HDC target=GetDC(surface),mem=CreateCompatibleDC(target);
    BYTE *pixels=NULL;
    HBITMAP bitmap=CreateDIBSection(target,&bi,DIB_RGB_COLORS,(void **)&pixels,NULL,0);
    ReleaseDC(surface,target);
    if(!mem||!bitmap||!pixels)return false;
    HGDIOBJ old=SelectObject(mem,bitmap);
    if(isolated_dialog){
        /* Own well-known client area and child controls, never the desktop. */
        SendMessageW(surface,WM_PRINT,(WPARAM)mem,PRF_CLIENT|PRF_CHILDREN|PRF_ERASEBKGND);
        GdiFlush();
        for(size_t cell=0;cell<(size_t)w*h;cell++)pixels[4*cell+3]=255;
    }else{
        bool glass=a->theme.mica;a->theme.mica=false;
        demo_paint(a,mem);a->theme.mica=glass;
    }
    IWICImagingFactory *factory=NULL;IWICStream *stream=NULL;
    IWICBitmapEncoder *enc=NULL;IWICBitmapFrameEncode *frame=NULL;
    WICPixelFormatGUID format=GUID_WICPixelFormat32bppBGRA;
    HRESULT hr=CoCreateInstance(&CLSID_WICImagingFactory,NULL,CLSCTX_INPROC_SERVER,&IID_IWICImagingFactory,(void **)&factory);
    if(SUCCEEDED(hr))hr=IWICImagingFactory_CreateStream(factory,&stream);
    if(SUCCEEDED(hr))hr=IWICStream_InitializeFromFilename(stream,path,GENERIC_WRITE);
    if(SUCCEEDED(hr))hr=IWICImagingFactory_CreateEncoder(factory,&GUID_ContainerFormatPng,NULL,&enc);
    if(SUCCEEDED(hr))hr=IWICBitmapEncoder_Initialize(enc,(IStream *)stream,WICBitmapEncoderNoCache);
    if(SUCCEEDED(hr))hr=IWICBitmapEncoder_CreateNewFrame(enc,&frame,NULL);
    if(SUCCEEDED(hr))hr=IWICBitmapFrameEncode_Initialize(frame,NULL);
    if(SUCCEEDED(hr))hr=IWICBitmapFrameEncode_SetSize(frame,w,h);
    if(SUCCEEDED(hr))hr=IWICBitmapFrameEncode_SetPixelFormat(frame,&format);
    if(SUCCEEDED(hr)&&!IsEqualGUID(&format,&GUID_WICPixelFormat32bppBGRA))hr=E_FAIL;
    if(SUCCEEDED(hr))hr=IWICBitmapFrameEncode_WritePixels(frame,h,4*w,4*w*h,pixels);
    if(SUCCEEDED(hr))hr=IWICBitmapFrameEncode_Commit(frame);
    if(SUCCEEDED(hr))hr=IWICBitmapEncoder_Commit(enc);
    if(frame)IWICBitmapFrameEncode_Release(frame);
    if(enc)IWICBitmapEncoder_Release(enc);
    if(stream)IWICStream_Release(stream);
    if(factory)IWICImagingFactory_Release(factory);
    SelectObject(mem,old);DeleteDC(mem);DeleteObject(bitmap);
    return SUCCEEDED(hr);
}
static const wchar_t *selection;
static int child_id,completed;
static bool testing_layout;
static ULONGLONG end_dialog;
static BOOL CALLBACK confirm(HWND h,LPARAM ignored)
{
    (void)ignored;
    if(!GetDlgItem(h,child_id))return TRUE;
    if(child_id==111)SetDlgItemTextW(h,111,selection);
    if(child_id==202)SetDlgItemTextW(h,202,testing_layout?L"权重分片":L"main.py");
    if(child_id==211){
        wchar_t b[8192];
        GetDlgItemTextW(h,212,b,8192);
        if(testing_layout&&(!wcsstr(b,L"公开模板")||!wcsstr(b,L"匹配依据")||!wcsstr(b,L"分片序号完整"))){
            EndDialog(h,IDCANCEL);return FALSE;
        }
        if(testing_layout){
            SetDlgItemTextW(h,211,L"演示目录  ·  已隐藏位置  ·  model.safetensors.index.json");
            SendDlgItemMessageW(h,212,EM_SETSEL,0,0);
            isolated_dialog=h;
            bool ok=png(test_owner,test_output,L"evidence");
            isolated_dialog=NULL;
            if(!ok){EndDialog(h,IDCANCEL);return FALSE;}
        }
        if(!wcsstr(b,L"L1")||!wcsstr(b,L"L5")||(!wcsstr(b,L"文件声明的发布者")&&!wcsstr(b,L"Self-declared publisher"))){EndDialog(h,IDCANCEL);return FALSE;}
    }
    completed=child_id;PostMessageW(h,WM_COMMAND,IDOK,0);return FALSE;
}
static void CALLBACK confirm_timer(HWND hwnd,UINT msg,UINT_PTR id,DWORD when)
{
    (void)msg;(void)when;
    EnumThreadWindows(GetCurrentThreadId(),confirm,0);
    if(completed||GetTickCount64()>end_dialog){
        KillTimer(hwnd,id);
        if(!completed){
            HWND pop=GetLastActivePopup(hwnd);
            if(pop&&pop!=hwnd&&GetWindowThreadProcessId(pop,NULL)==GetCurrentThreadId())PostMessageW(pop,WM_COMMAND,IDCANCEL,0);
        }
    }
}
static bool modal(App *a,int command,int control)
{
    child_id=control;completed=0;end_dialog=GetTickCount64()+3000;
    if(!SetTimer(a->hwnd,988,75,confirm_timer))return false;
    bool ok=click(a,command);KillTimer(a->hwnd,988);
    return ok&&completed==control;
}
static bool in_bounds(App *a)
{
    if(!paint(a))return false;
    RECT area;GetClientRect(a->hwnd,&area);
    for(size_t i=0;i<a->hitCount;i++){
        const Hit *h=&a->hits[i];
        if(h->id<SM_OPEN||h->id>=SM_END)continue;
        if(h->rect.left<0||h->rect.right>area.right||h->rect.right<=h->rect.left||h->rect.top>=h->rect.bottom)return false;
        for(size_t j=0;j<i;j++)if(a->hits[j].id>=SM_OPEN&&a->hits[j].id<SM_END){
            RECT r;if(IntersectRect(&r,&a->hits[j].rect,&h->rect))return false;
        }
    }
    return true;
}
/* View-only scale exercise. It creates no files on the target disk. The
   CLI replay separately drives the classifier with real anonymous metadata. */
static int million(App *a)
{
    SemPanel *p=a->sem;SmSet *s=&p->display;
    const size_t count=1000000;
    CHECK(!s->ready&&!s->inventory.entries&&!s->result.rows&&!s->scope&&!p->view.ids);
    s->inventory.entries=calloc(count,sizeof(DsvmEntry));
    s->inventory.dirs=calloc(1,sizeof(DsvmAnalysisDir));
    s->result.rows=calloc(count,sizeof(SemFile));
    s->result.dirs=calloc(1,sizeof(SemDir));
    s->scope=_wcsdup(L"Benchmark");
    CHECK(s->inventory.entries&&s->inventory.dirs&&s->result.rows&&s->result.dirs&&s->scope);
    s->inventory.count=s->result.count=count;
    s->inventory.dir_count=s->result.dir_count=1;
    s->inventory.dirs[0].directory.path=L"Benchmark";
    s->inventory.dirs[0].directory.parent=SIZE_MAX;
    s->ready=true;s->result.mode=SEM_SMART;s->result.dkb=s->result.so=true;
    uint64_t logical=0;unsigned matches=0;
    for(unsigned j=0;j<count;j++){
        DsvmEntry *e=s->inventory.entries+j;
        e->owner=j;e->consistent=true;e->paths=1;e->file.logical_bytes=1+((uint64_t)j*6151u)%2000003;
        logical+=e->file.logical_bytes;
        bool select=j%103==0;if(select)matches++;
        e->file.name=select?L"main.py":(j%4?L"example.png":L"unknown.bin");
        e->file.path=select?L"Benchmark\\main.py":j%4?L"Benchmark\\example.png":L"Benchmark\\unknown.bin";
        e->file.extension=select?L"py":j%4?L"png":L"bin";
        SemFile *r=s->result.rows+j;
        r->purpose=SEM_UNKNOWN;r->assessed=SEM_SMART;
        if(j%4&&!select){
            r->format=SF_PNG;r->facts[SL_TYPE]=(SemFact){STY_IMAGE,SB_SHAPE,ST_CHECKED};
            r->facts[SL_USE]=(SemFact){SU_IMAGE,SB_SHAPE,ST_CHECKED};r->facts[SL_FORMAT]=(SemFact){SF_PNG,SB_SHAPE,ST_CHECKED};
            s->result.levels[SL_USE].checked.files++;
        }else s->result.unclassified.files++;
    }
    s->inventory.progress.logical=logical;
    p->stop=CreateEventW(NULL,TRUE,FALSE,NULL);CHECK(p->stop);
    p->searching=true;p->next.spec.role=-1;
    ULONGLONG t=GetTickCount64();
    CHECK(!sm_filter_rows(p));p->searching=false;
    CloseHandle(p->stop);p->stop=NULL;
    p->view=p->next;p->next=(SmView){0};
    CHECK(p->view.count==count&&p->view.bytes==logical&&paint(a)&&p->shown>=12&&p->shown<64);
    ULONGLONG initial=GetTickCount64()-t;
    CHECK(respond(a)&&!p->offset);
    t=GetTickCount64();CHECK(sm_key(a,VK_END,false,false)&&p->picked==count-1&&paint(a));
    CHECK(p->offset==count-p->shown&&sm_key(a,VK_HOME,false,false)&&paint(a)&&!p->offset);
    for(unsigned k=0;k<40;k++){
        SendMessageW(a->hwnd,WM_MOUSEWHEEL,MAKEWPARAM(0,(WORD)-WHEEL_DELTA),0);CHECK(paint(a));
    }
    CHECK(p->offset==120);ULONGLONG scroll=GetTickCount64()-t;
    t=GetTickCount64();CHECK(click(a,SM_NAME)&&settle(a,60000)&&p->view.spec.by_name&&!p->error);
    ULONGLONG names=GetTickCount64()-t;
    t=GetTickCount64();CHECK(modal(a,SM_SEARCH,202)&&settle(a,60000)&&p->view.count==matches);
    ULONGLONG search=GetTickCount64()-t;
    CHECK(click(a,SM_RESET)&&settle(a,60000)&&p->view.count==count);
    t=GetTickCount64();
    CHECK(click(a,SM_FILTER+SM_UNKNOWN)&&settle(a,60000)&&p->view.count==s->result.unclassified.files);
    ULONGLONG filter=GetTickCount64()-t;
    CHECK(click(a,SM_FILTER+SM_ALL)&&settle(a,60000)&&p->view.count==count);
    t=GetTickCount64();CHECK(click(a,SM_DIM+SM_USES)&&settle(a,60000)&&p->view.buckets&&p->view.count==2);
    CHECK(p->view.bytes==logical&&p->view.files==count);
    ULONGLONG group=GetTickCount64()-t;
    PROCESS_MEMORY_COUNTERS mem={0};CHECK(GetProcessMemoryInfo(GetCurrentProcess(),&mem,sizeof(mem)));
    printf("{\"synthetic_view_only\":true,\"rows\":%llu,\"first_sort_ms\":%llu,\"name_sort_ms\":%llu,"
           "\"find_ms\":%llu,\"matches\":%u,\"unresolved_filter_ms\":%llu,\"group_ms\":%llu,"
           "\"scroll_and_42_paints_ms\":%llu,\"peak_ws\":%llu,\"sum_ok\":true",
           (uint64_t)count,initial,names,search,matches,filter,group,scroll,(uint64_t)mem.PeakWorkingSetSize);
    /* String constants used for the scale test do not belong to the scanner. */
    free(s->inventory.entries);free(s->inventory.dirs);free(s->result.rows);free(s->result.dirs);free(s->scope);
    *s=(SmSet){0};free(p->view.ids);free(p->view.buckets);p->view=(SmView){0};
    return 0;
}
int wmain(int argc,wchar_t **argv)
{
    uint64_t startup=tick_us(),panel_us=0;
    CHECK(argc==4||argc==5);
    CHECK(SUCCEEDED(CoInitializeEx(NULL,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE)));
    App *a=calloc(1,sizeof(*a));CHECK(a);
    CHECK(gui_create(a,GetModuleHandleW(NULL),argv[1])&&settle(a,18000));
    int actual=a->theme.actual;bool mica=a->theme.mica;
    CHECK(SUCCEEDED(a->theme.queried)&&actual==(mica?4:1));
    bool perf=argc==5;
    selection=argv[2];
    a->prefs.language=1;a->prefs.theme=1;CHECK(language_load(a));theme_apply(a);
    resize(a,1180,844);
    if(a->product->panel==PR_GUIDE){
        CHECK(click(a,SM_OPEN)&&sm_active(a));
        CHECK(click(a,PR_CLOSE)&&a->product->panel==PR_GUIDE);
        CHECK(click(a,PR_CLOSE)&&!a->product->panel);
    }
    CHECK(click(a,NAV+1)&&settle(a,15000));
    CHECK(click(a,SM_OPEN)&&sm_active(a));
    SemPanel *p=a->sem;CHECK(p->mode==SEM_SMART&&p->has_kb&&p->has_so);
    CHECK(in_bounds(a));
    if(perf){CHECK(GdiFlush());panel_us=tick_us()-startup;}
    if(perf&&!wcscmp(argv[4],L"million")){CHECK(!million(a));goto finish;}
    if(!perf)CHECK(png(a,argv[3],L"start"));
    CHECK(modal(a,SM_PICK,111)&&p->scope&&*p->scope);
    if(!perf){
        CHECK(click(a,SM_MODE+SEM_BASIC)&&p->mode==SEM_BASIC);
        CHECK(click(a,SM_START)&&settle(a,25000)&&p->display.ready&&!p->error);
        CHECK(p->display.result.probes>0&&!p->display.result.so&&!p->display.result.lrm&&p->view.count);
        CHECK(p->display.result.purpose.files>0&&p->display.result.format_hint.files>0&&p->display.result.role_hint.files>0);
        CHECK(png(a,argv[3],L"basic"));
        CHECK(click(a,SM_FILTER+SM_KNOWN)&&settle(a,8000)&&p->view.count==p->display.result.levels[SL_USE].checked.files);
        CHECK(click(a,SM_FILTER+SM_MEMBER)&&settle(a,8000)&&p->view.count==p->display.result.scope_confirmed.files&&p->view.count>0);
        CHECK(click(a,SM_FILTER+SM_UNKNOWN)&&settle(a,8000)&&p->view.count+p->display.result.levels[SL_USE].checked.files==p->display.result.count);
        CHECK(click(a,SM_FILTER+SM_ALL)&&settle(a,8000));
        CHECK(click(a,SM_MODE+SEM_SMART));
    }
    ULONGLONG began=GetTickCount64();
    uint64_t press=tick_us(),progress=0;
    CHECK(click(a,SM_START)&&(perf?while_loading(a,press,&progress):settle(a,900000))&&p->display.ready&&!p->error);
    CHECK(p->display.result.mode==SEM_SMART&&p->display.result.so&&p->display.result.dkb&&!p->display.result.lrm);
    CHECK(in_bounds(a));
    if(perf)CHECK(GdiFlush());
    uint64_t results=tick_us()-press;
    ULONGLONG elapsed=GetTickCount64()-began;
    PROCESS_MEMORY_COUNTERS mem={0};CHECK(GetProcessMemoryInfo(GetCurrentProcess(),&mem,sizeof(mem)));
    size_t count=p->display.result.count;
    uint64_t bytes=p->display.inventory.progress.logical;
    printf("{\"mica\":%d,\"backdrop\":%d,\"dpi\":%u,\"files\":%llu,\"bytes\":%llu,\"scan_ms\":%llu,\"analysis_ms\":%llu,"
        "\"wall_to_paint_ms\":%llu,\"process_peak_ws\":%llu,\"probes\":%llu,\"purpose\":%llu,\"purpose_bytes\":%llu,"
        "\"roots\":%llu,\"partial\":%u,\"limited\":%u",
        (int)mica,actual,a->dpi,(uint64_t)count,bytes,p->display.scan_ms,p->display.result.elapsed_ms,elapsed,
        (uint64_t)mem.PeakWorkingSetSize,p->display.result.probes,p->display.result.purpose.files,p->display.result.purpose.bytes,
        (uint64_t)p->display.inventory.root_count,(unsigned)p->display.partial,(unsigned)p->display.result.limited);
    if(perf){
        CHECK(p->view.count==count&&p->shown&&count>p->shown&&p->display.result.eligible.bytes==bytes);
        printf(",\"rows_in_view\":%zu,\"L4\":%llu,\"L4_bytes\":%llu,\"history_hits\":%llu",p->shown,
            p->display.result.levels[SL_USE].checked.files,p->display.result.levels[SL_USE].checked.bytes,
            p->display.result.history_hits);
        printf(",\"to_progress_us\":%llu,\"to_results_us\":%llu,\"launch_to_results_us\":%llu,"
               "\"directories\":%llu,\"objects\":%llu,\"charged\":%llu,\"bytes_read\":%llu",
               progress,results,press-startup+results,(uint64_t)p->display.inventory.dir_count,
               (uint64_t)p->display.inventory.objects,p->display.result.eligible.charged,
               p->display.result.bytes_read);
        CHECK(respond(a));
    }
    if(!perf){
        CHECK(count>12&&p->view.count==count&&p->display.result.purpose.files);
        CHECK(png(a,argv[3],L"smart"));
        CHECK(same_pixels(a,false));
        CHECK(same_pixels(a,true));
        CHECK(saved_report(a,argv[1],true,false)&&saved_report(a,argv[1],false,false));
        wchar_t test_flag[12]={0};
        if(GetEnvironmentVariableW(L"DSVM_SYNTHETIC_UI",test_flag,12)==1&&test_flag[0]=='1'){
            CHECK(p->display.result.inventory_only&&p->display.result.layout_files>=2);
            CHECK(do_report(a,argv[1],true,false,false)&&do_report(a,argv[1],false,false,false));
            printf(",\"layout_files\":%llu,\"layout_locations\":%llu",p->display.result.layout_files,
                p->display.result.layout_locations);
            testing_layout=true;test_owner=a;test_output=argv[3];gui_action(a,DISMISS);
            CHECK(modal(a,SM_SEARCH,202)&&settle(a,15000)&&p->view.count>=1&&p->view.count<count);
            CHECK(in_bounds(a)&&modal(a,SM_INFO,211));
            testing_layout=false;test_owner=NULL;test_output=NULL;
            CHECK(click(a,SM_RESET)&&settle(a,20000)&&p->view.count==count);
            size_t found=0;
            while(found<count&&!p->display.result.rows[sm_id(p,found)].layout_rule)found++;
            CHECK(found<count);
            p->picked=found;p->offset=found>3?found-3:0;
            CHECK(in_bounds(a)&&png(a,argv[3],L"layout"));
            CHECK(sm_key(a,VK_HOME,false,false)&&p->picked==0&&!p->offset);
        }
        gui_action(a,DISMISS);
        CHECK(sm_same(a)&&p->shown>=12&&p->shown<count&&p->display.result.history_hits>0);
        printf(",\"rows_in_view\":%zu,\"history_hits\":%llu,\"L4\":%llu,\"disk\":%llu",
            p->shown,p->display.result.history_hits,p->display.result.levels[SL_USE].checked.files,p->display.result.eligible.charged);
        SendMessageW(a->hwnd,WM_MOUSEWHEEL,MAKEWPARAM(0,(WORD)-WHEEL_DELTA),0);CHECK(p->offset==3);
        CHECK(sm_key(a,VK_END,false,false)&&p->picked==count-1&&p->offset==count-p->shown);
        CHECK(sm_key(a,VK_HOME,false,false)&&p->picked==0&&!p->offset);
        RECT thumb;CHECK(paint(a)&&hit_id(a,SM_TRACK,&thumb));
        LPARAM bottom=MAKELPARAM(thumb.left+2,thumb.bottom-1);
        SendMessageW(a->hwnd,WM_LBUTTONDOWN,MK_LBUTTON,bottom);
        SendMessageW(a->hwnd,WM_LBUTTONUP,0,bottom);
        CHECK(p->offset==count-p->shown&&sm_key(a,VK_HOME,false,false));
        for(int k=SM_GROUPS;k<SM_NDIM;k++){
            CHECK(click(a,SM_DIM+k)&&settle(a,10000)&&p->view.buckets&&p->view.count);
            uint64_t n=0,sum=0,known=0;
            for(size_t j=0;j<p->view.count;j++){
                const SmBucket *b=p->view.buckets+j;
                CHECK(b->known<=b->files);
                n+=b->files;sum+=b->bytes;known+=b->known;
            }
            CHECK(known==p->display.result.levels[SL_USE].checked.files);
            CHECK(n==count&&sum==bytes&&in_bounds(a));
            CHECK(same_pixels(a,false));
            if(k==SM_OWNERS||k==SM_MODULES){
                CHECK(p->view.count>=2);
                CHECK(png(a,argv[3],k==SM_OWNERS?L"membership":L"modules"));
                size_t j=0;
                while(j<p->view.count&&!p->view.buckets[j].key)j++;
                if(j<p->shown&&j<p->view.count){
                    uint64_t match=p->view.buckets[j].files;
                    CHECK(click(a,SM_ROW+(int)j)&&settle(a,10000)&&p->view.count==match);
                    CHECK(click(a,SM_BACK)&&settle(a,10000)&&p->view.buckets);
                }
            }
            if(k==SM_PROGRAMS){
                CHECK(png(a,argv[3],L"applications"));
                size_t j=0;while(j<p->view.count&&p->view.buckets[j].group!=SG_GAME)j++;
                CHECK(j<p->view.count&&j<p->shown);
                uint64_t match=p->view.buckets[j].files;
                CHECK(click(a,SM_ROW+(int)j)&&settle(a,10000)&&p->view.count==match);
                CHECK(png(a,argv[3],L"game"));
                CHECK(click(a,SM_BACK)&&settle(a,10000)&&p->view.buckets);
            }
            CHECK(click(a,SM_CHARGE)&&settle(a,10000)&&p->view.bytes==p->display.result.eligible.charged);
            CHECK(click(a,SM_CHARGE)&&settle(a,10000)&&p->view.bytes==bytes);
        }
        CHECK(click(a,SM_DIM)&&settle(a,10000)&&p->view.count==count&&p->view.ids);
        CHECK(click(a,SM_NAME)&&settle(a,10000)&&p->view.spec.by_name);
        CHECK(click(a,SM_ORDER)&&settle(a,10000)&&!p->view.spec.by_name);
        uint64_t largest=p->display.inventory.entries[sm_id(p,0)].file.logical_bytes;
        CHECK(click(a,SM_NEXT)&&p->offset>0&&click(a,SM_PREV)&&!p->offset);
        CHECK(click(a,SM_ORDER)&&p->ascending);
        CHECK(largest>p->display.inventory.entries[sm_id(p,0)].file.logical_bytes);
        CHECK(click(a,SM_ORDER)&&!p->ascending);
        CHECK(click(a,SM_ROW+1)&&p->picked==1);
        CHECK(modal(a,SM_INFO,211));
        CHECK(click(a,SM_FILTER+SM_UNKNOWN)&&settle(a,20000));
        CHECK(p->view.count==p->display.result.unclassified.files);
        CHECK(saved_report(a,argv[1],true,true));
        CHECK(click(a,SM_FILTER+SM_CONFLICT)&&settle(a,20000));
        CHECK(p->view.count==p->display.result.any_conflict.files&&p->view.count>0);
        CHECK(click(a,SM_FILTER+SM_ALL)&&settle(a,20000));
        CHECK(modal(a,SM_SEARCH,202)&&settle(a,10000));
        CHECK(p->view.count&&p->view.count<count&&click(a,SM_RESET)&&settle(a,20000));
        CHECK(p->view.count==count&&click(a,SM_SUMMARY)&&p->more&&in_bounds(a));
        gui_action(a,DISMISS);
        CHECK(png(a,argv[3],L"advanced"));
        CHECK(click(a,SM_SUMMARY)&&!p->more);
        CHECK(click(a,SM_TREE)&&settle(a,15000)&&a->page==1&&!sm_active(a)&&sm_same(a));
        CHECK(in_bounds(a)&&png(a,argv[3],L"directory"));
        CHECK(click(a,EX_MAP)&&settle(a,15000)&&png(a,argv[3],L"map"));
        CHECK(click(a,EX_MIX)&&settle(a,15000)&&png(a,argv[3],L"split"));
        CHECK(click(a,SM_DIR_USES)&&settle(a,10000)&&sm_active(a)&&p->view.spec.directory&&p->view.buckets);
        CHECK(click(a,PR_CLOSE)&&click(a,NAV)&&settle(a,10000)&&in_bounds(a)&&png(a,argv[3],L"overview"));
        CHECK(click(a,SM_REVIEW)&&settle(a,10000)&&p->view.count==p->display.result.unclassified.files);
        CHECK(click(a,SM_RESET)&&settle(a,10000)&&p->view.count==count);
        a->prefs.language=2;a->prefs.theme=2;CHECK(language_load(a));theme_apply(a);
        CHECK(in_bounds(a)&&png(a,argv[3],L"dark"));
        resize(a,600,766);CHECK(in_bounds(a)&&png(a,argv[3],L"narrow"));
        resize(a,1180,844);
        CHECK(click(a,SM_MODE+SEM_DEEP)&&p->mode==SEM_DEEP);
        CHECK(click(a,SM_START)&&sm_busy(a));sm_cancel(a);
        CHECK(settle(a,20000)&&p->error==ERROR_CANCELLED&&p->display.result.mode==SEM_SMART&&p->view.count==count);
        CHECK(click(a,SM_START)&&settle(a,180000)&&!p->error&&p->display.result.mode==SEM_DEEP);
        if(p->has_lrm)CHECK(p->display.result.lrm&&p->display.result.lrm_calls);
        else CHECK(!p->display.result.lrm&&p->display.result.lrm_error);
        printf(",\"basic_ok\":true,\"details_ok\":true,\"scope_ok\":true,\"filter_ok\":true,"
            "\"cancel_ok\":true,\"deep_calls\":%llu,\"deep_error\":%lu",p->display.result.lrm_calls,p->display.result.lrm_error);
        uint64_t allprobes=p->display.result.probes;
        CHECK(click(a,SM_FILE_DEEP)&&settle(a,150000)&&!p->error&&p->display.focus_file&&!p->display.scan_ms&&sm_same(a));
        CHECK(p->display.result.probes<allprobes&&p->display.result.focus_retained+1==count);
        printf(",\"all_probes\":%llu,\"focus_probes\":%llu,\"retained\":%llu",
            allprobes,p->display.result.probes,p->display.result.focus_retained);
        CHECK(click(a,SM_DIR_DEEP)&&settle(a,150000)&&!p->error&&p->display.focus_dir&&!p->display.scan_ms&&sm_same(a));
        CHECK(click(a,PR_CLOSE)&&!a->product->panel);
        CHECK(click(a,NAV)&&click(a,SM_OPEN)&&p->display.result.mode==SEM_DEEP);
        CHECK(click(a,SM_SUMMARY)&&click(a,SM_CLEAR)&&!p->display.ready);
    }
finish:
    if(perf){
        printf(",\"to_file_panel_us\":%llu",panel_us);
        printf(",\"partial_repaints\":%u",partial_frames);
        stats_us(&busy_frames,"progress_paint");stats_us(&interactions,"scroll");stats_us(&reference_frames,"scroll_full");
    }
    CHECK(!sm_busy(a));SendMessageW(a->hwnd,WM_CLOSE,0,0);
    ULONGLONG until=GetTickCount64()+8000;
    while(IsWindow(a->hwnd)&&GetTickCount64()<until){pump();Sleep(10);}
    CHECK(!IsWindow(a->hwnd)&&!a->sem);
    task_release(a);free(a->pending);free(a);CoUninitialize();printf(",\"closed\":true}\n");return 0;
}
