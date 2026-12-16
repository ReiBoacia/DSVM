#include "semantic_ui.h"
#include <string.h>
#include <math.h>
static RECT rect(Canvas *c,int x,int y,int w,int h)
{
    App *a=c->a;y+=c->yoff;
    return (RECT){gui_scale(a,x),gui_scale(a,y),gui_scale(a,x+w),gui_scale(a,y+h)};
}
void box(Canvas *c,int x,int y,int w,int h,int radius,COLORREF fill,COLORREF border)
{
    if (w<=0 || h<=0) return;
    RECT r=rect(c,x,y,w,h);
    if (r.bottom<0 || r.top>gui_scale(c->a,c->a->height) || !RectVisible(c->dc,&r)) return;
    SetDCPenColor(c->dc,border);SetDCBrushColor(c->dc,fill);
    int d=gui_scale(c->a,radius*2);
    if (d>0) RoundRect(c->dc,r.left,r.top,r.right,r.bottom,d,d);
    else Rectangle(c->dc,r.left,r.top,r.right,r.bottom);
}
void label(Canvas *c,int x,int y,int w,int h,const wchar_t *s,int font,COLORREF color,UINT align)
{
    if (!s || w<=0) return;
    RECT r=rect(c,x,y,w,h);
    if (r.bottom<0 || r.top>gui_scale(c->a,c->a->height) || !RectVisible(c->dc,&r)) return;
    SetTextColor(c->dc,color);SelectObject(c->dc,c->a->fonts[font]);
    Product *p=c->a->product;
    if(p && p->hover && PtInRect(&r,p->point)){
        SIZE extent;
        if(GetTextExtentPoint32W(c->dc,s,(int)wcslen(s),&extent) && extent.cx>r.right-r.left)
            gui_copy(p->hint,s,32768);
    }
    DrawTextW(c->dc,s,-1,&r,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|align|((align&DT_PATH_ELLIPSIS)?0:DT_END_ELLIPSIS));
}
void hit(Canvas *c,int id,int x,int y,int w,int h,bool enabled)
{
    if (c->record && c->a->hitCount<sizeof(c->a->hits)/sizeof(Hit))
        c->a->hits[c->a->hitCount++]=(Hit){id,rect(c,x,y,w,h),enabled};
}
void button(Canvas *c,int id,int x,int y,int w,int h,const wchar_t *s,int style,bool enabled)
{
    App *a=c->a;Theme *t=&a->theme;
    bool over=id==a->hot && enabled,down=id==a->pressed && over,sel=style==2;
    COLORREF fill=t->surface,ink=t->ink,line=t->line;
    if (!enabled) {fill=t->raised;ink=t->muted;}
    else if (style==1) {fill=t->accent;ink=t->accentInk;line=t->accent;}
    else if (over || sel) fill=t->selected;
    if (enabled && (a->focus==id || down || (over && style==1))) line=t->ink;
    box(c,x,y,w,h,6,fill,line);
    if (sel) box(c,x+w/2-8,y+h-4,16,2,1,t->accent,t->accent);
    label(c,x+4,y,w-8,h,s,F_BODY,ink,DT_CENTER);hit(c,id,x,y,w,h,enabled);
}
void bar(Canvas *c,int x,int y,int w,int h,double ratio,COLORREF color)
{
    Theme *t=&c->a->theme;
    box(c,x,y,w,h,h/2,t->raised,t->line);
    if (ratio>0 && w>0) {
        int end=(int)(w*fmin(1,ratio)+.5);
        if (!end) end=1;
        box(c,x,y,end,h,h/2,color,color);
    }
}
void size_text(const App *a,uint64_t n,wchar_t *s,size_t cap)
{
    double unit=a->prefs.binary?1024.0:1000.0;
    if ((double)n<unit*unit*unit) {
        if (n<(uint64_t)unit) swprintf(s,cap,L"%llu B",(unsigned long long)n);
        else if ((double)n<unit*unit) swprintf(s,cap,L"%.1f %ls",n/unit,a->prefs.binary?L"KiB":L"KB");
        else swprintf(s,cap,L"%.1f %ls",n/(unit*unit),a->prefs.binary?L"MiB":L"MB");
    } else swprintf(s,cap,L"%.1f %ls",n/(unit*unit*unit),a->prefs.binary?L"GiB":L"GB");
}
typedef struct {HDC dc;HBITMAP bitmap;HGDIOBJ old;DWORD *bits;} Layer;
static bool layer_create(Layer *l,HDC target,int w,int h)
{
    BITMAPINFO bi={0};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=w;
    bi.bmiHeader.biHeight=-h;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
    l->dc=CreateCompatibleDC(target);
    if (!l->dc) return false;
    l->bitmap=CreateDIBSection(target,&bi,DIB_RGB_COLORS,(void **)&l->bits,NULL,0);
    if (!l->bitmap || !l->bits) return false;
    l->old=SelectObject(l->dc,l->bitmap);
    if(!l->old || l->old==HGDI_ERROR){l->old=NULL;return false;}
    SelectObject(l->dc,GetStockObject(DC_BRUSH));SelectObject(l->dc,GetStockObject(DC_PEN));SetBkMode(l->dc,TRANSPARENT);
    return true;
}
static void layer_free(Layer *l)
{
    if (l->dc && l->old) SelectObject(l->dc,l->old);
    if (l->bitmap) DeleteObject(l->bitmap);
    if (l->dc) DeleteDC(l->dc);
}
typedef struct Backing {Layer dark,light;int w,h;bool glass;} Backing;
void gui_layers_free(App *a)
{
    Backing *b=a->backing;
    if(!b)return;
    KillTimer(a->hwnd,74);
    layer_free(&b->light);layer_free(&b->dark);free(b);a->backing=NULL;
}
static Backing *layers(App *a,HDC dc,int w,int h)
{
    Backing *b=a->backing;
    if(b && (b->w<w || b->h<h || b->glass!=a->theme.mica || b->w>w+256 || b->h>h+256)){
        gui_layers_free(a);b=NULL;
    }
    if(!b){
        b=a->backing=calloc(1,sizeof(*b));if(!b)return NULL;
        b->w=(w+63)&~63;b->h=(h+63)&~63;b->glass=a->theme.mica;
        if(!layer_create(&b->dark,dc,b->w,b->h) || (b->glass && !layer_create(&b->light,dc,b->w,b->h))){
            gui_layers_free(a);return NULL;
        }
    }
    SetTimer(a->hwnd,74,1800,NULL);
    return b;
}
/* A rounded list box fills its interior on both canvases. Within that
   interior black/white reconstruction is exactly opaque. Never extend
   this to the rounded border, a popup or the translucent window margins. */
