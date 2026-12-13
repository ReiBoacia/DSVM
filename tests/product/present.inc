/* Explicit test-only measurement. Read DXGI present timestamps and dirty
 * rectangles only. Never map the desktop texture or store its pixels. */
#ifdef _MSC_VER
#include <d3d11.h>
#include <dxgi1_2.h>
#pragma comment(lib,"d3d11.lib")
#pragma comment(lib,"dxguid.lib")
#pragma comment(lib,"dxgi.lib")
static IDXGIOutputDuplication *observer;
static RECT clientArea;
static void observe_monitor(HWND hwnd)
{
    IDXGIFactory1 *factory=NULL;
    if(FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1,(void **)&factory)))return;
    HMONITOR monitor=MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST);
    IDXGIAdapter1 *adapter=NULL;
    for(UINT i=0;!observer && SUCCEEDED(factory->lpVtbl->EnumAdapters1(factory,i,&adapter));i++){
        IDXGIOutput *out=NULL;
        for(UINT j=0;!observer && SUCCEEDED(adapter->lpVtbl->EnumOutputs(adapter,j,&out));j++){
            DXGI_OUTPUT_DESC d={0};IDXGIOutput1 *one=NULL;
            if(SUCCEEDED(out->lpVtbl->GetDesc(out,&d)) && d.Monitor==monitor &&
               SUCCEEDED(out->lpVtbl->QueryInterface(out,&IID_IDXGIOutput1,(void **)&one))){
                ID3D11Device *device=NULL;
                if(SUCCEEDED(D3D11CreateDevice((IDXGIAdapter *)adapter,D3D_DRIVER_TYPE_UNKNOWN,NULL,0,NULL,0,
                     D3D11_SDK_VERSION,&device,NULL,NULL))){
                    one->lpVtbl->DuplicateOutput(one,(IUnknown *)device,&observer);
                    device->lpVtbl->Release(device);
                }
                one->lpVtbl->Release(one);
                GetClientRect(hwnd,&clientArea);
                MapWindowPoints(hwnd,NULL,(POINT *)&clientArea,2);
                OffsetRect(&clientArea,-d.DesktopCoordinates.left,-d.DesktopCoordinates.top);
            }
            out->lpVtbl->Release(out);
        }
        adapter->lpVtbl->Release(adapter);
    }
    factory->lpVtbl->Release(factory);
}
static double present_stamp(int *combined)
{
    if(!observer)return 0;
    DXGI_OUTDUPL_FRAME_INFO f={0};IDXGIResource *resource=NULL;
    if(FAILED(observer->lpVtbl->AcquireNextFrame(observer,0,&f,&resource)))return 0;
    RECT rects[256],tmp;UINT bytes=0;bool touched=false;
    if(f.LastPresentTime.QuadPart && SUCCEEDED(observer->lpVtbl->GetFrameDirtyRects(observer,sizeof(rects),rects,&bytes)))
        for(UINT j=0;j<bytes/sizeof(RECT);j++)if(IntersectRect(&tmp,&rects[j],&clientArea)){touched=true;break;}
    resource->lpVtbl->Release(resource);observer->lpVtbl->ReleaseFrame(observer);
    if(!touched)return 0;
    if(f.AccumulatedFrames>1)(*combined)++;
    LARGE_INTEGER freq;QueryPerformanceFrequency(&freq);return 1000.*(double)f.LastPresentTime.QuadPart/(double)freq.QuadPart;
}
static void stop_observation(void)
{
    if(observer){observer->lpVtbl->Release(observer);observer=NULL;}
}
#else
static void observe_monitor(HWND h){(void)h;}
static double present_stamp(int *combined){(void)combined;return 0;}
static void stop_observation(void){}
#endif
