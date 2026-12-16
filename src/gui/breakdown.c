#include "hub.h"
#include <string.h>

/* Per-drive summaries are projections, never inputs to classification.
   No paths or file rows are retained here. Only the live generation can drill. */
typedef struct {
    uint64_t bytes,files,missing;
    unsigned key;
    wchar_t *title;
} Piece;
typedef struct {Piece *data;size_t count;} Series;
struct RcSlices {
    Series groups[RC_FOLDER];
    uint64_t generation,total,files,missing;
    bool whole,partial;
    SemMode mode;
};
static int descending(const void *l,const void *r)
{
    const Piece *a=l,*b=r;
    if(a->bytes!=b->bytes)return a->bytes>b->bytes?-1:1;
    if(a->files!=b->files)return a->files>b->files?-1:1;
    return (a->key>b->key)-(a->key<b->key);
}
void rc_slices_free(RcSlices **pp)
{
    RcSlices *p=*pp;if(!p)return;
    for(int j=0;j<RC_FOLDER;j++){
        Series *g=p->groups+j;
        if(j==RC_INSTALL)for(size_t i=0;i<g->count;i++)free(g->data[i].title);
        free(g->data);
    }
    free(p);*pp=NULL;
}
static unsigned value(const SemFile *f,int axis)
{
    unsigned layer=axis==RC_TYPE?SL_TYPE:axis==RC_FORMAT?SL_FORMAT:axis==RC_INSTALL?SL_SCOPE:SL_USE;
    if(!sem_known(f->facts[layer]))return 0;
    if(axis==RC_INSTALL)return (f->kind==SG_APP||f->kind==SG_GAME||f->kind==SG_PLATFORM)?f->scope:0;
    return f->facts[layer].value;
}
void rc_slices_build(SmSet *s,HANDLE cancel)
{
    const DsvmAnalysis *d=&s->inventory;
    const DsvmSemantic *r=&s->result;
    if(!r->count||r->count!=d->count||r->product_count>=UINT32_MAX)return;
    const size_t limits[]={SU_COUNT,STY_COUNT,SF_COUNT,r->product_count+1};
    size_t left=64u*1024*1024/sizeof(Piece);
    for(size_t i=0;i<d->count;i++){
        if(!(i%1024)&&cancel&&WaitForSingleObject(cancel,0)!=WAIT_TIMEOUT)goto fail;
        const DsvmEntry *e=d->entries+i;const wchar_t *path=ex_path(e->file.path);
        int k=path?path[0]-L'A':-1;if(k<0||k>=26||path[1]!=L':')continue;
        RcSlices *p=s->pending[k];
        if(!p){
            p=s->pending[k]=calloc(1,sizeof(*p));if(!p)goto fail;
            p->partial=d->progress.phase!=DSVM_DONE;p->mode=r->mode;
            for(size_t j=0;j<d->root_count;j++){
                const wchar_t *root=ex_path(d->roots[j].path);
                if(root&&root[0]==path[0]&&wcslen(root)==3)p->whole=true;
            }
            for(int j=0;j<RC_FOLDER;j++){
                if(limits[j]>left)goto fail;
                left-=limits[j];
                p->groups[j].data=calloc(limits[j],sizeof(Piece));
                if(!p->groups[j].data)goto fail;
            }
        }
        bool unknown=sem_allocation(d,i)==SA_ALLOCATION_UNKNOWN||!e->file.identity_known;
        uint64_t n=unknown?0:sem_charge(d,i);
        if(n>UINT64_MAX-p->total)goto fail;
        p->total+=n;p->files++;p->missing+=unknown;
        for(int j=0;j<RC_FOLDER;j++){
            unsigned id=value(r->rows+i,j);if(id>=limits[j])goto fail;
            Piece *q=p->groups[j].data+id;q->key=id;q->bytes+=n;q->files++;q->missing+=unknown;
        }
    }
    for(int k=0;k<26;k++){
        RcSlices *p=s->pending[k];if(!p)continue;
        for(int j=0;j<RC_FOLDER;j++){
            Series *g=p->groups+j;
            for(size_t i=0;i<limits[j];i++){
                Piece b=g->data[i];if(!b.files)continue;
                if(j==RC_INSTALL&&b.key){
                    const wchar_t *name=sem_scope_title(r,b.key);
                    if(name&&*name){b.title=_wcsdup(name);if(!b.title)goto fail;}
                }
                g->data[g->count++]=b;
            }
            qsort(g->data,g->count,sizeof(Piece),descending);
            Piece *compact=realloc(g->data,g->count*sizeof(Piece));if(compact)g->data=compact;
        }
    }
    return;
fail:
    for(int k=0;k<26;k++)rc_slices_free(&s->pending[k]);
}
void rc_slices_attach(App *a)
{
    if(!sm_same(a))return;
    SmSet *s=&a->sem->display;
    if(s->focus_file||s->focus_dir){
        /* A one-off deep check did not re-evaluate the entire drive. */
        for(int k=0;k<26;k++)if(s->pending[k]&&a->hub.slices[k])
            s->pending[k]->mode=a->hub.slices[k]->mode;
    }
    for(size_t i=0;i<s->inventory.root_count;i++){
        const DsvmVolume *v=&s->inventory.roots[i].volume;
        int k=v->root[0]-L'A';
        if(k<0||k>=26||!a->present[k]||!*v->guid||_wcsicmp(v->guid,a->volumes[k].guid)||!s->pending[k])continue;
        rc_slices_free(a->hub.slices+k);
        a->hub.slices[k]=s->pending[k];s->pending[k]=NULL;
        a->hub.slices[k]->generation=s->generation;
        a->hub.view.slicePage[k]=0;
    }
}
static bool live(const App *a,const RcSlices *p)
{
    return p&&sm_same(a)&&p->generation==a->sem->display.generation;
}
static const wchar_t *piece_name(const App *a,const Piece *q,int axis)
{
    bool zh=*RW("中","en")==L'中';
    if(q->title)return q->title;
    if(axis==RC_INSTALL)return q->key?RW("未命名安装目录","Unnamed installation"):RW("其他位置或待确认","Outside or unknown");
    if(axis==RC_FORMAT)return q->key?sem_format_friendly(q->key,zh):RW("格式待确认","Format unknown");
    if(axis==RC_TYPE)return q->key?sem_type_name(q->key,zh):RW("类型待确认","Type unknown");
    return q->key?sem_use_name(q->key,zh):RW("用途待确认","Purpose unknown");
}
/* Legacy summaries contain path-based uses and broad extension groups.
   Keep these visibly distinct from a semantic scan. */