static bool solid_list(App *a,const RECT *clip,RECT *solid)
{
    if(!sm_active(a)||a->dialog||a->product->hover||a->sem->more||a->sem->thread)return false;
    RECT r={0};int n=0;
    for(size_t k=0;k<a->hitCount;k++){
        const Hit *h=a->hits+k;
        if(h->id<SM_ROW||h->id>=SM_END)continue;
        if(h->id!=SM_ROW+n)return false;
        if(n++==0)r=h->rect;
        else{
            if(r.left!=h->rect.left||r.right!=h->rect.right||r.bottom!=h->rect.top)return false;
            r.bottom=h->rect.bottom;
        }
    }
    if(n<3)return false;
    int pad=gui_scale(a,9);
    InflateRect(&r,-pad,-pad);
    int bottom=gui_scale(a,a->height-24);
    if(r.bottom>bottom)r.bottom=bottom;
    return IntersectRect(solid,&r,clip)!=0;
}
static void foreground(App *a,HDC dc,const RECT *clip,COLORREF fill,bool record,const RECT *opaque)
{
    int saved=SaveDC(dc);
    if(!saved)return;
    IntersectClipRect(dc,clip->left,clip->top,clip->right,clip->bottom);
    if(opaque)ExcludeClipRect(dc,opaque->left,opaque->top,opaque->right,opaque->bottom);
    SetDCBrushColor(dc,fill);FillRect(dc,clip,(HBRUSH)GetStockObject(DC_BRUSH));
    Canvas c={a,dc,0,record};draw_pages(&c);RestoreDC(dc,saved);
}
void gui_paint(App *a,HDC target)
{
    gui_paint_region(a,target,NULL,false);
}
void gui_paint_region(App *a,HDC target,const RECT *region,bool full)
{
    RECT client;GetClientRect(a->hwnd,&client);
    int w=client.right,h=client.bottom;
    if (w<=0 || h<=0) return;
    a->width=MulDiv(w,96,(int)a->dpi);a->height=MulDiv(h,96,(int)a->dpi);a->hitCount=0;
    if (a->job.thread) {
        AcquireSRWLockShared(&a->job.lock);a->display=a->job.live;ReleaseSRWLockShared(&a->job.lock);
        a->displayMs=GetTickCount64()-a->job.start;
    }
    RECT clip=client,dirty;
    if(WindowFromDC(target)==a->hwnd && GetClipBox(target,&dirty)!=ERROR && IntersectRect(&dirty,&client,&dirty))clip=dirty;
    if(region&&!IntersectRect(&clip,&clip,region))return;
    Backing *b=layers(a,target,w,h);
    if(b){
        foreground(a,b->dark.dc,&clip,b->glass?0:a->theme.base,true,NULL);
        RECT solid={0};
        bool skip=!full&&b->glass&&solid_list(a,&clip,&solid);
        if(b->glass)foreground(a,b->light.dc,&clip,RGB(255,255,255),false,skip?&solid:NULL);
        GdiFlush();
        /* The black/white transmission mask covers only invalid pixels. */
        for(int y=clip.top;y<clip.bottom;y++){
            size_t offset=(size_t)y*b->w;
            DWORD *dst=b->dark.bits+offset;
            if(b->glass){
                const DWORD *src=b->light.bits+offset;
                bool opaque=skip&&y>=solid.top&&y<solid.bottom;
                int left=opaque?solid.left:clip.right;
                int right=opaque?solid.right:clip.right;
                for(int x=clip.left;x<left;x++)
                    dst[x]=(dst[x]&0xffffff)|((255u-((src[x]-dst[x])&255u))<<24);
                for(int x=left;x<right;x++)dst[x]|=0xff000000;
                for(int x=right;x<clip.right;x++)
                    dst[x]=(dst[x]&0xffffff)|((255u-((src[x]-dst[x])&255u))<<24);
            }else for(int x=clip.left;x<clip.right;x++)dst[x]|=0xff000000;
        }
        BitBlt(target,clip.left,clip.top,clip.right-clip.left,clip.bottom-clip.top,b->dark.dc,clip.left,clip.top,SRCCOPY);
    } else {
        int state=SaveDC(target);
        SelectObject(target,GetStockObject(DC_BRUSH));SelectObject(target,GetStockObject(DC_PEN));
        SetDCBrushColor(target,a->theme.base);FillRect(target,&client,(HBRUSH)GetStockObject(DC_BRUSH));SetBkMode(target,TRANSPARENT);
        Canvas c={a,target,0,true};draw_pages(&c);RestoreDC(target,state);
    }
    a->scrollMax=a->contentHeight>a->height?a->contentHeight-a->height:0;
    if (a->scroll>a->scrollMax) {a->scroll=a->scrollMax;InvalidateRect(a->hwnd,NULL,FALSE);}
}

