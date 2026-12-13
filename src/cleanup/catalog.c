#include "private.h"

#define TEMP_RULE(id,en,zh,path,base,risk) \
    {id,en,zh,L"Temporary working files",L"程序运行时的临时工作数据", \
     L"May still be needed by a running task.",L"正在运行的任务可能仍需这些文件。", \
     path,L"*.tmp / *.temp (direct)",L"",L"",2,CU_SYSTEM,risk,base,TEMP_FILE,CU_WINDOWS,true}

#define BROWSER(id,group,base,proc) \
    {L"app." id L".cache",L"Web resources",L"网页资源缓存", \
     L"Local copies of network resources",L"复用已下载的网页资源", \
     L"Pages may download resources again.",L"网页可能需要重新下载资源。", \
     L"Cache",L"Cache_Data / Chromium index, data_N, f_hex or hex16_[01s]",L"",proc, \
     2,CU_APPLICATIONS,2,base,WEB_CACHE,group,true}, \
    {L"app." id L".code-cache",L"Code cache",L"代码缓存", \
     L"Compiled JavaScript and WebAssembly",L"复用已编译的 JavaScript 和 WebAssembly", \
     L"Scripts may need recompilation.",L"脚本可能需要重新编译。", \
     L"Code Cache",L"js / wasm + Chromium index or entry",L"",proc, \
     2,CU_APPLICATIONS,2,base,CODE_CACHE,group,true}, \
    {L"app." id L".gpucache",L"GPU cache",L"图形缓存", \
     L"Reusable graphics data",L"浏览器渲染时复用的图形数据", \
     L"Rendering may slow during a rebuild.",L"重建期间渲染可能变慢。", \
     L"GPUCache",L"Chromium index, data_N, f_hex or hex16_[01s]",L"",proc, \
     2,CU_APPLICATIONS,2,base,GPU_CACHE,group,true}

const CuRule cu_builtin[] = {
    TEMP_RULE(L"system.user-temp",L"User temporary files",L"用户临时文件",L"",USER_TEMP,2),
    TEMP_RULE(L"system.windows-temp",L"Windows temporary files",L"系统临时文件",L"Temp",WINDOWS_DIR,3),
    {L"system.thumbnails",L"Explorer thumbnails",L"资源管理器缩略图",
     L"File preview images",L"在资源管理器中快速显示文件预览",
     L"Previews may need rebuilding.",L"下次浏览时可能重新生成预览。",
     L"Microsoft\\Windows\\Explorer",L"thumbcache_<size|idx|custom_stream|exif|wide|wide_alternate>.db",L"",L"explorer.exe",
     2,CU_SYSTEM,1,LOCAL_DATA,THUMBNAIL,CU_WINDOWS,true},
    {L"system.directx",L"DirectX shader cache",L"DirectX 着色器缓存",
     L"Compiled shaders and their indexes",L"复用编译后的着色器及其索引",
     L"Recompilation can slow the first frame.",L"重新编译时首帧可能变慢。",
     L"D3DSCache",L"hex / GUID*.dxcache, GUID.idx, GUID.val, *.cache",L"",L"",
     2,CU_SYSTEM,1,LOCAL_DATA,SHADER,CU_WINDOWS,true},
    {L"system.delivery-optimization",L"Delivery Optimization",L"传递优化文件",
     L"Cached update and app content",L"缓存系统更新和应用下载内容",
     L"Windows may download content again.",L"Windows 可能需要重新下载。",
     L"ServiceProfiles\\NetworkService\\AppData\\Local\\Microsoft\\Windows\\DeliveryOptimization\\Cache",
     L"hex40 / hex64",L"",L"",2,CU_SYSTEM,3,WINDOWS_DIR,DELIVERY,CU_WINDOWS,true},
    {L"system.update-download",L"Windows Update downloads",L"Windows 更新下载缓存",
     L"Update packages and download blocks",L"Windows 更新下载的包和数据块",
     L"Updates may still be in progress.",L"更新可能仍在进行中。",
     L"SoftwareDistribution\\Download",L"hex32 / hex40 / hex64 or *.cab, *.msu, *.psf, *.esd",L"",L"",
     2,CU_SYSTEM,3,WINDOWS_DIR,UPDATE_PACKAGE,CU_WINDOWS,true},
    BROWSER(L"edge",CU_EDGE,EDGE_PROFILE,L"msedge.exe"),
    BROWSER(L"chrome",CU_CHROME,CHROME_PROFILE,L"chrome.exe"),
    {L"app.firefox.cache2",L"Web resources",L"网页资源缓存",
     L"Local copies of network resources",L"复用已下载的网页资源",
     L"Pages may download resources again.",L"网页可能需要重新下载资源。",
     L"cache2\\entries",L"hex40",L"",L"firefox.exe",
     2,CU_APPLICATIONS,2,FIREFOX_LOCAL,FIREFOX_ENTRY,CU_FIREFOX,true}
};
const size_t cu_builtin_count=ARRAYSIZE(cu_builtin);