typedef struct {
    const Piece *rows;
    Piece *owned;
    const RcSlices *s;
    bool partial,whole,legacy,folders,valid,scanned,prior;
    size_t count;
    uint64_t bytes,missing;
    int page,axis;
    Piece dirs[RC_RANKED];
} List;
static void load_list(const App *a,int k,List *l)
{
    const Summary *old=a->results+k;
    const RcTop *t=a->hub.top[k];
    const DsvmVolume *v=a->volumes+k;
    int axis=l->axis=a->hub.view.axis[k];
    const RcSlices *p=l->s=a->hub.slices[k];
    bool known=v->volume_space_known&&v->total&&v->used<=v->total;
    if(axis==RC_FOLDER&&t){
        l->folders=l->scanned=true;l->partial=t->partial;l->whole=t->whole;l->prior=t->restored;
        l->rows=l->dirs;
        for(int i=0;i<t->count[0];i++){
            const RcFolder *f=t->items[0]+i;
            if(UINT64_MAX-l->bytes<f->bytes)return;
            l->dirs[l->count++]=(Piece){f->bytes,f->files,f->unknown,(unsigned)i,NULL};
            l->bytes+=f->bytes;l->missing+=f->unknown;
        }
    }else if(axis==RC_FOLDER){l->scanned=p!=NULL||old->scope!=NULL;return;}
    else if(p){
        l->scanned=true;l->partial=p->partial;l->whole=p->whole;l->prior=!live(a,p);
        l->rows=p->groups[axis].data;l->count=p->groups[axis].count;
        l->bytes=p->total;l->missing=p->missing;
    }else if(old->scope&&(old->phase==DSVM_DONE||old->phase==DSVM_INCOMPLETE)){
        l->legacy=l->scanned=true;l->partial=old->phase!=DSVM_DONE;l->prior=old->restored;
        l->whole=!_wcsicmp(ex_path(old->scope),v->root);
        l->bytes=old->allocated;l->missing=old->unknown;
        if(axis!=RC_TYPE&&axis!=RC_USE)return;
        const DsvmCategory *items=axis==RC_USE?old->usage:old->format;
        size_t n=axis==RC_USE?old->usages:old->formats;
        if(!n||n>65536)return;
        l->owned=calloc(n,sizeof(Piece));if(!l->owned)return;
        uint64_t sum=0;
        for(size_t i=0;i<n;i++)if(items[i].files){
            if(items[i].charged>l->bytes-sum){l->count=0;return;}
            sum+=items[i].charged;
            l->owned[l->count++]=(Piece){items[i].charged,items[i].files,0,(unsigned)i,items[i].name};
        }
        if(sum!=l->bytes){l->count=0;return;}
        qsort(l->owned,l->count,sizeof(Piece),descending);l->rows=l->owned;
    }
    if(!l->scanned&&t){l->scanned=true;l->whole=t->whole;l->partial=t->partial;l->prior=t->restored;}
    l->valid=known&&l->bytes<=v->used&&l->scanned;
    int page=a->hub.view.slicePage[k];
    l->page=page>0&&(size_t)page*RC_PER_PAGE<l->count?page:0;
}
static bool available(const App *a,int k)
{
    const DsvmVolume *v=a->volumes+k;
    return a->present[k]&&v->accessible&&*v->guid&&v->type!=DRIVE_REMOTE&&!a->job.thread&&
        !ex_busy(a)&&!a->scanGate&&!recent_busy(a)&&!a->browser->modal&&!a->report;
}
static size_t root_index(const Inventory *s,const DsvmVolume *v)
{
    if(!s->scope||s->stale||!s->branches)return SIZE_MAX;
    const DsvmVolume *saw=NULL;
    for(size_t j=0;j<s->data.root_count;j++)if(*v->guid&&!_wcsicmp(v->guid,s->data.roots[j].volume.guid))saw=&s->data.roots[j].volume;
    if(!saw)return SIZE_MAX;
    for(size_t i=s->first;i!=SIZE_MAX;i=s->branches[i].sibling)
        if(!_wcsicmp(ex_path(s->data.dirs[i].directory.path),v->root))return i;
    return SIZE_MAX;
}
static void enter(App *a,int k)
{
    Browser *b=a->browser;const DsvmVolume *v=a->volumes+k;
    if(!available(a,k))return;
    if(root_index(&b->cache,v)==SIZE_MAX&&root_index(&b->parked,v)!=SIZE_MAX)
        ex_restore(a,b->parked.scope);
    size_t root=root_index(&b->cache,v);
    const wchar_t *scope=root==SIZE_MAX?v->root:b->cache.scope;
    wchar_t *copy=_wcsdup(scope);if(!copy)return;
    free(b->scope);b->scope=copy;
    ViewRequest *q=b->views;q->filter=(ViewFilter){0};q->filter.sort=2;
    q->allocationMap=true;q->relative=q->mixed=q->map=q->expanded=false;
    q->directory=root;
    ex_projection_free(b->pages);a->hub.view.files=1;
    gui_dispatch(a,NAV+1);
    if(root==SIZE_MAX&&a->results[k].scope&&!_wcsicmp(ex_path(a->results[k].scope),v->root))recent_visit(a,true);
}
bool rc_slice_action(App *a,int id)
{
    if(id>=RC_MODE&&id<RC_MODE+3){sm_choose_mode(a,id-RC_MODE);return true;}
    if(a->page||a->detail>=0||a->hub.drawer)return true;
    RcView *v=&a->hub.view;
    if(id>=RC_RUN&&id<RC_RUN+26){enter(a,id-RC_RUN);return true;}
    if(id>=RC_DRILL&&id<RC_DRILL+26){enter(a,id-RC_DRILL);return true;}
    if(id>=RC_AXIS&&id<RC_AXIS+26*RC_AXES){
        int k=(id-RC_AXIS)/RC_AXES;
        v->axis[k]=(id-RC_AXIS)%RC_AXES;v->slicePage[k]=0;
    }else if(id>=RC_LESS&&id<RC_LESS+26){
        int k=id-RC_LESS;if(v->slicePage[k]>0)v->slicePage[k]--;
    }else if(id>=RC_MORE_ROWS&&id<RC_MORE_ROWS+26){
        int k=id-RC_MORE_ROWS;List l={0};load_list(a,k,&l);
        if((size_t)(l.page+1)*RC_PER_PAGE<l.count)v->slicePage[k]=l.page+1;
        free(l.owned);
    }else if(id>=RC_SLICE&&id<RC_SLICE+26*RC_PER_PAGE){
        int k=(id-RC_SLICE)/RC_PER_PAGE;List l={0};load_list(a,k,&l);
        size_t i=(size_t)l.page*RC_PER_PAGE+(id-RC_SLICE)%RC_PER_PAGE;
        if(i<l.count&&l.rows&&available(a,k)){
            const Piece *q=l.rows+i;
            if(l.folders){
                const RcFolder *f=&a->hub.top[k]->items[0][q->key];
                if(!rc_jump(a,f))gui_prompt(a,k,f->path);
            }else if(live(a,l.s))sm_slice(a,k,l.axis,q->key);
        }
        free(l.owned);return true;
    }
    a->hot=a->pressed=-1;gui_redraw(a);return true;
}

