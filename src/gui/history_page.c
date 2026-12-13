#include "history_ui.h"
#define W(zh,en) ex_word(a,L##zh,L##en)
static int line(Canvas *c,int x,int y,int w,const wchar_t *s,bool strong)
{label(c,x,y,w,26,s,strong?F_BODY:F_SMALL,strong?c->a->theme.ink:c->a->theme.muted,DT_PATH_ELLIPSIS);return y+28;}
static int buttons(Canvas *c,int x,int y,int w,int n,const int *ids,const wchar_t **names,const bool *enabled,int marked)
{
    int cols=w<480&&n>2?2:w<825&&n>3?3:n,step=(w+6)/cols;if(step>174)step=174;
    for(int i=0;i<n;i++)button(c,ids[i],x+(i%cols)*step,y+(i/cols)*37,step-6,31,names[i],ids[i]==marked?2:0,enabled[i]);
    return y+((n+cols-1)/cols)*37+4;
}
static const wchar_t *cell(const HistGrid *g,size_t row,size_t col)
{return row<g->rows && col<g->cols && g->cells[row*g->cols+col]?g->cells[row*g->cols+col]:L"unknown";}
static const wchar_t *phase(App *a,int v,bool full)
{
    if(v==DSVM_STOPPED)return tr(a,T_cancelled);
    if(v==DSVM_ERROR)return tr(a,T_failed);
    return tr(a,full?T_complete:T_partial);
}
static const wchar_t *name(App *a,const wchar_t *v)
{
    static const struct {const wchar_t *key,*zh,*en;} items[]={
        {L"added",L"新增对象",L"Added objects"},{L"removed",L"范围内消失",L"Removed from scope"},{L"moved",L"移动",L"Moved"},
        {L"renamed",L"同目录改名",L"Renamed"},{L"moved-renamed",L"移动并改名",L"Moved and renamed"},
        {L"resized",L"大小变化对象",L"Size changes"},{L"size",L"大小变化",L"Size changed"},
        {L"metadata",L"元数据变化",L"Metadata changes"},{L"uncertain",L"不确定变化",L"Uncertain changes"},
        {L"link_add",L"新增硬链接路径",L"Added link paths"},{L"link_remove",L"移除硬链接路径",L"Removed link paths"},
        {L"link-added",L"新增硬链接路径",L"Link path added"},{L"link-removed",L"移除硬链接路径",L"Link path removed"},
        {L"link-observed",L"本次观察到链接路径",L"Newly observed link"},{L"link-unobserved",L"未观察到链接路径",L"Link not observed"},{L"uncertain-match",L"低可信度路径匹配",L"Low-confidence path match"},
        {L"observed-only",L"本次才观察到",L"Newly observed"},{L"unobserved",L"本次未观察到",L"Not observed"},
        {L"added_bytes",L"新增逻辑字节",L"Added logical B"},{L"removed_bytes",L"减少逻辑字节",L"Removed logical B"},
        {L"net_logical",L"独立对象逻辑净变化 (B)",L"Object logical delta (B)"},{L"net_allocation",L"独立对象分配净变化 (B)",L"Object allocation delta (B)"},
        {L"old_unknown_alloc",L"基准未知分配对象",L"Earlier unknown allocations"},{L"new_unknown_alloc",L"本次未知分配对象",L"Later unknown allocations"},
        {L"old_objects",L"基准观察对象",L"Earlier observed objects"},{L"new_objects",L"本次观察对象",L"Later observed objects"},
        {L"old_paths",L"基准路径数",L"Earlier paths"},{L"new_paths",L"本次路径数",L"Later paths"},
        {L"known_allocation_subtotal_delta",L"已知分配小计变化 (B)",L"Known allocation subtotal delta (B)"}};
    for(size_t i=0;i<sizeof(items)/sizeof(*items);i++)if(!wcscmp(items[i].key,v))return ex_word(a,items[i].zh,items[i].en);
    return v;
}
int hu_savebar(Canvas *c,int x,int y,int w)
{
    App *a=c->a;HUI *s=a->history;Inventory *inv=&a->browser->cache;
    if(!s||!inv->scope||s->hidden||inv->stale||a->job.thread||(ex_busy(a)&&a->browser->scan))return y;
    int ids[]={HV_SAVE,HV_LATER};const wchar_t *names[]={W("保存本次快照","Save snapshot"),W("暂不保存","Not now")};bool ok[]={!s->thread,!s->thread};
    if(s->thread&&s->work.op==HW_SAVE){int stop=HV_CANCEL;const wchar_t *caption=W("取消保存","Cancel save");bool yes=true;return buttons(c,x,y,w,1,&stop,&caption,&yes,-1);}
    if(s->error.code)y=line(c,x,y,w,history_label(a,s->error.text),true);
    return buttons(c,x,y,w,2,ids,names,ok,-1);
}
void hu_overview(Canvas *c,int k,int x,int y,int w)
{
    App *a=c->a;HUI *s=a->history;wchar_t text[440];const wchar_t *v=W("暂无可比较的整卷快照","No comparable full-volume history");
    if(s)for(size_t i=0;i<s->overview.rows;i++)if(!_wcsicmp(cell(&s->overview,i,0),a->volumes[k].guid)){
        if(s->overview.cells[i*s->overview.cols+2]){wchar_t date[48];ex_date((uint64_t)_wtoi64(cell(&s->overview,i,1)),date,48);
            swprintf(text,440,L"%ls · Δ %ls / %ls B · %ls",W("历史逻辑 / 分配","History logical / alloc"),cell(&s->overview,i,2),cell(&s->overview,i,3),date);v=text;}break;}
    label(c,x,y,w,22,v,F_SMALL,a->theme.muted,0);
}
static int graph(Canvas *c,int x,int y,int w)
{
    App *a=c->a;HUI *s=a->history;HistGrid *g=&s->grid;
    const wchar_t *names[]={tr(a,T_capacity),tr(a,T_used),tr(a,T_free),W("文件大小（按路径）","Path logical size"),W("已知占用（按路径）","Path known allocation")};
    int cols[]={6,7,8,3,4},col=cols[s->metric];button(c,HV_METRIC,x,y,w,30,names[s->metric],2,true);y+=40;
    if(!g->rows)return line(c,x,y,w,W("无兼容快照。请先选择基准。","Choose a baseline with compatible observations."),false);
    int height=150;box(c,x,y,w,height,8,a->theme.surface,a->theme.line);
    int64_t first=_wtoi64(cell(g,0,1)),last=_wtoi64(cell(g,g->rows-1,1)),hi=0,lo=INT64_MAX;
    for(size_t i=0;i<g->rows;i++)if(g->cells[i*g->cols+col]){int64_t v=_wtoi64(cell(g,i,col));if(v>hi)hi=v;if(v<lo)lo=v;}
    bool prev=false;int px=0,py=0;
    for(size_t i=0;i<g->rows;i++){
        if(!g->cells[i*g->cols+col]){prev=false;continue;}
        bool complete=_wtoi(cell(g,i,2)) && !(col==4 && _wtoi64(cell(g,i,5))>0);
        int xx=x+16+(last>first?(int)((double)(_wtoi64(cell(g,i,1))-first)/(double)(last-first)*(w-32)):(w-32)/2);
        int yy=y+height-18-(hi>lo?(int)((double)(_wtoi64(cell(g,i,col))-lo)/(double)(hi-lo)*(height-36)):(height-36)/2);
        if(prev&&complete){SetDCPenColor(c->dc,a->theme.accent);MoveToEx(c->dc,gui_scale(a,px),gui_scale(a,py+c->yoff),NULL);LineTo(c->dc,gui_scale(a,xx),gui_scale(a,yy+c->yoff));}
        box(c,xx-3,yy-3,7,7,3,complete?a->theme.accent:a->theme.surface,a->theme.accent);px=xx;py=yy;prev=complete;
    }
    y+=height+5;wchar_t begin[48],end[48],labelText[320];ex_date((uint64_t)first,begin,48);ex_date((uint64_t)last,end,48);
    swprintf(labelText,320,L"%ls — %ls  ·  %ls %ls B",begin,end,W("最新","Latest"),cell(g,g->rows-1,col));y=line(c,x,y,w,labelText,false);
    return line(c,x,y,w,g->rows==1?W("仅有一次观测。保存后续快照即可查看趋势。","One observation. Save another snapshot to show a trend."):
        W("横轴为扫描时间；空心点或断线表示不完整或未知。","Scan time on the horizontal axis. Hollow points or gaps indicate incomplete or unknown data."),false);
}
int hu_draw(Canvas *c,int x,int y,int w)
{
    App *a=c->a;HUI *s=a->history;if(!s)return y;
    bool busy=s->thread!=NULL;HistGrid *g=&s->grid;wchar_t buf[640];int page=a->page;
    if(page==7){
        y=line(c,x,y,w,W("历史快照","History snapshots"),true);y=line(c,x,y,w,ex_path(s->database),false);
        swprintf(buf,640,L"%ls · %ls %llu B",W("未加密；路径、身份、分类及大小仅保存于本机","Unencrypted local paths, identities, categories and sizes"),W("占用","Footprint"),(unsigned long long)s->bytes);
        y=line(c,x,y,w,s->size_known?buf:W("数据库占用未知；信息仅保存在本机。","Database footprint unknown. Data stays on this computer."),false);
        int ids[]={HV_AUTO,HV_INTEGRITY,HV_FOLDER,HV_CLEAR};const wchar_t *n[]={a->prefs.autoHistory?W("自动存快照 · 开","Snapshots on"):W("自动存快照 · 关","Snapshots off"),
            W("完整性检查","Check integrity"),W("打开数据目录","Data folder"),W("清空历史","Clear history")};bool ok[]={!busy,!busy,!busy&&s->size_known,!busy&&s->cutoff>0};y=buttons(c,x,y,w,4,ids,n,ok,-1);
    }else if(page==6){
        int ids[]={HV_FILTER,HV_SORT,HV_INFO,HV_DELETE,HV_CLEAR,HV_CMP};const wchar_t *n[]={W("范围 / 卷筛选","Scope / volume"),s->listSort?W("最早在前","Oldest first"):W("最新在前","Newest first"),W("详情","Details"),W("删除所选","Remove selected"),W("清空","Clear all"),W("比较所选","Compare selected")};
        bool ok[]={!busy,!busy,!busy&&s->selected<g->rows,!busy&&s->count>0,!busy&&s->cutoff>0,!busy&&s->count==2};y=buttons(c,x,y,w,6,ids,n,ok,-1);
        if(s->pick)y=line(c,x,y,w,s->pick==HV_BASE?W("点击基准快照","Choose baseline snapshot"):W("点击较新的对比快照","Choose later snapshot"),true);
        else {swprintf(buf,640,L"%ls %zu   ·   %ls",W("已选","Selected"),s->count,W("点击快照可勾选或取消","Click a snapshot to select or deselect it"));y=line(c,x,y,w,buf,false);}
    }else{
        int ids[]={HV_BASE,HV_NEW};wchar_t l[90],r[90];swprintf(l,90,L"%ls  #%lld",W("选择基准","Baseline"),(long long)s->a);swprintf(r,90,L"%ls  #%lld",W("选择对比","Compare to"),(long long)s->b);
        const wchar_t *ns[]={l,r};bool ok[]={!busy,!busy};y=buttons(c,x,y,w,2,ids,ns,ok,-1);
        int tabs[]={HV_SUM,HV_FILES,HV_RANK,HV_GRAPH};const wchar_t *n[]={W("摘要","Summary"),W("文件变化","File changes"),W("目录排行","Folders"),W("历史趋势","Trends")};
        bool yes[]={!busy,!busy,!busy,!busy};y=buttons(c,x,y,w,4,tabs,n,yes,s->view==H_SUMMARY?HV_SUM:s->view==H_EVENTS?HV_FILES:s->view==H_DIRS?HV_RANK:HV_GRAPH);
    }
    if(busy){int id=HV_CANCEL;const wchar_t *n=W("取消操作","Cancel");bool yes=true;return buttons(c,x,y,w,1,&id,&n,&yes,-1);}
    if(s->error.code){swprintf(buf,640,L"%ls  (%d)  %ls",W("历史操作未完成","History operation incomplete"),s->error.code,history_label(a,s->error.text));return line(c,x,y,w,buf,true);}
    if(page==7){if(s->lastOp==HW_CHECK)y=line(c,x,y,w,W("数据库与外键完整性检查通过","Database and foreign key integrity checks passed"),true);return y;}
    if(s->shown!=page)return line(c,x,y,w,W("正在读取历史记录","Loading history"),false);
    if(page==6 || (page==5 && (s->view==H_EVENTS || s->view==H_DIRS))){
        if(page==5){
            int ids[]={HV_FILTER,HV_SORT};const wchar_t *n[]={W("搜索变化…","Search changes…"),
                s->view==H_DIRS?(s->sort==0?W("增长最多","Largest growth"):s->sort==1?W("减少最多","Largest decrease"):W("新增最多","Most added")):
                (s->sort==0?W("事件顺序","Event order"):s->sort==1?W("变化量优先","Largest change"):W("按路径","By path"))};
            bool ok[]={true,true};y=buttons(c,x,y,w,2,ids,n,ok,-1);
        }
        const wchar_t *find=page==5?s->search:s->only?W("任务快照","Task snapshot"):s->path[0]?s->path:s->volume;
        swprintf(buf,640,W("历史观察  ·  匹配 %llu   %.480ls","Saved observations  ·  %llu matches   %.480ls"),g->matched,find);
        label(c,x,y,w-112,30,buf,F_SMALL,a->theme.muted,DT_PATH_ELLIPSIS);
        button(c,HV_RESET,x+w-106,y,106,30,W("清除筛选","Clear filters"),0,true);y+=40;
    }
    if(page==5 && !s->a && (*s->volume || *s->path))y=line(c,x,y,w,*s->path?s->path:s->volume,false);
    if(page==5 && s->view==H_TREND)y=graph(c,x,y,w);
    else if(!g->rows){
        return line(c,x,y,w,page==6?W("没有匹配记录。可在扫描完成后保存快照。","No matching history. Save a snapshot after scanning."):
            (!s->a||!s->b)?W("选择基准和对比快照。单次快照可查看趋势。","Choose a baseline and a later snapshot. One snapshot is enough to view a trend."):
            W("没有可列出的变化；不完整范围不提供目录净增长。","No changes to list. Incomplete coverage has no reliable directory growth ranking."),false);
    }else if(page==5 && s->view==H_SUMMARY){
        y=line(c,x,y,w,_wtoi(cell(g,0,0))?W("卷、范围和统计策略兼容；完整覆盖","Compatible volumes, scopes and policy; complete coverage"):
            W("仅比较已观察记录。缺失、删除和净变化无法完整推断。","Observed records only. Missing objects and net totals are uncertain."),true);
        if(g->cols>11 && !wcscmp(g->names[9],L"added_bytes") && !wcscmp(g->names[10],L"removed_bytes") && !wcscmp(g->names[11],L"net_logical")){
            const wchar_t *labels[]={W("新增逻辑量","Added bytes"),W("减少逻辑量","Removed bytes"),W("净变化","Net change")};
            for(size_t j=0;j<3;j++){
                size_t col=9+j;int width=w/3,left=x+(int)j*width;
                const wchar_t *raw=cell(g,0,col);bool known=g->cells[col]!=NULL && _wtoi(cell(g,0,0));
                int64_t delta=_wtoi64(raw);
                COLORREF hue=semantic(&a->theme,!known||!delta?L"unknown":j==1||delta<0?L"@shrink":L"@growth");
                wchar_t val[64]=L"—";
                if(known)size_text(a,delta<0?0-(uint64_t)delta:(uint64_t)delta,val,64);
                swprintf(buf,640,L"%ls%ls",known && delta?(j==1||delta<0?L"−":L"+"):L"",val);
                box(c,left,y+10,4,45,2,hue,hue);
                label(c,left+12,y+4,width-16,22,labels[j],F_SMALL,a->theme.muted,0);
                label(c,left+12,y+26,width-16,32,buf,F_SUBTITLE,a->theme.ink,0);
            }
            y+=74;
        }
        int cols=w>=560?3:2,step=w/cols;
        for(size_t i=1;i<g->cols;i++){int xx=x+(int)((i-1)%cols)*step,yy=y+(int)((i-1)/cols)*64;
            box(c,xx,yy,step-6,58,6,a->theme.surface,a->theme.line);label(c,xx+10,yy+3,step-24,22,name(a,g->names[i]),F_SMALL,a->theme.muted,0);
            label(c,xx+10,yy+26,step-24,28,history_label(a,cell(g,0,i)),F_SUBTITLE,a->theme.ink,0);}
        return y+(int)((g->cols-1+cols-1)/cols)*64;
    }else{
        if(page==5){
            int ids[]={HV_INFO,HV_SORT,HV_DRILL,HV_JUMP};const wchar_t *ns[]={W("记录详情","Details"),s->sort==0?W("增长最多","Largest growth"):s->sort==1?W("减少最多","Largest decrease"):W("新增最多","Most added"),W("查看目录变化","Changes here"),W("目录分析","Directory analysis")};
            bool sel=s->selected<g->rows,ok[]={sel,sel,sel};ids[1]=HV_DRILL;ids[2]=HV_JUMP;ns[1]=ns[2];ns[2]=ns[3];
            y=buttons(c,x,y,w,s->view==H_DIRS?3:1,ids,ns,ok,-1);
        }
        for(size_t i=0;i<g->rows;i++){
            bool active=i==s->selected;const wchar_t *title=NULL,*extra=NULL;
            if(page==6){
                int64_t id=_wtoi64(cell(g,i,0));for(size_t j=0;j<s->count;j++)if(s->ids[j]==id)active=true;
                swprintf(buf,640,L"#%lld   %ls   ·   %ls   ·   %ls", (long long)id,cell(g,i,1),cell(g,i,11),phase(a,_wtoi(cell(g,i,3)),_wtoi(cell(g,i,4))!=0));title=buf;extra=cell(g,i,2);
            }else if(s->view==H_DIRS){swprintf(buf,640,L"Δ %ls B   ·   %ls %ls   ·   %ls %ls",cell(g,i,2),W("路径数变化","Path count delta"),cell(g,i,4),W("未知分配","Unknown allocation"),cell(g,i,6));title=buf;extra=cell(g,i,0);}
            else {swprintf(buf,640,L"%ls  ·  %ls → %ls B",name(a,cell(g,i,0)),history_label(a,cell(g,i,4)),history_label(a,cell(g,i,5)));title=buf;extra=g->cells[i*g->cols+3]?cell(g,i,3):cell(g,i,2);}
            box(c,x,y,w,58,7,active || a->hot==HV_ROWS+(int)i?a->theme.selected:a->theme.surface,a->focus==HV_ROWS+(int)i?a->theme.ink:active?a->theme.accent:a->theme.line);
            size_t metric=s->view==H_DIRS?2:6;
            int64_t delta=page==6?0:_wtoi64(cell(g,i,metric));
            const wchar_t *tone=page==6?(_wtoi(cell(g,i,4))?L"user":L"temporary"):
                !delta?L"unknown":delta>0?L"@growth":L"@shrink";
            COLORREF ink=semantic(&a->theme,tone);
            box(c,x+8,y+10,4,38,2,ink,ink);
            label(c,x+16,y,32,58,page==6?L"\xe81c":delta>0?L"\xe74a":delta<0?L"\xe74b":L"\xe9ce",F_ICON,ink,DT_CENTER);
            label(c,x+56,y+3,w-68,24,title,F_BODY,a->theme.ink,0);label(c,x+56,y+29,w-68,22,ex_path(extra),F_SMALL,a->theme.muted,DT_PATH_ELLIPSIS);hit(c,HV_ROWS+(int)i,x,y,w,58,true);y+=64;
        }
    }
    int ids[]={HV_PREV,HV_NEXT,HV_REFRESH};const wchar_t *n[]={W("上一页","Previous"),W("下一页","Next"),tr(a,T_refresh)};
    bool ok[]={s->offset>0,g->more,true};return buttons(c,x,y,w,3,ids,n,ok,-1);
}
