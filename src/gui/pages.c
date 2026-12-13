#include "product.h"
#define W(zh,en) ex_word(a,L##zh,L##en)
#include "automation_ui.h"
#include "cleanup_ui.h"
#include <math.h>
static const wchar_t glyphs[]={0xe7f1,0xe8b7,0xe9f9,0xe8c8,0xea99,0xe9ec,0xe81c,0xe713};
static TextId phase(DsvmPhase p)
{
    switch (p) {
        case DSVM_DONE:return T_complete;case DSVM_INCOMPLETE:return T_partial;
        case DSVM_STOPPED:return T_cancelled;case DSVM_ERROR:return T_failed;
        case DSVM_CLASSIFYING:return T_classifying;default:return T_running;
    }
}
static TextId drive_type(UINT t)
{
    switch(t) {case DRIVE_FIXED:return T_fixed;case DRIVE_REMOVABLE:return T_removable;
        case DRIVE_CDROM:return T_optical;case DRIVE_RAMDISK:return T_ram;default:return T_drive;}
}
static void value(Canvas *c,int x,int y,int w,TextId key,const wchar_t *v)
{
    label(c,x,y,w,18,tr(c->a,key),F_SMALL,c->a->theme.muted,0);
    label(c,x,y+18,w,26,v,F_SUBTITLE,c->a->theme.ink,0);
}
static void count_text(uint64_t n,wchar_t *buf) {swprintf(buf,48,L"%llu",(unsigned long long)n);}
static void amount(const App *a,bool known,uint64_t n,wchar_t *buf)
{
    if (known) size_text(a,n,buf,64);else swprintf(buf,64,L"%ls",tr(a,T_unknown));
}
static void sidebar(Canvas *c,int width)
{
    App *a=c->a;Theme *t=&a->theme;bool wide=width>80;
    pr_icon(c,16,11,36);
    if(wide)label(c,61,10,width-64,38,L"DSVM",F_SUBTITLE,t->ink,0);
    pr_summary(c,width);
    int step=(a->height-132)/8;if(step>48)step=48;
    int row=step<40?step-2:38;
    for (int i=0;i<8;i++) {
        int y=i==7?a->height-8-row:103+i*step+(i>3?14:0),id=NAV+i;
        bool active=a->page==i;
        if (active || a->hot==id || a->focus==id) box(c,9,y,width-18,row,7,active?t->selected:t->raised,a->focus==id?t->ink:active?t->selected:t->raised);
        if (active) box(c,10,y+row/2-9,4,18,2,t->accent,t->accent);
        if (i==5) {
            POINT points[4];const int coords[][2]={{24,25},{30,18},{35,21},{43,12}};
            for (int j=0;j<4;j++) points[j]=(POINT){gui_scale(a,coords[j][0]),gui_scale(a,y+coords[j][1])};
            SetDCPenColor(c->dc,t->ink);Polyline(c->dc,points,4);
        } else {
            wchar_t g[]={glyphs[i],0};label(c,18,y,32,row,g,F_ICON,t->ink,DT_CENTER);
        }
        if (wide) label(c,57,y,width-64,row,tr(a,(TextId)(T_overview+i)),F_BODY,t->ink,0);
        hit(c,id,9,y,width-18,row,true);
    }
    box(c,16,103+4*step+4,width-32,1,0,t->line,t->line);
    box(c,width-1,16,1,a->height-32,0,t->line,t->line);
}
static void distribution(Canvas *c,int x,int y,int w,const DsvmCategory *items,size_t n)
{
    double total=0;for(size_t i=0;i<n;i++)total+=(double)items[i].logical;
    int edge=0;double consumed=0;
    box(c,x,y,w,13,4,c->a->theme.raised,c->a->theme.raised);
    if(!total)return;
    for(size_t i=0;i<n;i++){
        consumed+=(double)items[i].logical;
        int end=(int)(consumed/total*w+.5);
        COLORREF color=semantic(&c->a->theme,items[i].name);
        if(end>edge)box(c,x+edge,y,end-edge,13,0,color,c->a->theme.contrast?c->a->theme.surface:color);
        edge=end;
    }
}
static const wchar_t *medium(App *a,const DiskInfo *d)
{
    switch(d->medium){
        case DISK_SOLID:return L"SSD";
        case DISK_ROTATING:return L"HDD";
        case DISK_VIRTUAL:return W("虚拟磁盘","Virtual disk");
        default:return W("介质未知","Unknown medium");
    }
}
static void hardware_line(App *a,const DiskInfo *d,wchar_t *out,size_t cap)
{
    const wchar_t *bus=disk_bus(d->bus);
    swprintf(out,cap,L"%ls %ls   ·   %ls",bus?bus:W("总线未知","Unknown bus"),medium(a,d),
        *d->model?d->model:W("型号未知","Unknown model"));
}
static bool has_chart(const App *a,int k)
{
    const Summary *s=a->results+k;
    return s->scope && (s->phase==DSVM_DONE || s->phase==DSVM_INCOMPLETE) && (s->formats||s->usages);
}
static double estimate(const Snapshot *s,wchar_t *labelText)
{
    double pct=ratio_of(s->counts.logical,s->reference)*100.0;
    if(pct>99)pct=99;
    if(pct>0 && pct<0.01)swprintf(labelText,32,L"< 0.01%%");
    else swprintf(labelText,32,L"%.2f%%",pct);
    return pct/100.;
}
bool card_amounts(const DsvmVolume *v,const Summary *s,uint64_t *other)
{
    *other=v->used;
    if(!v->volume_space_known || !v->total || v->used>v->total || v->total-v->used<v->free ||
       !s->scope || _wcsicmp(ex_path(s->scope),v->root) ||
       (s->phase!=DSVM_DONE && s->phase!=DSVM_INCOMPLETE) || s->allocated>v->used)return false;
    uint64_t u=0,f=0;
    for(size_t i=0;i<s->usages;i++){if(s->usage[i].charged>s->allocated-u)return false;u+=s->usage[i].charged;}
    for(size_t i=0;i<s->formats;i++){if(s->format[i].charged>s->allocated-f)return false;f+=s->format[i].charged;}
    if(u!=s->allocated || f!=s->allocated)return false;
    *other-=s->allocated;return true;
}
static void capacity(Canvas *c,int x,int y,int w,const DsvmVolume *v,const DsvmCategory *list,size_t n)
{
    Theme *t=&c->a->theme;
    COLORREF neutral=t->contrast?t->ink:t->dark?RGB(135,148,166):RGB(118,134,157);
    box(c,x,y,w,12,4,t->raised,t->line);
    if(!v->volume_space_known || !v->total)return;
    int used=(int)(w*ratio_of(v->used,v->total)+.5);
    if(!n && !t->contrast)neutral=t->dark?RGB(83,162,226):RGB(38,111,195);
    if(used>0)box(c,x,y,used,12,0,neutral,neutral);
    if(v->used<v->total && v->total-v->used>v->free){
        int stop=(int)(w*ratio_of(v->total-v->free,v->total)+.5);
        if(stop>used)box(c,x+used,y,stop-used,12,0,t->muted,t->muted);
    }
    int edge=0;uint64_t total=0;
    for(size_t i=0;i<n;i++){
        total+=list[i].charged;int end=(int)(w*ratio_of(total,v->total)+.5);
        COLORREF color=semantic(t,list[i].name);
        if(end>edge)box(c,x+edge,y,end-edge,12,0,color,color);
        edge=end;
    }
}
static void volume_card(Canvas *c,int k,int x,int y,int w,int h)
{
    App *a=c->a;Theme *t=&a->theme;DsvmVolume *v=a->volumes+k;Summary *s=a->results+k;
    bool busy=a->job.thread && a->job.slot==k,ready=v->accessible&&!a->job.thread&&!ex_busy(a)&&!recent_busy(a);
    DiskSet *set=a->hardware+k;
    wchar_t buf[660],num[64],total[64],space[64],hw[320];
    box(c,x,y,w,h,12,t->surface,t->line);
    x+=18;w-=36;
    box(c,x,y+16,38,38,10,t->selected,t->selected);
    label(c,x,y+16,38,38,L"\xeda2",F_ICON,t->ink,DT_CENTER);
    swprintf(buf,660,L"%ls  (%lc:)",*v->label?v->label:tr(a,T_volume),v->root[0]);
    label(c,x+50,y+11,w-139,28,buf,F_SUBTITLE,t->ink,0);
    label(c,x+w-86,y+13,86,24,*v->filesystem?v->filesystem:tr(a,T_unknown),F_SMALL,t->muted,DT_RIGHT);
    if(set->count)hardware_line(a,set->items,hw,320);
    else swprintf(hw,320,L"%ls   ·   %ls",tr(a,drive_type(v->type)),W("硬件信息不可用","Hardware unavailable"));
    if(set->count>1)swprintf(buf,660,W("%zu 台设备   ·   %ls","%zu devices   ·   %ls"),set->count,hw);
    else swprintf(buf,660,L"%ls",hw);
    label(c,x+50,y+37,w-50,20,buf,F_SMALL,t->muted,0);
    amount(a,v->volume_space_known,v->used,num);amount(a,v->volume_space_known,v->total,total);
    amount(a,v->volume_space_known || v->caller_space_known,v->free,space);
    bool known=v->volume_space_known && v->total;
    double fraction=ratio_of(v->used,v->total);
    swprintf(buf,660,W("已用 %ls  /  %ls","%ls used of %ls"),num,total);
    label(c,x,y+68,w-80,24,buf,F_BODY,t->ink,0);
    if(known)swprintf(buf,660,L"%.1f%%",fraction*100);
    else swprintf(buf,660,L"—");
    label(c,x+w-78,y+65,78,28,buf,F_SUBTITLE,t->ink,DT_RIGHT);
    bool chart=has_chart(a,k) && !busy,fmt=a->view!=0;
    const DsvmCategory *items=fmt?s->format:s->usage;size_t n=fmt?s->formats:s->usages;
    uint64_t other=v->used;
    bool physical=chart && card_amounts(v,s,&other);
    capacity(c,x,y+101,w,v,items,physical?n:0);
    swprintf(buf,660,W("剩余 %ls","%ls free"),space);
    label(c,x,y+118,w/2,21,buf,F_SMALL,t->muted,0);
    if(!chart){
        int pc=busy?scan_percent(&a->display,true):-1;
        const wchar_t *state=tr(a,!v->accessible?T_unavailable:busy?T_running:s->scope?phase(s->phase):T_unscanned);
        if(busy){
            wchar_t pct[32]=L"";
            if(pc>=0)estimate(&a->display,pct);
            swprintf(buf,660,L"%ls %llu %ls  %ls%ls",state,(unsigned long long)a->display.counts.files,
                tr(a,T_files),pc>=0?L"≈ ":L"",pct);
        }else swprintf(buf,660,L"%ls",state);
        label(c,x+w/3,y+118,w-w/3,21,buf,F_SMALL,t->muted,DT_RIGHT);
    }else{
        if(physical){
            size_text(a,other,num,64);
            swprintf(buf,660,W("未归类已用 %ls","Other used %ls"),num);
        }else swprintf(buf,660,W("已用空间 · 分类另计","Used · separate breakdown"));
        label(c,x+w/3,y+118,w-w/3,21,buf,F_SMALL,t->muted,DT_RIGHT);
        button(c,CARD_USAGE+k,x,y+147,66,27,W("用途","Usage"),fmt?0:2,true);
        button(c,CARD_FORMAT+k,x+70,y+147,66,27,W("格式","Format"),fmt?2:0,true);
        label(c,x+141,y+147,w-141,27,physical?W("已知实际占用","Known usage"):W("范围内文件大小","File sizes in scope"),F_SMALL,t->muted,DT_RIGHT);
        uint64_t sum=0;
        for(size_t i=0;i<n;i++)sum+=physical?items[i].charged:items[i].logical;
        size_t ranks[3]={SIZE_MAX,SIZE_MAX,SIZE_MAX};
        for(size_t i=0;i<n;i++){
            if(!items[i].files)continue;
            size_t id=i;
            for(int j=0;j<3 && id!=SIZE_MAX;j++)if(ranks[j]==SIZE_MAX ||
                (physical?items[id].charged>items[ranks[j]].charged:items[id].logical>items[ranks[j]].logical)){
                size_t tmp=ranks[j];ranks[j]=id;id=tmp;
            }
        }
        for(int j=0;j<3 && ranks[j]!=SIZE_MAX;j++){
            const DsvmCategory *it=items+ranks[j];int row=y+181+21*j;
            COLORREF color=semantic(t,it->name);
            box(c,x,row+6,10,10,3,color,color);int bar=w/4;
            int width=(int)(bar*ratio_of(physical?it->charged:it->logical,sum)+.5);
            if(w>=350){
                box(c,x+w*2/3-bar-6,row+9,bar,4,2,t->raised,t->raised);
                if(width>0)box(c,x+w*2/3-bar-6,row+9,width,4,2,color,color);
            }else bar=0;
            label(c,x+17,row,w*2/3-bar-24,21,category(a,it->name),F_SMALL,t->ink,0);
            size_text(a,physical?it->charged:it->logical,num,64);
            label(c,x+w*2/3,row,w-w*2/3,21,num,F_SMALL,t->ink,DT_RIGHT);
        }
        swprintf(buf,660,W("上次分析 %04u/%02u/%02u %02u:%02u  ·  %ls","Last analyzed %04u/%02u/%02u %02u:%02u  ·  %ls"),
            s->at.wYear,s->at.wMonth,s->at.wDay,s->at.wHour,s->at.wMinute,
            s->phase==DSVM_INCOMPLETE?W("结果不完整","Incomplete"):ex_path(s->scope));
        label(c,x,y+248,w,20,buf,F_SMALL,t->muted,DT_PATH_ELLIPSIS);
    }
    int unit=(w-12)/3,at=y+h-48;
    if(busy)button(c,CANCEL_SCAN,x,at,unit,32,tr(a,T_cancel),0,true);
    else button(c,SCAN+k,x,at,unit,32,tr(a,T_analyze),1,ready);
    button(c,PR_DRIVE+k,x+unit+6,at,unit,32,W("目录分析","Folders"),0,ready);
    button(c,DETAILS+k,x+unit*2+12,at,w-2*unit-12,32,busy?tr(a,T_progress):W("详细信息","Details"),0,true);
}
static int overview(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;int count=0,known=0;bool overflow=false;uint64_t totals[3]={0};
    int slots[26];
    for(int i=0;i<26;i++)if(a->present[i]){
        DsvmVolume *v=a->volumes+i;slots[count++]=i;
        if(!v->volume_space_known)continue;
        ++known;uint64_t add[]={v->total,v->used,v->free};
        for(int j=0;j<3;j++){if(UINT64_MAX-totals[j]<add[j])overflow=true;else totals[j]+=add[j];}
    }
    for(int i=0;i<3;i++){
        int left=x+i*w/3;wchar_t valueText[64];amount(a,known && !overflow,totals[i],valueText);
        label(c,left,y,w/3-6,19,tr(a,(TextId)(T_capacity+i)),F_SMALL,t->muted,0);
        label(c,left,y+18,w/3-4,35,valueText,w<680?F_SUBTITLE:F_METRIC,t->ink,0);
    }
    y+=65;
    if(known<count || overflow){label(c,x,y,w,22,tr(a,T_reduced),F_SMALL,t->muted,0);y+=26;}
    y=im_modes(c,x,y,w,NULL,a->job.thread!=NULL)+4;
    if(a->volumeError || !count){label(c,x,y,w,32,tr(a,a->volumeError?T_notready:a->enumeration.thread?T_loading:T_empty),F_BODY,t->muted,0);y+=44;}
    int cols=w>=1220?3:w>=742?2:1,card=(w-(cols-1)*14)/cols;
    for(int i=0;i<count;i+=cols){
        int h=198;
        for(int j=i;j<i+cols && j<count;j++)if(has_chart(a,slots[j]))h=328;
        for(int j=i;j<i+cols && j<count;j++)volume_card(c,slots[j],x+(j-i)*(card+14),y,card,h);
        y+=h+14;
    }
    return y;
}
static int device_details(Canvas *c,int k,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;DsvmVolume *v=a->volumes+k;DiskSet *set=a->hardware+k;
    wchar_t buf[800],tmp[320],amounts[4][64];
    swprintf(buf,800,L"%ls  (%lc:)   ·   %ls",v->label,*v->root,*v->filesystem?v->filesystem:tr(a,T_unknown));
    label(c,x,y,w,28,buf,F_SUBTITLE,t->ink,0);y+=34;
    for(size_t i=0;i<set->count;i++){
        DiskInfo *d=set->items+i;hardware_line(a,d,tmp,320);
        swprintf(buf,800,L"%ls %lu    %ls",W("磁盘","Disk"),d->number,tmp);
        label(c,x,y,w,26,buf,F_BODY,t->ink,0);y+=28;
        if(d->error){swprintf(buf,800,L"%ls · Win32 %lu",tr(a,T_unknown),d->error);label(c,x,y,w,20,buf,F_SMALL,t->muted,0);y+=22;}
    }
    if(set->count){
        label(c,x,y,w,21,W("介质类型由设备寻道属性估算，转接器或阵列可能隐藏底层信息。","Media estimate uses seek penalty. Bridges and arrays may hide the underlying device."),F_SMALL,t->muted,0);y+=27;
    }
    if(!set->count){
        swprintf(buf,800,W("未能读取设备信息 · Win32 %lu","Device unavailable · Win32 %lu"),set->error);
        label(c,x,y,w,24,buf,F_BODY,t->muted,0);y+=27;
    }
    uint64_t values[]={v->used,v->total,v->free,v->caller_available};
    TextId keys[]={T_used,T_capacity,T_free,T_available};
    for(int i=0;i<4;i++){
        amount(a,i==3?v->caller_space_known:v->volume_space_known,values[i],amounts[i]);
        swprintf(buf,800,L"%ls    %ls",tr(a,keys[i]),amounts[i]);
        label(c,x+i%2*w/2,y+i/2*24,w/2-6,23,buf,F_SMALL,t->muted,0);
    }
    y+=46;
    const wchar_t *links[]={tr(a,T_folder),W("目录","Folders"),W("大文件","Large files"),W("重复文件","Duplicates"),W("空间变化","Changes"),W("历史","History")};
    int unit=(w+6)/3;
    for(int j=0;j<6;j++)button(c,j?PR_DRIVE+26*(j-1)+k:FOLDER+k,x+j%3*unit,y+j/3*38,unit-6,32,links[j],0,
        j>=4 || (v->accessible&&!a->job.thread&&!ex_busy(a)&&!recent_busy(a)));
    y+=80;
    hu_overview(c,k,x,y,w);y+=30;
    am_card(c,k,x,y,w-130);button(c,AM_CARD+k,x+w-124,y,124,32,W("自动化","Automation"),0,true);
    return y+78;
}
static int details(Canvas *c,int k,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;Summary *s=&a->results[k];
    bool busy=a->job.thread && a->job.slot==k;
    const Snapshot *p=busy?&a->display:&s->last;
    const wchar_t *scope=busy?a->job.result.scope:s->scope;
    wchar_t buf[1200],str[64];
    if (!busy)y=device_details(c,k,x,y,w);
    if(!scope)return im_modes(c,x,y,w,NULL,a->job.thread!=NULL);
    if(!busy)y=im_modes(c,x,y,w,&s->index,false);
    bool full=!_wcsicmp(scope,a->volumes[k].root);
    label(c,x,y,w,23,busy?(full?W("全卷扫描","Full volume"):W("目录扫描","Folder scan")):tr(a,full?T_volumeScope:T_folderScope),F_SUBTITLE,t->ink,0);
    label(c,x,y+27,w,22,scope,F_BODY,t->muted,DT_PATH_ELLIPSIS);
    y+=64;
    bool stopping=busy && WaitForSingleObject(a->job.cancel,0)==WAIT_OBJECT_0;
    box(c,x,y,w,busy?208:170,10,t->surface,t->line);
    label(c,x+16,y+10,w-166,26,tr(a,busy?(stopping?T_stopping:phase(p->counts.phase)):phase(s->phase)),F_SUBTITLE,t->ink,0);
    if (busy) {
        button(c,CANCEL_SCAN,x+w-130,y+9,114,30,tr(a,T_stop),0,!stopping);
        int percent=scan_percent(p,true);
        wchar_t ref[64],done[64];
        size_text(a,p->counts.logical,done,64);size_text(a,p->reference,ref,64);
        if(percent>=0){
            wchar_t pct[32];double fraction=estimate(p,pct);
            swprintf(buf,1200,W("%lc:    约 %ls     %ls / %ls（参考容量）","%lc:    ≈ %ls     %ls / %ls reference"),
                a->volumes[k].root[0],pct,done,ref);
            bar(c,x+16,y+72,w-32,10,fraction,t->accent);
        }else{
            swprintf(buf,1200,W("%ls   ·   进度待定","%ls   ·   Progress indeterminate"),done);
            box(c,x+16,y+72,w-32,6,3,t->raised,t->raised);
        }
        label(c,x+16,y+39,w-32,27,buf,F_BODY,t->ink,0);
        y+=38;
    }
    uint64_t values[]={p->counts.files,p->counts.directories,p->counts.logical,p->counts.allocation_known,
        p->counts.skipped_dirs+p->counts.skipped_files,p->counts.errors};
    TextId keys[]={T_files,T_dirs,T_logical,T_allocFiles,T_skips,T_errors};
    for (int i=0;i<6;i++) {
        if (i==2) size_text(a,values[i],str,64);else count_text(values[i],str);
        value(c,x+16+(i%3)*(w-32)/3,y+56+(i/3)*50,(w-32)/3-8,keys[i],str);
    }
    y+=180;
    swprintf(buf,1200,L"%ls  %.1f s",tr(a,T_elapsed),(busy?a->displayMs:s->elapsed)/1000.0);
    label(c,x,y,w,24,buf,F_SMALL,t->muted,0);y+=26;
    if (busy) {
        button(c,LIVE_PATH,x,y,150,30,a->showPath?W("隐藏当前路径","Hide current path"):W("显示当前路径","Show current path"),0,true);
        if(a->showPath)label(c,x+158,y,w-158,30,p->path,F_BODY,t->ink,DT_PATH_ELLIPSIS);
        y+=40;
    }
    if (p->code && p->code!=ERROR_CANCELLED) {
        wchar_t reason[320]={0};FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM|FORMAT_MESSAGE_IGNORE_INSERTS,NULL,p->code,0,reason,320,NULL);
        swprintf(buf,1200,L"%ls %lu · %ls",tr(a,T_errors),p->code,reason);label(c,x,y,w,26,buf,F_BODY,t->ink,0);y+=26;
        if(!busy || a->showPath){label(c,x,y,w,22,p->issuePath,F_SMALL,t->muted,DT_PATH_ELLIPSIS);y+=28;}
    }
    if (busy) {
        label(c,x,y,w,26,W("估算按路径文件大小计算，硬链接、压缩与跳过项会影响比例。","Logical bytes are an estimate. Links, compression and skips affect the ratio."),F_SMALL,t->muted,0);
        return y+32;
    }
    amount(a,p->counts.allocation_known>0 || (s->phase==DSVM_DONE && !p->counts.files),s->allocated,str);
    swprintf(buf,1200,L"%ls  %ls   ·   %ls  %llu",tr(a,T_allocated),str,tr(a,T_unknownFiles),(unsigned long long)s->unknown);
    label(c,x,y,w,28,buf,F_BODY,t->ink,0);y+=39;
    button(c,USE_VIEW,x,y,130,32,tr(a,T_usage),a->view==0?2:0,true);
    button(c,FORMAT_VIEW,x+137,y,130,32,tr(a,T_format),a->view?2:0,true);y+=48;
    DsvmCategory *items=a->view?s->format:s->usage;size_t n=a->view?s->formats:s->usages;
    label(c,x,y,w,22,W("按文件大小计算占比","Share of scanned logical bytes"),F_SMALL,t->muted,0);y+=27;
    distribution(c,x,y,w,items,n);y+=22;
    if (!n) {label(c,x,y,w,28,tr(a,T_noCategories),F_BODY,t->muted,0);y+=28;}
    for (size_t i=0;i<n;i++) {
        COLORREF color=semantic(t,items[i].name);box(c,x+6,y+12,9,9,3,color,color);
        label(c,x+26,y,w/2-24,32,category(a,items[i].name),F_BODY,t->ink,0);
        size_text(a,items[i].logical,str,64);swprintf(buf,1200,L"%llu %ls   ·   %ls   ·   %.1f%%",(unsigned long long)items[i].files,tr(a,T_files),str,100*ratio_of(items[i].logical,p->counts.logical));
        label(c,x+w/2,y,w/2-4,32,buf,F_BODY,t->muted,DT_RIGHT);y+=34;
    }
    return y;
}
static int option_row(Canvas *c,int x,int y,int w,TextId name,int first,const wchar_t **choices,int n,int selected)
{
    Theme *t=&c->a->theme;bool narrow=w<640;int h=narrow?88:62;
    box(c,x,y,w,h,8,t->surface,t->line);
    label(c,x+16,y+(narrow?6:0),narrow?w-32:158,narrow?27:h,tr(c->a,name),F_BODY,t->ink,0);
    int start=narrow?x+16:x+171,area=x+w-16-start;
    if(area>450){start+=area-450;area=450;}
    for (int i=0;i<n;i++) button(c,first+i,start+i*area/n,y+(narrow?39:14),area/n-5,34,choices[i],selected==i?2:0,true);
    return y+h+8;
}
static int settings(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Settings *s=&a->prefs;
    const wchar_t *themes[]={W("标准浅色","Light"),W("标准暗色","Dark"),W("Mica Alt 浅色","Mica Alt light"),W("Mica Alt 暗色","Mica Alt dark")};
    const wchar_t *accents[]={tr(a,T_system),tr(a,T_custom)};
    const wchar_t *langs[]={tr(a,T_system),L"简体中文",L"English"};
    const wchar_t *units[]={L"GB",L"GiB"},*yn[]={tr(a,T_off),tr(a,T_on)};
    const wchar_t *tabs[]={W("外观","Appearance"),W("扫描与历史","Scan & history"),W("隐私与帮助","Privacy & help")};
    for(int i=0;i<3;i++)button(c,PREF_TAB+i,x+i*(w+6)/3,y,(w+6)/3-6,36,tabs[i],a->settingsTab==i?2:0,true);
    y+=46;
    if(!a->settingsTab){
    label(c,x,y,w,30,W("外观与主题","Appearance and theme"),F_SUBTITLE,a->theme.ink,0);y+=38;
    int themeIds[]={SOLID_LIGHT,SOLID_DARK,THEME+1,THEME+2};
    int cols=w>=580?4:2,tw=(w+6)/cols;
    for(int i=0;i<4;i++)button(c,themeIds[i],x+i%cols*tw,y+i/cols*39,tw-6,33,themes[i],
        i==(s->standard?0:2)+(a->theme.dark?1:0)?2:0,true);
    y+=39*(4/cols);
    button(c,THEME,x,y,200,30,!s->theme?W("✓ 跟随系统","✓ Follow system"):W("跟随系统","Follow system"),!s->theme?2:0,true);y+=43;
    y=option_row(c,x,y,w,T_accent,ACCENT,accents,2,s->custom);
    y=option_row(c,x,y,w,T_remember,REMEMBER,yn,2,s->remember);
    wchar_t info[200];swprintf(info,200,L"%ls  ·  %ls",tr(a,T_material),a->theme.mica?L"Mica Alt":tr(a,T_fallback));
    label(c,x+4,y,w-8,26,info,F_SMALL,a->theme.muted,0);y+=34;
    y=option_row(c,x,y,w,T_language,LANG,langs,3,s->language);
    return option_row(c,x,y,w,T_units,UNITS,units,2,s->binary);
    }
    if(a->settingsTab==1){
    label(c,x,y+6,w,31,W("扫描与分析","Scan and analysis"),F_SUBTITLE,a->theme.ink,0);y+=44;
    const wchar_t *sections[]={W("快速扫描记录","File index and scan mode"),W("自动化与监控","Automation and monitoring"),W("系统托盘及通知","System tray and notifications")};
    const int ids[]={IM_OPEN,AM_OPEN,AM_SYSTEM};
    int cols=w<660?1:3;
    for(int i=0;i<3;i++)button(c,ids[i],x+i%cols*(w/cols),y+i/cols*37,cols==1?278:w/cols-6,31,sections[i],0,true);
    y+=37*(3/cols);
    return hu_draw(c,x,y+12,w)+14;
    }
    label(c,x,y,w,30,W("本地数据及隐私","Local data and privacy"),F_SUBTITLE,a->theme.ink,0);y+=32;
    label(c,x,y,w,26,W("完全离线。导出文件可能包含个人路径，分享前请检查。","Offline only. Review exported paths before sharing reports."),F_SMALL,a->theme.muted,0);y+=36;
    wchar_t volume[64],summary[160];size_text(a,a->resultBytes,volume,64);
    swprintf(summary,160,W("已保存结果占用 %ls","Saved results use %ls"),volume);
    label(c,x,y,w,27,summary,F_BODY,a->theme.ink,0);y+=30;
    label(c,x,y,w,24,W("文件名称、路径和统计仅保存在本机，不保存正文。","Names, paths and statistics stay on this PC. File contents are excluded."),F_SMALL,a->theme.muted,0);y+=31;
    button(c,SAVE_RESULTS,x,y,228,32,s->noResults?W("自动保存分析结果 · 关","Auto-save results · Off"):W("自动保存分析结果 · 开","Auto-save results · On"),s->noResults?0:2,!recent_busy(a));
    button(c,ERASE_RESULTS,x+235,y,w<420?w-235:185,32,W("清除已保存结果","Clear saved results"),0,!recent_busy(a)&&!a->scanGate&&a->resultBytes);y+=44;
    y=option_row(c,x,y,w,T_welcome,WELCOME,yn,2,s->welcome);
    button(c,PR_GUIDE,x,y,w/2-4,36,W("使用引导","Quick start"),0,true);
    button(c,PR_ABOUT,x+w/2+4,y,w/2-4,36,W("关于 DSVM","About DSVM"),2,true);
    return y+48;
}
static int prompt(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;bool scan=a->dialog==D_SCAN;
    box(c,x,y,w,214,12,t->surface,t->line);
    label(c,x+18,y+13,w-36,34,tr(a,scan?T_confirm:T_exitTitle),F_SUBTITLE,t->ink,0);
    if (scan) {
        wchar_t info[360];swprintf(info,360,L"%ls  %ls  %ls",tr(a,T_volume),a->volumes[a->selected].root,a->volumes[a->selected].label);
        label(c,x+18,y+53,w-36,22,info,F_BODY,t->ink,0);
        if (!a->scopeEdit) label(c,x+18,y+78,w-36,22,a->pending,F_BODY,t->ink,DT_PATH_ELLIPSIS);
    }
    RECT r={gui_scale(a,x+18),gui_scale(a,y+c->yoff+105),gui_scale(a,x+w-18),gui_scale(a,y+c->yoff+163)};
    SelectObject(c->dc,a->fonts[F_BODY]);SetTextColor(c->dc,t->muted);
    DrawTextW(c->dc,tr(a,scan?T_confirmText:T_exitText),-1,&r,DT_WORDBREAK|DT_NOPREFIX);
    button(c,DISMISS_DIALOG,x+16,y+166,100,32,tr(a,T_cancel),0,true);
    button(c,CONFIRM,x+124,y+166,w-140>200?200:w-140,32,tr(a,scan?T_start:T_exit),1,true);return y+236;
}
void draw_pages(Canvas *c)
{
    App *a=c->a;int side=66;
    a->product->hint[0]=0;
    int clip=SaveDC(c->dc);
    IntersectClipRect(c->dc,a->dialog?0:gui_scale(a,rail_width(a)),0,gui_scale(a,a->width),gui_scale(a,a->height-24));
    int x=a->dialog?24:side+24,w=a->width-x-24,y=20;
    c->yoff=-a->scroll;
    TextId title=a->page==0 && a->detail>=0?T_result:(TextId)(T_overview+a->page);
    const wchar_t *heading=tr(a,title);
    if(!a->page && a->detail>=0){
        if(a->job.thread && a->detail==a->job.slot)heading=W("扫描进度","Scan progress");
        else if(!a->results[a->detail].scope)heading=W("卷与设备","Volume & hardware");
    }
    if (a->dialog) y=prompt(c,x,y,w);
    else {
        if(!a->prefs.noResults && !a->prefs.privacySeen && !a->product->panel){
            label(c,x,y,w-76,27,W("本机自动保存文件名、路径和分析统计，可在隐私设置中关闭。","Names, paths and statistics are saved locally. Turn this off in Privacy."),F_SMALL,a->theme.muted,0);
            button(c,ACK_RESULTS,x+w-72,y,72,26,W("知道了","Got it"),0,true);y+=34;
        }
        if (a->banner>=0) {
            box(c,x,y,w,40,7,a->theme.raised,a->theme.line);
            label(c,x+12,y,w-102,40,a->notice[0]?a->notice:tr(a,(TextId)a->banner),F_SMALL,a->theme.ink,0);
            button(c,DISMISS,x+w-77,y+6,70,28,tr(a,T_dismiss),0,true);y+=50;
        }
        if(a->product->panel){y=pr_draw(c,x,y,w);goto finish;}
        bool stack=!a->page && w<505;
        label(c,x,y,w-100-(!a->page && !stack?104:0),42,heading,F_TITLE,a->theme.ink,0);
        button(c,PR_EXPORT,x+w-94,y+5,94,32,W("导出…","Export…"),0,!a->report);
        if(!a->page)button(c,a->detail<0?REFRESH:BACK,stack?x:x+w-198,y+(stack?46:5),96,32,a->detail<0?tr(a,T_refresh):W("返回","Back"),0,a->detail>=0||!a->enumeration.thread);
        y+=stack?84:44;
        if((!a->page && a->detail<0) || a->page>=4){label(c,x,y,w,23,pr_subtitle(a),F_SMALL,a->theme.muted,0);y+=30;}
        else y+=12;
        if (a->page>=1 && a->page<=3) y=ex_draw(c,x,y,w);
        else if (a->page==4) y=cu_ui_draw(c,x,y,w);
        else if (a->page==7 && a->indexes->open)y=im_draw(c,x,y,w);
        else if (a->page==7 && a->automation && a->automation->open)y=am_draw(c,x,y,w);
        else if (a->page==7) y=settings(c,x,y,w);
        else if (a->page==5 || a->page==6)y=hu_draw(c,x,y,w);
        else if (a->page==0) y=a->detail<0?overview(c,x,y,w):details(c,a->detail,x,y,w);
        else {box(c,x,y,w,108,12,a->theme.surface,a->theme.line);
            label(c,x+20,y+24,w-40,60,tr(a,T_coming),F_SUBTITLE,a->theme.muted,DT_CENTER);y+=108;}
    }
    if(!a->dialog && !a->job.thread && a->page==0 && a->detail>=0 && a->browser->cache.scope && a->results[a->detail].scope &&
       !wcscmp(a->browser->cache.scope,a->results[a->detail].scope))y=hu_savebar(c,x,y,w);
finish:
    RestoreDC(c->dc,clip);
    a->contentHeight=y+42;c->yoff=0;
    label(c,a->width-105,a->height-24,88,21,DSVM_TAG_W,F_SMALL,a->theme.muted,DT_RIGHT);
    if(recent_busy(a))label(c,side+22,a->height-24,a->width-side-135,21,recent_state(a),F_SMALL,a->theme.muted,0);
    if(!a->dialog){
        int width=rail_width(a);
        /* The rail uses the same DWM backdrop as the body throughout motion. */
        sidebar(c,width);
    }
    pr_hint(c);
}