const wchar_t *cu_group_name(CuGroup group)
{
    static const wchar_t *const names[]={L"Windows",L"Microsoft Edge",L"Google Chrome",L"Mozilla Firefox",L"Custom"};
    return (unsigned)group<ARRAYSIZE(names)?names[group]:L"Unknown";
}

const wchar_t *cu_management_uri(const CuRule *r)
{
    return r && r->group==CU_WINDOWS && r->category==CU_SYSTEM ? L"ms-settings:storagesense" : NULL;
}

static bool hex(const wchar_t *s,size_t n)
{
    return wcsspn(s,L"0123456789ABCDEFabcdef")==n && wcslen(s)==n;
}
static bool chromium_entry(const wchar_t *name)
{
    size_t n=wcslen(name);
    if(!wcscmp(name,L"index"))return true;
    if(n>=6 && n<=8 && !wcsncmp(name,L"data_",5))return wcsspn(name+5,L"0123456789")==n-5;
    if(n==8 && !wcsncmp(name,L"f_",2))return hex(name+2,6);
    return n==18 && name[16]==L'_' && wcschr(L"01s",name[17]) &&
           wcsspn(name,L"0123456789abcdefABCDEF")==16;
}
static bool thumbnail(const wchar_t *name)
{
    if(_wcsnicmp(name,L"thumbcache_",11))return false;
    const wchar_t *stem=name+11;
    size_t n=wcsspn(stem,L"0123456789");
    if(n && n<=4 && !_wcsicmp(stem+n,L".db"))return true;
    const wchar_t *const types[]={L"idx.db",L"custom_stream.db",L"exif.db",L"wide.db",L"wide_alternate.db"};
    for(size_t i=0;i<ARRAYSIZE(types);i++)if(!_wcsicmp(stem,types[i]))return true;
    return false;
}
static bool shader(const wchar_t *name,const wchar_t *ext)
{
    if(!ext || ext==name)return false;
    if(!_wcsicmp(ext,L".cache"))return wcschr(name,L'.')==ext;
    if(ext-name<36)return false;
    if(!_wcsicmp(ext,L".dxcache")){
        if(ext-name!=36 && (name[36]!=L'_' || ext-name<=37 ||
            wcsspn(name+37,L"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_&")!=(size_t)(ext-name-37)))return false;
    }else if(ext-name!=36 || (_wcsicmp(ext,L".idx") && _wcsicmp(ext,L".val")))return false;
    for(size_t i=0;i<36;i++){
        if(i==8 || i==13 || i==18 || i==23){if(name[i]!=L'-')return false;}
        else if(!wcschr(L"0123456789abcdefABCDEF",name[i]))return false;
    }
    return true;
}
bool cu_match(const CuRule *r,const wchar_t *rel,const wchar_t *name,bool dir)
{
    const wchar_t *ext=wcsrchr(name,L'.');
    bool direct=!wcschr(rel,L'\\');
    size_t n=wcslen(name);
    switch(r->kind){
    case TEMP_FILE:
        return !dir && direct && ext && ext!=name && wcschr(name,L'.')==ext &&
               (!_wcsicmp(ext,L".tmp") || !_wcsicmp(ext,L".temp"));
    case THUMBNAIL:return !dir && direct && thumbnail(name);
    case SHADER:
        return dir?(direct && n>=8 && n<=32 && hex(name,n)):shader(name,ext);
    case DELIVERY:return dir?(direct && hex(name,40)):(!direct && hex(name,64));
    case UPDATE_PACKAGE:
        if((n==32 || n==40 || n==64) && hex(name,n))return !dir || direct;
        return !dir && ext && ext!=name && (!_wcsicmp(ext,L".cab") || !_wcsicmp(ext,L".msu") ||
            !_wcsicmp(ext,L".psf") || !_wcsicmp(ext,L".esd"));
    case WEB_CACHE:case CODE_CACHE:case GPU_CACHE:
        if(dir){
            if(direct && r->kind==WEB_CACHE && !wcscmp(name,L"Cache_Data"))return true;
            if(direct && r->kind==CODE_CACHE && (!wcscmp(name,L"js") || !wcscmp(name,L"wasm")))return true;
            return !wcscmp(name,L"index-dir") && !wcsstr(rel,L"index-dir\\") && (r->kind!=CODE_CACHE || !direct);
        }
        if(r->kind==CODE_CACHE && direct)return false;
        if(wcsstr(rel,L"index-dir\\"))return !wcscmp(name,L"the-real-index");
        return chromium_entry(name);
    case FIREFOX_ENTRY:return !dir && hex(name,40);
    case USER_CACHE:return dir || (ext && ext!=name && wcschr(name,L'.')==ext && !_wcsicmp(ext,L".cache"));
    default:return false;
    }
}