static COLORREF shade(Theme *t,const List *l,const Piece *p,size_t rank)
{
    if(l->legacy)return semantic(t,p->title);
    if(!l->folders&&!p->key)return t->muted;
    return rc_color(t,(int)(rank%10));
}
static void stack(Canvas *c,int x,int y,int w,const DsvmVolume *v,const List *l,COLORREF color)
{
    Theme *t=&c->a->theme;
    COLORREF bg=rc_blend(t->surface,t->muted,t->dark?20:16);
    box(c,x,y,w,10,4,bg,bg);
    if(!v->volume_space_known||!v->total||v->used>v->total)return;
    int used=(int)(w*ratio_of(v->used,v->total)+.5);
    COLORREF rest=l->valid&&l->count?rc_blend(bg,t->muted,49):color;
    if(used)box(c,x,y,used,10,0,rest,rest);
    if(!l->valid||!l->rows)return;
    int left=0;uint64_t sum=0;
    for(size_t i=0;i<l->count;i++){
        const Piece *q=l->rows+i;
        sum+=q->bytes;
        int right=(int)(w*ratio_of(sum,v->total)+.5);
        COLORREF ink=shade(t,l,q,i);
        if(right>left)box(c,x+left,y,right-left,10,0,ink,ink);
        left=right;
        if(!q->bytes)break;
    }
}
static void row(Canvas *c,int k,int x,int y,int w,const List *l,int slot)
{
    App *a=c->a;Theme *t=&a->theme;
    size_t i=(size_t)l->page*RC_PER_PAGE+slot;
    if(!l->rows||i>=l->count)return;
    const Piece *q=l->rows+i;
    const wchar_t *name=l->folders?ex_leaf(a->hub.top[k]->items[0][q->key].path):
        l->legacy?category(a,q->title):piece_name(a,q,l->axis);
    int id=RC_SLICE+k*RC_PER_PAGE+slot;
    bool clickable=available(a,k)&&!sm_busy(a)&&(l->folders||live(a,l->s));
    bool hover=clickable&&(a->hot==id||a->focus==id);
    if(hover)box(c,x-4,y,w+8,25,5,t->selected,a->focus==id?t->ink:t->selected);
    COLORREF ink=shade(t,l,q,i);
    box(c,x+1,y+8,9,9,3,ink,ink);
    int right=x+w,tail=clickable?16:0,sz=right-tail-165;
    int meter=w>=400?(w-310)*40/100:0;
    if(meter>130)meter=130;
    label(c,x+17,y,sz-x-23-meter,25,name,F_SMALL,t->ink,0);
    wchar_t pct[40],bytes[72],tmp[60];
    bool marked=q->missing||l->partial||(l->legacy&&l->missing);
    uint64_t base=l->valid?a->volumes[k].total:0;
    if(q->missing&&!q->bytes){
        gui_copy(bytes,RW("占用未知","Unknown"),72);base=0;
    }else{
        size_text(a,q->bytes,tmp,60);
        swprintf(bytes,72,L"%ls%ls",marked?L"≥ ":L"",tmp);
    }
    rc_percent(q->bytes,base,pct,40);
    if(marked&&base){
        gui_copy(tmp,pct,60);
        if(q->bytes&&*tmp!=L'<')swprintf(pct,40,L"≥ %.24ls",tmp);
        else if(q->bytes)gui_copy(pct,L"≈ <0.1%",40);
        else gui_copy(pct,L"—",40);
    }
    if(meter&&base)rc_track(c,sz-meter,y+10,meter,5,ratio_of(q->bytes,base),ink);
    label(c,sz,y,97,25,bytes,F_SMALL,t->ink,DT_RIGHT);
    label(c,sz+98,y,67,25,pct,F_SMALL,t->ink,DT_RIGHT);
    if(clickable){
        label(c,right-14,y,13,25,L"›",F_BODY,t->muted,DT_RIGHT);
        hit(c,id,x-4,y,w+8,25,true);
    }
}
static int draw_drive(Canvas *c,int k,int x,int y,int w,int n,int h)
{
    App *a=c->a;Theme *t=&a->theme;
    const DsvmVolume *v=a->volumes+k;const DiskSet *hw=a->hardware+k;
    bool known=v->volume_space_known&&v->total&&v->used<=v->total;
    bool running=a->job.thread&&a->job.slot==k;
    bool ready=available(a,k),can=ready&&!sm_busy(a);
    int click=RC_RUN+k;bool hover=ready&&(a->hot==click||a->focus==click);
    List l={0};load_list(a,k,&l);
    COLORREF accent=rc_color(t,n);
    box(c,x,y,w,h,13,t->surface,hover?t->accent:t->line);
    x+=15;w-=30;
    COLORREF fill=hover?t->selected:rc_blend(t->surface,accent,18);
    box(c,x,y+13,36,36,9,fill,fill);rc_glyph(c,x,y+13,36,0xeda2,accent);
    wchar_t b[640],used[64],freeSize[64],size[64],pct[40];
    swprintf(b,640,L"%lc:    %ls  %ls",L'A'+k,*v->label?v->label:tr(a,T_volume),ready?L"›":L"");
    label(c,x+48,y+7,w-142,30,b,F_SUBTITLE,hover?accent:t->ink,0);
    if(hw->count==1)rc_hardware(a,hw->items,b,640);
    else if(hw->count)swprintf(b,640,RW("跨 %zu 块物理硬盘","Spans %zu disks"),hw->count);
    else gui_copy(b,v->type==DRIVE_REMOTE?RW("网络盘，仅显示盘符","Network drive, listed only"):RW("系统未提供硬盘信息","Hardware not reported"),640);
    label(c,x+48,y+35,w-48,21,b,F_SMALL,t->muted,0);
    hit(c,click,x,y+4,w-96,53,ready);
    rc_link(c,RC_LEGEND+k,x+w-95,y+6,95,28,RW("硬盘详情","Hardware"),false);
    if(known){
        size_text(a,v->used,used,64);size_text(a,v->total,size,64);size_text(a,v->free,freeSize,64);
        swprintf(b,640,RW("已用 %ls / %ls","%ls used of %ls"),used,size);
        rc_percent(v->used,v->total,pct,40);
        label(c,x+w-82,y+60,82,25,pct,F_SUBTITLE,t->ink,DT_RIGHT);
    }else gui_copy(b,RW("无法读取容量","Capacity unavailable"),640);
    label(c,x,y+60,w-87,25,b,F_BODY,t->ink,0);
    stack(c,x,y+91,w,v,&l,accent);
    if(known){
        swprintf(b,640,RW("可用 %ls","%ls free"),freeSize);
        label(c,x,y+105,w*40/100,21,b,F_SMALL,t->muted,0);
    }
    if(l.valid&&l.count){
        size_text(a,v->used-l.bytes,size,64);rc_percent(v->used-l.bytes,v->total,pct,40);
        swprintf(b,640,RW("其余已用 %ls  ·  %ls","Other used %ls  ·  %ls"),size,pct);
    }else gui_copy(b,running?RW("正在更新","Updating"):l.scanned?RW("分类待核对","Breakdown pending"):RW("未扫描","Not scanned"),640);
    label(c,x+w*40/100,y+105,w-w*40/100,21,b,F_SMALL,t->muted,DT_RIGHT);
    int start=y+133;
    if(l.scanned||(a->hub.top[k]&&a->hub.top[k]->present)){
        const wchar_t *names[]={RW("用途","Purpose"),RW("类型","Type"),RW("格式","Format"),RW("软件与游戏","Apps"),RW("文件夹","Folders")};
        int ids[RC_AXES];for(int j=0;j<RC_AXES;j++)ids[j]=RC_AXIS+k*RC_AXES+j;
        rc_tabs(c,x,start,w,RC_AXES,ids,names,l.axis);
        start+=39;
        const wchar_t *scope=l.folders?RW("最大文件夹","Top folders"):l.legacy?RW("初步分类","Preliminary"):
            l.axis==RC_INSTALL?RW("按安装目录统计","Install locations"):l.s?sm_mode(a,l.s->mode):RW("扫描","Scan");
        const SYSTEMTIME *at=a->hub.top[k]?&a->hub.top[k]->at:&a->results[k].at;
        swprintf(b,640,L"%ls  ·  %ls%ls%ls  %02u:%02u",scope,l.whole?RW("整盘","Drive"):RW("局部","Partial"),
            l.partial?RW(" · 不完整"," · Incomplete"):L"",l.prior?RW(" · 历史"," · Saved"):L"",at->wHour,at->wMinute);
        label(c,x,start,w-122,22,b,F_SMALL,t->muted,0);
        label(c,x+w-119,start,119,22,RW("占用  /  占整盘","Size / % drive"),F_SMALL,t->muted,DT_RIGHT);
        start+=24;
        if(l.count&&l.rows){
            for(int j=0;j<RC_PER_PAGE;j++)row(c,k,x,start+j*26,w,&l,j);
            if(l.count>RC_PER_PAGE){
                int line=start+RC_PER_PAGE*26+1;
                swprintf(b,640,RW("第 %d / %zu 页，共 %zu 类","Page %d / %zu  ·  %zu groups"),l.page+1,(l.count+RC_PER_PAGE-1)/RC_PER_PAGE,l.count);
                label(c,x,line,w-152,26,b,F_SMALL,t->muted,0);
                button(c,RC_LESS+k,x+w-149,line,72,26,RW("上一页","Prev"),0,l.page>0);
                button(c,RC_MORE_ROWS+k,x+w-72,line,72,26,RW("下一页","Next"),0,(size_t)(l.page+1)*RC_PER_PAGE<l.count);
            }else{
                const wchar_t *note=!l.valid?RW("容量无法核对，刷新后再看占比","Refresh to verify drive shares"):
                    l.folders?RW("含子目录，最多列出前 10 项","Up to 10 folders, including subfolders"):
                    l.legacy?RW("分析文件后可看细分用途","Analyze files for detailed uses"):
                    l.prior?RW("仅保留汇总，重新分析可看文件","Summary only. Analyze again to list files"):
                    l.missing||l.partial?RW("≥ 表示仅计入已知占用","≥ counts known space only"):
                    l.axis==RC_INSTALL?RW("安装位置不能证明文件归属","Location alone cannot prove ownership"):
                    RW("选择一项查看文件","Select a group to see files");
                label(c,x,start+RC_PER_PAGE*26,w,24,note,F_SMALL,t->muted,0);
            }
        }else{
            label(c,x,start+25,w,27,l.folders?RW("没有可统计的子文件夹","No folders with known usage"):
                RW("需要先识别文件用途","Analyze files for this breakdown"),F_BODY,t->muted,DT_CENTER);
        }
    }else{
        if(h>300)start+=77;
        label(c,x,start+2,w,25,running?RW("正在只读扫描…","Scanning…"):!v->accessible||v->type==DRIVE_REMOTE?
            RW("此盘当前无法分析","This drive is unavailable"):
            RW("扫描后显示各类文件和用途占比","Scan to see file types and purposes"),F_SMALL,t->muted,DT_CENTER);
    }
    int bottom=y+h-45,unit=(w-8)/2;
    button(c,RC_DRILL+k,x,bottom,unit,32,RW("浏览文件夹","Explore folders"),l.scanned?1:0,ready);
    if(running)button(c,DETAILS+k,x+unit+8,bottom,w-unit-8,32,RW("查看进度","Progress"),1,true);
    else{
        if(a->prefs.skipInsights)gui_copy(b,RW("仅扫描清单","List files only"),640);
        else swprintf(b,640,RW("%ls分析","%ls analysis"),sm_mode(a,a->sem?a->sem->mode:SEM_SMART));
        button(c,SCAN+k,x+unit+8,bottom,w-unit-8,32,b,l.scanned?0:1,can);
    }
    free(l.owned);
    return y+h;
}
int rc_cards(Canvas *c,int x,int y,int w)
{
    App *a=c->a;int slots[26],count=0,number[26],ord=0;
    for(int k=0;k<26;k++)if(a->present[k]){
        number[k]=ord++;
        if(!a->hub.view.drive||a->hub.view.drive==k+1)slots[count++]=k;
    }
    int cols=w>=874&&count>1?2:1;
    int cw=(w-14*(cols-1))/cols;
    for(int i=0;i<count;i+=cols){
        int h=217;
        for(int j=i;j<count&&j<i+cols;j++){
            int k=slots[j];
            if(a->hub.slices[k]||a->hub.top[k]||a->results[k].scope)h=410;
        }
        for(int j=i;j<count&&j<i+cols;j++){
            int k=slots[j];draw_drive(c,k,x+(j-i)*(cw+14),y,cw,number[k],h);
        }
        y+=h+13;
    }
    label(c,x,y,w,24,RW("其余已用含尚未统计的空间。相同磁盘编号表示共用一块硬盘。","Other used includes unmeasured space. Matching disk numbers share one disk."),F_SMALL,a->theme.muted,0);
    return y+30;
}
