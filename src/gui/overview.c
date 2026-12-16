#include "hub.h"
#include <math.h>
#include <string.h>

/* The working set owns the original paths. Only two stacked, independent
   shortlists per letter survive a subsequent scan. No recursive I/O on paint. */
static uint64_t amount_of(const RcFolder *f,int metric){return metric?f->logical:f->bytes;}
static void push_rank(RcFolder *items,int *count,int metric,RcFolder row)
{
    uint64_t size=amount_of(&row,metric);
    if(!size)return;
    int i=*count;
    while(i>0){
        uint64_t old=amount_of(items+i-1,metric);
        if(old>size||(old==size&&_wcsicmp(items[i-1].path,row.path)<=0))break;
        if(i<RC_RANKED)items[i]=items[i-1];
        --i;
    }
    if(i<RC_RANKED){items[i]=row;if(*count<RC_RANKED)++*count;}
}
void rc_top_build(Inventory *s)
{
    DsvmAnalysis *d=&s->data;
    if(!s->branches||!d->dir_count||s->tops)return;
    s->tops=calloc(26,sizeof(RcTop));if(!s->tops)return;
    for(size_t root=s->first;root!=SIZE_MAX;root=s->branches[root].sibling){
        const wchar_t *path=ex_path(d->dirs[root].directory.path);
        int k=(int)path[0]-'A';if(k<0||k>=26||path[1]!=L':')continue;
        RcTop *t=s->tops+k;t->present=true;t->at=s->at;
        bool drive=wcslen(path)==3;t->whole|=drive;
        t->partial|=d->progress.phase!=DSVM_DONE;
        /* Rank disjoint children of each scan root. A leaf chosen by the
           user contributes itself instead of an empty child list. */
        size_t i=s->branches[root].child;
        if(i==SIZE_MAX&&!drive)i=root;
        while(i!=SIZE_MAX){
            const DsvmAnalysisDir *row=d->dirs+i;
            RcFolder f={ex_path(row->directory.path),row->unique_allocated,row->directory.tree_bytes,
                        s->branches[i].files,row->unknown_allocation+s->branches[i].weak,i,k};
            for(int m=0;m<2;m++)push_rank(t->items[m],t->count+m,m,f);
            if(i==root)break;
            i=s->branches[i].sibling;
        }
    }
}
void rc_top_destroy(RcTop *t)
{
    if(!t)return;
    for(int m=0;m<2;m++)for(int j=0;j<t->count[m];j++)free((void *)t->items[m][j].path);
    free(t);
}
void rc_top_clear(App *a,int k)
{
    if(k<0||k>=26)return;
    rc_slices_free(&a->hub.slices[k]);a->hub.view.slicePage[k]=0;
    rc_top_destroy(a->hub.top[k]);a->hub.top[k]=NULL;
    if(a->hub.drawer==RC_RANK_CARD&&a->hub.folder.slot==k)rc_close(a);
}
void rc_top_observe(App *a,const Inventory *s)
{
    if(!s->tops||s->stale)return;
    for(size_t root=0;root<s->data.root_count;root++){
        const DsvmVolume *v=&s->data.roots[root].volume;
        int k=v->root[0]-L'A';
        if(k<0||k>=26||!a->present[k]||!v->guid[0]||_wcsicmp(v->guid,a->volumes[k].guid))continue;
        const RcTop *src=s->tops+k;
        if(!src->present||(s->restored&&a->hub.top[k]&&!a->hub.top[k]->restored))continue;
        bool repeated=false;
        for(size_t j=0;j<root;j++)if(s->data.roots[j].volume.root[0]==v->root[0]){repeated=true;break;}
        if(repeated)continue;
        RcTop *t=calloc(1,sizeof(*t));if(!t)continue;
        *t=*src;t->count[0]=t->count[1]=0;t->restored=s->restored;t->at=s->at;
        bool ok=true;
        for(int m=0;m<2;m++)for(int j=0;j<src->count[m];j++){
            t->items[m][j].path=_wcsdup(src->items[m][j].path);
            if(!t->items[m][j].path){ok=false;break;}
            t->count[m]++;
        }
        rc_top_clear(a,k);
        if(ok)a->hub.top[k]=t;else rc_top_destroy(t);
    }
}
static bool alias_of(const App *a,int k,int j)
{
    return a->present[j]&&*a->volumes[k].guid&&!_wcsicmp(a->volumes[k].guid,a->volumes[j].guid);
}
static bool has_capacity(const DsvmVolume *v)
{
    return v->volume_space_known&&v->total&&v->used<=v->total&&v->free<=v->total;
}
static bool first_drive(const App *a,int k)
{
    if(a->hub.view.drive)return k+1==a->hub.view.drive;
    for(int j=0;j<k;j++)if(alias_of(a,k,j)&&has_capacity(a->volumes+j))return false;
    return true;
}
static int ranking(const App *a,RcFolder *rows,int *scanned,int *full,int *partial,int *outdated)
{
    int n=0,m=a->hub.view.logical?1:0;
    *scanned=*full=*partial=*outdated=0;
    for(int k=0;k<26;k++){
        const RcTop *t=a->hub.top[k];
        if(!a->present[k]||!t||(a->hub.view.drive&&a->hub.view.drive!=k+1))continue;
        bool alias=false;
        if(!a->hub.view.drive)for(int j=0;j<k;j++)if(a->hub.top[j]&&alias_of(a,k,j)){alias=true;break;}
        if(alias)continue;
        ++*scanned;*full+=t->whole;*partial+=t->partial;*outdated+=t->restored;
        for(int i=0;i<t->count[m];i++)push_rank(rows,&n,m,t->items[m][i]);
    }
    return n;
}
bool rc_choose_rank(App *a,int slot)
{
    RcFolder rows[RC_RANKED];int scanned,full,partial,restored;
    int n=ranking(a,rows,&scanned,&full,&partial,&restored);
    if(slot<0||slot>=n)return false;
    a->hub.folder=rows[slot];
    a->hub.at=a->hub.top[rows[slot].slot]->at;
    return true;
}
bool rc_jump(App *a,const RcFolder *f)
{
    Browser *b=a->browser;
    if(!b||!f||!f->path||ex_busy(a))return false;
    Inventory *s=&b->cache;
    if(!s->scope||s->stale||f->index>=s->data.dir_count||
       _wcsicmp(ex_path(s->data.dirs[f->index].directory.path),f->path))return false;
    wchar_t *name=_wcsdup(s->scope);if(!name)return false;
    free(b->scope);b->scope=name;
    ViewRequest *q=&b->views[0];
    q->directory=f->index;q->filter=(ViewFilter){0};q->filter.sort=2;
    q->allocationMap=true;q->map=q->mixed=q->relative=false;
    ex_projection_free(b->pages);a->hub.view.files=1;
    gui_dispatch(a,NAV+1);return true;
}
void rc_hardware(const App *a,const DiskInfo *d,wchar_t *out,size_t cap)
{
    const wchar_t *bus=disk_bus(d->bus);
    const wchar_t *kind=d->medium==DISK_SOLID?RW("固态硬盘 SSD","SSD"):
        d->medium==DISK_ROTATING?RW("机械硬盘 HDD","HDD"):
        d->medium==DISK_VIRTUAL?RW("虚拟磁盘","Virtual disk"):RW("介质未报告","Medium unavailable");
    wchar_t bytes[64];if(d->capacity)size_text(a,d->capacity,bytes,64);
    else gui_copy(bytes,RW("容量未报告","Capacity unavailable"),64);
    swprintf(out,cap,RW("磁盘 %lu  ·  %ls%ls%ls  ·  %ls  ·  %ls","Disk %lu  ·  %ls%ls%ls  ·  %ls  ·  %ls"),
        (unsigned long)d->number,bus?bus:L"",bus?L" ":L"",kind,bytes,*d->model?d->model:RW("型号未报告","Model unavailable"));
}
static bool add_amount(uint64_t *p,uint64_t n)
{
    if(*p>UINT64_MAX-n)return false;
    *p+=n;return true;
}
RcTotals rc_totals(const App *a)
{
    RcTotals r={0};
    for(int k=0;k<26;k++){
        if(!a->present[k]||(a->hub.view.drive&&k+1!=a->hub.view.drive))continue;
        ++r.present;
        const DsvmVolume *v=a->volumes+k;
        if(!has_capacity(v)){++r.missing;continue;}
        if(!first_drive(a,k)){++r.duplicates;continue;}
        r.used[k]=v->used;++r.known;
        if(!add_amount(&r.total,v->total)||!add_amount(&r.occupied,v->used)||!add_amount(&r.free,v->free))r.overflow=true;
    }
    if(r.overflow){r.total=r.occupied=r.free=0;memset(r.used,0,sizeof(r.used));}
    return r;
}
typedef struct {
    int n;COLORREF colors[26],bg,track;uint64_t used[26],total;
} RingKey;
typedef struct RcRing {RingKey key;DWORD *pixels;} RcRing;
void rc_free_ring(App *a)
{
    if(a->hub.ring)free(a->hub.ring->pixels);
    free(a->hub.ring);a->hub.ring=NULL;
}
static int ordinal(const App *a,int k)
{
    int n=0;for(int j=0;j<k;j++)if(a->present[j])n++;return n;
}
/* A cached, antialiased annulus. Each coloured arc represents the used
   portion of ONE volume divided by the capacity of all selected volumes. */