void pr_hint(Canvas *c)
{
    App *a=c->a;Product *p=a->product;if(!p->hover)return;
    const wchar_t *extra=advanced_hint(a,p->keyHint?a->focus:a->hot);
    if(extra)gui_copy(p->hint,extra,32768);
    if(!*p->hint)return;
    int w=a->width<620?a->width-24:590;
    RECT rc={0,0,gui_scale(a,w-24),0};
    SelectObject(c->dc,a->fonts[F_BODY]);UINT flags=DT_NOPREFIX|DT_EDITCONTROL|DT_WORDBREAK;
    DrawTextW(c->dc,p->hint,-1,&rc,flags|DT_CALCRECT);
    int h=MulDiv(rc.bottom,96,a->dpi)+20;if(h>a->height-24)h=a->height-24;
    int x=MulDiv(p->point.x,96,a->dpi),y=MulDiv(p->point.y,96,a->dpi)+22;
    if(x<12)x=12;
    if(x+w>a->width-12)x=a->width-12-w;
    if(y+h>a->height-12)y-=h+30;
    if(y<12)y=12;
    box(c,x,y,w,h,7,a->theme.surface,a->theme.muted);
    rc=rect(c,x+12,y+8,w-24,h-16);SetTextColor(c->dc,a->theme.ink);
    DrawTextW(c->dc,p->hint,-1,&rc,flags|DT_END_ELLIPSIS);
}
