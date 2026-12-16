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
#include "hub.h"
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
    if(r->kind==ROW_FILE&&sm_same(a)&&r->index<a->sem->display.result.count){
        const DsvmSemantic *result=&a->sem->display.result;
        const SemFile *item=result->rows+r->index;
        bool zh=*W("中","en")==L'中';
        if(sem_known(item->facts[SL_TYPE]))return sem_type_name(item->facts[SL_TYPE].value,zh);
        if(sem_known(item->facts[SL_FORMAT]))return sem_format_friendly(item->facts[SL_FORMAT].value,zh);
        if(sem_conflict(item->facts[SL_TYPE]))return W("待核对","Needs review");
        return W("待确定","Unverified");
    }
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
    if(!known || !base || n>base || (lower&&!n))gui_copy(out,L"—",40);
    else if(n && ratio_of(n,base)<.0001)gui_copy(out,lower||subset?L"≈ <0.01%":L"<0.01%",40);
    else if(n && ratio_of(n,base)<.01)swprintf(out,40,L"%ls%.2f%%",subset?L"≈ ":lower?L"≥ ":L"",100*ratio_of(n,base));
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
/* Disk share always uses the unique allocation on the row's own volume,
   even when the map is switched to logical sizes or a parent-relative view. */
static void disk_share(const Inventory *s,const ViewRow *r,wchar_t pct[40])
{
    const DsvmVolume *v=ex_volume(s,r->path);
    bool known=false;uint64_t bytes=0;
    if(v&&v->total&&v->used<=v->total){
        if(r->kind==ROW_FILE&&r->index<s->data.count){
            const DsvmEntry *e=s->data.entries+r->index;
            if(e->file.identity_known&&e->owner!=r->index&&e->owner<s->data.count){
                gui_copy(pct,L"—",40);return;
            }
            known=e->file.identity_known&&sem_allocation(&s->data,r->index)==SA_ALLOCATED;
            bytes=sem_charge(&s->data,r->index);
        }else if(r->kind==ROW_DIR&&r->index<s->data.dir_count){
            known=ex_directory_known(s,r->index);bytes=s->data.dirs[r->index].unique_allocated;
            if(wcslen(ex_path(r->path))==3){bytes=v->used;known=true;}
        }
    }
    share_text(pct,bytes,v?v->total:0,known,lower_bound(s,r),false);
}
static void usage_text(App *a,const Inventory *s,const ViewRow *r,wchar_t *out,size_t cap)
{
    bool zh=*W("中","en")==L'中';
    if(r->kind==ROW_DIR){
        if(!r->files){gui_copy(out,W("未统计到文件","No files recorded"),cap);return;}
        if(sm_same(a)&&r->index<a->sem->display.result.dir_count){
            const DsvmSemantic *res=&a->sem->display.result;
            const SemDir *d=res->dirs+r->index;unsigned primary=sem_majority(d);
            const wchar_t *place=d->dominant_scope&&d->dominant_scope<=res->product_count?
                sem_scope_title(res,d->dominant_scope):L"";
            const wchar_t *what=primary?sem_use_name(primary,zh):d->known_count?
                W("多种用途","Mixed uses"):W("用途待确认","Purpose unknown");
            swprintf(out,cap,L"%ls%ls%ls%.140ls",primary?W("主要为","Mostly "):L"",what,
                place&&*place?W("  ·  位于 ","  ·  In "):L"",place?place:L"");
            return;
        }
        swprintf(out,cap,W("含 %llu 个文件，待识别用途","%llu files, purpose pending"),U(r->files));return;
    }
    if(sm_same(a)&&r->index<a->sem->display.result.count){
        const DsvmSemantic *res=&a->sem->display.result;
        const SemFile *f=res->rows+r->index;
        if(sem_conflict(f->facts[SL_USE]))gui_copy(out,W("证据冲突，用途待查","Conflicting evidence"),cap);
        else if(sem_known(f->facts[SL_USE])||sem_known(f->facts[SL_DETAIL]))sem_description(res,f,zh,out,cap);
        else if(sem_known(f->owner_fact)){
            const wchar_t *who=sem_scope_title(res,f->owner_fact.value);
            swprintf(out,cap,W("用途待确认  ·  %.150ls","Purpose unknown  ·  %.150ls"),who?who:L"");
        }else gui_copy(out,W("用途待确认","Purpose unknown"),cap);
        return;
    }
    if(r->index<s->data.count&&s->data.entries[r->index].usage<s->data.usage_count){
        const wchar_t *name=s->data.usage[s->data.entries[r->index].usage].name;
        swprintf(out,cap,W("初步分类  ·  %.140ls","Preliminary  ·  %.140ls"),category(a,name));return;
    }
    gui_copy(out,W("用途待确认","Purpose unknown"),cap);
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
        if(!tail && rw>100 && rh>82){
            bool semantic_row=sm_hint(a,&t->row,text,1024);
            label(c,r.left+7,r.bottom-29,rw-14,21,semantic_row?text:row_type(a,s,&t->row),F_SMALL,ink,0);
        }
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
        wchar_t description[520]={0},total[40];disk_share(s,r,total);usage_text(a,s,r,description,520);
        swprintf(text,1024,W("%ls  ·  占整盘 %ls  ·  %.90ls  ·  %.350ls  ·  %.220ls","%ls  ·  %ls of drive  ·  %.90ls  ·  %.350ls  ·  %.220ls"),
            bytes,total,row_type(a,s,r),description,r->name);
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
            const DsvmGroup *g=s->data.groups+v->index;
            wchar_t example[560]={0};
            ViewRow sample={0};sample.kind=ROW_FILE;
            if(g->count)sample.index=g->members[0];
            if(g->count&&sm_hint(a,&sample,example,560))
                swprintf(desc,300,W("首个文件  ·  %.182ls   ·   冗余 %ls，展开核对各位置","First file  ·  %.182ls   ·   %ls redundant. Expand for locations"),example,bytes);
            else swprintf(desc,300,W("展开查看所有位置  ·  冗余 %ls","Expand to view locations  ·  Redundant %ls"),bytes);
        }
        label(c,x+42,y+4,w-(wide?320:165),25,group?name:v->name,F_BODY,t->ink,0);
        ex_date(v->modified,stamp,60);
        label(c,wide?x+w-270:x+42,y+(wide?5:49),wide?144:w-60,22,stamp,F_SMALL,t->muted,0);
        size_text(a,v->logical,bytes,64);
        if(group)swprintf(stamp,60,W("每个 %.40ls","%.40ls each"),bytes);
        label(c,x+w-130,y+4,118,25,group?stamp:bytes,F_BODY,t->ink,DT_RIGHT);
        wchar_t hint[600];
        const wchar_t *sub=group?desc:sm_hint(a,v,hint,600)?hint:ex_path(v->path);
        label(c,x+42,y+28,w-56,21,sub,F_SMALL,t->muted,DT_PATH_ELLIPSIS);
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
    bool wide=w>=635,extra=w>=785&&a->browser->views[0].directory<s->data.dir_count;
    int sx=x+w-215-(extra?80:0),ux=x+38+(sx-x-38)*53/100;
    int nameWidth=(wide?ux:sx)-x-47;
    swprintf(text,740,W("%zu–%zu / %zu 项   ·   匹配 %zu","%zu–%zu of %zu   ·   %zu matches"),
        p->offset+1,p->count-p->offset>EX_BATCH?p->offset+EX_BATCH:p->count,p->count,p->matched);
    if(!directory||p->count>EX_BATCH||p->count!=p->matched){label(c,x+4,y,w-8,24,text,F_SMALL,t->muted,0);y+=26;}
    if(directory){
        int order=a->browser->views[0].filter.sort;
        bool asc=a->browser->views[0].filter.asc;
        const wchar_t *keys[]={wide?W("名称 / 类型","Name / Type"):W("名称","Name"),alloc?W("实际占用","On disk"):W("文件大小","File size"),W("修改时间","Modified")};
        int at[]={x+6,sx,wide?ux+(sx-ux)/3:x+94},width[]={wide?ux-x-12:86,96,wide?(sx-ux)*2/3-4:sx-x-97};
        for(int i=0;i<3;i++){
            bool on=i==0?!order:i==1?(order==1||order==2):order==3;
            swprintf(text,740,L"%ls%ls",keys[i],on?(asc?L" ↑":L" ↓"):L"");
            int id=EX_SORT_NAME+i;
            if(width[i]<16)continue;
            if(a->hot==id||a->focus==id)box(c,at[i],y,width[i],27,6,t->selected,a->focus==id?t->ink:t->selected);
            label(c,at[i]+2,y,width[i]-4,27,text,F_SMALL,on?t->ink:t->muted,i==1?DT_RIGHT:0);
            hit(c,id,at[i],y,width[i],27,true);
        }
        if(wide)label(c,ux,y,(sx-ux)/3,27,W("用途","Use"),F_SMALL,t->muted,0);
        label(c,sx+96,y,73,27,W("占整盘","% drive"),F_SMALL,t->muted,DT_RIGHT);
        if(extra)label(c,sx+173,y,76,27,alloc?W("占本层","% folder"):W("大小占比","% by size"),F_SMALL,t->muted,DT_RIGHT);
        y+=30;
    }else y=file_list(c,x,y,w,p);
    if(directory)for(size_t k=0;k<EX_BATCH && k+p->offset<p->count;k++){
        size_t index=p->offset+k;const ViewRow *r=p->rows+index;
        int id=EX_ROW+(int)k,open=EX_ENTER+(int)k;
        bool selected=p->selection==index+1,hover=hovering(a,p,index)||a->hot==open;
        bool folder=r->kind==ROW_DIR;
        bool known=!alloc||r->known,alias=alloc&&!folder&&r->index<s->data.count&&
            s->data.entries[r->index].owner!=r->index&&s->data.entries[r->index].owner<s->data.count;
        bool partial=lower_bound(s,r);
        uint64_t n=alloc?r->allocated:r->logical;
        if(known)size_text(a,n,size,64);else gui_copy(size,W("占用未知","Unknown"),64);
        if(alias&&known)gui_copy(size,W("已计入","Counted"),64);
        if(partial&&known){swprintf(text,740,L"≥ %ls",size);gui_copy(size,text,64);}
        wchar_t drive[40],use[520]={0};
        disk_share(s,r,drive);usage_text(a,s,r,use,520);
        int h=wide?58:67,cy=wide?27:16;
        COLORREF fill=hover||selected?t->selected:t->surface;
        COLORREF color=ex_color(t,s,r);
        box(c,x,y,w,h,7,fill,a->focus==id?t->ink:fill);
        if(selected)box(c,x,y+6,3,h-12,1,t->accent,t->accent);
        label(c,x+6,y+cy-15,28,30,folder?L"\xe8b7":L"\xe8a5",F_ICON,color,DT_CENTER);
        label(c,x+38,y+4,nameWidth,24,r->name,F_BODY,t->ink,0);
        const wchar_t *kind=row_type(a,s,r);
        if(wide){
            label(c,x+38,y+29,nameWidth,20,kind,F_SMALL,t->muted,0);
            label(c,ux,y+3,sx-ux-9,24,use,F_SMALL,t->ink,0);
            if(folder)swprintf(text,740,W("含子目录共 %llu 个文件","%llu files in tree"),U(r->files));
            else{
                wchar_t stamp[48];ex_date(r->modified,stamp,48);
                swprintf(text,740,W("修改时间  %ls","Modified  %ls"),!wcscmp(stamp,L"unknown")?W("未知","Unknown"):stamp);
            }
            label(c,ux,y+29,sx-ux-6,21,text,F_SMALL,t->muted,0);
        }else{
            swprintf(text,740,L"%ls  ·  %.490ls",kind,use);
            label(c,x+38,y+29,w-87,22,text,F_SMALL,t->muted,0);
        }
        label(c,sx,y+cy-13,96,26,size,F_SMALL,t->ink,DT_RIGHT);
        label(c,sx+96,y+cy-13,73,26,drive,F_BODY,t->ink,DT_RIGHT);
        if(extra){
            share_text(share,n,p->denominator,known&&!alias,partial,partial_base(s,a->browser->views,p));
            label(c,sx+173,y+cy-13,76,26,share,F_SMALL,t->muted,DT_RIGHT);
        }
        const DsvmVolume *vol=ex_volume(s,r->path);
        uint64_t disk=vol?vol->total:0;
        if(disk&&*drive!=L'—'){
            uint64_t bytes=folder?s->data.dirs[r->index].unique_allocated:sem_charge(&s->data,r->index);
            if(folder&&wcslen(ex_path(r->path))==3)bytes=vol->used;
            rc_track(c,wide?sx+18:x+38,y+(wide?46:55),wide?150:w-90,4,ratio_of(bytes,disk),color);
        }
        hit(c,id,x,y,w-39,h,true);
        rc_link(c,open,x+w-38,y+(h-34)/2,35,34,folder?L"›":L"…",a->focus==open);
        y+=h+4;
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
    bool compact=usable&&a->page==1&&!busy&&!q->expanded;
    if(recent_busy(a)&&(!s->scope||!same))return line(c,x,y,w,recent_state(a),true);
    if(a->page==1&&!busy&&!same&&b->scope&&wcslen(b->scope)==3&&b->scope[1]==L':'&&b->scope[2]==L'\\'){
        int k=b->scope[0]-L'A';
        if(k>=0&&k<26&&a->present[k]){
            const DsvmVolume *v=a->volumes+k;Theme *t=&a->theme;
            box(c,x,y,w,182,12,t->surface,t->line);
            swprintf(text,1024,L"%lc:   %ls",L'A'+k,v->label);
            label(c,x+17,y+12,w-34,31,text,F_SUBTITLE,t->ink,0);
            label(c,x+17,y+49,w-34,24,a->results[k].scope?
                W("上次只保留了汇总或局部清单。扫描整盘后可逐层浏览。","Only a summary or partial list is available. Scan this drive to explore."):
                W("先扫描这个盘，就能逐层查看文件夹和文件。","Scan this drive to browse its folders and files."),F_BODY,t->ink,0);
            label(c,x+17,y+81,w-34,24,a->prefs.skipInsights?
                W("当前只建立清单，之后可单独识别用途。","Inventory only. You can identify files later."):
                W("只读分析，文件留在本机。","Read-only analysis. Files stay on this computer."),F_SMALL,t->muted,0);
            if(a->prefs.skipInsights)gui_copy(text,W("仅扫描清单","List files only"),1024);
            else swprintf(text,1024,W("开始%ls分析","Start %ls scan"),sm_mode(a,a->sem?a->sem->mode:SEM_SMART));
            int step=(w-40)/2;
            button(c,EX_SCAN,x+16,y+124,step,36,text,1,v->accessible&&*v->guid&&v->type!=DRIVE_REMOTE&&!sm_busy(a)&&!a->report&&!recent_busy(a));
            button(c,EX_SCOPE,x+24+step,y+124,step,36,W("更换位置","Change location"),0,true);
            return y+194;
        }
    }
    if(a->page==1 && (!usable || b->views[0].expanded))y=im_modes(c,x,y,w,same && !s->verified && !busy?&s->data.index:NULL,a->job.thread || (b->thread && b->scan));
    int ids[]={EX_SCOPE,EX_SCAN,busy?EX_CANCEL:EX_FILTER};
    const wchar_t *names[]={W("选择位置…","Choose locations…"),a->page==3?W("检测重复文件","Find duplicates"):same?tr(a,T_scanAgain):tr(a,T_start),busy?tr(a,T_cancel):W("筛选与排序…","Filters & sort…")};
    bool on[]={!busy,!busy && !sm_busy(a) && !a->report && b->scope && *b->scope,busy||usable};
    if(compact){
        bool reuse=sm_same(a)&&a->sem->mode!=a->sem->display.result.mode&&sm_can_use(a);
        int step=(w+6)/4;
        if(reuse){
            swprintf(text,1024,W("用%ls模式分析","Apply %ls"),sm_mode(a,a->sem->mode));
            names[1]=text;ids[1]=SM_USE_CACHE;
        }
        for(int i=0;i<3;i++)button(c,ids[i],x+step*i,y,step-6,29,names[i],i==1&&reuse?1:0,on[i]);
        button(c,EX_PARENT,x+step*3,y,step-6,29,W("扫描信息","Scan info"),0,true);
        y+=36;
    }else y=toolbar(c,x,y,w,ids,names,on,3);
    if(!b->scope || !*b->scope)return line(c,x,y,w,W("尚未选择范围。请先选择本地目录或卷。","Choose local folders or volumes to start."),true);
    if(!compact && same && a->page==1 && !busy){
        button(c,EX_PARENT,x+w-110,y,110,25,b->views[0].expanded?W("收起信息","Less"):W("扫描信息","Scan info"),0,true);
    }
    const wchar_t *nl=wcspbrk(b->scope,L"\r\n");
    if(nl) {
        size_t length=(size_t)(nl-b->scope);if(length>860)length=860;
        swprintf(text,1024,L"%.*ls  ·  %ls",(int)length,b->scope,W("多个位置","Multiple locations"));
    }
    if(!compact){
        label(c,x,y,w-(same&&a->page==1&&!busy?118:0),25,nl?text:b->scope,F_SMALL,a->theme.muted,DT_PATH_ELLIPSIS);
        y+=30;
    }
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
    if(a->page==3 && !s->verified)return line(c,x,y,w,W("尚未比对重复内容。启动重复检测时需确认读取文件。","Duplicates have not been verified. Confirm content access to compare files."),true);
    if(!p->ready || p->error)return line(c,x,y,w,p->error==ERROR_CANCELLED?tr(a,T_cancelled):p->error?tr(a,T_scanError):W("正在准备视图…","Preparing view…"),false);
    if(a->page!=1)y=sm_progress_line(c,x,y,w);
    if(a->page==1){
        size_t dir=q->directory;bool actual=dir<s->data.dir_count;
        button(c,EX_UP,x,y,56,32,W("上级","Up"),0,actual);
        button(c,EX_CRUMB,x+62,y,w-148,32,actual?ex_path(s->data.dirs[dir].directory.path):W("扫描范围","Roots"),0,true);
        button(c,EX_TREE,x+w-80,y,80,32,W("目录树","Tree"),0,true);y+=40;
        bool join=w>=884&&sm_same(a)&&!sm_background(a)&&!b->cache.insightsPending&&!q->expanded;
        int split=join?w*46/100:w;
        int controlsEnd=sm_directory(c,join?x+split+8:x,y,join?w-split-8:w);
        if(!join)y=controlsEnd;
        int ids2[]={EX_LIST,EX_MAP,EX_MIX,EX_METRIC};
        const wchar_t *tabs[]={W("列表","List"),W("空间分布图","Space map"),W("混合","Split"),
            q->allocationMap?(q->relative?W("占当前目录","Folder share"):W("占磁盘容量","Disk share")):W("文件大小","File size")};
        for(int i=0;i<4;i++){
            bool chosen=i==0?(!q->mixed&&!q->map):i==1?q->map:i==2?q->mixed:q->allocationMap;
            button(c,ids2[i],x+i*(split+6)/4,y,(split+6)/4-6,30,tabs[i],chosen?2:0,true);
        }
        y+=36;if(join&&controlsEnd>y)y=controlsEnd;
        wchar_t amount[64];size_text(a,p->denominator,amount,64);
        if(q->allocationMap && actual && !ex_directory_known(s,dir))swprintf(amount,64,L"%ls",tr(a,T_unknown));
        const wchar_t *basis=q->allocationMap?W("已知实际占用","Known disk usage"):W("当前目录大小","Folder size");
        if(!actual && q->allocationMap && !q->relative){basis=W("各磁盘分别计算占比","Share of each drive");*amount=0;}
        if(q->allocationMap && actual && !q->relative){
            const DsvmVolume *vol=ex_volume(s,s->data.dirs[dir].directory.path);
            if(!vol&&s->data.root_count==1&&s->data.roots[0].volume.volume_space_known)
                vol=&s->data.roots[0].volume;
            basis=W("整盘容量","Drive capacity");
            if(vol && vol->total)size_text(a,vol->total,amount,64);else gui_copy(amount,tr(a,T_unknown),64);
        }else if(partial_base(s,q,p))basis=W("已知部分 · 占比为近似值","Known subset · approximate shares");
        swprintf(text,1024,W("%ls  %ls    ·    本层 %zu 个%ls    %zu 个%ls","%ls  %ls    ·    Direct  %zu %ls    %zu %ls"),basis,amount,p->directDirs,W("目录","folders"),p->directFiles,W("文件","files"));
        /* Selecting an item must not change the height above the rows or
           the map. On wide screens share the totals line. Otherwise reuse
           the instruction line. Only an explicit view change can reflow. */
        bool inlinePick=w>=860&&!q->expanded;
        int totalsY=y,totalsWidth=inlinePick?w-470:w-115;
        if(w<585){
            swprintf(text,1024,L"%ls  %ls",basis,amount);
            label(c,x,y,w-115,24,text,F_BODY,a->theme.ink,0);
            swprintf(text,1024,W("本层 %zu 个%ls    %zu 个%ls","Direct  %zu %ls    %zu %ls"),p->directDirs,W("目录","folders"),p->directFiles,W("文件","files"));
            label(c,x,y+24,w,22,text,F_SMALL,a->theme.muted,0);
        }else label(c,x,y,totalsWidth,30,text,F_BODY,a->theme.ink,0);
        button(c,EX_DETAILS,x+w-110,y,110,30,W("目录详情","Details"),0,actual);y+=w<585?50:34;
        if(q->allocationMap && p->unknown){
            swprintf(text,1024,L"%ls  %zu",tr(a,T_unknownFiles),p->unknown);y=line(c,x,y,w,text,false);
        }
        if(p->selection && p->selection<=p->count){
            const ViewRow *picked=p->rows+p->selection-1;
            wchar_t stamp[48];ex_date(picked->modified,stamp,48);
            const wchar_t *timeLabel=!wcscmp(stamp,L"unknown")?W("不可用","unavailable"):stamp;
            int pickY=inlinePick?totalsY:y,pickX=x+w-(inlinePick?226:110);
            if(inlinePick){
                swprintf(text,1024,W("修改时间  %ls","Modified  %ls"),timeLabel);
                label(c,x+totalsWidth+6,pickY,pickX-x-totalsWidth-16,30,text,F_SMALL,a->theme.muted,DT_RIGHT);
            }else{
                swprintf(text,1024,W("类型  %ls   ·   修改时间  %ls   ·   %.700ls","Type  %ls   ·   Modified  %ls   ·   %.700ls"),
                         row_type(a,s,picked),timeLabel,picked->name);
                label(c,x,y,w-112,30,text,F_SMALL,a->theme.ink,0);
            }
            button(c,EX_PICK,pickX,pickY,110,30,picked->kind==ROW_DIR?W("进入文件夹","Open folder"):W("文件详情","File details"),0,true);
        }else if(!inlinePick){
            label(c,x,y,w,30,W("单击选中，双击打开文件夹。点 … 查看文件详情。","Click to select, double-click a folder to open it. Use … for file details."),F_SMALL,a->theme.muted,0);
        }
        if(!inlinePick)y+=36;
        if(q->expanded && q->allocationMap && (s->data.unknown_identity || s->data.unique_logical!=s->data.progress.logical))
            y=line(c,x,y,w,W("硬链接只计一次，身份不明的文件不计入已知占用","Hard links count once. Files with unknown identity are excluded."),false);
        if(q->map || q->mixed){
            button(c,EX_PRECISE,x,y,132,30,q->exact?W("精确比例","Exact scale"):W("易读模式","Readable"),2,true);
            label(c,x+144,y,w-144,30,q->exact?W("按可见项容量绘制","Area follows visible bytes"):W("小项放大或合并，容量不变","Small items enlarged or grouped"),F_SMALL,a->theme.muted,0);y+=32;
            const wchar_t *scope=q->allocationMap && !q->relative?W("占所属卷总容量","of total drive capacity"):W("占当前目录","of current folder");
            swprintf(text,1024,W("面积按可见项 · 百分比%ls · 零值 %zu · 占用未知 %zu","Visible area · %% %ls · Zero %zu · Size unknown %zu"),scope,p->zeros,p->unknown);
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
    if(id>=EX_ENTER&&id<EX_ENTER+EX_BATCH&&a->page==1)id=EX_ROW+id-EX_ENTER;
    if(id==EX_CANCEL){ex_cancel(a);job_cancel(a);return;}
    if(ex_busy(a)||a->job.thread)return;
    if(id==EX_SCOPE || id==EX_FILTER){ex_controls(a,id);if(id==EX_SCOPE && !ex_restore(a,b->scope))recent_visit(a,true);}
    else if(id==EX_SCAN && b->scope && *b->scope) {
        const wchar_t *ask=a->page==3?(a->prefs.skipInsights?
            W("允许读取以下范围内的文件内容，计算 SHA-256 并逐字节比对？","Allow reading file contents in these scopes for SHA-256 and byte verification?"):
            W("允许在本机读取文件、计算 SHA-256、逐字节比对并识别用途？","Read files locally for SHA-256, byte comparison and purpose checks?")):
            a->prefs.skipInsights?W("开始对以下范围进行只读元数据扫描？","Start a read-only metadata scan of these scopes?"):
            W("只读扫描并按所选模式在本机识别文件用途？","Scan read-only and identify purposes locally using the selected mode?");
        size_t n=wcslen(ask)+wcslen(b->scope)+5;wchar_t *msg=calloc(n,sizeof(*msg));
        if(msg) {swprintf(msg,n,L"%ls\r\n\r\n%ls",ask,b->scope);
            int answer=gui_message(a,msg,W("等待确认","Awaiting confirmation"),MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION);free(msg);
            if(answer==IDYES){
                if(!ex_scan(a)){a->banner=T_scanError;a->notice[0]=0;}
                else b->runInsights=!a->prefs.skipInsights;
            }}
    } else if(!p->ready || !s->scope || !b->scope || wcscmp(s->scope,b->scope) || s->stale)return;
    else if(id==EX_UP && q->directory<s->data.dir_count) {
        const DsvmDirectory *folder=&s->data.dirs[q->directory].directory;
        if(folder->parent==SIZE_MAX&&s->data.root_count==1&&wcslen(ex_path(folder->path))==3){
            gui_dispatch(a,NAV);return;
        }
        q->directory=folder->parent;ex_projection_free(p);
    }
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