static void bake_ring(RcRing *r,const RingKey *key)
{
    int n=key->n;double ends[27]={0},tau=6.283185307179586;
    double rad=n*.494,inner=n*.382;
    DWORD *pixels=malloc((size_t)n*(size_t)n*sizeof(*pixels));if(!pixels)return;
    for(int i=0;i<26;i++)ends[i+1]=ends[i]+(key->total?(double)key->used[i]/(double)key->total:0);
    for(int y=0;y<n;y++)for(int x=0;x<n;x++){
        double dx=x+.5-n*.5,dy=y+.5-n*.5,d=sqrt(dx*dx+dy*dy);
        double ink=fmin(rad-d+.5,d-inner+.5);
        COLORREF color=key->bg;
        if(ink>0){
            double angle=atan2(dx,-dy)/tau;if(angle<0)angle+=1.;
            int k=0;while(k<26&&ends[k+1]<=angle)++k;
            color=k<26?key->colors[k]:key->track;
            if(k<26&&ends[k+1]-ends[k]>.01&&ends[k+1]-ends[k]<.99999){
                double gap=fmin(angle-ends[k],ends[k+1]-angle)*tau*d;
                ink=fmin(ink,gap-.60);
            }
            if(ink<1)color=rc_blend(key->bg,color,(int)(fmax(0.,ink)*100.));
        }
        pixels[(size_t)y*n+x]=((DWORD)GetRValue(color)<<16)|((DWORD)GetGValue(color)<<8)|GetBValue(color);
    }
    free(r->pixels);r->pixels=pixels;r->key=*key;
}
static void ring(Canvas *c,int x,int y,int size,const RcTotals *s)
{
    App *a=c->a;Theme *t=&a->theme;
    int n=gui_scale(a,size);if(n<=0||n>1536)return;
    int px=gui_scale(a,x),py=gui_scale(a,y+c->yoff);
    RECT bounds={px,py,px+n,py+n};if(!RectVisible(c->dc,&bounds))return;
    RingKey key={0};key.n=n;key.bg=t->surface;key.track=t->contrast?t->line:rc_blend(t->surface,t->muted,t->dark?24:15);
    key.total=s->total;memcpy(key.used,s->used,sizeof(key.used));
    for(int k=0;k<26;k++)key.colors[k]=rc_color(t,ordinal(a,k));
    if(!a->hub.ring)a->hub.ring=calloc(1,sizeof(RcRing));
    RcRing *r=a->hub.ring;
    if(r){
        if(memcmp(&r->key,&key,sizeof(key)))bake_ring(r,&key);
        if(r->pixels&&!memcmp(&r->key,&key,sizeof(key))){
            BITMAPINFO bi={0};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=n;
            bi.bmiHeader.biHeight=-n;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
            SetDIBitsToDevice(c->dc,px,py,n,n,0,0,0,n,r->pixels,&bi,DIB_RGB_COLORS);
        }
    }
    wchar_t pct[32];rc_percent(s->occupied,s->total,pct,32);
    label(c,x+12,y+size/2-25,size-24,32,pct,size>=126?F_METRIC:F_SUBTITLE,t->ink,DT_CENTER);
    label(c,x+12,y+size/2+5,size-24,22,RW("已用","Used"),F_SMALL,t->muted,DT_CENTER);
}
static int scope_strip(Canvas *c,int x,int y,int w)
{
    App *a=c->a;RcView *v=&a->hub.view;
    const int ids[]={RC_DRIVES,RC_FOLDERS};
    const wchar_t *tabs[]={RW("磁盘占用","Drive usage"),RW("占用最多的文件夹","Largest folders")};
    int tw=w>=620?308:280,count=0;
    for(int i=0;i<26;i++)count+=a->present[i];
    rc_tabs(c,x,y,tw,2,ids,tabs,v->overview);
    int left=x+tw+12,right=x+w,unit=41,choice=80;
    if(left+choice+unit*count>right){left=x;y+=42;}
    else left=right-choice-unit*count;
    for(int i=0;i<=26;i++){
        if(i&&!a->present[i-1])continue;
        int bw=i?unit:choice;
        if(left+bw>right){left=x;y+=35;}
        wchar_t root[4]={(wchar_t)(L'A'+i-1),L':',0};
        rc_link(c,RC_DRIVE+i,left,y+2,bw-3,30,i?root:RW("全部盘符","All drives"),v->drive==i);
        left+=bw;
    }
    return y+48;
}
static int totals_card(Canvas *c,int x,int y,int w,const RcTotals *s)
{
    App *a=c->a;Theme *t=&a->theme;int size=w<600?112:138;
    int h=size+28,dx=x+size+(w<600?27:54),avail=x+w-dx-12;
    bool stacked=avail<420;
    if(stacked&&(!s->total||s->missing||s->duplicates))h+=28;
    box(c,x,y,w,h,14,t->surface,t->line);
    ring(c,x+(stacked?10:22),y+14,size,s);
    wchar_t buf[256];
    if(a->hub.view.drive)swprintf(buf,256,RW("%lc:  的空间","Space on %lc:"),L'A'+a->hub.view.drive-1);
    else swprintf(buf,256,RW("全部盘符  ·  已统计 %d 个分区","All drives  ·  %d volumes counted"),s->known);
    label(c,dx,y+13,avail,26,buf,stacked?F_BODY:F_SUBTITLE,t->ink,0);
    const wchar_t *keys[]={RW("已用空间","Used"),RW("可用空间","Free"),RW("总容量","Volume capacity")};
    const uint64_t vals[]={s->occupied,s->free,s->total};
    for(int i=0;i<3;i++){
        if(s->total)size_text(a,vals[i],buf,256);else gui_copy(buf,L"—",256);
        if(stacked){
            int row=y+41+i*24;
            label(c,dx,row,avail/2,23,keys[i],F_SMALL,t->muted,0);
            label(c,dx+avail/2,row,avail-avail/2-5,23,buf,F_BODY,t->ink,DT_RIGHT);
        }else{
            int col=dx+i*avail/3,step=avail/3;
            if(i)box(c,col-13,y+61,1,41,0,t->line,t->line);
            label(c,col,y+51,step-12,22,keys[i],F_SMALL,t->muted,0);
            label(c,col,y+72,step-14,34,buf,step<194?F_SUBTITLE:F_METRIC,t->ink,0);
        }
    }
    const wchar_t *note=RW("彩色部分是各盘符已使用的空间，灰色部分是剩余空间。","Each colour shows one drive’s usage. The track is the remaining space.");
    if(s->overflow)note=RW("容量合计超出可表示范围。请按盘符查看。","Total out of range. Select a drive.");
    else if(!s->total)note=RW("无法读取卷容量，未估算占用。","No readable capacity. Usage unavailable.");
    else if(s->duplicates||s->missing)note=RW("同一个分区只统计一次，容量未知的盘符未计入。","Duplicate volumes and drives without a known capacity are excluded.");
    else if(s->total-s->occupied!=s->free)note=RW("灰色部分含保留空间，可用容量以系统报告为准。","The unused portion may include reserves. Free space is reported separately.");
    else if(a->hub.view.drive)note=RW("占比按这个分区的总容量计算。","Usage is relative to this volume’s capacity.");
    if(!stacked||!s->total||s->missing||s->duplicates)label(c,dx,y+h-33,avail,23,note,F_SMALL,t->muted,0);
    return y+h+11;
}
static int volume_row(Canvas *c,int k,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;const DsvmVolume *v=a->volumes+k;
    const DiskSet *set=a->hardware+k;
    bool known=has_capacity(v);
    bool narrow=w<625;
    int h=narrow?111:80,pad=15,mid=x+(narrow?11:w*37/100),end=x+w-98;
    int hover=RC_LEGEND+k;
    bool interactive=a->focus==hover||a->hot==hover;
    COLORREF color=rc_color(t,ordinal(a,k));
    COLORREF fill=interactive?t->selected:t->surface;
    box(c,x,y,w,h,11,fill,a->focus==hover?t->ink:t->line);
    box(c,x+pad,y+16,10,10,5,color,color);
    wchar_t text[480],used[64],space[64],freeSpace[64],pct[32];
    const wchar_t *fallback=v->type==DRIVE_REMOTE?RW("非本地盘符","Non-local drive"):
        v->type==DRIVE_REMOVABLE?RW("可移动磁盘","Removable drive"):
        v->type==DRIVE_CDROM?RW("光盘驱动器","Optical drive"):RW("本地磁盘","Local disk");
    swprintf(text,480,L"%lc:    %ls",L'A'+k,*v->label?v->label:fallback);
    int labelW=(narrow?end:mid)-x-46;
    label(c,x+34,y+7,labelW,28,text,F_SUBTITLE,t->ink,0);
    if(known){
        size_text(a,v->used,used,64);size_text(a,v->free,freeSpace,64);size_text(a,v->total,space,64);
        rc_percent(v->used,v->total,pct,32);
        int by=y+(narrow?65:10),len=end-mid-6;
        swprintf(text,480,RW("已用 %ls / %ls    ·    可用 %ls","%ls of %ls used    ·    %ls free"),used,space,freeSpace);
        label(c,mid,by,len-66,21,text,F_SMALL,t->ink,0);
        label(c,mid+len-65,by,65,21,pct,F_BODY,t->ink,DT_RIGHT);
        rc_track(c,mid,by+26,len,7,ratio_of(v->used,v->total),color);
    }else{
        label(c,mid,y+(narrow?67:10),end-mid-5,30,v->type==DRIVE_REMOTE?
           RW("仅列出盘符，不访问网络。","Listed only. No network access."):
           RW("未就绪或无法读取容量","Not ready or capacity unavailable"),F_SMALL,t->muted,0);
    }
    if(set->count==1)rc_hardware(a,set->items,text,480);
    else if(set->count>1)swprintf(text,480,RW("跨 %llu 块磁盘  ·  点击查看每块硬盘的型号和容量","Spans %llu disks  ·  Select to see each model and capacity"),(unsigned long long)set->count);
    else gui_copy(text,v->type==DRIVE_REMOTE?RW("不适用","Not applicable"):RW("系统未提供硬盘型号或介质","Hardware information not reported"),480);
    label(c,x+(narrow?15:34),y+(narrow?36:47),end-x-(narrow?16:36),22,text,F_SMALL,t->muted,0);
    hit(c,hover,x+1,y+1,w-94,h-2,true);
    bool running=a->job.thread&&a->job.slot==k;
    bool can=v->accessible&&*v->guid&&!a->job.thread&&!ex_busy(a)&&!a->scanGate;
    if(running)button(c,DETAILS+k,x+w-85,y+(h-31)/2,72,31,RW("进度","Status"),1,true);
    else button(c,SCAN+k,x+w-85,y+(h-31)/2,72,31,RW("扫描","Scan"),0,can);
    return y+h+8;
}
static int folders(Canvas *c,int x,int y,int w,const RcTotals *s)
{
    App *a=c->a;Theme *t=&a->theme;int scanned,full,partial,outdated;
    RcFolder rows[RC_RANKED];
    int n=ranking(a,rows,&scanned,&full,&partial,&outdated);
    bool logical=a->hub.view.logical;
    wchar_t text[320],sz[72];
    swprintf(text,320,RW("已扫描 %d / %d 个盘符  ·  整盘 %d，局部 %d","%d of %d volumes scanned  ·  %d whole, %d partial scopes"),
        scanned,s->present-s->duplicates,full,scanned-full);
    label(c,x,y,w-156,32,text,F_BODY,t->ink,0);
    button(c,RC_FOLDER_METRIC,x+w-150,y,150,32,logical?RW("按文件大小 ⇄","File size ⇄"):RW("按实际占用 ⇄","Space used ⇄"),0,true);
    y+=40;
    if(partial||outdated){
        label(c,x,y,w,24,partial?RW("部分内容未能读取。排行仅包含已统计的文件。","Some content was inaccessible. Only observed files are ranked."):
            RW("含上次保存的结果，重新扫描可更新。","Includes saved results. Rescan to update."),F_SMALL,t->muted,0);y+=26;
    }
    if(!n){
        box(c,x,y,w,142,13,t->surface,t->line);
        label(c,x+10,y+21,w-20,29,!scanned?RW("先选择要扫描的磁盘","Choose a drive to scan"):
            RW("当前范围没有可排行的文件夹","No folders available for this ranking"),F_SUBTITLE,t->ink,DT_CENTER);
        label(c,x+12,y+52,w-24,25,!scanned?RW("扫描只读取文件信息，切换排行不会重新扫描。","Read-only. Switching views does not rescan."):
            RW("可切换大小口径，或选择其他范围。","Change the size metric or the selected drive."),F_SMALL,t->muted,DT_CENTER);
        button(c,RC_LAUNCH,x+w/2-86,y+89,172,32,RW("选择扫描范围","Choose scan area"),1,true);
        y+=156;
    }else{
        box(c,x,y,w,38+n*63+4,13,t->surface,t->line);
        label(c,x+15,y+2,w/2-18,34,RW("文件夹","Folder"),F_SMALL,t->muted,0);
        label(c,x+w/2,y+2,w/2-15,34,logical?RW("文件大小  ·  占所在分区","File size  ·  % of volume"):RW("已核实占用  ·  占所在分区","Space accounted for  ·  % of volume"),F_SMALL,t->muted,DT_RIGHT);
        y+=38;
        for(int j=0;j<n;j++){
            const RcFolder *f=rows+j;
            const DsvmVolume *v=a->volumes+f->slot;
            uint64_t size=amount_of(f,logical?1:0);
            size_text(a,size,sz,72);
            swprintf(text,320,L"%ls%ls",!logical&&f->unknown?L"≥ ":L"",sz);
            rc_draw_card(c,RC_RANK+j,x+1,y,w-2,ex_leaf(f->path),f->path,text,has_capacity(v)?
                (double)size/(double)v->total:-1.,rc_color(t,ordinal(a,f->slot)),true);
            y+=63;
        }
        y+=11;
    }
    label(c,x,y,w,24,RW("按各盘符最近一次扫描的一级文件夹排行，大小包含子目录。","Top-level folders of the latest scan per drive, including their contents."),F_SMALL,t->muted,0);y+=23;
    label(c,x,y,w,24,logical?RW("文件大小按路径统计，硬链接等可能使合计超过容量。","File sizes count paths and can exceed capacity, e.g. with hard links."):
        RW("实际占用去除已知硬链接重复。≥ 表示有文件未报告占用。","Known hard links count once. ≥ marks missing allocation data."),F_SMALL,t->muted,0);
    y+=28;
    if(scanned<s->present-s->duplicates||scanned>full){
        label(c,x,y,w,35,RW("未完整扫描的盘符","Drives without a whole-volume scan"),F_SUBTITLE,t->ink,0);y+=40;
        for(int k=0;k<26;k++)if(a->present[k]&&first_drive(a,k)&&(!a->hub.top[k]||!a->hub.top[k]->whole))y=volume_row(c,k,x,y,w);
    }
    return y;
}
int rc_overview(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;
    if(a->job.thread){
        wchar_t status[180],bytes[64];
        size_text(a,a->display.counts.logical,bytes,64);
        swprintf(status,180,RW("正在扫描 %lc:   ·   %llu 个文件   ·   %ls","Scanning %lc:   ·   %llu files   ·   %ls"),L'A'+a->job.slot,a->display.counts.files,bytes);
        box(c,x,y,w,48,10,t->surface,t->line);
        label(c,x+14,y+4,w-128,38,status,F_BODY,t->ink,0);
        button(c,CANCEL_SCAN,x+w-100,y+8,90,31,tr(a,T_stop),0,WaitForSingleObject(a->job.cancel,0)==WAIT_TIMEOUT);y+=59;
    }
    y=scope_strip(c,x,y,w);
    RcTotals s=rc_totals(a);
    if(a->volumeError||!s.present){
        label(c,x,y,w,40,tr(a,a->volumeError?T_notready:a->enumeration.thread?T_loading:T_empty),F_BODY,t->muted,0);
        y+=48;
    }
    if(a->hub.view.overview==1)y=folders(c,x,y,w,&s);
    else if(s.present){
        y=totals_card(c,x,y,w,&s);
        label(c,x,y,w-145,32,RW("点盘名浏览文件夹","Explore a drive"),F_SUBTITLE,t->ink,0);
        rc_link(c,RC_MORE,x+w-144,y,144,30,RW("更多扫描选项  ›","Scan settings  ›"),false);y+=40;
        y=rc_cards(c,x,y,w);
    }
    if(sm_same(a)&&!a->hub.view.drive&&!a->job.thread){
        wchar_t txt[180];swprintf(txt,180,RW("上次分析  ·  %llu 个文件用途待确认","Last analysis  ·  %llu purposes to review"),a->sem->display.result.unclassified.files);
        button(c,SM_REVIEW,x,y,w,32,txt,0,!sm_busy(a));y+=38;
    }else if(sm_background(a)||a->browser->cache.insightsPending)y=sm_progress_line(c,x,y,w);
    int chips[]={NAV+5,NAV+6,PR_EXPORT};
    const wchar_t *links[]={RW("空间变化","Space changes"),RW("历史记录","History"),RW("导出报告","Export")};
    for(int i=0;i<3;i++)button(c,chips[i],x+i*(w+8)/3,y+6,(w+8)/3-8,31,links[i],0,i!=2||!a->report);
    return y+42;
}
