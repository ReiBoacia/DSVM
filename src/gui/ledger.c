#include "hub.h"
#include <shlwapi.h>
#include <string.h>
#include <wctype.h>
#include <math.h>

/* All groupings are a display projection. Neither installed location nor a
   group's majority can promote a file's ownership, format or purpose. */
static RcCard classify(const SmSet *s,size_t i)
{
    const SemFile *f=s->result.rows+i;
    RcCard k={0};k.category=RC_OTHER;k.disk=-1;
    const wchar_t *path=ex_path(s->inventory.entries[i].file.path);
    if(path&&path[0]>=L'A'&&path[0]<=L'Z'&&path[1]==L':')k.disk=path[0]-L'A';
    k.group=sem_known(f->facts[SL_SCOPE])&&f->kind<SG_COUNT?f->kind:SG_NONE;
    if(k.group==SG_GAME)k.category=RC_GAMES;
    else if(k.group==SG_USER)k.category=RC_PERSONAL;
    else if(k.group==SG_APP||k.group==SG_PLATFORM||k.group==SG_APPDATA)k.category=RC_SOFTWARE;
    if((k.group==SG_APP||k.group==SG_GAME||k.group==SG_PLATFORM)&&f->scope&&f->scope<=s->result.product_count)
        k.scope=f->scope;
    if(!k.scope&&k.group!=SG_WINDOWS&&sem_known(f->facts[SL_TYPE]))k.type=f->facts[SL_TYPE].value;
    return k;
}
static uint32_t hash_key(const RcCard *c)
{
    uint32_t n=c->scope*0x9e3779b1u+c->type*257u+c->group*31u+(unsigned)(c->disk+1);
    n^=n>>16;n*=0x7feb352du;n^=n>>15;return n;
}
static bool same_key(const RcCard *p,const RcCard *q)
{
    return p->disk==q->disk&&p->scope==q->scope&&p->group==q->group&&p->type==q->type;
}
static bool grow(RcLedger *g,uint32_t **keys,size_t *length)
{
    size_t n=*length?*length*2:64;
    if(n<*length||n>SIZE_MAX/sizeof(uint32_t))return false;
    uint32_t *p=calloc(n,sizeof(*p));if(!p)return false;
    for(size_t j=0;j<g->count;j++){
        size_t h=hash_key(g->cards+j)&(n-1);
        while(p[h])h=(h+1)&(n-1);
        p[h]=(uint32_t)j+1;
    }
    free(*keys);*keys=p;*length=n;return true;
}
void rc_ledger_free(RcLedger *g)
{
    free(g->cards);free(g->which);*g=(RcLedger){0};
}
void rc_ledger_build(SmSet *s,HANDLE cancel)
{
    const DsvmAnalysis *d=&s->inventory;
    RcLedger g={0};uint32_t *keys=NULL;size_t length=0;
    rc_ledger_free(&s->ledger);
    if(!d->count||s->result.count!=d->count||d->count>=UINT32_MAX||d->count>SIZE_MAX/sizeof(uint32_t))return;
    g.which=malloc(d->count*sizeof(*g.which));if(!g.which)return;
    for(size_t i=0;i<d->count;i++){
        if(!(i%1024)&&cancel&&WaitForSingleObject(cancel,0)!=WAIT_TIMEOUT)goto aborted;
        if(2*g.count>=length&&!grow(&g,&keys,&length))goto aborted;
        RcCard key=classify(s,i);
        size_t h=hash_key(&key)&(length-1);
        while(keys[h]&&!same_key(g.cards+keys[h]-1,&key))h=(h+1)&(length-1);
        if(!keys[h]){
            if(g.count==g.capacity){
                size_t n=g.capacity?g.capacity*2:32;
                if(n<g.capacity||n>SIZE_MAX/sizeof(RcCard))goto aborted;
                RcCard *more=realloc(g.cards,n*sizeof(RcCard));if(!more)goto aborted;
                g.cards=more;g.capacity=n;
            }
            g.cards[g.count++]=key;keys[h]=(uint32_t)g.count;
        }
        uint32_t id=keys[h]-1;g.which[i]=id;
        const SemFile *f=s->result.rows+i;
        RcCard *row=g.cards+id;
        uint64_t bytes=d->entries[i].file.logical_bytes,charge=sem_charge(d,i);
        if(UINT64_MAX-row->bytes<bytes||UINT64_MAX-row->charged<charge)goto aborted;
        row->bytes+=bytes;row->files++;row->charged+=charge;
        row->known+=sem_known(f->facts[SL_USE]);
        _Static_assert(SU_COUNT<=64,"display purposes");
        if(sem_known(f->facts[SL_USE])&&f->facts[SL_USE].value<SU_COUNT)
            row->uses|=UINT64_C(1)<<f->facts[SL_USE].value;
        row->confirmed+=sem_attribution(f)==SA_VERIFIED;
        row->conflicts+=sem_any_conflict(f);
        row->uncertain+=sem_allocation(d,i)==SA_ALLOCATION_UNKNOWN;
        int k=row->shown;
        while(k>0&&row->parts[k-1].bytes<bytes){
            if(k<RC_PIECES)row->parts[k]=row->parts[k-1];
            --k;
        }
        if(k<RC_PIECES){
            row->parts[k]=(RcPart){i,bytes};
            if(row->shown<RC_PIECES)++row->shown;
        }
    }
    free(keys);s->ledger=g;return;
aborted:
    free(keys);rc_ledger_free(&g);
}
static const wchar_t *cat_name(const App *a,int category)
{
    switch(category){
    case RC_GAMES:return RW("游戏","Games");
    case RC_PERSONAL:return RW("个人文件","Personal");
    case RC_SOFTWARE:return RW("软件","Apps");
    case RC_OTHER:return RW("其他","Other");
    default:return RW("全部文件","All files");
    }
}
void rc_card_label(const App *a,const SmSet *s,const RcCard *card,wchar_t *name,size_t nc,wchar_t *text,size_t tc)
{
    bool zh=*RW("中","en")==L'中';
    const wchar_t *what=card->type?sem_type_name(card->type,zh):NULL;
    const wchar_t *scope=card->scope?sem_scope_title(&s->result,card->scope):NULL;
    const wchar_t *where=card->group?sem_group_name(card->group,zh):RW("位置待确认","Location unknown");
    if(scope&&*scope)gui_copy(name,scope,nc);
    else if(card->group==SG_WINDOWS)gui_copy(name,RW("Windows 系统目录","Windows system folders"),nc);
    else if(what&&*what)gui_copy(name,what,nc);
    else if(card->group)gui_copy(name,where,nc);
    else gui_copy(name,RW("类型待确认","Unidentified files"),nc);
    wchar_t drive[6]=L"";
    if(card->disk>=0)swprintf(drive,6,L"%lc:  ",L'A'+card->disk);
    const wchar_t *detail=card->group==SG_GAME?RW("游戏安装目录","Game install"):
        card->group==SG_APP?RW("软件安装目录","App install"):
        card->group==SG_USER?RW("个人文件夹","Personal folder"):
        card->group==SG_WINDOWS?RW("系统位置","System location"):where;
    if(card->files==1&&card->shown){
        const SemFile *f=s->result.rows+card->parts[0].index;
        if(sem_known(f->facts[SL_USE]))detail=sem_use_name(f->facts[SL_USE].value,zh);
    }
    swprintf(text,tc,RW("%ls%ls  ·  %llu 个文件","%ls%ls  ·  %llu files"),drive,detail,(unsigned long long)card->files);
}
typedef struct {
    uint32_t id;uint64_t bytes;wchar_t name[152],text[164];
} Pick;
typedef struct RcResults {
    Pick *rows;size_t count;
    uint64_t denominator,matched;
    size_t total;
    int sort,cat;bool zh;wchar_t term[128];
} RcResults;
static int by_size(const void *v,const void *w)
{
    const Pick *x=v,*y=w;
    if(x->bytes!=y->bytes)return x->bytes>y->bytes?-1:1;
    return (x->id>y->id)-(x->id<y->id);
}
static int by_name(const void *v,const void *w)
{
    const Pick *x=v,*y=w;int n=StrCmpLogicalW(x->name,y->name);
    return n?n:by_size(v,w);
}
static int smaller(const void *v,const void *w){return by_size(w,v);}
static int reverse(const void *v,const void *w){return by_name(w,v);}
void rc_free_results(App *a)
{
    if(a->hub.results)free(a->hub.results->rows);
    free(a->hub.results);a->hub.results=NULL;
}
void rc_invalidate(App *a,bool fresh)
{
    rc_free_results(a);a->hub.visibleCount=0;
    if(a->hub.drawer==RC_CARD)rc_close(a);
    if(fresh){
        a->hub.view.offset=0;
        if(a->hub.view.files!=1){a->hub.view.category=RC_ALL;a->hub.view.term[0]=0;}
    }
}
void rc_order(App *a)
{
    if(!sm_same(a))return;
    const SmSet *s=&a->sem->display;const RcLedger *g=&s->ledger;
    RcView *v=&a->hub.view;
    bool zh=*RW("中","en")==L'中';
    RcResults *r=a->hub.results;
    if(r&&r->cat==v->category&&r->zh==zh&&r->sort==v->sort&&!wcscmp(r->term,v->term))return;
    rc_free_results(a);
    r=calloc(1,sizeof(*r));if(!r)return;
    r->rows=calloc(g->count+1,sizeof(Pick));if(!r->rows){free(r);return;}
    r->zh=zh;r->cat=v->category;r->sort=v->sort;gui_copy(r->term,v->term,128);
    wchar_t term[128];gui_copy(term,v->term,128);
    wchar_t *q=term;while(*q&&iswspace(*q))++q;
    size_t n=wcslen(q);while(n&&iswspace(q[n-1]))q[--n]=0;
    for(size_t j=0;j<g->count;j++){
        const RcCard *card=g->cards+j;
        if(v->category&&card->category!=(unsigned)v->category)continue;
        if(UINT64_MAX-r->denominator<card->bytes){free(r->rows);free(r);return;}
        r->denominator+=card->bytes;r->total++;
        Pick *p=r->rows+r->count;p->id=(uint32_t)j;p->bytes=card->bytes;
        rc_card_label(a,s,card,p->name,152,p->text,164);
        if(*q&&!StrStrIW(p->name,q)&&!StrStrIW(p->text,q)&&!StrStrIW(cat_name(a,(int)card->category),q)){
            bool purpose=false;
            for(unsigned role=1;role<SU_COUNT;role++)if((card->uses&(UINT64_C(1)<<role))&&StrStrIW(sem_use_name(role,zh),q)){purpose=true;break;}
            if(!purpose)continue;
        }
        r->matched+=card->bytes;r->count++;
    }
    if(r->count>1)qsort(r->rows,r->count,sizeof(Pick),!v->sort?by_size:v->sort==1?by_name:v->sort==2?smaller:reverse);
    if(v->offset>=r->count)v->offset=0;
    a->hub.results=r;
}
static int category_bar(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;
    int cw=w>=705?425:w,at=w>=705?x+cw+12:x,sy=w>=705?y:y+43;
    const wchar_t *names[RC_KIND_COUNT];int ids[RC_KIND_COUNT];
    for(int i=0;i<RC_KIND_COUNT;i++){names[i]=cat_name(a,i);ids[i]=RC_FILTER+i;}
    rc_tabs(c,x,y,cw,RC_KIND_COUNT,ids,names,a->hub.view.category);
    int sw=x+w-at;
    box(c,at,sy,sw,35,8,t->surface,a->hub.editing?t->accent:t->line);
    rc_glyph(c,at+6,sy+1,32,0xe721,t->muted);
    if(!a->hub.editing)label(c,at+41,sy+1,sw-79,32,*a->hub.view.term?a->hub.view.term:
        RW("搜索名称或用途","Search names or purpose"),F_BODY,*a->hub.view.term?t->ink:t->muted,0);
    hit(c,RC_SEARCH,at,sy,sw-34,35,true);
    if(*a->hub.view.term)rc_link(c,RC_CLEAR,at+sw-34,sy+2,31,30,L"×",false);
    if(c->record){
        a->hub.input=(RECT){gui_scale(a,at+39),gui_scale(a,sy+8+c->yoff),gui_scale(a,at+sw-35),gui_scale(a,sy+31+c->yoff)};
        a->hub.editShown=true;
    }
    return sy+45;
}
static int legend(Canvas *c,int x,int y,int w,const RcResults *r)
{
    App *a=c->a;Theme *t=&a->theme;RcView *v=&a->hub.view;
    wchar_t text[256],size[64];size_text(a,r->matched,size,64);
    swprintf(text,256,RW("%llu 项  ·  %ls","%llu items  ·  %ls"),(unsigned long long)r->count,size);
    label(c,x,y,w-205,32,text,F_BODY,t->ink,0);
    int ids[]={RC_LIST,RC_MAP};
    const wchar_t *names[]={RW("列表","List"),RW("空间图","Space map")};
    rc_tabs(c,x+w-200,y,200,2,ids,names,v->map?1:0);
    return y+42;
}
static int page_bar(Canvas *c,int x,int y,int w,const RcResults *r)
{
    App *a=c->a;RcView *v=&a->hub.view;
    if(r->count<=RC_PAGE)return y;
    wchar_t txt[80];
    swprintf(txt,80,L"%llu / %llu",(unsigned long long)(1+v->offset/RC_PAGE),(unsigned long long)((r->count+RC_PAGE-1)/RC_PAGE));
    button(c,RC_PREV,x,y,98,32,RW("上一页","Previous"),0,v->offset>=RC_PAGE);
    label(c,x+104,y,w-208,32,txt,F_BODY,a->theme.muted,DT_CENTER);
    button(c,RC_NEXT,x+w-98,y,98,32,RW("下一页","Next"),0,v->offset+RC_PAGE<r->count);
    return y+42;
}
static int list(Canvas *c,int x,int y,int w,const RcResults *r)
{
    App *a=c->a;RcView *v=&a->hub.view;Theme *t=&a->theme;
    size_t end=v->offset+RC_PAGE;if(end>r->count)end=r->count;
    box(c,x,y,w,45+(int)(end-v->offset)*63,12,t->surface,t->line);
    rc_link(c,RC_SORT_NAME,x+6,y+3,84,30,v->sort==1?RW("名称 ↑","Name ↑"):v->sort==3?RW("名称 ↓","Name ↓"):RW("名称","Name"),false);
    if(w>480)label(c,x+w/2-26,y,w/2-160,37,RW("占当前分类","Share of category"),F_SMALL,t->muted,0);
    rc_link(c,RC_SORT_SIZE,x+w-179,y+3,98,30,!v->sort?RW("大小 ↓","Size ↓"):v->sort==2?RW("大小 ↑","Size ↑"):RW("大小","Size"),false);
    label(c,x+w-78,y,62,37,RW("占比","Share"),F_SMALL,t->muted,DT_RIGHT);
    y+=38;
    for(size_t j=v->offset;j<end;j++){
        const Pick *p=r->rows+j;
        int id=RC_ROW+(int)(j-v->offset);
        if(c->record)a->hub.visible[a->hub.visibleCount++]=p->id;
        wchar_t size[64];size_text(a,p->bytes,size,64);
        const RcCard *entry=&a->sem->display.ledger.cards[p->id];
        rc_draw_card(c,id,x+1,y,w-2,p->name,p->text,size,
                     r->denominator?ratio_of(p->bytes,r->denominator):-1.,
                     rc_color(t,(int)entry->category-1),false);
        y+=63;
    }
    return y+19;
}
static int space_map(Canvas *c,int x,int y,int w,const RcResults *r)
{
    App *a=c->a;Theme *t=&a->theme;
    Tile tiles[RC_PAGE+2]={0};RECT bounds[RC_PAGE+2];size_t n=0;
    int ids[RC_PAGE+2];uint64_t rest=r->matched;
    const SmSet *s=&a->sem->display;
    const Pick *rows[RC_PAGE+2]={0};
    for(size_t j=a->hub.view.offset;j<r->count&&j<a->hub.view.offset+RC_PAGE;j++){
        const Pick *p=r->rows+j;
        if(!p->bytes)continue;
        rest-=p->bytes;
        rows[n]=p;ids[n]=RC_ROW+(int)n;
        if(c->record)a->hub.visible[a->hub.visibleCount++]=p->id;
        tiles[n++].weight=p->bytes;
    }
    if(rest){ids[n]=RC_MATCHED;tiles[n++].weight=rest;}
    if(r->denominator>r->matched){ids[n]=RC_CLEAR;tiles[n++].weight=r->denominator-r->matched;}
    int h=a->height-y-96;if(h<285)h=285;if(h>560)h=560;
    if(!n){
        label(c,x,y,w,50,RW("这些文件没有可绘制的大小，请使用列表。","These files have no size to plot. Switch to List."),F_BODY,t->muted,0);
        return y+55;
    }
    ex_layout(tiles,n,bounds,(RECT){x,y,x+w,y+h});
    for(size_t j=0;j<n;j++){
        int id=ids[j],l=bounds[j].left,top=bounds[j].top,tw=bounds[j].right-l-3,th=bounds[j].bottom-top-3;
        if(tw<2||th<2)continue;
        const wchar_t *name=rows[j]?rows[j]->name:id==RC_CLEAR?RW("其余未匹配项","Outside search"):RW("其他页","Other pages");
        COLORREF color=rows[j]?rc_color(t,(int)s->ledger.cards[rows[j]->id].category-1):t->muted;
        bool selected=a->hot==id||a->focus==id;
        COLORREF bg=t->contrast?t->surface:rc_blend(t->surface,color,selected?42:t->dark?31:21);
        box(c,l,top,tw,th,tw<22||th<22?1:9,bg,selected?t->ink:t->contrast?t->line:bg);
        if(tw>52&&th>27){
            int p=tw<100?6:13;
            label(c,l+p,top+(th<61?1:12),tw-2*p,25,name,tw<162?F_BODY:F_SUBTITLE,t->ink,0);
            if(th>=61){
                wchar_t line[100],size[64],pct[32];
                size_text(a,tiles[j].weight,size,64);rc_percent(tiles[j].weight,r->denominator,pct,32);
                swprintf(line,100,L"%ls  ·  %ls",size,pct);
                label(c,l+p,top+37,tw-2*p,22,line,F_SMALL,t->ink,0);
                if(th>=93&&tw>100)rc_track(c,l+p,top+th-19,tw-2*p,5,ratio_of(tiles[j].weight,r->denominator),color);
            }
        }
        hit(c,id,l,top,tw,th,true);
    }
    return y+h+6;
}
static int no_results(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;
    box(c,x,y,w,188,13,t->surface,t->line);
    rc_glyph(c,x+w/2-18,y+19,36,0xe721,t->muted);
    label(c,x+12,y+58,w-24,34,RW("没有找到匹配项","No matching items"),F_SUBTITLE,t->ink,DT_CENTER);
    button(c,*a->hub.view.term?RC_CLEAR:RC_FILTER,x+w/2-80,y+114,160,35,*a->hub.view.term?
        RW("清除搜索","Clear search"):RW("查看全部文件","See all files"),0,true);
    return y+204;
}
static int groups(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;
    rc_order(a);RcResults *r=a->hub.results;
    if(!r){label(c,x,y,w,55,RW("无法汇总，请按目录查看。","Summary unavailable. Use Folders."),F_BODY,t->muted,0);return y+64;}
    y=category_bar(c,x,y,w);
    y=legend(c,x,y,w,r);
    if(!r->count)y=no_results(c,x,y,w);
    else {
        y=page_bar(c,x,y,w,r);
        y=a->hub.view.map?space_map(c,x,y,w,r):list(c,x,y,w,r);
        if(!a->hub.view.map&&r->count>RC_PAGE){
            rc_link(c,RC_RETURN,x,y,w,32,RW("返回顶部切换分页","Back to page controls"),false);y+=36;
        }
    }
    label(c,x,y,w,23,RW("按文件大小统计，占比以当前分类为准。搜索不会改变占比。","File sizes as a share of the whole category, even when searching."),F_SMALL,t->muted,0);y+=24;
    label(c,x,y,w,23,RW("按安装位置分组，不代表其中每个文件都属于该软件。","An install folder can include files from other sources."),F_SMALL,t->muted,0);
    return y+32;
}
static int choose_scope(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;Browser *b=a->browser;
    bool pending=b->scope&&*b->scope;
    box(c,x,y,w,221,14,t->surface,t->line);
    rc_glyph(c,x+w/2-23,y+21,46,0xe8b7,rc_color(t,0));
    label(c,x+16,y+73,w-32,30,pending?RW("准备好扫描了","Ready to scan"):RW("从一个文件夹或磁盘开始","Start with a folder or drive"),F_SUBTITLE,t->ink,DT_CENTER);
    label(c,x+16,y+105,w-32,24,pending?b->scope:RW("只读分析，文件留在这台电脑上。","Read-only analysis. Your files stay on this PC."),F_BODY,t->muted,DT_CENTER|DT_PATH_ELLIPSIS);
    button(c,EX_SCOPE,x+w/2-(pending?164:82),y+153,160,36,pending?RW("重新选择","Change location"):RW("选择位置","Choose location"),pending?0:1,!ex_busy(a));
    if(pending)button(c,EX_SCAN,x+w/2+4,y+153,160,36,RW("开始扫描","Start scan"),1,!sm_busy(a)&&!ex_busy(a)&&!a->scanGate);
    return y+232;
}
int rc_files(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Browser *b=a->browser;RcView *v=&a->hub.view;
    if(c->record)a->hub.visibleCount=0;
    bool match=b->cache.scope&&b->scope&&!wcscmp(b->cache.scope,b->scope)&&!b->cache.stale;
    bool usable=match&&sm_same(a)&&a->sem->display.ledger.count;
    bool tree=v->files==1||(!v->files&&match&&!usable&&!b->cache.restored&&!b->cache.insightsPending&&!sm_background(a));
    int ids[]={RC_GROUPS,RC_TREE,NAV+2,NAV+3};
    const wchar_t *names[]={RW("按分类","Categories"),RW("按目录","Folders"),RW("大文件","Large files"),RW("重复文件","Duplicates")};
    int active=a->page==1?(tree?1:0):a->page;
    rc_tabs(c,x,y,w>575?542:w,4,ids,names,active);y+=48;
    if(a->page!=1||tree)return ex_draw(c,x,y,w);
    if(recent_busy(a)&&!b->cache.scope){
        label(c,x,y,w,48,recent_state(a),F_BODY,a->theme.muted,0);return y+60;
    }
    if(ex_busy(a)&&b->scan)return ex_draw(c,x,y,w);
    if(!match)return choose_scope(c,x,y,w);
    if(sm_background(a)||b->cache.insightsPending)y=sm_progress_line(c,x,y,w);
    if(!usable){
        bool pending=sm_busy(a)||b->cache.insightsPending;
        if(!pending){
            Theme *t=&a->theme;
            box(c,x,y,w,146,13,t->surface,t->line);
            label(c,x+16,y+15,w-32,28,b->cache.restored?RW("已恢复上次清单","Saved inventory restored"):
                b->cache.data.count?RW("已有文件清单","Inventory ready"):RW("当前范围没有文件","No files in this area"),F_SUBTITLE,t->ink,0);
            label(c,x+16,y+48,w-32,24,b->cache.restored?RW("重新核对文件后才能显示最新用途。","Recheck files to refresh their purposes."):
                RW("可按目录查看文件，或在本机识别用途。","Browse folders or identify file purposes locally."),F_SMALL,t->muted,0);
            bool restored=b->cache.restored;
            button(c,restored?SM_RECHECK:SM_USE_CACHE,x+16,y+88,168,33,restored?RW("重新核对","Recheck files"):RW("识别文件用途","Identify purposes"),1,restored||sm_can_use(a));
            button(c,EX_SCOPE,x+194,y+88,155,33,RW("更换范围","Change location"),0,!ex_busy(a));
            y+=160;
        }
        return y;
    }
    label(c,x,y,w-143,29,b->scope,F_SMALL,a->theme.muted,DT_PATH_ELLIPSIS);
    rc_link(c,EX_SCOPE,x+w-135,y,135,29,RW("更换范围  ›","Change location  ›"),false);
    return groups(c,x,y+39,w);
}

uint64_t rc_denominator(const App *a){return a->hub.results?a->hub.results->denominator:0;}
