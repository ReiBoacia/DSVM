#include "gui.h"
#include <math.h>
/* Windows SDK 22621 dwmapi.h. Enum identifiers are absent in MinGW-w64 7. */
#ifdef _MSC_VER
_Static_assert(DWMWA_SYSTEMBACKDROP_TYPE==38 && DWMSBT_TABBEDWINDOW==4 &&
    DWMWA_USE_IMMERSIVE_DARK_MODE==20 && DWMWA_WINDOW_CORNER_PREFERENCE==33,"DWM SDK contract");
#else
enum {DWMWA_SYSTEMBACKDROP_TYPE=38,DWMSBT_TABBEDWINDOW=4,DWMWA_USE_IMMERSIVE_DARK_MODE=20,
    DWMWA_WINDOW_CORNER_PREFERENCE=33,DWMWCP_ROUND=2,DWMSBT_NONE=1};
#endif
_Static_assert(sizeof(BOOL)==4 && sizeof(int)==4,"DWM scalar size");
static bool preference(const wchar_t *name,DWORD *v)
{
    DWORD size=sizeof(*v);
    return RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        name,RRF_RT_REG_DWORD,NULL,v,&size)==ERROR_SUCCESS && *v<=1;
}
static double channel(int v)
{
    double c=v/255.0; return c<=0.04045 ? c/12.92 : pow((c+0.055)/1.055,2.4);
}
static double luminance(COLORREF c)
{
    return .2126*channel(GetRValue(c))+.7152*channel(GetGValue(c))+.0722*channel(GetBValue(c));
}
bool theme_palette(App *a,bool available,bool contrast)
{
    Theme *t=&a->theme;
    t->contrast=contrast;
    DWORD light=0,transparency=1;
    bool osDark=preference(L"AppsUseLightTheme",&light) ? !light : luminance(GetSysColor(COLOR_WINDOW))<.3;
    t->dark=t->contrast ? luminance(GetSysColor(COLOR_WINDOW))<.3 : (a->prefs.theme ? a->prefs.theme==2 : osDark);
    DWORD color; BOOL opaque;
    COLORREF accent=GetSysColor(COLOR_HIGHLIGHT);
    if (SUCCEEDED(DwmGetColorizationColor(&color,&opaque))) accent=RGB((color>>16)&255,(color>>8)&255,color&255);
    t->accent=a->prefs.custom?a->prefs.accent:accent;
    if (t->dark) {
        t->base=RGB(23,29,39);t->surface=RGB(33,41,54);t->raised=RGB(42,52,68);
        t->line=RGB(58,70,88);t->ink=RGB(247,248,251);t->muted=RGB(188,194,201);t->selected=RGB(37,63,98);
    } else {
        t->base=RGB(242,246,251);t->surface=RGB(255,255,255);t->raised=RGB(240,243,247);
        t->line=RGB(221,228,237);t->ink=RGB(28,41,60);t->muted=RGB(80,97,118);t->selected=RGB(222,236,253);
    }
    if (t->contrast) {
        t->surface=t->base=GetSysColor(COLOR_WINDOW);t->raised=t->selected=GetSysColor(COLOR_BTNFACE);
        t->ink=t->muted=t->line=GetSysColor(COLOR_WINDOWTEXT);t->accent=GetSysColor(COLOR_HIGHLIGHT);
    }
    t->accentInk=t->contrast?GetSysColor(COLOR_HIGHLIGHTTEXT):(luminance(t->accent)>.179?RGB(0,0,0):RGB(255,255,255));
    BOOL dark=t->dark; int corner=DWMWCP_ROUND, choice=DWMSBT_TABBEDWINDOW;
    if (a->prefs.standard || !available || t->contrast || (preference(L"EnableTransparency",&transparency) && !transparency)) choice=DWMSBT_NONE;
    t->title=DwmSetWindowAttribute(a->hwnd,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
    t->corner=DwmSetWindowAttribute(a->hwnd,DWMWA_WINDOW_CORNER_PREFERENCE,&corner,sizeof(corner));
    t->backdrop=DwmSetWindowAttribute(a->hwnd,DWMWA_SYSTEMBACKDROP_TYPE,&choice,sizeof(choice));
    t->actual=-1;t->queried=DwmGetWindowAttribute(a->hwnd,DWMWA_SYSTEMBACKDROP_TYPE,&t->actual,sizeof(t->actual));
    bool selected=SUCCEEDED(t->backdrop) && choice==DWMSBT_TABBEDWINDOW && (FAILED(t->queried)||t->actual==choice);
    MARGINS margins={0};
    if (selected) margins=(MARGINS){-1,-1,-1,-1};
    t->frame=DwmExtendFrameIntoClientArea(a->hwnd,&margins);
    t->mica=selected && SUCCEEDED(t->frame);
    wchar_t diag[256];
    swprintf(diag,256,L"DSVM DWM backdrop=%08lx read=%08lx value=%d frame=%08lx dark=%08lx corners=%08lx\n",
        (unsigned long)t->backdrop,(unsigned long)t->queried,t->actual,(unsigned long)t->frame,(unsigned long)t->title,(unsigned long)t->corner);
    OutputDebugStringW(diag);
    return t->mica;
}
bool theme_material(App *a,bool available)
{
    HIGHCONTRASTW hc={0};hc.cbSize=sizeof(hc);
    bool contrast=SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0) && (hc.dwFlags&HCF_HIGHCONTRASTON);
    return theme_palette(a,available,contrast);
}
bool theme_apply(App *a) {return theme_material(a,true);}
int gui_scale(const App *a,int val) {return MulDiv(val,(int)a->dpi,96);}
void fonts_free(App *a)
{
    for (int i=0;i<6;i++) if (a->fonts[i]) {DeleteObject(a->fonts[i]);a->fonts[i]=NULL;}
}
void fonts_update(App *a)
{
    static const int sizes[]={14,13,18,27,25,19},weights[]={400,400,600,600,600,400};
    fonts_free(a);
    bool zh=a->prefs.language==1||(!a->prefs.language&&PRIMARYLANGID(GetUserDefaultUILanguage())==LANG_CHINESE);
    for (int i=0;i<6;i++)
        a->fonts[i]=CreateFontW(-gui_scale(a,sizes[i]),0,0,0,weights[i],FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,
            i==F_ICON?L"Segoe Fluent Icons":zh&&i!=F_METRIC?L"Microsoft YaHei UI":L"Segoe UI");
}
