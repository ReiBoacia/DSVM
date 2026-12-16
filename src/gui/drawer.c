#include "hub.h"
#include <string.h>
#include <math.h>

static RcLast observed(const DsvmSemantic *o,DWORD error,uint64_t elapsed)
{
    RcLast value={0};
    value.seen=true;value.problem=o->lrm_fallback;value.backend=o->lrm_backend;
    value.adapter=o->lrm_device.adapter!=0;value.layers=o->lrm_cuda_info.layers;value.total=o->lrm_device.total_layers;
    value.calls=o->lrm_calls;value.gpu=o->lrm_gpu_calls;value.cpu=o->lrm_cpu_calls;
    value.attempts=o->lrm_attempts;value.ms=elapsed;
    value.error=error?error:o->lrm_error;
    value.limited=o->lrm_limited;value.candidates=o->lrm_candidates;
    if(memchr(o->lrm_device.device,0,sizeof(o->lrm_device.device)))
        MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,o->lrm_device.device,-1,value.device,100);
    for(int k=0;value.device[k];k++)if(value.device[k]<32)value.device[k]=L' ';
    return value;
}
void rc_last(App *a,const SemPanel *p)
{
    a->hub.last=observed(&p->incoming.result,p->error,p->incoming.total_ms);
}
void rc_result_status(const App *a,const DsvmSemantic *o,wchar_t *out,size_t cap)
{
    RcLast value=observed(o,o->error,o->elapsed_ms);
    rc_status(a,&value,out,cap);
}
static int wrap(Canvas *c,int x,int y,int w,const wchar_t *text,COLORREF ink)
{
    if(!text||!*text)return y;
    App *a=c->a;HDC dc=c->dc;
    RECT r={gui_scale(a,x),gui_scale(a,y+c->yoff),gui_scale(a,x+w),0};
    SelectObject(dc,a->fonts[F_BODY]);SetTextColor(dc,ink);
    UINT flags=DT_WORDBREAK|DT_NOPREFIX|DT_EDITCONTROL;
    RECT area=r;int h=DrawTextW(dc,text,-1,&area,flags|DT_CALCRECT);
    if(h<1)return y;
    r.bottom=r.top+h+1;DrawTextW(dc,text,-1,&r,flags|DT_END_ELLIPSIS);
    return y+MulDiv(h,96,(int)a->dpi)+7;
}
void rc_status(const App *a,const RcLast *s,wchar_t *out,size_t cap)
{
    bool zh=*RW("中","en")==L'中';
    if(!s->seen)gui_copy(out,RW("尚未运行深度分析。","No deep analysis yet."),cap);
    else if(s->error==ERROR_CANCELLED)gui_copy(out,RW("上次分析已停止。","The last analysis was stopped."),cap);
    else if(s->error==ERROR_FILE_NOT_FOUND||s->error==ERROR_PATH_NOT_FOUND)
        gui_copy(out,RW("缺少深度模型或组件，仍可使用智能分析。","Deep model or component missing. Smart analysis is still available."),cap);
    else if(s->error)swprintf(out,cap,RW("上次深度分析未完成，错误 %lu。","Deep analysis was incomplete. Error %lu."),(unsigned long)s->error);
    else if(!s->calls&&s->limited)gui_copy(out,RW("本次时间不足，已保留智能分析结果。","Out of time. Smart results were kept."),cap);
    else if(!s->calls&&!s->candidates)gui_copy(out,RW("本次没有需要深查的文件，未调用深度模型。","No files needed deeper review. The model stayed idle."),cap);
    else if(!s->calls)gui_copy(out,RW("上次没有调用深度模型。","The last run did not call the deep model."),cap);
    else if(s->gpu&&s->cpu)swprintf(out,cap,RW("%ls，已改用处理器完成。","%ls. The CPU finished the analysis."),sem_gpu_issue(s->problem,zh));
    else if(s->gpu&&s->backend==SEM_DEVICE_CUDA&&s->total&&s->layers==s->total&&s->adapter)
        swprintf(out,cap,RW("已用显卡加速  ·  %ls","Accelerated with  ·  %ls"),*s->device?s->device:L"NVIDIA CUDA");
    else if(s->cpu&&s->problem)swprintf(out,cap,RW("%ls，已用处理器完成。","%ls. Completed on the CPU."),sem_gpu_issue(s->problem,zh));
    else if(s->cpu)gui_copy(out,RW("上次使用处理器完成。","The last run used the CPU."),cap);
    else gui_copy(out,RW("无法确认本次推理设备。","Device not confirmed."),cap);
}
int rc_acceleration(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;
    const RcLast *s=&a->hub.last;
    wchar_t line[320];
    label(c,x,y,w,30,RW("深度分析","Deep analysis"),F_SUBTITLE,t->ink,0);y+=38;
    y=wrap(c,x,y,w,RW("运行前检查显卡和可用显存。不能加速时自动改用处理器。",
        "Checks the graphics card and free video memory first. Uses the CPU if acceleration is unavailable."),t->muted)+7;
    const int ids[]={RC_AUTO,RC_CPU};
    const wchar_t *names[]={RW("自动加速（推荐）","Auto (recommended)"),RW("仅使用处理器","CPU only")};
    y=rc_tabs(c,x,y,w>525?525:w,2,ids,names,a->prefs.cpuOnly?1:0)+9;
    label(c,x,y,w,22,RW("上次深度分析","Last deep analysis"),F_SMALL,t->muted,0);y+=29;
    if(!s->seen&&a->hub.packChecked&&!a->hub.hasPack)
        gui_copy(line,RW("缺少深度模型或组件，仍可使用智能分析。","Deep model or component missing. Smart analysis is still available."),320);
    else rc_status(a,s,line,320);
    COLORREF col=rc_color(t,s->error?3:s->gpu&&!s->cpu?1:0);
    box(c,x,y+4,10,10,5,col,col);
    y=wrap(c,x+19,y,w-22,line,t->ink);
    if(s->seen&&(s->calls||s->attempts)){
        if(s->gpu&&s->layers)swprintf(line,320,RW("显卡 %llu 次  ·  处理器 %llu 次  ·  %u / %u 层",
            "%llu GPU calls  ·  %llu CPU calls  ·  %u / %u layers"),s->gpu,s->cpu,s->layers,s->total);
        else swprintf(line,320,RW("显卡 %llu 次  ·  处理器 %llu 次","%llu GPU calls  ·  %llu CPU calls"),s->gpu,s->cpu);
        label(c,x+19,y,w-22,25,line,F_SMALL,t->muted,0);y+=28;
    }
    if(sm_busy(a))y=wrap(c,x,y+5,w,RW("新的选择将在下次分析生效。","Changes take effect on the next run."),t->muted);
    return y+10;
}
static int quick(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;
    label(c,x,y,w,32,RW("外观","Appearance"),F_SUBTITLE,t->ink,0);y+=41;
    int ids[]={THEME+1,THEME+2,SOLID_LIGHT,SOLID_DARK};
    const wchar_t *titles[]={RW("云母浅色","Mica Alt light"),RW("云母深色","Mica Alt dark"),RW("标准浅色","Light"),RW("标准深色","Dark")};
    int step=(w+8)/2;
    int selected=(a->prefs.standard?2:0)+(t->dark?1:0);
    for(int i=0;i<4;i++)button(c,ids[i],x+i%2*step,y+(i/2)*44,step-8,36,titles[i],selected==i?2:0,true);
    y+=93;
    label(c,x,y,w,22,t->mica?RW("当前已启用原生 Mica Alt","Native Mica Alt is active"):
        a->prefs.standard?RW("当前使用标准背景","Using a solid background"):RW("系统当前使用标准背景","Windows is using a solid background"),F_SMALL,t->muted,0);
    box(c,x,y+39,w,1,0,t->line,t->line);y+=60;
    y=rc_acceleration(c,x,y,w);
    box(c,x,y+9,w,1,0,t->line,t->line);y+=36;
    button(c,RC_ADVANCED,x,y,w,37,RW("更多设置与帮助  ›","All settings and help  ›"),0,true);
    label(c,x,y+46,w,24,RW("语言、显示单位、扫描、自动化和隐私","Language, units, scanning, automation and privacy"),F_SMALL,t->muted,0);
    return y+83;
}
static void metric(Canvas *c,int x,int y,int w,const wchar_t *key,const wchar_t *val)
{
    label(c,x,y,w,21,key,F_SMALL,c->a->theme.muted,0);
    label(c,x,y+21,w,31,val,F_SUBTITLE,c->a->theme.ink,0);
}
int rc_disk_detail(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;
    int k=a->hub.focusDisk;
    if(k<0||k>=26||!a->present[k])return y;
    const DsvmVolume *v=a->volumes+k;const DiskSet *set=a->hardware+k;
    wchar_t line[512],val[66];
    swprintf(line,512,L"%lc:   %ls",L'A'+k,v->label);
    label(c,x,y,w,40,line,F_TITLE,t->ink,0);y+=44;
    if(*v->filesystem){label(c,x,y,w,22,v->filesystem,F_SMALL,t->muted,0);y+=27;}
    if(v->volume_space_known&&v->total&&v->used<=v->total){
        rc_track(c,x,y+5,w,9,ratio_of(v->used,v->total),rc_color(t,0));y+=28;
        const wchar_t *names[]={RW("分区容量","Capacity"),RW("已用","Used"),RW("可用","Free")};
        uint64_t values[]={v->total,v->used,v->free};
        for(int i=0;i<3;i++){size_text(a,values[i],val,66);metric(c,x+w*i/3,y,w/3-5,names[i],val);}
        y+=68;
    }else y=wrap(c,x,y,w,RW("无法读取此卷的容量。","The volume capacity is unavailable."),t->muted);
    box(c,x,y,w,1,0,t->line,t->line);y+=17;
    label(c,x,y,w,29,RW("物理硬盘","Physical disks"),F_SUBTITLE,t->ink,0);y+=36;
    if(!set->count)y=wrap(c,x,y,w,RW("系统未提供设备信息，不猜测硬盘类型或型号。","Windows did not report the device type and model."),t->muted);
    for(size_t j=0;j<set->count;j++){
        const DiskInfo *d=set->items+j;
        rc_hardware(a,d,line,512);y=wrap(c,x,y,w,line,t->ink);
        size_t pos=0;line[0]=0;
        for(int l=0;l<26;l++)if(a->present[l])for(size_t i=0;i<a->hardware[l].count;i++){
            if(a->hardware[l].items[i].number!=d->number)continue;
            if(pos+6<512){swprintf(line+pos,512-pos,L"%lc:   ",L'A'+l);pos+=5;}
            break;
        }
        if(pos){label(c,x,y,w,24,line,F_SMALL,t->muted,0);y+=28;}
        y+=8;
    }
    if(set->count)y=wrap(c,x,y,w,RW("编号相同的分区共用硬盘。硬盘类型根据系统提供的信息判断，转接器可能影响结果。",
        "Matching numbers indicate a shared disk. Media is estimated from seek behaviour. Bridges can hide the underlying device."),t->muted);
    y+=16;
    button(c,RC_FOLDERS,x,y,w,36,RW("查看这个盘占用最多的文件夹","Largest folders on this drive"),0,true);y+=44;
    bool can=v->accessible&&*v->guid&&!a->job.thread&&!ex_busy(a)&&!a->scanGate;
    button(c,FOLDER+k,x,y,w/2-4,36,RW("选择文件夹","Choose folder"),0,can);
    button(c,DETAILS+k,x+w/2+4,y,w/2-4,36,RW("全部详情","Full details"),0,true);y+=45;
    button(c,SCAN+k,x,y,w,36,RW("扫描这个盘","Scan this drive"),1,can);
    return y+54;
}
int rc_rank_detail(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;RcFolder *f=&a->hub.folder;const SYSTEMTIME *at=&a->hub.at;
    wchar_t text[360],val[64],pct[32];
    if(!f->path||f->slot<0||f->slot>=26)return y;
    label(c,x,y,w,33,ex_leaf(f->path),F_SUBTITLE,t->ink,0);y+=38;
    label(c,x,y,w,24,f->path,F_SMALL,t->muted,DT_PATH_ELLIPSIS);y+=43;
    size_text(a,f->bytes,val,64);
    swprintf(text,360,L"%ls%ls",f->unknown?L"≥ ":L"",val);
    metric(c,x,y,w/2-6,RW("已核实占用","Known allocation"),text);
    size_text(a,f->logical,val,64);
    metric(c,x+w/2,y,w-w/2,RW("文件大小","File size"),val);y+=69;
    DsvmVolume *v=a->volumes+f->slot;
    rc_percent(f->bytes,v->volume_space_known?v->total:0,pct,32);
    swprintf(text,360,RW("占所在分区 %ls    ·    %llu 个文件","%ls of volume    ·    %llu files"),pct,f->files);
    label(c,x,y,w,28,text,F_BODY,t->ink,0);y+=32;
    if(v->volume_space_known&&v->total)rc_track(c,x,y,w,8,ratio_of(f->bytes,v->total),rc_color(t,0));
    y+=26;
    if(f->unknown){
        swprintf(text,360,RW("另有 %llu 个文件无法确认实际占用，显示值为下限。","Allocation missing for %llu files. The value is a lower bound."),f->unknown);
        y=wrap(c,x,y,w,text,t->muted);
    }
    swprintf(text,360,RW("扫描时间  %04u-%02u-%02u  %02u:%02u","Scanned  %04u-%02u-%02u  %02u:%02u"),at->wYear,at->wMonth,at->wDay,at->wHour,at->wMinute);
    label(c,x,y,w,24,text,F_SMALL,t->muted,0);y+=39;
    Inventory *s=&a->browser->cache;
    bool available=s->scope&&!s->stale&&f->index<s->data.dir_count&&
        !_wcsicmp(ex_path(s->data.dirs[f->index].directory.path),f->path);
    if(!available)y=wrap(c,x,y,w,RW("当前只保留这份摘要。可重新扫描此文件夹。","Only this summary is available. Rescan to browse its files."),t->muted)+8;
    button(c,RC_CONTENTS,x,y,w,36,available?RW("浏览文件夹","Browse folder"):RW("重新扫描此文件夹…","Rescan folder…"),1,!a->job.thread&&!ex_busy(a));
    return y+54;
}
int rc_group_detail(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;bool zh=*RW("中","en")==L'中';
    if(!sm_same(a)||a->hub.card>=a->sem->display.ledger.count){
        label(c,x,y,w,28,RW("文件清单已更改，请返回。","Inventory changed. Return to the list."),F_BODY,t->muted,0);
        return y+58;
    }
    const SmSet *s=&a->sem->display;const RcCard *r=s->ledger.cards+a->hub.card;
    wchar_t name[158],line[480],val[72],pct[32];
    rc_card_label(a,s,r,name,158,line,480);
    label(c,x,y,w,35,name,F_SUBTITLE,t->ink,0);y+=36;
    label(c,x,y,w,23,line,F_SMALL,t->muted,0);y+=38;
    size_text(a,r->bytes,val,72);
    metric(c,x,y,w/2-4,RW("文件大小","File size"),val);
    size_text(a,r->charged,val,72);swprintf(line,480,L"%ls%ls",r->uncertain?L"≥ ":L"",val);
    metric(c,x+w/2,y,w/2,RW("已核实占用","Known allocation"),line);y+=63;
    uint64_t capacity=0;
    if(r->disk>=0&&r->shown){
        const DsvmVolume *v=ex_volume(&a->browser->cache,s->inventory.entries[r->parts[0].index].file.path);
        if(v)capacity=v->total;
    }
    rc_percent(r->bytes,rc_denominator(a),pct,32);
    rc_percent(r->bytes,capacity,val,72);
    swprintf(line,480,RW("文件大小占分类 %ls    ·    占所在分区 %ls","File size    ·    %ls of category    ·    %ls of volume"),pct,val);
    label(c,x,y,w,25,line,F_BODY,t->ink,0);y+=28;
    swprintf(line,480,RW("用途已核实  %llu / %llu    ·    仍需核对 %llu","Purpose verified  %llu / %llu    ·    To check %llu"),r->known,r->files,r->files-r->known);
    label(c,x,y,w,25,line,F_BODY,t->muted,0);y+=39;
    label(c,x,y,w,30,RW("最大的文件","Largest files"),F_SUBTITLE,t->ink,0);y+=38;
    uint64_t sum=0;
    int left=0;
    for(int i=0;i<=r->shown;i++){
        bool rest=i==r->shown;
        if(rest&&r->files<=(unsigned)r->shown)break;
        uint64_t bytes=rest?r->bytes-sum:r->parts[i].bytes;
        sum+=bytes;
        int end=(int)(w*ratio_of(sum,r->bytes)+.5);
        const wchar_t *title=rest?RW("其余内容","Other files"):s->inventory.entries[r->parts[i].index].file.name;
        COLORREF color=rest?t->muted:rc_color(t,i);
        if(end>left)box(c,x+left,y,end-left,11,0,color,color);
        int row=y+22+i*27;
        box(c,x,row+8,9,9,5,color,color);
        label(c,x+18,row,w-124,24,title,F_BODY,t->ink,0);
        size_text(a,bytes,val,72);label(c,x+w-106,row,106,24,val,F_SMALL,t->muted,DT_RIGHT);
        left=end;
    }
    y+=34+(r->shown+(r->files>(uint64_t)r->shown?1:0))*27;
    button(c,RC_WHY,x,y,w,33,a->hub.why?RW("收起判断依据  ⌃","Hide evidence  ⌃"):RW("为什么这样判断？  ⌄","Why this result?  ⌄"),0,true);y+=45;
    if(a->hub.why){
        swprintf(line,480,RW("逐文件核对后，%llu 个文件有明确的软件归属，%llu 个文件存在证据冲突。","Checked individually. %llu have verified membership and %llu have conflicting evidence."),r->confirmed,r->conflicts);
        y=wrap(c,x,y,w,line,t->muted);
        if(r->scope)y=wrap(c,x,y,w,RW("分组依据是安装位置。放在这里的其他文件可能与该软件无关。",
            "This group describes an installation location. Some files here can belong to something else."),t->muted);
        if(r->shown){
            const SemFile *f=s->result.rows+r->parts[0].index;
            label(c,x,y,w,27,RW("以最大的文件为例","Largest file example"),F_BODY,t->ink,0);y+=28;
            sem_description(&s->result,f,zh,line,480);
            y=wrap(c,x,y,w,line,t->muted);
            if(sem_known(f->facts[SL_USE]))y=wrap(c,x,y,w,sem_field_basis(f,SEM_ROLE_FIELD,zh),t->muted);
            else y=wrap(c,x,y,w,sem_need(f,zh),t->muted);
            rc_link(c,RC_FOCUS,x,y,w,30,RW("查看这个文件的证据  ›","View file evidence  ›"),false);y+=41;
        }
    }
    button(c,RC_CONTENTS,x,y,w,38,RW("查看组内文件","Browse files in this group"),1,!sm_busy(a));
    return y+59;
}
int rc_drawer_left(const App *a)
{
    int width=a->width/3+92;if(width<409)width=409;if(width>538)width=538;
    return a->width-width>0?a->width-width:0;
}
static void shade(Canvas *c,int left)
{
    /* No screen capture. Constant-alpha source on this app's paint buffer. */
    App *a=c->a;
    if(a->theme.contrast||left<=0)return;
    HDC dc=CreateCompatibleDC(c->dc);if(!dc)return;
    HBITMAP bit=CreateCompatibleBitmap(c->dc,1,1);
    if(bit){
        HGDIOBJ old=SelectObject(dc,bit);
        SetPixelV(dc,0,0,RGB(10,18,29));
        BLENDFUNCTION blend={AC_SRC_OVER,0,(BYTE)(a->theme.dark?92:50),0};
        AlphaBlend(c->dc,0,0,gui_scale(a,left),gui_scale(a,a->height),dc,0,0,1,1,blend);
        SelectObject(dc,old);DeleteObject(bit);
    }
    DeleteDC(dc);
}
void rc_overlay(Canvas *c)
{
    App *a=c->a;RcUi *u=&a->hub;Theme *t=&a->theme;
    if(!u->drawer||a->dialog)return;
    int left=rc_drawer_left(a),x=left+24,w=a->width-x-25,top=73;
    if(c->record){a->hitCount=0;a->product->hint[0]=0;}
    c->yoff=0;
    shade(c,left);
    box(c,left-1,0,a->width-left+2,a->height+1,0,t->surface,t->line);
    int saved=SaveDC(c->dc);
    IntersectClipRect(c->dc,gui_scale(a,left),gui_scale(a,top),gui_scale(a,a->width),gui_scale(a,a->height));
    c->yoff=-u->drawerScroll;
    int y=top+11;
    if(u->drawer==RC_OPTIONS)y=quick(c,x,y,w);
    else if(u->drawer==RC_VOLUME)y=rc_disk_detail(c,x,y,w);
    else if(u->drawer==RC_RANK_CARD)y=rc_rank_detail(c,x,y,w);
    else y=rc_group_detail(c,x,y,w);
    RestoreDC(c->dc,saved);c->yoff=0;
    u->drawerMax=y>a->height?y-a->height:0;
    if(u->drawerScroll>u->drawerMax&&c->record)PostMessageW(a->hwnd,WM_APP+95,0,0);
    if(u->drawerMax){
        int track=a->height-top-8,h=MulDiv(track,track,y-top);if(h<24)h=24;
        int offset=MulDiv(u->drawerScroll,track-h,u->drawerMax);
        box(c,a->width-7,top+offset,4,h,2,t->muted,t->muted);
    }
    label(c,x,15,w-60,39,u->drawer==RC_OPTIONS?RW("设置","Settings"):u->drawer==RC_VOLUME?
        RW("磁盘信息","Drive details"):u->drawer==RC_RANK_CARD?RW("文件夹详情","Folder details"):RW("占用详情","Space details"),F_SUBTITLE,t->ink,0);
    box(c,x,top-3,w,1,0,t->line,t->line);
    button(c,RC_CLOSE,x+w-37,18,37,33,L"×",0,true);
}
