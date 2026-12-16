#include "hub.h"
#include "cleanup_ui.h"
#include <commctrl.h>
#include <uxtheme.h>
#include <math.h>
#include <string.h>

COLORREF rc_blend(COLORREF x,COLORREF y,int weight)
{
    if(weight<=0)return x;
    if(weight>=100)return y;
#define MIX(q) ((q(x)*(100-weight)+q(y)*weight+50)/100)
    return RGB(MIX(GetRValue),MIX(GetGValue),MIX(GetBValue));
#undef MIX
}
COLORREF rc_color(const Theme *t,int i)
{
    static const COLORREF palette[]={RGB(52,125,221),RGB(22,163,143),RGB(141,104,222),RGB(230,137,52),
        RGB(119,142,172),RGB(199,81,131),RGB(44,153,186),RGB(132,161,68),RGB(84,99,191),RGB(193,113,76)};
    if(t->contrast)return t->ink;
    COLORREF color=palette[(unsigned)i%ARRAYSIZE(palette)];
    return t->dark?rc_blend(color,RGB(255,255,255),17):color;
}
static void percent(double ratio,wchar_t *str,size_t n)
{
    if(ratio<0||!isfinite(ratio))gui_copy(str,L"—",n);
    else if(ratio==0)gui_copy(str,L"0%",n);
    else if(ratio<.001)gui_copy(str,L"<0.1%",n);
    else if(ratio>99.999)gui_copy(str,L">9,999%",n);
    else swprintf(str,n,L"%.1f%%",ratio*100.);
}
void rc_percent(uint64_t n,uint64_t all,wchar_t *str,size_t cap)
{
    percent(all?(double)n/(double)all:-1.,str,cap);
}
void rc_glyph(Canvas *c,int x,int y,int size,wchar_t glyph,COLORREF color)
{
    wchar_t s[]={glyph,0};label(c,x,y,size,size,s,F_ICON,color,DT_CENTER);
}
void rc_track(Canvas *c,int x,int y,int w,int h,double ratio,COLORREF color)
{
    if(w<1||h<1)return;
    Theme *t=&c->a->theme;
    COLORREF track=t->contrast?t->surface:rc_blend(t->surface,t->muted,t->dark?24:15);
    box(c,x,y,w,h,h/2,track,t->contrast?t->ink:track);
    if(ratio>0){
        int end=(int)(fmin(1.,ratio)*w+.5);if(!end)end=1;
        box(c,x,y,end,h,h/2,color,color);
    }
}
void rc_link(Canvas *c,int id,int x,int y,int w,int h,const wchar_t *text,bool selected)
{
    App *a=c->a;Theme *t=&a->theme;
    bool active=a->hot==id||a->focus==id;
    COLORREF fill=selected?t->selected:t->raised;
    if(selected||active)box(c,x,y,w,h,7,fill,a->focus==id?t->ink:fill);
    COLORREF ink=t->contrast||selected?t->ink:t->dark?RGB(152,199,255):RGB(14,85,173);
    label(c,x+3,y,w-6,h,text,F_BODY,ink,DT_CENTER);
    hit(c,id,x,y,w,h,true);
}
int rc_tabs(Canvas *c,int x,int y,int w,int count,const int *ids,const wchar_t *const *names,int active)
{
    App *a=c->a;Theme *t=&a->theme;
    box(c,x,y,w,36,9,t->raised,t->line);
    for(int i=0;i<count;i++){
        int id=ids[i],left=x+3+i*(w-6)/count,unit=x+3+(i+1)*(w-6)/count-left;
        bool selected=i==active;
        if(selected||a->hot==id||a->focus==id){
            COLORREF fill=selected?t->surface:t->selected;
            box(c,left,y+3,unit,30,7,fill,a->focus==id?t->ink:selected?t->line:fill);
        }
        label(c,left+2,y+2,unit-4,31,names[i],unit<80?F_SMALL:F_BODY,selected?t->ink:t->muted,DT_CENTER);
        if(selected)box(c,left+unit/2-10,y+30,20,2,1,t->accent,t->accent);
        hit(c,id,left,y+2,unit,32,true);
    }
    return y+46;
}
void rc_draw_card(Canvas *c,int id,int x,int y,int w,const wchar_t *name,const wchar_t *subtitle,
                  const wchar_t *size,double ratio,COLORREF color,bool path)
{
    App *a=c->a;Theme *t=&a->theme;
    bool active=a->hot==id||a->focus==id;
    if(active)box(c,x+3,y+1,w-6,61,8,t->selected,a->focus==id?t->ink:t->selected);
    box(c,x+14,y,w-28,1,0,t->line,t->line);
    COLORREF tint=t->contrast?t->surface:rc_blend(t->surface,color,t->dark?24:12);
    box(c,x+14,y+14,36,36,10,tint,tint);
    rc_glyph(c,x+14,y+14,36,path?0xe8b7:0xe71d,color);
    int middle=w>=548?w/2-22:w-192,bw=w-205-middle;
    label(c,x+62,y+8,middle-67,25,name,F_BODY,t->ink,0);
    label(c,x+62,y+32,middle-67,22,subtitle,F_SMALL,t->muted,path?DT_PATH_ELLIPSIS:0);
    if(bw>34)rc_track(c,x+middle,y+29,bw,7,ratio,color);
    wchar_t pct[32];percent(ratio,pct,32);
    label(c,x+w-190,y+1,110,61,size,F_BODY,t->ink,DT_RIGHT);
    label(c,x+w-78,y+1,64,61,pct,F_SMALL,t->muted,DT_RIGHT);
    hit(c,id,x+2,y+1,w-4,61,true);
}
int rc_side(const App *a){return a->width>=1030?178:66;}
const wchar_t *rc_title(const App *a,int page)
{
    switch(page){
    case 0:return RW("空间概览","Overview");
    case 1:case 2:case 3:return RW("文件分析","File analysis");
    case 4:return RW("清理建议","Suggestions");
    case 5:return RW("空间变化","Space changes");
    case 6:return RW("历史记录","History");
    default:return RW("设置","Settings");
    }
}
void rc_sidebar(Canvas *c,int width)
{
    App *a=c->a;Theme *t=&a->theme;
    bool wide=width>80;
    pr_icon(c,16,16,35);
    if(wide){
        label(c,60,10,width-67,38,L"DSVM",F_SUBTITLE,t->ink,0);
        if(width>=168 && *RW("中","en")==L'中')
            label(c,10,50,width-20,22,L"磁盘空间可视化管理工具",F_SMALL,t->muted,DT_CENTER);
        else if(width>=168){
            label(c,8,46,width-16,16,L"Disk Space Visualization",F_SMALL,t->muted,DT_CENTER);
            label(c,8,62,width-16,16,L"& Management",F_SMALL,t->muted,DT_CENTER);
        }
    }
    int group=a->page==7?7:a->page==4?4:(!a->page||a->page==5||a->page==6)?0:1;
    int pages[]={0,1,4,7};
    const wchar_t glyph[]={0xe80f,0xe8b7,0xea99,0xe713};
    for(int i=0;i<4;i++){
        int page=pages[i],id=i==3?RC_QUICK:NAV+page;
        int y=i==3?a->height-62:83+i*53;
        bool on=group==page&&a->product->panel!=PR_TASKS;
        bool hover=a->hot==id||a->focus==id;
        COLORREF bg=on?t->selected:t->raised;
        if(on||hover)box(c,10,y,width-20,44,9,bg,a->focus==id?t->ink:bg);
        if(on)box(c,11,y+12,4,20,2,t->accent,t->accent);
        COLORREF ink=on&&!t->contrast?(t->dark?RGB(152,199,255):RGB(13,83,172)):t->ink;
        rc_glyph(c,15,y+4,36,glyph[i],ink);
        if(wide)label(c,57,y,width-66,44,rc_title(a,page),F_BODY,ink,0);
        hit(c,id,10,y,width-20,44,true);
    }
    pr_summary(c,width);
    box(c,16,a->height-72,width-32,1,0,t->line,t->line);
    box(c,width-1,16,1,a->height-32,0,t->line,t->line);
}
int rc_header(Canvas *c,int x,int y,int w,const wchar_t *legacy)
{
    App *a=c->a;Theme *t=&a->theme;
    bool home=!a->page&&a->detail<0,detail=!a->page&&!home,browse=a->page>=1&&a->page<=3;
    bool files=home||browse||detail,compact=w<545;
    const wchar_t *title=detail?legacy:rc_title(a,a->page);
    if(home&&a->hub.view.overview==2)title=RW("扫描与分类","Scan details");
    bool back=detail||(home&&a->hub.view.overview==2)||a->page==5||a->page==6;
    int mainW=compact?122:153,auxW=compact?76:97;
    int mainId=files?SM_OPEN:a->page==7?PR_GUIDE:PR_EXPORT;
    const wchar_t *action=files?(sm_busy(a)?RW("正在分析","Analyzing…"):
        browse?RW("分析选项","Analysis options"):RW("分析文件","Analyze files")):
        a->page==7?RW("使用引导","Quick start"):RW("导出报告","Export");
    int aux=back?(detail?BACK:home?RC_DRIVES:NAV):home?REFRESH:(browse||a->page==7)?PR_EXPORT:-1;
    int labelWidth=w-mainW-12-(aux>0?auxW+6:0);
    label(c,x,y,labelWidth,40,title,F_TITLE,t->ink,0);
    if(aux>0)button(c,aux,x+w-mainW-8-auxW,y+3,auxW,34,back?RW("返回","Back"):home?RW("刷新","Refresh"):RW("导出","Export"),0,
        (aux!=REFRESH||!a->enumeration.thread)&&(aux!=PR_EXPORT||!a->report));
    button(c,mainId,x+w-mainW,y+3,mainW,34,action,files?1:0,mainId!=PR_EXPORT||!a->report);
    y+=44;
    const wchar_t *sub=home?RW("按盘符选择扫描方式，查看初步分类。","Choose scan settings and review preliminary groups."):
        a->page==1?RW("查看文件大小、用途和所在位置。","Explore size, purpose and location."):
        a->page==2?RW("按大小寻找占用较多的文件。","Find the files using the most space."):
        a->page==3?RW("通过内容比对确认重复，文件名相同不代表内容相同。","Compare contents. Identical names alone do not prove a match."):
        a->page==4?RW("先查看占用，再决定保留什么。这里不会删除文件。","Review space before deciding what to keep. No files are deleted here."):
        a->page==7?RW("外观、分析偏好和本地数据。","Appearance, analysis preferences and local data."):pr_subtitle(a);
    if((home&&a->hub.view.overview!=2)||a->page==1){
        int selected=a->sem?(int)a->sem->mode:SEM_SMART;
        int width=w<500?202:228;
        label(c,x,y,85,32,RW("分析模式","Mode"),F_SMALL,t->muted,0);
        for(int i=0;i<3;i++)
            button(c,RC_MODE+i,x+79+i*width/3,y,width/3-5,30,sm_mode(a,i),i==selected?2:0,
                !sm_busy(a)&&!a->job.thread&&!ex_busy(a));
        const wchar_t *note=a->prefs.skipInsights?RW("扫描仅生成清单。可用“分析文件”单独识别。","Inventory only. Analyze separately to identify purposes."):
            selected==SEM_BASIC?RW("快速查看文件类型和常见用途","Quick check of types and common uses"):
            selected==SEM_DEEP?RW("深入核对疑难文件，用时较长","Check difficult files in detail. Takes longer."):
            RW("结合文件和目录判断用途，推荐日常使用","Use files and folders together. Recommended.");
        if(w>540)label(c,x+width+90,y,w-width-90,30,note,F_SMALL,t->muted,0);
        y+=38;
    }else if(!detail){label(c,x,y,w,22,sub,F_BODY,t->muted,0);y+=27;}
    else{rc_link(c,PR_EXPORT,x,y,103,28,RW("导出报告","Export"),false);y+=32;}
    return y+8;
}
int rc_clean(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;
    if(a->hub.view.tools){
        rc_link(c,RC_RECOMMEND,x,y,174,30,RW("‹  返回清理建议","‹  Suggestions"),false);
        return cu_ui_draw(c,x,y+43,w);
    }
    int ids[]={NAV+2,NAV+3,RC_TOOLS};
    const wchar_t *names[]={RW("查看大文件","Review large files"),RW("检查重复文件","Check duplicates"),RW("查看临时文件与缓存","Review temporary files and caches")};
    const wchar_t *desc[]={RW("按大小排列，先看哪些文件占用最多。","Sort by size to see the biggest files first."),
        RW("只有通过内容比对的文件才会列为重复。","Only files that pass content comparison are listed as duplicates."),
        RW("了解系统和应用的缓存来自哪里，查看已知占用。","Check how much space Windows and apps use for caches.")};
    const wchar_t *actions[]={RW("查看列表","View list"),RW("检查内容","Review"),RW("查看来源","Sources")};
    const wchar_t icons[]={0xe8b7,0xe8c8,0xe9ce};
    for(int i=0;i<3;i++){
        int h=w<660?127:100;bool narrow=h>100;
        box(c,x,y,w,h,13,t->surface,t->line);
        COLORREF color=rc_color(t,i);
        COLORREF tint=t->contrast?t->surface:rc_blend(t->surface,color,17);
        box(c,x+17,y+21,47,47,12,tint,tint);rc_glyph(c,x+17,y+21,47,icons[i],color);
        label(c,x+79,y+16,w-(narrow?96:233),30,names[i],F_SUBTITLE,t->ink,0);
        label(c,x+79,y+49,w-(narrow?96:233),25,desc[i],F_BODY,t->muted,0);
        button(c,ids[i],narrow?x+79:x+w-139,y+(narrow?81:32),119,34,actions[i],i?0:1,true);
        y+=h+13;
    }
    return y+7;
}
static void end_edit(App *a)
{
    if(a->hub.editing){
        a->hub.editing=false;
        if(a->hub.edit&&IsWindow(a->hub.edit))ShowWindow(a->hub.edit,SW_HIDE);
        gui_redraw(a);
    }
}
static LRESULT CALLBACK search_proc(HWND win,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR value)
{
    App *a=(App *)value;
    if(msg==WM_NCDESTROY){RemoveWindowSubclass(win,search_proc,id);a->hub.edit=NULL;}
    if(msg==WM_KILLFOCUS)end_edit(a);
    if(msg==WM_KEYDOWN&&(w==VK_ESCAPE||w==VK_RETURN||w==VK_TAB)){
        if(w==VK_ESCAPE)SetWindowTextW(win,L"");
        SetFocus(a->hwnd);return 0;
    }
    if(msg==WM_KEYDOWN&&w=='A'&&(GetKeyState(VK_CONTROL)&0x8000)){SendMessageW(win,EM_SETSEL,0,-1);return 0;}
    return DefSubclassProc(win,msg,w,l);
}
void rc_search_change(App *a)
{
    if(!a->hub.editing||!a->hub.edit)return;
    GetWindowTextW(a->hub.edit,a->hub.view.term,128);
    a->hub.view.offset=0;a->scroll=0;gui_redraw(a);
}
void rc_sync_edit(App *a)
{
    RcUi *u=&a->hub;if(!u->edit||!u->editing)return;
    RECT r=u->input;
    if(!u->editShown||u->drawer||r.bottom>gui_scale(a,a->height-24)||r.top<0||r.right<=r.left||a->dialog||
       (a->product&&a->product->panel)){end_edit(a);return;}
    SetWindowPos(u->edit,HWND_TOP,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_SHOWWINDOW|SWP_NOACTIVATE);
}
static void begin_edit(App *a)
{
    RcUi *u=&a->hub;if(!u->editShown)return;
    if(!u->edit){
        u->edit=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_TABSTOP|ES_AUTOHSCROLL,0,0,0,0,
                                a->hwnd,(HMENU)(INT_PTR)RC_SEARCH,GetModuleHandleW(NULL),NULL);
        if(!u->edit)return;
        SetWindowSubclass(u->edit,search_proc,303,(DWORD_PTR)a);
        SendMessageW(u->edit,EM_SETLIMITTEXT,127,0);
    }
    SetWindowTheme(u->edit,a->theme.dark?L"DarkMode_Explorer":L"Explorer",NULL);
    SendMessageW(u->edit,WM_SETFONT,(WPARAM)a->fonts[F_BODY],FALSE);
    SetWindowTextW(u->edit,u->view.term);
    a->scroll=0;u->editing=true;
    gui_redraw(a);UpdateWindow(a->hwnd);rc_sync_edit(a);
    if(u->editing){SetFocus(u->edit);SendMessageW(u->edit,EM_SETSEL,0,-1);}
}
void rc_close(App *a)
{
    RcUi *u=&a->hub;if(!u->drawer)return;
    u->drawer=RC_OFF;u->drawerMax=u->drawerScroll=0;u->why=false;
    u->folder=(RcFolder){0};
    a->hot=a->pressed=-1;a->focus=u->priorFocus;
    if(!a->closing&&a->product){a->product->hover=false;gui_redraw(a);}
}
static void popup(App *a,int kind)
{
    RcUi *u=&a->hub;end_edit(a);
    u->priorFocus=a->focus;u->drawer=kind;u->drawerMax=u->drawerScroll=0;u->why=false;
    a->hot=a->pressed=-1;a->focus=RC_CLOSE;a->product->hover=false;rail_to(a,false);gui_redraw(a);
}
bool rc_wheel(App *a,int delta)
{
    RcUi *u=&a->hub;
    if(!u->drawer||a->dialog)return false;
    int value=u->drawerScroll-MulDiv(delta,55,WHEEL_DELTA);
    u->drawerScroll=value<0?0:value>u->drawerMax?u->drawerMax:value;
    a->hot=-1;gui_redraw(a);return true;
}
bool rc_key(App *a,WPARAM key,bool ctrl)
{
    if(a->dialog)return false;
    if(a->hub.drawer){
        if(key==VK_ESCAPE){rc_close(a);return true;}
        if(key==VK_NEXT||key==VK_PRIOR)return rc_wheel(a,(key==VK_NEXT?-1:1)*6*WHEEL_DELTA);
        if(key==VK_HOME||key==VK_END){a->hub.drawerScroll=key==VK_HOME?0:a->hub.drawerMax;gui_redraw(a);return true;}
        if(ctrl)return true;
        return false;
    }
    
    if(ctrl&&key=='F'&&a->page==1&&a->hub.editShown&&!a->product->panel){begin_edit(a);return true;}
    return false;
}
void rc_release(App *a)
{
    a->hub.editing=false;
    if(a->hub.edit&&IsWindow(a->hub.edit))DestroyWindow(a->hub.edit);
    a->hub.drawer=RC_OFF;
    for(int i=0;i<26;i++)rc_top_clear(a,i);
    rc_free_ring(a);rc_free_results(a);
}
bool rc_dispatch(App *a,int id)
{
    RcUi *u=&a->hub;RcView *v=&u->view;
    if(id<RC_DRIVES||id>=RC_END){
        if(u->drawer&&(id==SOLID_LIGHT||id==SOLID_DARK||id==THEME+1||id==THEME+2))return false;
        if(u->drawer)rc_close(a);
        if(id>=CU_START&&id<=CU_UNIFIED&&a->page==4)v->tools=true;
        if(id==NAV+7)rc_probe_pack(a);
        if(id>=NAV&&id<=NAV+7){
            if(id==NAV&&v->overview==2)v->overview=0;
            if(id==NAV+4)v->tools=false;
        }
        return false;
    }
    if(id>=RC_RUN)return rc_slice_action(a,id);
    if(id==RC_CLOSE){rc_close(a);return true;}
    if(id==RC_RESUME){
        if(sm_same(a)&&a->sem->display.ledger.count){
            v->files=2;v->offset=0;v->term[0]=0;v->category=0;v->map=false;
            gui_dispatch(a,NAV+1);
        }
        return true;
    }
    if(id==RC_QUICK)rc_probe_pack(a);
    if(id==RC_QUICK){popup(a,RC_OPTIONS);return true;}
    if(id==RC_AUTO||id==RC_CPU){
        bool old=a->prefs.cpuOnly;a->prefs.cpuOnly=id==RC_CPU;
        if(!gui_persist(a))a->prefs.cpuOnly=old;
        gui_redraw(a);return true;
    }
    if(id==RC_WHY){u->why=!u->why;gui_redraw(a);return true;}
    if(id==RC_ADVANCED){rc_close(a);a->settingsTab=0;gui_dispatch(a,NAV+7);return true;}
    if(id==RC_CONTENTS){
        if(u->drawer==RC_CARD){uint32_t key=u->card;rc_close(a);sm_show_card(a,key);}
        else if(u->drawer==RC_RANK_CARD){
            RcFolder f=u->folder;rc_close(a);
            if(!rc_jump(a,&f))gui_prompt(a,f.slot,f.path);
        }
        return true;
    }
    if(id==RC_FOCUS&&u->drawer==RC_CARD){
        uint32_t k=u->card;
        if(sm_same(a)&&k<a->sem->display.ledger.count){
            const RcCard *r=&a->sem->display.ledger.cards[k];
            if(r->shown){uint32_t index=(uint32_t)r->parts[0].index;rc_close(a);sm_details(a,index);}
        }
        return true;
    }
    if(id==RC_LAUNCH){
        rc_close(a);v->files=0;gui_dispatch(a,NAV+1);
        if(!ex_busy(a))gui_dispatch(a,EX_SCOPE);
        return true;
    }
    if(id==RC_SEARCH){begin_edit(a);return true;}
    if(id>=RC_LEGEND&&id<RC_LEGEND+26){
        if(a->present[id-RC_LEGEND]){u->focusDisk=id-RC_LEGEND;popup(a,RC_VOLUME);}
        return true;
    }
    if(id>=RC_ROW&&id<RC_ROW+RC_PAGE){
        unsigned j=(unsigned)(id-RC_ROW);
        if(j<u->visibleCount&&sm_same(a)&&u->visible[j]<a->sem->display.ledger.count){
            u->card=u->visible[j];popup(a,RC_CARD);
        }
        return true;
    }
    if(id>=RC_RANK&&id<RC_RANK+RC_RANKED){
        if(rc_choose_rank(a,id-RC_RANK))popup(a,RC_RANK_CARD);
        return true;
    }
    if(id>=RC_DRIVE&&id<=RC_DRIVE+26){
        int k=id-RC_DRIVE;
        if(!k||a->present[k-1])v->drive=k;
        if(u->drawer)rc_close(a);
    }else if(id==RC_DRIVES||id==RC_FOLDERS||id==RC_MORE){
        if(u->drawer==RC_VOLUME)v->drive=u->focusDisk+1;
        if(u->drawer)rc_close(a);
        v->overview=id-RC_DRIVES;
    }else if(id==RC_FOLDER_METRIC)v->logical=!v->logical;
    else if(id==RC_GROUPS||id==RC_TREE){
        v->files=id==RC_TREE?1:2;
        if(a->page!=1){gui_dispatch(a,NAV+1);return true;}
        ex_query(a);
    }else if(id==RC_TOOLS||id==RC_RECOMMEND)v->tools=id==RC_TOOLS;
    else if(id==RC_MAP||id==RC_LIST||id==RC_MATCHED)v->map=id==RC_MAP;
    else if(id==RC_PREV){if(v->offset>=RC_PAGE)v->offset-=RC_PAGE;}
    else if(id==RC_NEXT){if(v->offset<=SIZE_MAX-RC_PAGE)v->offset+=RC_PAGE;}
    else if(id==RC_SORT_SIZE||id==RC_SORT_NAME){
        int dir=id==RC_SORT_NAME?1:0;v->sort=v->sort==dir?dir+2:dir;v->offset=0;
    }else if(id>=RC_FILTER&&id<RC_FILTER+RC_KIND_COUNT){v->category=id-RC_FILTER;v->offset=0;}
    else if(id==RC_CLEAR){end_edit(a);v->term[0]=0;v->offset=0;}
    a->hot=a->pressed=-1;a->scroll=0;gui_redraw(a);return true;
}
