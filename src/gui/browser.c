#include "product.h"
#include "index_ui.h"
#include "history_ui.h"
#include <string.h>
#define W(zh,en) ex_word(a,L##zh,L##en)
#define U(n) ((unsigned long long)(n))
const wchar_t *phase_text(App *a,DsvmPhase phase)
{
    switch(phase) {
        case DSVM_SCANNING:return W("扫描中","Scanning");
        case DSVM_CLASSIFYING:return W("分类中","Classifying");
        case DSVM_FILTERING:return W("分析与筛选中","Analyzing and filtering");
        case DSVM_HASHING:return W("检查文件内容","Checking file contents");
        case DSVM_VERIFYING:return W("逐字节验证中","Verifying bytes");
        case DSVM_DONE:return W("已完成","Completed");
        case DSVM_INCOMPLETE:return W("部分文件无法分析，结果可能不完整","Some files could not be analyzed");
        case DSVM_STOPPED:return W("已取消","Cancelled");
        case DSVM_ERROR:return W("失败","Failed");
        default:return W("未开始","Not started");
    }
}
static int line(Canvas *c,int x,int y,int w,const wchar_t *s,bool strong)
{
    label(c,x,y,w,24,s,strong?F_BODY:F_SMALL,strong?c->a->theme.ink:c->a->theme.muted,0);return y+25;
}
static int toolbar(Canvas *c,int x,int y,int w,const int *ids,const wchar_t **names,const bool *on,int n)
{
    int width=(w-6*(n-1))/n;if(width>172)width=172;
    for(int i=0;i<n;i++)button(c,ids[i],x+i*(width+6),y,width,32,names[i],ids[i]==EX_SCAN?1:0,on[i]);
    return y+40;
}
static const wchar_t *row_category(const Inventory *s,const ViewRow *r)
{
    if(r->kind==ROW_DIR)return L"@directory";
    if(r->kind==ROW_GROUP)return L"@duplicate";
    return r->format<s->data.format_count?s->data.format[r->format].name:L"unknown";
}
static const wchar_t *row_type(App *a,const Inventory *s,const ViewRow *r)
{
    return r->kind==ROW_DIR?W("文件夹","Folder"):category(a,row_category(s,r));
}
static bool hovering(const App *a,const Projection *p,size_t index)
{
    int id=a->hot;
    if(id>=EX_ROW && id<EX_ROW+EX_BATCH)return index==p->offset+(size_t)(id-EX_ROW);
    if(id>=EX_TILE && id<EX_TILE+EX_TILES-1 && (size_t)(id-EX_TILE)<(p->laidOut?p->shown:p->tilesCount))return index==p->tilePos[id-EX_TILE];
    return false;
}
COLORREF ex_color(const Theme *t,const Inventory *s,const ViewRow *r)
{
    if(t->contrast || r->kind!=ROW_DIR)return semantic(t,row_category(s,r));
    static const COLORREF hues[]={
        RGB(50,106,205),RGB(221,117,43),RGB(27,145,121),RGB(147,82,188),
        RGB(204,74,104),RGB(30,139,191),RGB(180,146,30),RGB(94,152,68),
        RGB(104,92,198),RGB(194,90,53),RGB(20,149,156),RGB(184,76,162)};
    const wchar_t *path=ex_path(r->path);
    size_t slot=s->branches && r->index<s->data.dir_count?s->branches[r->index].ordinal:r->index;
    if(path && wcslen(path)==3 && path[0]>=L'A' && path[0]<=L'Z')slot=(size_t)(path[0]-L'A');
    COLORREF color=hues[slot%12];
    return color+RGB(7,7,7)*((slot/12)%3);
}
static void share_text(wchar_t out[40],uint64_t n,uint64_t base,bool known,bool lower,bool subset)
{
    if(!known || !base || n>base)gui_copy(out,L"—",40);
    else if(n && ratio_of(n,base)<.001)gui_copy(out,lower||subset?L"≈ <0.1%":L"<0.1%",40);
    else swprintf(out,40,L"%ls%.1f%%",subset?L"≈ ":lower?L"≥ ":L"",100*ratio_of(n,base));
}
static bool lower_bound(const Inventory *s,const ViewRow *r)
{
    return r->kind==ROW_DIR && r->index<s->data.dir_count && wcslen(ex_path(r->path))>3 &&
        (s->data.dirs[r->index].unknown_allocation || s->branches[r->index].weak || s->data.progress.phase==DSVM_INCOMPLETE);
}
static bool partial_base(const Inventory *s,const ViewRequest *q,const Projection *p)
{
    return (!q->allocationMap || q->relative) && (s->data.progress.phase==DSVM_INCOMPLETE || (q->allocationMap && (p->unknown || s->data.unknown_identity)));
}
static int draw_map(Canvas *c,int x,int y,int w,Projection *p,const ViewRequest *q)
{
    App *a=c->a;Inventory *s=&a->browser->cache;Theme *theme=&a->theme;
    wchar_t text[1024],bytes[64];int h=q->mixed && w<430?254:300;
    RECT *rects=p->rects,area={x,y,x+w,y+h};
    ex_arrange(p,area,q->exact);
    if(!p->tilesCount){
        box(c,x,y,w,86,8,theme->surface,theme->line);
        label(c,x+12,y,w-24,86,W("无可绘制的正值","No known positive sizes"),F_BODY,theme->muted,DT_CENTER);h=86;
    }
    size_t tiny=0;uint64_t tinyBytes=0;
    for(size_t i=0;i<p->shown+(p->grouped.combined!=0);i++){
        bool tail=i==p->shown;int id=tail?EX_TAIL:EX_TILE+(int)i;
        const Tile *t=tail?&p->grouped:p->tiles+i;RECT r=rects[i];int rw=r.right-r.left,rh=r.bottom-r.top;
        if(rw<=0||rh<=0){if(!tail){tiny++;tinyBytes+=t->weight;}continue;}
        COLORREF color=tail?semantic(theme,L"unknown"):ex_color(theme,s,&t->row),ink=chart_ink(theme,color);
        box(c,r.left,r.top,rw,rh,0,color,theme->base);
        bool chosen=!tail && p->selection==p->tilePos[i]+1;
        if(tail && p->selection && p->selection<=p->count){
            const ViewRow *selectedRow=p->rows+p->selection-1;
            chosen=q->allocationMap?(selectedRow->known && selectedRow->allocated>0):selectedRow->logical>0;
            for(size_t j=0;chosen && j<i;j++)if(p->selection==p->tilePos[j]+1)chosen=false;
        }
        if((chosen || a->focus==id || a->hot==id || (!tail && hovering(a,p,p->tilePos[i]))) && rw>7 && rh>7){
            box(c,r.left+1,r.top+1,rw-2,3,0,ink,ink);box(c,r.left+1,r.bottom-4,rw-2,3,0,ink,ink);
            box(c,r.left+1,r.top+1,3,rh-2,0,ink,ink);box(c,r.right-4,r.top+1,3,rh-2,0,ink,ink);
        }
        hit(c,tail?EX_TAIL:id,r.left,r.top,rw,rh,true);
        if(rw>48 && rh>22)label(c,r.left+7,r.top+3,rw-14,21,tail?W("其他小文件","Other small items"):t->row.name,F_BODY,ink,0);
        size_text(a,t->weight,bytes,64);
        if(rw>54 && rh>49){
            wchar_t share[40];
            if(tail)swprintf(text,1024,L"%zu  ·  %ls",t->combined,bytes);
            else {
                share_text(share,t->weight,ex_basis(s,q,p,&t->row),true,lower_bound(s,&t->row),partial_base(s,q,p));
                if(rw<148)gui_copy(text,share,1024);
                else swprintf(text,1024,L"%ls  ·  %ls",bytes,share);
            }
            label(c,r.left+7,r.top+25,rw-14,20,text,F_SMALL,ink,0);
        }
        if(!tail && rw>100 && rh>82)
            label(c,r.left+7,r.bottom-29,rw-14,21,row_type(a,s,&t->row),F_SMALL,ink,0);
    }
    y+=h+7;
    const ViewRow *picked=NULL;
    if(p->selection && p->selection<=p->count)picked=p->rows+p->selection-1;
    for(size_t j=0;j<p->shown;j++)
        if(hovering(a,p,p->tilePos[j]))picked=&p->tiles[j].row;
    if(a->hot==EX_TAIL && p->grouped.combined){
        size_text(a,p->grouped.weight,bytes,64);swprintf(text,1024,W("其他小文件  ·  %zu 项  ·  %ls","Other small items  ·  %zu  ·  %ls"),p->grouped.combined,bytes);
    }else if(picked){
        const ViewRow *r=picked;
        if(q->allocationMap && !r->known)swprintf(bytes,64,L"%ls",tr(a,T_unknown));
        else size_text(a,q->allocationMap?r->allocated:r->logical,bytes,64);
        wchar_t percent[40];
        share_text(percent,q->allocationMap?r->allocated:r->logical,ex_basis(s,q,p,r),!q->allocationMap||r->known,lower_bound(s,r),partial_base(s,q,p));
        swprintf(text,1024,L"%ls  ·  %ls  ·  %.800ls",bytes,percent,r->name);
    }else swprintf(text,1024,W("面积按可见项分配 · 零值 %zu · 未知 %zu","Area by visible items · Zero %zu · Unknown %zu"),p->zeros,p->unknown);
    label(c,x,y,w,24,text,F_SMALL,theme->muted,0);y+=28;
    if(p->grouped.combined){
        const Tile *tail=&p->grouped;size_text(a,tail->weight,bytes,64);
        swprintf(text,1024,W("其他小文件 · 查看 %zu 项   ·   %ls  ›","Other small items · %zu   ·   %ls  ›"),tail->combined,bytes);
        button(c,EX_MORE,x,y,w,30,text,0,true);y+=36;
    }
    if(tiny){
        size_text(a,tinyBytes,bytes,64);
        swprintf(text,1024,W("%zu 项小于像素 · %ls · 切至列表查看","%zu subpixel · %ls · View in list"),tiny,bytes);
        label(c,x,y,w,24,text,F_SMALL,theme->muted,0);y+=26;
    }
    /* A wrapping legend is bounded by the visible tiles. */
    int per=w/138;if(per<1)per=1;int step=w/per,pos=0;
    for(size_t i=0;i<p->shown;i++){
        const ViewRow *row=&p->tiles[i].row;if(row->kind==ROW_DIR)continue;
        bool seen=false;
        for(size_t j=0;j<i;j++)if(!wcscmp(row_category(s,row),row_category(s,&p->tiles[j].row)))seen=true;
        if(seen)continue;
        int left=x+(pos%per)*step,top=y+(pos/per)*25;pos++;
        COLORREF color=semantic(theme,row_category(s,row));
        box(c,left,top+7,10,10,3,color,color);
        label(c,left+16,top,step-18,24,row_type(a,s,row),F_SMALL,theme->ink,0);
    }
    return y+((pos+per-1)/per)*25+6;
}
static const wchar_t *const formats[]={L"",L"document",L"image",L"video",L"audio",L"archive",L"executable",L"development"};
static const wchar_t *const limits[]={L"0",L"10MiB",L"100MiB",L"1GiB"};
static int file_tools(Canvas *c,int x,int y,int w,const ViewRequest *q,const Projection *p)
{
    App *a=c->a;const ViewFilter *f=&q->filter;
    wchar_t amount[64],extra[64],lineText[300];
    size_text(a,p->matchedBytes,amount,64);size_text(a,p->redundantBytes,extra,64);
    if(q->page==2)swprintf(lineText,300,W("%zu 个匹配文件  ·  %ls %ls","%zu matching files  ·  %ls %ls"),p->matched,
        f->allocated?W("已知占用","Known usage"):W("文件总大小","Combined size"),amount);
    else swprintf(lineText,300,W("重复文件共 %ls   ·   理论冗余 %ls","Duplicate files %ls   ·   Redundant data %ls"),amount,extra);
    label(c,x,y,w,30,lineText,F_SUBTITLE,a->theme.ink,0);y+=34;
    if(q->page==3)y=line(c,x,y,w,W("硬链接不重复计算。冗余是文件大小，不等于可释放空间。","Hard links count once. Redundant bytes do not predict disk savings."),false);
    if(q->group!=SIZE_MAX)return y+4;
    int cols=w<640?4:8,step=(w+4)/cols;if(step>130)step=130;
    for(int i=0;i<8;i++){
        int left=x+i%cols*step,top=y+i/cols*34;
        button(c,EX_KIND+i,left,top,step-5,29,i?category(a,formats[i]):W("所有文件","All files"),
            !_wcsicmp(f->format,formats[i])?2:0,true);
        if(i && step>=100){COLORREF color=semantic(&a->theme,formats[i]);box(c,left+7,top+11,7,7,3,color,color);}
    }
    y+=34*(8/cols);
    int cell=(w-64)/4;if(cell>101)cell=101;
    label(c,x,y,62,28,W("至少","At least"),F_SMALL,a->theme.muted,0);
    for(int i=0;i<4;i++)button(c,EX_LIMIT+i,x+64+i*cell,y,cell-4,27,i?limits[i]:W("不限","Any"),
        !*f->maximumText && ((!i&&!f->minimum) || !_wcsicmp(f->size,limits[i]))?2:0,true);
    return y+35;
}
static int file_list(Canvas *c,int x,int y,int w,Projection *p)
{
    App *a=c->a;Theme *t=&a->theme;Inventory *s=&a->browser->cache;
    bool wide=w>=660;wchar_t bytes[64],stamp[60],desc[300],name[340];
    for(size_t k=0;k<EX_BATCH && k+p->offset<p->count;k++){
        ViewRow *v=&p->rows[p->offset+k];int id=EX_ROW+(int)k;
        bool group=v->kind==ROW_GROUP;
        int h=wide?58:75;
        if(y+c->yoff>a->height || y+c->yoff+h<0){hit(c,id,x,y,w,h,true);y+=h+3;continue;}
        COLORREF fill=a->hot==id?t->selected:t->surface;
        box(c,x,y,w,h,6,fill,a->focus==id?t->ink:fill);
        label(c,x+6,y,32,h,group?L"\xe76c":L"\xe8a5",F_ICON,ex_color(t,s,v),DT_CENTER);
        if(group){
            swprintf(name,340,W("%.270ls   ·   %llu 个文件","%.270ls   ·   %llu files"),v->name,U(v->files));
            size_text(a,s->data.groups[v->index].redundant_logical,bytes,64);
            swprintf(desc,300,W("展开查看所有位置  ·  冗余 %ls","Expand to view locations  ·  Redundant %ls"),bytes);
        }
        label(c,x+42,y+4,w-(wide?320:165),25,group?name:v->name,F_BODY,t->ink,0);
        ex_date(v->modified,stamp,60);
        label(c,wide?x+w-270:x+42,y+(wide?5:49),wide?144:w-60,22,stamp,F_SMALL,t->muted,0);
        size_text(a,v->logical,bytes,64);
        if(group)swprintf(stamp,60,W("每个 %.40ls","%.40ls each"),bytes);
        label(c,x+w-130,y+4,118,25,group?stamp:bytes,F_BODY,t->ink,DT_RIGHT);
        label(c,x+42,y+28,w-56,21,group?desc:ex_path(v->path),F_SMALL,t->muted,DT_PATH_ELLIPSIS);
        hit(c,id,x,y,w,h,true);y+=h+3;
    }
    return y;
}
static int listing(Canvas *c,int x,int y,int w,Projection *p)
{
    App *a=c->a;Inventory *s=&a->browser->cache;Theme *t=&a->theme;
    bool directory=a->page==1,alloc=directory && a->browser->views[0].allocationMap;
    wchar_t text[740],size[64],share[40];
    if(!p->count)return line(c,x,y,w,a->page==3?W("未发现已验证的重复组","No verified groups match"):
        a->page==2?W("没有匹配的文件，请检查阈值","No matching files. Check the size threshold."):
        W("此层级没有匹配项","No matches at this level"),false);
    uint64_t base=p->denominator;
    int sizeWidth=w>=550?112:85,ratioWidth=w>=550?74:60;
    int meter=w>=710?w/4:w>=422?w/5:0;
    int sz=x+w-sizeWidth-ratioWidth-12,track=sz-meter-12;
    bool narrow=meter==0;
    swprintf(text,740,W("%zu–%zu / %zu 项   ·   匹配 %zu","%zu–%zu of %zu   ·   %zu matches"),
        p->offset+1,p->count-p->offset>EX_BATCH?p->offset+EX_BATCH:p->count,p->count,p->matched);
    label(c,x+4,y,w-8,24,text,F_SMALL,t->muted,0);y+=29;
    if(directory){
        int order=a->browser->views[0].filter.sort;
        bool asc=a->browser->views[0].filter.asc;
        int third=(w+6)/3;
        const wchar_t *keys[]={W("名称","Name"),W("大小","Size"),W("修改时间","Modified")};
        for(int i=0;i<3;i++){
            bool on=i==0?!order:i==1?(order==1||order==2):order==3;
            swprintf(text,740,L"%ls%ls",keys[i],on?(asc?L"  ↑":L"  ↓"):L"");
            button(c,EX_SORT_NAME+i,x+third*i,y,third-6,29,text,on?2:0,true);
        }
        y+=35;
    }else y=file_list(c,x,y,w,p);
    if(directory)for(size_t k=0;k<EX_BATCH && k+p->offset<p->count;k++){
        size_t index=p->offset+k;const ViewRow *r=p->rows+index;int id=EX_ROW+(int)k;
        int h=narrow?54:43;
        bool selected=p->selection==index+1,hover=hovering(a,p,index);
        COLORREF color=ex_color(t,s,r);
        if(directory)base=ex_basis(s,a->browser->views,p,r);
        bool known=!alloc||r->known;
        uint64_t n=alloc?r->allocated:r->logical;

        if(known)size_text(a,n,size,64);else swprintf(size,64,L"%ls",tr(a,T_unknown));
        bool alias=alloc && r->kind==ROW_FILE && r->index<s->data.count && s->data.entries[r->index].owner!=r->index;
        bool partial=directory && lower_bound(s,r);
        if(alias && known)gui_copy(size,W("已计入","Counted"),64);
        if(partial && known){swprintf(text,740,L"≥ %ls",size);gui_copy(size,text,64);}
        share_text(share,n,base,known && !alias,partial,directory && partial_base(s,a->browser->views,p));
        COLORREF fill=hover||selected?t->selected:t->surface;
        box(c,x,y,w,h,5,fill,a->focus==id?t->ink:fill);
        if(selected)box(c,x,y+6,3,h-12,1,t->accent,t->accent);
        int cy=narrow?18:h/2;
        label(c,x+8,y+cy-15,26,30,r->kind==ROW_DIR?L"\xe8b7":L"\xe8a5",F_ICON,color,DT_CENTER);
        const wchar_t *title=r->name;
        label(c,x+42,y+cy-14,track-x-44,28,title,F_BODY,t->ink,0);
        label(c,sz,y+cy-13,sizeWidth,26,size,F_BODY,t->ink,DT_RIGHT);
        label(c,sz+sizeWidth,y+cy-13,ratioWidth,26,share,F_SMALL,t->muted,DT_RIGHT);
        int bw=narrow?w-56:meter;
        if(known && base && n<=base)bar(c,narrow?x+42:track,y+(narrow?37:cy-4),bw,narrow?5:8,ratio_of(n,base),color);
        hit(c,id,x,y,w,h,true);y+=h+3;
    }
    if(p->count>EX_BATCH){
        int ids[]={EX_PREV,EX_NEXT};const wchar_t *names[]={W("上一页","Previous"),W("下一页","Next")};
        bool on[]={p->offset>0,p->count-p->offset>EX_BATCH};y=toolbar(c,x,y+4,w,ids,names,on,2);
    }
    return y;
}
int ex_draw(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Browser *b=a->browser;if(!b)return y;
    bool busy=ex_busy(a)||a->job.thread;
    Inventory *s=&b->cache;ViewRequest *q=&b->views[a->page-1];Projection *p=&b->pages[a->page-1];
    bool same=s->scope && b->scope && !wcscmp(s->scope,b->scope);wchar_t text[1024];
    bool usable=same && !s->stale && (s->data.progress.phase==DSVM_DONE || s->data.progress.phase==DSVM_INCOMPLETE);
    if(a->page==1 && (!usable || b->views[0].expanded))y=im_modes(c,x,y,w,same && !s->verified && !busy?&s->data.index:NULL,a->job.thread || (b->thread && b->scan));
    int ids[]={EX_SCOPE,EX_SCAN,busy?EX_CANCEL:EX_FILTER};
    const wchar_t *names[]={W("选择位置…","Choose locations…"),a->page==3?W("检测重复文件","Find duplicates"):same?tr(a,T_scanAgain):tr(a,T_start),busy?tr(a,T_cancel):W("筛选与排序…","Filters & sort…")};
    bool on[]={!busy,!busy && !a->report && b->scope && *b->scope,busy||usable};y=toolbar(c,x,y,w,ids,names,on,3);
    if(recent_busy(a) && !s->scope)return line(c,x,y,w,recent_state(a),true);
    if(!b->scope || !*b->scope)return line(c,x,y,w,W("尚未选择范围。请先选择本地目录或卷。","Choose local folders or volumes to start."),true);
    if(same && a->page==1 && !busy){
        button(c,EX_PARENT,x+w-110,y,110,25,b->views[0].expanded?W("收起信息","Less"):W("扫描信息","Scan info"),0,true);
    }
    const wchar_t *nl=wcspbrk(b->scope,L"\r\n");
    if(nl) {
        size_t length=(size_t)(nl-b->scope);if(length>860)length=860;
        swprintf(text,1024,L"%.*ls  ·  %ls",(int)length,b->scope,W("多个位置","Multiple locations"));
    }
    if(!usable || a->page!=1 || busy || q->expanded)
        label(c,x,y,w-(same&&a->page==1&&!busy?118:0),25,nl?text:b->scope,F_SMALL,a->theme.muted,DT_PATH_ELLIPSIS);
    else label(c,x,y,w-118,25,phase_text(a,s->data.progress.phase),F_SMALL,a->theme.muted,0);
    y+=30;
    if(busy) {
        Snapshot curr;
        if(b->thread){AcquireSRWLockShared(&b->lock);curr=b->status;ReleaseSRWLockShared(&b->lock);}else curr=a->display;
        swprintf(text,1024,L"%ls  ·  %llu %ls",phase_text(a,curr.counts.phase),U(curr.counts.files),tr(a,T_files));
        y=line(c,x,y,w,text,true);label(c,x,y,w,22,curr.path,F_SMALL,a->theme.muted,DT_PATH_ELLIPSIS);return y+26;
    }
    if(!same)return line(c,x,y,w,W("所选范围尚未扫描。请启动分析。","Selected scopes have no snapshot. Start analysis."),true);
    if(s->restored || q->expanded){
        swprintf(text,1024,W("上次分析 %04u/%02u/%02u %02u:%02u   ·   %ls","Last analyzed %04u/%02u/%02u %02u:%02u   ·   %ls"),
            s->at.wYear,s->at.wMonth,s->at.wDay,s->at.wHour,s->at.wMinute,s->verified?
            W("路径和内容仅在当时验证","Paths and matches verified at that time"):W("已保存的记录，可能已变化","Saved information may have changed"));
        y=line(c,x,y,w,text,false);
    }
    if(a->page!=1 && same){
        button(c,EX_PARENT,x,y,138,27,q->expanded?W("收起分析信息","Less info"):W("分析信息","Analysis info"),0,true);y+=32;
    }
    if(q->expanded || a->history->thread)y=hu_savebar(c,x,y,w);
    if(s->status.code || *s->status.issuePath || s->data.progress.phase==DSVM_INCOMPLETE) {
        const wchar_t *why=s->status.code==ERROR_ACCESS_DENIED?W("部分文件没有访问权限","Access was denied for some files"):
            s->status.code==ERROR_SHARING_VIOLATION?W("部分文件或目录正在使用","Some files or folders were in use"):
            s->status.code==ERROR_FILE_NOT_FOUND || s->status.code==ERROR_PATH_NOT_FOUND?W("扫描时部分位置已不存在","Some locations disappeared during the scan"):
            W("部分项目无法分析，结果可能不完整","Some items could not be analyzed. Results may be incomplete.");
        y=line(c,x,y,w,why,false);
        if(q->expanded){
            swprintf(text,1024,L"%ls %llu  ·  %ls %llu  ·  Win32 %lu",tr(a,T_errors),U(s->data.progress.errors),tr(a,T_skips),U(s->data.progress.skipped_dirs+s->data.progress.skipped_files),s->status.code);
            y=line(c,x,y,w,text,false);label(c,x,y,w,25,s->status.issuePath,F_SMALL,a->theme.muted,DT_PATH_ELLIPSIS);y+=28;
        }
    }
    if(s->stale)return line(c,x,y,w,W("设备发生变化。请重新扫描以更新快照。","Storage changed. Rescan to refresh the snapshot."),true);
    if(!usable)return line(c,x,y,w,W("没有可查看的结果，可以重新分析。","No results available. Run the analysis again."),false);
    if(a->page==3 && !s->verified)return line(c,x,y,w,W("当前快照只含元数据。启动重复检测并确认读取内容。","This snapshot contains metadata only. Start duplicate detection to verify content."),true);
    if(!p->ready || p->error)return line(c,x,y,w,p->error==ERROR_CANCELLED?tr(a,T_cancelled):p->error?tr(a,T_scanError):W("正在准备视图…","Preparing view…"),false);
    if(a->page==1){
        size_t dir=q->directory;bool actual=dir<s->data.dir_count;
        button(c,EX_UP,x,y,56,32,W("上级","Up"),0,actual);
        button(c,EX_CRUMB,x+62,y,w-148,32,actual?ex_path(s->data.dirs[dir].directory.path):W("扫描范围","Roots"),0,true);
        button(c,EX_TREE,x+w-80,y,80,32,W("目录树","Tree"),0,true);y+=40;
        int ids2[]={EX_LIST,EX_MAP,EX_MIX,EX_METRIC};
        const wchar_t *tabs[]={W("列表","List"),W("空间分布图","Space map"),W("混合","Split"),
            q->allocationMap?(q->relative?W("占当前目录","Folder share"):W("占磁盘容量","Disk share")):W("文件大小","File size")};
        for(int i=0;i<4;i++){
            bool chosen=i==0?(!q->mixed&&!q->map):i==1?q->map:i==2?q->mixed:q->allocationMap;
            button(c,ids2[i],x+i*(w+6)/4,y,(w+6)/4-6,32,tabs[i],chosen?2:0,true);
        }
        y+=42;
        wchar_t amount[64];size_text(a,p->denominator,amount,64);
        if(q->allocationMap && actual && !ex_directory_known(s,dir))swprintf(amount,64,L"%ls",tr(a,T_unknown));
        const wchar_t *basis=q->allocationMap?W("已知实际占用","Known disk usage"):W("当前目录大小","Folder size");
        if(!actual && q->allocationMap && !q->relative){basis=W("各磁盘分别计算占比","Share of each drive");*amount=0;}
        if(q->allocationMap && actual && !q->relative){
            const DsvmVolume *vol=ex_volume(s,s->data.dirs[dir].directory.path);
            basis=W("卷总容量","Drive capacity");
            if(vol && vol->total)size_text(a,vol->total,amount,64);else gui_copy(amount,tr(a,T_unknown),64);
        }else if(partial_base(s,q,p))basis=W("已知部分 · 占比为近似值","Known subset · approximate shares");
        swprintf(text,1024,L"%ls  %ls    ·    %zu %ls    %zu %ls",basis,amount,p->directDirs,tr(a,T_dirs),p->directFiles,tr(a,T_files));
        if(w<585){
            swprintf(text,1024,L"%ls  %ls",basis,amount);
            label(c,x,y,w-115,24,text,F_BODY,a->theme.ink,0);
            swprintf(text,1024,L"%zu %ls    %zu %ls",p->directDirs,tr(a,T_dirs),p->directFiles,tr(a,T_files));
            label(c,x,y+24,w,22,text,F_SMALL,a->theme.muted,0);
        }else label(c,x,y,w-115,30,text,F_BODY,a->theme.ink,0);
        button(c,EX_DETAILS,x+w-110,y,110,30,W("目录详情","Details"),0,actual);y+=w<585?50:34;
        if(q->allocationMap && p->unknown){
            swprintf(text,1024,L"%ls  %zu",tr(a,T_unknownFiles),p->unknown);y=line(c,x,y,w,text,false);
        }
        if(p->selection && p->selection<=p->count){
            const ViewRow *picked=p->rows+p->selection-1;
            wchar_t stamp[48];ex_date(picked->modified,stamp,48);
            swprintf(text,1024,L"%ls  ·  %ls  ·  %.700ls",row_type(a,s,picked),stamp,picked->name);
            label(c,x,y,w-112,30,text,F_SMALL,a->theme.ink,0);
            button(c,EX_PICK,x+w-110,y,110,30,picked->kind==ROW_DIR?W("进入文件夹","Open folder"):W("文件详情","File details"),0,true);y+=36;
        }
        else {
            label(c,x,y,w,28,W("单击选择，双击进入或查看详情","Select a row, double-click to open or inspect"),F_SMALL,a->theme.muted,0);y+=36;
        }
        if(q->allocationMap && (s->data.unknown_identity || s->data.unique_logical!=s->data.progress.logical))
            y=line(c,x,y,w,W("硬链接只计一次，身份不明的文件不计入已知占用","Hard links count once. Files with unknown identity are excluded."),false);
        if(q->map || q->mixed){
            button(c,EX_PRECISE,x,y,132,30,q->exact?W("精确比例","Exact scale"):W("易读模式","Readable"),2,true);
            label(c,x+144,y,w-144,30,q->exact?W("按可见项容量绘制","Area follows visible bytes"):W("小项放大或合并，容量不变","Small items enlarged or grouped"),F_SMALL,a->theme.muted,0);y+=32;
            const wchar_t *scope=q->allocationMap && !q->relative?W("占所属卷总容量","of total drive capacity"):W("占当前目录","of current folder");
            swprintf(text,1024,W("面积按可见项 · 百分比%ls · 零值 %zu · 未知 %zu","Visible area · %% %ls · Zero %zu · Unknown %zu"),scope,p->zeros,p->unknown);
            y=line(c,x,y,w,text,false);
        }
        if(q->map)return draw_map(c,x,y+4,w,p,q);
        if(q->mixed){
            if(w>=740){
                int left=w*55/100;
                int end=listing(c,x,y,left,p);
                int other=draw_map(c,x+left+16,y+4,w-left-16,p,q);return end>other?end:other;
            }
            y=draw_map(c,x,y+4,w,p,q);
        }
    }
    if(a->page>=2)y=file_tools(c,x,y,w,q,p);
    if(a->page==3 && q->group!=SIZE_MAX) {
        int nav[]={EX_BACK,EX_DETAILS};const wchar_t *labs[]={W("收起分组","Collapse group"),W("分组详情…","Group details…")};bool on2[]={true,true};
        y=toolbar(c,x,y,w,nav,labs,on2,2);
    }
    return listing(c,x,y,w,p);
}
bool ex_select(App *a,int id)
{
    if(a->page!=1 || !a->browser || a->dialog || a->product->panel || ex_busy(a) || a->job.thread)return false;
    Browser *b=a->browser;Projection *p=b->pages;
    if(!p->ready || p->error || b->cache.stale)return false;
    size_t pos;
    if(id>=EX_ROW && id<EX_ROW+EX_BATCH)pos=p->offset+(size_t)(id-EX_ROW);
    else if(id>=EX_TILE && id<EX_TILE+EX_TILES-1 && (size_t)(id-EX_TILE)<(p->laidOut?p->shown:p->tilesCount)){
        pos=p->tilePos[id-EX_TILE];p->offset=pos-pos%EX_BATCH;
    }else return false;
    if(pos>=p->count)return false;
    p->selection=pos+1;gui_redraw(a);return true;
}
void ex_action(App *a,int id)
{
    Browser *b=a->browser;if(!b||a->page<1||a->page>3)return;
    ViewRequest *q=b->views+a->page-1;Projection *p=b->pages+a->page-1;Inventory *s=&b->cache;
    if(id==EX_CANCEL){ex_cancel(a);job_cancel(a);return;}
    if(ex_busy(a)||a->job.thread)return;
    if(id==EX_SCOPE || id==EX_FILTER){ex_controls(a,id);if(id==EX_SCOPE && !ex_restore(a,b->scope))recent_visit(a,true);}
    else if(id==EX_SCAN && b->scope && *b->scope) {
        const wchar_t *ask=a->page==3?W("允许读取以下范围内的文件内容，计算 SHA-256 并逐字节比对？","Allow reading file contents in these scopes for SHA-256 and byte verification?"):
            W("开始对以下范围进行只读元数据扫描？","Start a read-only metadata scan of these scopes?");
        size_t n=wcslen(ask)+wcslen(b->scope)+5;wchar_t *msg=calloc(n,sizeof(*msg));
        if(msg) {swprintf(msg,n,L"%ls\r\n\r\n%ls",ask,b->scope);
            int answer=gui_message(a,msg,W("等待确认","Awaiting confirmation"),MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION);free(msg);
            if(answer==IDYES && !ex_scan(a)){a->banner=T_scanError;a->notice[0]=0;}}
    } else if(!p->ready || !s->scope || !b->scope || wcscmp(s->scope,b->scope) || s->stale)return;
    else if(id==EX_UP && q->directory<s->data.dir_count) {q->directory=s->data.dirs[q->directory].directory.parent;ex_projection_free(p);}
    else if(id==EX_TREE || id==EX_CRUMB)ex_tree(a,id==EX_CRUMB);
    else if(id==EX_PARENT)q->expanded=!q->expanded;
    else if(id==EX_PRECISE){q->exact=!q->exact;p->laidOut=false;gui_redraw(a);return;}
    else if(id==EX_MAP){q->map=!q->map;q->mixed=false;}
    else if(id==EX_LIST || id==EX_MIX){q->map=false;q->mixed=id==EX_MIX;}
    else if((id==EX_TAIL || id==EX_MORE) && p->grouped.combined && p->groupedFirst<p->count){
        p->offset=p->groupedFirst-p->groupedFirst%EX_BATCH;p->selection=p->groupedFirst+1;
        q->map=false;q->mixed=false;
    }
    else if(id>=EX_SORT_NAME && id<=EX_SORT_TIME && a->page==1){
        int sort=id==EX_SORT_NAME?0:id==EX_SORT_TIME?3:q->allocationMap?2:1;
        q->filter.asc=q->filter.sort==sort?!q->filter.asc:sort==0;
        q->filter.sort=sort;ex_projection_free(p);
    }
    else if(id==EX_METRIC){
        if(q->allocationMap && !q->relative)q->relative=true;
        else {q->relative=false;q->allocationMap=!q->allocationMap;}
        if(q->filter.sort==1||q->filter.sort==2)q->filter.sort=q->allocationMap?2:1;
        ex_projection_free(p);}
    else if(id>=EX_KIND && id<EX_KIND+8 && a->page>=2){
        gui_copy(q->filter.format,formats[id-EX_KIND],180);q->group=SIZE_MAX;ex_projection_free(p);
    }
    else if(id>=EX_LIMIT && id<EX_LIMIT+4 && a->page>=2){
        gui_copy(q->filter.size,limits[id-EX_LIMIT],64);
        if(!dsvm_parse_bytes(q->filter.size,&q->filter.minimum))q->filter.minimum=0;
        q->filter.maximum=0;*q->filter.maximumText=0;q->group=SIZE_MAX;ex_projection_free(p);
    }
    else if(id==EX_BACK){q->group=SIZE_MAX;ex_projection_free(p);}
    else if(id==EX_PREV && p->offset>=EX_BATCH)p->offset-=EX_BATCH;
    else if(id==EX_NEXT && p->count-p->offset>EX_BATCH)p->offset+=EX_BATCH;
    else if(id==EX_DETAILS) {
        ViewRow r={0};
        if(a->page==3 && q->group<s->data.group_count) {r.kind=ROW_GROUP;r.index=q->group;r.logical=s->data.entries[s->data.groups[r.index].members[0]].file.logical_bytes;}
        else if(a->page==1 && q->directory<s->data.dir_count) {DsvmAnalysisDir *d=s->data.dirs+q->directory;
            r.kind=ROW_DIR;r.index=q->directory;r.path=d->directory.path;r.logical=d->directory.tree_bytes;r.known=ex_directory_known(s,q->directory);r.allocated=d->path_allocated;r.modified=ex_time(d->directory.modified);}
        else return;
        ex_details(a,&r);
    } else {
        ViewRow *row=NULL;
        if(id>=EX_ROW && id<EX_ROW+EX_BATCH && p->offset+(size_t)(id-EX_ROW)<p->count)row=&p->rows[p->offset+(size_t)(id-EX_ROW)];
        if(id>=EX_TILE && id<EX_TILE+EX_TILES-1 && (size_t)(id-EX_TILE)<(p->laidOut?p->shown:p->tilesCount))row=&p->tiles[id-EX_TILE].row;
        if(id==EX_PICK && p->selection && p->selection<=p->count)row=p->rows+p->selection-1;
        if(!row)return;
        if(row->kind==ROW_DIR){q->directory=row->index;ex_projection_free(p);}
        else if(row->kind==ROW_GROUP){q->group=row->index;ex_projection_free(p);}
        else ex_details(a,row);
    }
    if((id==EX_NEXT || id==EX_PREV) && a->page>=2 && !a->scroll && !a->product->hover && a->hot<0){
        for(size_t j=0;j<a->hitCount;j++)if(a->hits[j].id==EX_ROW){
            RECT list=a->hits[j].rect;list.top-=gui_scale(a,32);list.bottom=gui_scale(a,a->height);
            InvalidateRect(a->hwnd,&list,FALSE);return;
        }
    }
    a->scroll=0;a->hot=-1;ex_query(a);gui_redraw(a);
}
