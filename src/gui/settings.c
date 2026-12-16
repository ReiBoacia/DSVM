#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS /* Portable C stdio with constant formats. */
#endif
#include "gui.h"
#include <shlobj.h>
#include <string.h>
#include <errno.h>

static const struct {const char *key; const wchar_t *english;} words[] = {
#define GUI_STRING(id, key, fallback) {key, fallback},
#include "strings.def"
#undef GUI_STRING
};
const wchar_t *tr(const App *a, TextId id)
{
    return id >= 0 && id < T_COUNT ? (a->strings[id][0] ? a->strings[id] : words[id].english) : L"[?]";
}
const wchar_t *category(const App *a,const wchar_t *name)
{
    if (!wcscmp(name,L"system")) return tr(a,T_systemcat);
    char key[100];
    if (WideCharToMultiByte(CP_UTF8,0,name,-1,key,sizeof(key),NULL,NULL))
        for (int i=T_application;i<=T_game_resource;i++) if (!strcmp(words[i].key,key)) return tr(a,(TextId)i);
    return !wcscmp(name,L"unknown") ? tr(a,T_unknown) : name;
}
bool gui_paths(App *a,const wchar_t *override)
{
    DWORD n=GetModuleFileNameW(NULL,a->baseDir,32768);
    if (!n || n>=32768) return false;
    wchar_t *slash=wcsrchr(a->baseDir,L'\\');
    if (!slash) return false;
    *slash=0;
    if (override) {
        DWORD length=GetFullPathNameW(override,32768,a->settingsPath,NULL);
        return length>0 && length<32768;
    }
    PWSTR base=NULL;
    if (FAILED(SHGetKnownFolderPath(&FOLDERID_LocalAppData,0,NULL,&base))) return false;
    int len=swprintf(a->settingsPath,32768,L"%ls\\DSVM",base);
    CoTaskMemFree(base);
    if (len<=0 || len>32750) return false;
    if (!CreateDirectoryW(a->settingsPath,NULL) && GetLastError()!=ERROR_ALREADY_EXISTS) return false;
    memcpy(a->settingsPath+len,L"\\settings.ini",sizeof(L"\\settings.ini"));
    return true;
}
static Settings defaults(void)
{
    Settings s={0}; s.verifyDays=7; s.binary=1; s.remember=1; s.welcome=1; s.accent=RGB(30,104,190);
    return s;
}
static bool integer_field(const char **cursor,const char *prefix,int radix,long low,long high,long *out)
{
    size_t n=strlen(prefix);const char *p=*cursor;
    if (strncmp(p,prefix,n)) return false;
    p+=n;
    if (!*p || *p==' ' || *p=='\t' || *p=='+') return false;
    char *end;errno=0;long value=strtol(p,&end,radix);
    if (end==p || errno==ERANGE || value<low || value>high) return false;
    *out=value;*cursor=end;return true;
}
bool settings_load(App *a)
{
    a->prefs=defaults();
    FILE *f=_wfopen(a->settingsPath,L"rb");
    if (!f) return errno==ENOENT;
    char data[2048];
    size_t n=fread(data,1,sizeof(data)-1,f);
    bool ok=!ferror(f) && n<sizeof(data)-1 && !memchr(data,0,n);fclose(f);
    if (!ok) return false;
    size_t dest=0;
    for (size_t i=0;i<n;i++) if (data[i]!='\r') data[dest++]=data[i];
    data[dest]=0;
    const char *p=data;
    long version=0,theme=0,lang=0,custom=0,color=0,binary=0,welcome=0,remember=0;
    long x=0,y=0,w=0,h=0,maximized=0;
    ok=integer_field(&p,"[DSVM]\nversion=",10,1,1,&version) &&
       integer_field(&p,"\ntheme=",10,0,2,&theme) && integer_field(&p,"\nlanguage=",10,0,2,&lang) &&
       integer_field(&p,"\ncustom=",10,0,1,&custom) && integer_field(&p,"\naccent=",16,0,0xffffff,&color) &&
       integer_field(&p,"\nbinary=",10,0,1,&binary) && integer_field(&p,"\nwelcome=",10,0,1,&welcome) &&
       integer_field(&p,"\nremember=",10,0,1,&remember) && integer_field(&p,"\nwindow=",10,-999999,999999,&x) &&
       integer_field(&p,",",10,-999999,999999,&y) && integer_field(&p,",",10,0,65535,&w) &&
       integer_field(&p,",",10,0,65535,&h) && integer_field(&p,",",10,0,1,&maximized);
    long autosave=0,consent=0;
    if(ok && !strncmp(p,"\nauto_history=",sizeof("\nauto_history=")-1))
        ok=integer_field(&p,"\nauto_history=",10,0,1,&autosave) && integer_field(&p,"\nhistory_consent=",10,0,1,&consent);
    long indexed=0,mode=0,days=7;
    if(ok && !strncmp(p,"\nindex_consent=",sizeof("\nindex_consent=")-1))
        ok=integer_field(&p,"\nindex_consent=",10,0,1,&indexed) && integer_field(&p,"\nindex_mode=",10,0,2,&mode)
           && integer_field(&p,"\nindex_days=",10,1,3650,&days);
    long solid=0,noResults=0,seen=0,skip=0,cpu=0;
    if(ok && !strncmp(p,"\nstandard=",10))
        ok=integer_field(&p,"\nstandard=",10,0,1,&solid) &&
           integer_field(&p,"\nno_results=",10,0,1,&noResults) &&
           integer_field(&p,"\nprivacy_seen=",10,0,1,&seen);
    if(ok && !strncmp(p,"\nskip_insights=",sizeof("\nskip_insights=")-1))
        ok=integer_field(&p,"\nskip_insights=",10,0,1,&skip);
    if(ok && !strncmp(p,"\ncpu_only=",sizeof("\ncpu_only=")-1))
        ok=integer_field(&p,"\ncpu_only=",10,0,1,&cpu);
    if (!ok || p[strspn(p,"\n \t")]) return false;
    a->prefs=(Settings){(int)theme,(int)lang,(int)custom,(int)binary,(int)welcome,(int)remember,
        (COLORREF)color,{x,y,x+w,y+h},maximized!=0,autosave!=0 && consent!=0,consent!=0,indexed!=0,(unsigned)mode,(unsigned)days,solid!=0,noResults!=0,seen!=0,skip!=0,cpu!=0};
    return true;
}
static bool save_at(App *a,wchar_t *tmp)
{
    Settings s=a->prefs;
    if (!a->settingsPath[0] || swprintf(tmp,32768,L"%ls.%lu.%llu.tmp",a->settingsPath,
        GetCurrentProcessId(),(unsigned long long)GetTickCount64())<0) {
        SetLastError(ERROR_INVALID_NAME);
        return false;
    }
    HANDLE file=CreateFileW(tmp,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if (file==INVALID_HANDLE_VALUE) return false;
    char data[512];
    int n=snprintf(data,sizeof(data),"[DSVM]\nversion=1\ntheme=%d\nlanguage=%d\ncustom=%d\naccent=%06lx\nbinary=%d\nwelcome=%d\nremember=%d\nwindow=%ld,%ld,%ld,%ld,%d\nauto_history=%d\nhistory_consent=%d\nindex_consent=%d\nindex_mode=%u\nindex_days=%u\nstandard=%d\nno_results=%d\nprivacy_seen=%d\nskip_insights=%d\ncpu_only=%d\n",
        s.theme,s.language,s.custom,(unsigned long)s.accent,s.binary,s.welcome,s.remember,s.bounds.left,
        s.bounds.top,s.bounds.right-s.bounds.left,s.bounds.bottom-s.bounds.top,(int)s.maximized,(int)s.autoHistory,(int)s.historyConsent,(int)s.indexed,s.scanMode,s.verifyDays?s.verifyDays:7,(int)s.standard,(int)s.noResults,(int)s.privacySeen,(int)s.skipInsights,(int)s.cpuOnly);
    DWORD wrote=0;
    DWORD error=ERROR_SUCCESS;
    if (n<=0 || n>=(int)sizeof(data)) error=ERROR_INSUFFICIENT_BUFFER;
    else if (!WriteFile(file,data,(DWORD)n,&wrote,NULL)) error=GetLastError();
    else if (wrote!=(DWORD)n) error=ERROR_WRITE_FAULT;
    else if (!FlushFileBuffers(file)) error=GetLastError();
    if (!CloseHandle(file)) return false;
    if (!error && !MoveFileExW(tmp,a->settingsPath,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        error=GetLastError();
    if (!error) return true;
    DeleteFileW(tmp);
    SetLastError(error);
    return false;
}
bool settings_save(App *a)
{
    wchar_t *tmp=malloc(32768*sizeof(*tmp));
    if(!tmp){SetLastError(ERROR_OUTOFMEMORY);return false;}
    bool ok=save_at(a,tmp);DWORD error=GetLastError();
    free(tmp);if(!ok)SetLastError(error);return ok;
}
static bool chinese_ui(const App *a)
{
    return a->prefs.language==1 || (!a->prefs.language && PRIMARYLANGID(GetUserDefaultUILanguage())==LANG_CHINESE);
}
const wchar_t *gui_product_title(const App *a)
{
    return chinese_ui(a)?L"磁盘空间可视化管理工具（DSVM） · " DSVM_TAG_W:
                         L"Disk Space Visualization & Management (DSVM) · " DSVM_TAG_W;
}
bool language_load(App *a)
{
    memset(a->strings,0,sizeof(a->strings));
    bool zh=chinese_ui(a);
    if(a->hwnd)SetWindowTextW(a->hwnd,gui_product_title(a));
    wchar_t *path=malloc(32768*sizeof(*path));if(!path)return false;
    if (swprintf(path,32768,L"%ls\\locales\\%ls.ini",a->baseDir,zh?L"zh-CN":L"en-US")<0){free(path);return false;}
    FILE *f=_wfopen(path,L"rb");free(path);
    if (!f) return false;
    char line[1024];
    while (fgets(line,sizeof(line),f)) {
        line[strcspn(line,"\r\n")]=0;
        char *sep=strchr(line,'=');
        if (!sep) continue;
        *sep++=0;
        for (int i=0;i<T_COUNT;i++) if (!strcmp(line,words[i].key)) {
            if (!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,sep,-1,a->strings[i],180)) a->strings[i][0]=0;
            break;
        }
    }
    bool ok=!ferror(f);
    fclose(f);
    for (int i=0;i<T_COUNT;i++) if (!a->strings[i][0]) ok=false;
    return ok;
}
