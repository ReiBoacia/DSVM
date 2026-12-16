/* Compile only as a test. Real DSVM painting, isolated settings and a private
   fixture. No desktop pixels, machine labels or real drive names are saved. */
#define wmain previous_native_test
#include "ui.c"
#undef wmain
#include "hub.h"
#include "cleanup_ui.h"
static bool trip(App *a,DWORD ms)
{
    ULONGLONG until=GetTickCount64()+ms;
    do{
        pump();SendMessageW(a->hwnd,WM_TIMER,1,0);
        if(!a->job.thread&&!sm_busy(a)&&!recent_busy(a)&&!ex_busy(a)&&
           !a->browser->cache.insightsPending&&!a->enumeration.thread&&!a->history->thread)return true;
        Sleep(5);
    }while(GetTickCount64()<until);
    return false;
}
static bool has_id(App *a,int id){RECT r;return hit_id(a,id,&r);}
static bool all_fit(App *a)
{
    if(!paint(a))return false;
    for(size_t j=0;j<a->hitCount;j++){
        const Hit *h=a->hits+j;
        if(h->rect.left<0||h->rect.right>gui_scale(a,a->width)+2||h->rect.left>=h->rect.right||h->rect.top>=h->rect.bottom){
            fprintf(stderr,"outside %d size %dx%d page %d\n",h->id,a->width,a->height,a->page);return false;
        }
        for(size_t k=0;k<j;k++){
            const Hit *prev=a->hits+k;RECT overlap;
            if(IntersectRect(&overlap,&h->rect,&prev->rect)){
                if(a->hub.drawer&&(h->id==RC_CLOSE||prev->id==RC_CLOSE))continue;
                fprintf(stderr,"overlap %d %d page %d\n",h->id,prev->id,a->page);return false;
            }
        }
    }
    return true;
}
static int hardware_check(App *a)
{
    DWORD mask=GetLogicalDrives(),seen=0;
    int drives=0,known=0,local=0,model=0,medium=0,physical=0,maps=0,identical=0,disks=0;
    for(int k=0;k<26;k++)if(a->present[k]){
        seen|=1u<<k;drives++;
        const DsvmVolume *v=a->volumes+k;
        bool ok=v->accessible&&*v->guid;local+=ok;
        if(v->volume_space_known){known++;CHECK(v->used<=v->total&&v->free<=v->total);}
        const DiskSet *set=a->hardware+k;
        if(!ok){CHECK(!set->count);continue;}
        for(size_t j=0;j<set->count;j++){
            const DiskInfo *d=set->items+j;
            maps++;model+=!!d->model[0];medium+=d->medium!=DISK_UNCERTAIN;physical+=d->capacity!=0;
            bool shared=false;
            for(int i=0;i<k;i++)for(size_t m=0;m<a->hardware[i].count;m++){
                const DiskInfo *prev=a->hardware[i].items+m;
                if(d->number==prev->number){
                    CHECK(d->medium==prev->medium&&d->bus==prev->bus&&d->capacity==prev->capacity&&!wcscmp(d->model,prev->model));shared=true;
                }
            }
            if(shared)identical++;else disks++;
        }
    }
    CHECK(mask&&seen==mask&&all_fit(a));
    RcTotals t=rc_totals(a);CHECK(t.present==drives&&t.known+t.duplicates==known&&!t.overflow);
    printf("{\"letters\":%d,\"eligible\":%d,\"volumes\":%d,\"mappings\":%d,\"models\":%d,\"media\":%d,"
           "\"physical_capacity\":%d,\"disks\":%d,\"shared\":%d,\"logical_mask_match\":true,\"mica\":%d,\"backdrop\":%d,\"dpi\":%u}\n",
           drives,local,known,maps,model,medium,physical,disks,identical,a->theme.mica,a->theme.actual,a->dpi);return 0;
}
static void sample_drives(App *a)
{
    for(int k=0;k<26;k++){disk_clear(a->hardware+k);a->present[k]=false;rc_top_clear(a,k);}
    const wchar_t *names[]={L"Windows",L"工作资料",L"游戏库",L"归档与备份"};
    const unsigned slots[]={2,3,4,5},used[]={289,126,673,378},sizes[]={400,600,1000,2000};
    for(int j=0;j<4;j++){
        int k=(int)slots[j];DsvmVolume *v=a->volumes+k;*v=(DsvmVolume){0};
        a->present[k]=true;v->type=DRIVE_FIXED;v->accessible=v->volume_space_known=true;
        swprintf(v->root,4,L"%lc:\\",L'A'+k);swprintf(v->guid,64,L"fixture-%d",j);
        gui_copy(v->label,names[j],ARRAYSIZE(v->label));gui_copy(v->filesystem,L"NTFS",ARRAYSIZE(v->filesystem));
        v->total=(uint64_t)sizes[j]*1000000000;v->used=(uint64_t)used[j]*1000000000;v->free=v->total-v->used;
        DiskInfo disk={0};disk.number=j<2?0:j-1;
        disk.medium=j<3?DISK_SOLID:DISK_ROTATING;disk.bus=j<3?17:11;
        disk.capacity=(j==3?2000ull:1000ull)*1000000000;
        gui_copy(disk.model,j<2?L"Example S1":j==2?L"Example S2 Pro":L"Example Archive H2",ARRAYSIZE(disk.model));
        disk_add(a->hardware+k,&disk);
        RcTop *t=calloc(1,sizeof(*t));if(!t)continue;
        a->hub.top[k]=t;t->present=t->whole=true;t->at=(SYSTEMTIME){2026,12,0,16,15,30,0,0};
        const wchar_t *folders[]={L"Windows",L"Program Files",L"视频项目",L"文档资料",L"SteamLibrary",L"Games",L"影像归档",L"旧项目"};
        for(int i=0;i<2;i++)for(int m=0;m<2;m++){
            wchar_t tmp[64];swprintf(tmp,64,L"%lc:\\%ls",L'A'+k,folders[j*2+i]);
            uint64_t n=(i?2:6)*(v->used/10);
            t->items[m][i]=(RcFolder){_wcsdup(tmp),n,n+512,127*(uint64_t)(j+i+1),i==0&&j==2?1:0,SIZE_MAX,k};
            t->count[m]++;
        }
    }
    show_fixture_drives=true;
}
/* A two-volume projection includes aliases, conflicting evidence, a missing
   allocation and enough categories to test pagination on a single card. */
static int card_fixture(App *a,const wchar_t *out)
{
    sample_drives(a);SemPanel *p=a->sem;SmSet *s=&p->display;
    struct DsvmHistoryRoot roots[4]={0};DsvmEntry rows[32]={0};SemFile facts[32]={0};
    const uint16_t uses[]={SU_SYSTEM,SU_COMPONENT,SU_CACHE,SU_SETTINGS,SU_DOCUMENT,SU_CODE,SU_ASSET,SU_NONE};
    const uint16_t types[]={STY_VIDEO,STY_IMAGE,STY_DOCUMENT,STY_ARCHIVE,STY_CODE,STY_TEXT,STY_FONT,STY_NONE};
    const uint16_t formats[]={SF_VPK,SF_PAK,SF_UCAS,SF_BINK,SF_UTOC,SF_PNG,SF_PE,SF_NONE};
    const unsigned sizes[]={37,21,12,9,7,3,1,7};
    LONG shared=2;
    CHECK(!s->ready&&!s->owners&&!a->browser->cache.owners);
    for(int j=0;j<4;++j){
        roots[j].volume=a->volumes[j+2];roots[j].path=roots[j].volume.root;
        for(int i=0;i<8;++i){
            int pos=j*8+i;DsvmEntry *e=rows+pos;
            e->owner=(size_t)pos;e->consistent=true;e->file.path=roots[j].path;
            e->file.identity_known=e->file.allocated_known=true;
            e->file.logical_bytes=e->file.allocated_bytes=roots[j].volume.used/100*sizes[i];
            SemFile *f=facts+pos;
            if(i!=7){
                f->facts[SL_USE]=(SemFact){uses[i],SB_SHAPE,ST_CHECKED};
                f->facts[SL_TYPE]=(SemFact){types[i],SB_SHAPE,ST_CHECKED};
                f->facts[SL_FORMAT]=(SemFact){formats[i],SB_SHAPE,ST_CHECKED};
            }else f->facts[SL_USE]=(SemFact){SU_LAUNCH,SB_SHAPE,ST_CHECKED|ST_CONFLICT};
        }
    }
    rows[30].owner=29;rows[31].file.allocated_known=false;
    s->inventory.entries=rows;s->inventory.count=s->result.count=32;
    s->inventory.roots=roots;s->inventory.root_count=4;s->inventory.progress.phase=DSVM_DONE;
    s->result.rows=facts;s->result.mode=SEM_SMART;s->ready=true;s->generation=14;
    s->owners=a->browser->cache.owners=&shared;
    rc_slices_build(s,NULL);rc_slices_attach(a);
    for(int j=2;j<6;++j)CHECK(a->hub.slices[j]);
    a->prefs.theme=2;theme_apply(a);
    CHECK(all_fit(a)&&click(a,RC_AXIS+3*RC_AXES+RC_TYPE)&&a->hub.view.axis[2]==RC_USE);
    CHECK(click(a,RC_AXIS+4*RC_AXES+RC_FORMAT)&&click(a,RC_AXIS+5*RC_AXES+RC_FOLDER));
    resize(a,1340,1340);
    CHECK(all_fit(a)&&png(a,out,L"13-cards"));
    CHECK(click(a,RC_MORE_ROWS+2)&&a->hub.view.slicePage[2]==1&&a->hub.view.slicePage[3]==0&&click(a,RC_LESS+2));
    CHECK(click(a,RC_DRIVE+3)&&click(a,RC_AXIS+2*RC_AXES+RC_TYPE));
    CHECK(has_id(a,RC_SLICE+2*RC_PER_PAGE)&&!has_id(a,RC_SLICE+3*RC_PER_PAGE));
    wchar_t pct[32];rc_percent(rows[0].file.allocated_bytes,roots[0].volume.total,pct,32);
    CHECK(!wcscmp(pct,L"26.7%"));
    CHECK(click(a,RC_DRIVE));
    s->generation=15;CHECK(paint(a)&&!has_id(a,RC_SLICE+2*RC_PER_PAGE));
    s->owners=a->browser->cache.owners=NULL;
    s->inventory=(DsvmAnalysis){0};s->result=(DsvmSemantic){0};s->ready=false;
    for(int j=2;j<6;++j)rc_top_clear(a,j);
    CHECK(!a->hub.slices[2]&&!a->hub.slices[5]);
    printf("{\"drives\":4,\"paths\":32,\"axes\":5,\"cached_drill_blocked\":true}\n");
    return 0;
}
static int explore_fixture(App *a,const wchar_t *sample,const wchar_t *out)
{
    int k=sample[0]-L'A';CHECK(k>=0&&k<26&&a->present[k]);
    CHECK(click(a,RC_MODE+SEM_DEEP)&&a->sem->mode==SEM_DEEP&&!sm_busy(a));
    CHECK(click(a,RC_MODE+SEM_BASIC)&&a->sem->mode==SEM_BASIC);
    CHECK(click(a,RC_RUN+k)&&trip(a,12000)&&a->page==1&&!a->job.thread);
    CHECK(a->browser->scope&&!wcscmp(a->browser->scope,a->volumes[k].root)&&!a->browser->cache.scope);
    CHECK(click(a,NAV)&&trip(a,12000)&&gui_prompt(a,k,sample));
    gui_action(a,CONFIRM);CHECK(trip(a,60000)&&sm_same(a));
    CHECK(a->sem->display.result.mode==SEM_BASIC);
    CHECK(click(a,NAV+1)&&trip(a,12000)&&click(a,RC_MODE+SEM_SMART)&&a->sem->mode==SEM_SMART);
    LONG *before=a->browser->cache.owners;
    CHECK(click(a,RC_TREE)&&trip(a,12000)&&click(a,SM_USE_CACHE));CHECK(trip(a,60000)&&a->sem->display.result.mode==SEM_SMART);
    CHECK(a->browser->cache.owners==before&&sm_same(a)&&a->hub.slices[k]);
    CHECK(click(a,PR_CLOSE)&&click(a,NAV)&&trip(a,12000));
    CHECK(click(a,RC_DRIVE+k+1)&&all_fit(a));
    for(int axis=0;axis<RC_FOLDER;axis++){
        CHECK(click(a,RC_AXIS+k*RC_AXES+axis)&&all_fit(a));
        CHECK(click(a,RC_SLICE+k*RC_PER_PAGE)&&trip(a,12000)&&sm_active(a));
        SemPanel *p=a->sem;SmFilter *f=&p->view.spec;
        CHECK(f->drive==(unsigned)k+1&&f->charge&&p->view.files&&p->view.ids);
        uint64_t bytes=0,files=0;
        for(size_t i=0;i<p->display.result.count;i++){
            const SemFile *r=p->display.result.rows+i;
            const DsvmEntry *e=p->display.inventory.entries+i;
            if(ex_path(e->file.path)[0]!=sample[0])continue;
            unsigned dim=axis==RC_USE?SL_USE:axis==RC_TYPE?SL_TYPE:axis==RC_FORMAT?SL_FORMAT:SL_SCOPE;
            unsigned value=sem_known(r->facts[dim])?r->facts[dim].value:0;
            if(axis==RC_INSTALL)value=value&&(r->kind==SG_APP||r->kind==SG_GAME||r->kind==SG_PLATFORM)?r->scope:0;
            unsigned key=axis==RC_USE?(unsigned)f->role:axis==RC_TYPE?f->type-1:axis==RC_FORMAT?f->format-1:f->app-1;
            if(value==key){files++;bytes+=sem_charge(&p->display.inventory,i);}
        }
        CHECK(p->view.files==files&&p->view.bytes==bytes);
        CHECK(click(a,PR_CLOSE)&&all_fit(a));
    }
    CHECK(click(a,RC_AXIS+k*RC_AXES+RC_FOLDER)&&click(a,RC_SLICE+k*RC_PER_PAGE));
    CHECK(trip(a,12000)&&a->page==1&&a->hub.view.files==1&&a->browser->views->allocationMap);
    CHECK(click(a,EX_UP)&&trip(a,12000)&&all_fit(a));
    CHECK(a->browser->views->directory==a->browser->cache.first);
    a->prefs.theme=2;theme_apply(a);resize(a,1350,1120);
    CHECK(all_fit(a)&&png(a,out,L"14-tree"));
    CHECK(click(a,EX_METRIC)&&trip(a,12000)&&a->browser->views->relative);
    CHECK(click(a,EX_METRIC)&&trip(a,12000)&&!a->browser->views->allocationMap);
    CHECK(click(a,EX_METRIC)&&trip(a,12000)&&a->browser->views->allocationMap);
    Projection *pr=a->browser->pages;size_t pos=0;
    while(pos<pr->count&&pr->rows[pos].kind!=ROW_DIR)pos++;
    CHECK(pos<pr->count&&pos<EX_BATCH);
    size_t wanted=pr->rows[pos].index;
    CHECK(click(a,EX_ENTER+(int)pos)&&trip(a,12000)&&a->browser->views->directory==wanted);
    SendMessageW(a->hwnd,WM_XBUTTONUP,MAKEWPARAM(0,XBUTTON1),0);
    CHECK(trip(a,12000)&&a->browser->views->directory==a->browser->cache.first);
    resize(a,540,540);CHECK(all_fit(a));
    CHECK(click(a,EX_MIX)&&trip(a,12000)&&all_fit(a));
    CHECK(a->browser->cache.owners==before&&sm_same(a));
    printf("{\"axes\":5,\"files\":%zu,\"reused\":true,\"side\":true,\"modes\":3}\n",a->browser->cache.data.count);
    return 0;
}
static int test_preferences(App *a)
{
    CHECK(click(a,RC_QUICK)&&a->hub.drawer==RC_OPTIONS&&all_fit(a));
    CHECK(click(a,RC_CPU)&&a->prefs.cpuOnly&&settings_load(a)&&a->prefs.cpuOnly);
    CHECK(click(a,RC_AUTO)&&!a->prefs.cpuOnly&&settings_load(a)&&!a->prefs.cpuOnly);
    int themes[]={SOLID_LIGHT,SOLID_DARK,THEME+2,THEME+1};
    for(int i=0;i<4;i++){
        CHECK(click(a,themes[i])&&a->hub.drawer==RC_OPTIONS);
        CHECK(a->theme.dark==(i==1||i==2)&&a->prefs.standard==(i<=1));
    }
    CHECK(click(a,RC_CLOSE)&&!a->hub.drawer);
    wchar_t buf[160],skip[160],bad[160];
    RcLast value={0};rc_status(a,&value,buf,160);
    value.seen=true;rc_status(a,&value,skip,160);CHECK(wcscmp(skip,buf));
    value.error=ERROR_FILE_NOT_FOUND;rc_status(a,&value,bad,160);
    CHECK(wcscmp(skip,bad)&&wcscmp(buf,bad));
    for(int k=1;k<SEM_GPU_COUNT;k++){
        value.error=0;value.cpu=value.calls=1;value.problem=k;rc_status(a,&value,buf,160);
        CHECK(wcsstr(buf,sem_gpu_issue(k,true))&&wcsstr(buf,L"处理器"));
    }
    return 0;
}
static int test_drive_tabs(App *a,const wchar_t *out)
{
    sample_drives(a);
    CHECK(!a->hub.view.overview&&!a->hub.view.drive&&all_fit(a));
    CHECK(png(a,out,L"01-overview")&&click(a,RC_LEGEND+2)&&a->hub.drawer==RC_VOLUME);
    CHECK(all_fit(a)&&png(a,out,L"02-disk"));
    CHECK(click(a,RC_FOLDERS)&&a->hub.view.drive==3&&a->hub.view.overview==1&&all_fit(a));
    CHECK(has_id(a,RC_RANK+1)&&!has_id(a,RC_RANK+2));
    CHECK(click(a,RC_DRIVE)&&!a->hub.view.drive&&all_fit(a)&&has_id(a,RC_RANK+7));
    CHECK(png(a,out,L"03-largest"));
    CHECK(click(a,RC_RANK)&&a->hub.drawer==RC_RANK_CARD&&a->hub.folder.slot==4);
    CHECK(a->hub.folder.bytes==403800000000ull&&a->hub.folder.unknown==1);
    CHECK(png(a,out,L"04-folder"));
    SendMessageW(a->hwnd,WM_KEYDOWN,VK_ESCAPE,0);CHECK(!a->hub.drawer);
    CHECK(click(a,RC_FOLDER_METRIC)&&a->hub.view.logical);
    CHECK(click(a,RC_DRIVES)&&!a->hub.view.overview);
    CHECK(click(a,RC_DRIVE+4)&&a->hub.view.drive==4&&all_fit(a));
    CHECK(has_id(a,RC_LEGEND+3)&&!has_id(a,RC_LEGEND+2));
    SendMessageW(a->hwnd,WM_XBUTTONUP,MAKEWPARAM(0,XBUTTON1),0);CHECK(!a->hub.view.drive);
    CHECK(click(a,RC_DRIVE+4)&&click(a,SM_OPEN)&&sm_active(a));
    CHECK(a->sem->scope&&!wcscmp(a->sem->scope,a->volumes[3].root)&&!sm_busy(a)&&click(a,PR_CLOSE));
    CHECK(click(a,RC_DRIVE)&&trip(a,15000)&&!test_preferences(a)&&all_fit(a));
    CHECK(click(a,NAV+4)&&all_fit(a)&&has_id(a,RC_TOOLS)&&png(a,out,L"05-suggestions"));
    CHECK(click(a,RC_TOOLS)&&all_fit(a)&&has_id(a,CU_UNIFIED)&&click(a,RC_RECOMMEND));
    CHECK(click(a,NAV)&&all_fit(a));
    a->prefs.theme=2;theme_apply(a);
    CHECK(png(a,out,L"06-dark")&&click(a,RC_QUICK)&&png(a,out,L"07-settings"));
    SendMessageW(a->hwnd,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(12,56));
    SendMessageW(a->hwnd,WM_LBUTTONUP,0,MAKELPARAM(12,56));CHECK(!a->hub.drawer);
    return 0;
}
static int test_media(App *a)
{
    sample_drives(a);
    RcTotals t=rc_totals(a);
    CHECK(t.present==4&&t.known==4&&!t.duplicates&&!t.missing&&!t.overflow);
    CHECK(t.total==4000000000000ull&&t.occupied==1466000000000ull&&t.free==2534000000000ull);
    CHECK(t.used[2]==289000000000ull&&t.used[3]==126000000000ull);
    a->present[6]=true;a->volumes[6]=a->volumes[3];a->volumes[6].root[0]=L'G';
    a->present[7]=true;a->volumes[7]=(DsvmVolume){0};a->volumes[7].type=DRIVE_REMOTE;
    a->present[8]=true;a->volumes[8]=(DsvmVolume){0};a->volumes[8].type=DRIVE_REMOVABLE;
    RcTotals extra=rc_totals(a);
    CHECK(extra.present==7&&extra.known==4&&extra.missing==2&&extra.duplicates==1&&
        extra.occupied==t.occupied&&extra.total==t.total&&extra.free==t.free&&!extra.used[6]);
    CHECK(all_fit(a)&&click(a,RC_DRIVE+7)&&all_fit(a));
    extra=rc_totals(a);
    CHECK(extra.known==1&&extra.occupied==t.used[3]&&extra.total==a->volumes[3].total);
    CHECK(click(a,RC_DRIVE+8)&&all_fit(a));
    extra=rc_totals(a);CHECK(!extra.known&&!extra.total&&extra.missing==1);
    CHECK(click(a,RC_LEGEND+7)&&all_fit(a)&&click(a,RC_CLOSE));
    CHECK(click(a,RC_DRIVE+3)&&all_fit(a));
    DiskInfo another=a->hardware[4].items[0];
    CHECK(disk_add(a->hardware+2,&another)&&a->hardware[2].count==2);
    CHECK(click(a,RC_LEGEND+2)&&all_fit(a)&&click(a,RC_CLOSE));
    CHECK(click(a,RC_DRIVE)&&all_fit(a));
    for(int k=0;k<26;k++)if(!a->present[k]){
        a->present[k]=true;a->volumes[k]=(DsvmVolume){0};a->volumes[k].type=DRIVE_CDROM;
    }
    CHECK(rc_totals(a).present==26);
    resize(a,540,490);CHECK(all_fit(a)&&click(a,RC_FOLDERS)&&all_fit(a)&&click(a,RC_DRIVES));
    a->volumes[2].total=UINT64_MAX;
    t=rc_totals(a);CHECK(t.overflow&&!t.total&&!t.occupied&&!t.free&&all_fit(a));
    printf("{\"aliases\":1,\"offline\":2,\"spanned\":true,\"overflow\":true,\"max_letters\":26}\n");
    return 0;
}
static int test_reopen(App *a,const wchar_t *sample)
{
    int k=sample[0]-L'A';
    CHECK(k>=0&&k<26&&a->catalogRead&&a->hasResults&&!a->resultError&&a->present[k]);
    CHECK(!a->browser->cache.data.count&&!a->hub.view.overview&&!a->hub.view.drive);
    RcTop *t=a->hub.top[k];CHECK(t&&t->present&&t->restored&&!t->whole&&t->count[1]>0);
    CHECK(!a->hub.slices[k]&&click(a,RC_DRIVE+k+1)&&all_fit(a));
    CHECK(click(a,RC_AXIS+k*RC_AXES+RC_TYPE)&&all_fit(a)&&!has_id(a,RC_SLICE+k*RC_PER_PAGE));
    CHECK(click(a,RC_AXIS+k*RC_AXES+RC_USE)&&all_fit(a)&&click(a,RC_DRIVE));
    CHECK(click(a,RC_FOLDERS)&&click(a,RC_FOLDER_METRIC)&&all_fit(a));
    CHECK(click(a,RC_RANK)&&a->hub.drawer==RC_RANK_CARD&&a->hub.folder.slot==k&&all_fit(a));
    CHECK(!wcscmp(t->items[1][0].path,a->hub.folder.path));
    CHECK(!wcsncmp(a->hub.folder.path,sample,wcslen(sample))&&click(a,RC_CLOSE));
    CHECK(!a->browser->cache.data.count&&!a->job.thread&&!recent_busy(a));
    printf("{\"reopened\":%d,\"preview_only\":true}\n",t->count[1]);
    return 0;
}
static int test_group(App *a,const wchar_t *sample,const wchar_t *out)
{
    int k=sample[0]-L'A';CHECK(k>=0&&k<26&&a->present[k]);
    CHECK(gui_prompt(a,k,sample));gui_action(a,CONFIRM);CHECK(trip(a,60000)&&sm_same(a));
    CHECK(click(a,NAV)&&trip(a,15000)&&click(a,RC_FOLDERS)&&all_fit(a));
    RcTop *t=a->hub.top[k];
    CHECK(t&&t->present&&!t->whole&&t->count[1]>0);
    for(int m=0;m<2;m++)for(int i=0;i<t->count[m];i++){
        RcFolder *f=&t->items[m][i];const Inventory *s=&a->browser->cache;
        CHECK(f->index<s->data.dir_count);
        const DsvmAnalysisDir *d=s->data.dirs+f->index;
        CHECK(f->logical==d->directory.tree_bytes&&f->bytes==d->unique_allocated);
        CHECK(!wcscmp(f->path,ex_path(d->directory.path))&&f->files==s->branches[f->index].files);
    }
    CHECK(click(a,RC_FOLDER_METRIC)&&click(a,RC_RANK)&&a->hub.drawer==RC_RANK_CARD);
    size_t first=a->hub.folder.index;
    CHECK(click(a,RC_CONTENTS)&&trip(a,20000)&&a->page==1&&a->hub.view.files==1);
    CHECK(a->browser->views[0].directory==first);CHECK(paint(a)&&has_id(a,RC_GROUPS));
    CHECK(click(a,RC_GROUPS)&&trip(a,15000)&&all_fit(a)&&has_id(a,RC_MAP));
    SmSet *s=&a->sem->display;RcLedger *g=&s->ledger;
    CHECK(g->count>=3&&g->which);
    uint64_t total=0,n=0,paid=0,part=0;
    for(size_t j=0;j<g->count;j++){
        const RcCard *row=g->cards+j;
        n+=row->files;total+=row->bytes;paid+=row->charged;
        if(row->category==RC_GAMES)part+=row->bytes;
        for(int i=0;i<row->shown;i++){
            size_t index=row->parts[i].index;
            CHECK(index<s->inventory.count&&g->which[index]==j&&row->parts[i].bytes==s->inventory.entries[index].file.logical_bytes);
            CHECK(!i||row->parts[i-1].bytes>=row->parts[i].bytes);
        }
    }
    CHECK(total==s->inventory.progress.logical&&n==s->inventory.count&&paid==s->inventory.unique_allocated);
    CHECK(part&&part<total&&rc_denominator(a)==total&&png(a,out,L"08-files"));
    CHECK(click(a,RC_FILTER+RC_GAMES)&&all_fit(a)&&rc_denominator(a)==part&&a->hub.visibleCount>=2);
    CHECK(click(a,RC_SORT_NAME)&&paint(a)&&a->hub.view.sort==1);
    CHECK(click(a,RC_SORT_NAME)&&paint(a)&&a->hub.view.sort==3);
    CHECK(click(a,RC_SORT_SIZE)&&paint(a)&&!a->hub.view.sort);
    CHECK(click(a,RC_SEARCH)&&a->hub.edit&&a->hub.editing);
    SetWindowTextW(a->hub.edit,L"Aurora");
    SendMessageW(a->hub.edit,WM_KEYDOWN,VK_RETURN,0);CHECK(paint(a)&&rc_denominator(a)==part&&a->hub.visibleCount==1);
    CHECK(click(a,RC_MAP)&&all_fit(a)&&has_id(a,RC_CLEAR)&&a->hub.visibleCount==1&&png(a,out,L"09-filter"));
    CHECK(click(a,RC_CLEAR)&&paint(a)&&a->hub.visibleCount>=2);
    CHECK(click(a,RC_FILTER)&&paint(a)&&rc_denominator(a)==total&&png(a,out,L"10-map"));
    CHECK(click(a,RC_ROW)&&a->hub.drawer==RC_CARD);
    size_t selected=a->hub.card;uint64_t expected=g->cards[selected].files;
    CHECK(all_fit(a)&&click(a,RC_WHY)&&a->hub.why&&png(a,out,L"11-detail"));
    CHECK(click(a,RC_CONTENTS)&&trip(a,15000)&&sm_active(a)&&a->sem->view.count==expected);
    for(size_t i=0;i<a->sem->view.count;i++)CHECK(g->which[sm_id(a->sem,i)]==selected);
    CHECK(click(a,SM_RESET)&&trip(a,15000)&&a->sem->view.count==n&&all_fit(a));
    CHECK(click(a,SM_MODE+SEM_DEEP)&&paint(a)&&has_id(a,SM_USE_CACHE));
    CHECK(click(a,RC_RESUME)&&trip(a,15000)&&a->page==1&&!a->product->panel&&a->hub.view.files==2&&!a->hub.view.map);
    CHECK(click(a,RC_LIST)&&click(a,RC_SEARCH)&&a->hub.editing);
    SetWindowTextW(a->hub.edit,L"__does_not_exist_123__");SendMessageW(a->hub.edit,WM_KEYDOWN,VK_RETURN,0);
    CHECK(all_fit(a)&&!has_id(a,RC_ROW)&&has_id(a,RC_CLEAR)&&click(a,RC_CLEAR)&&all_fit(a)&&has_id(a,RC_ROW));
    printf("{\"items\":%llu,\"groups\":%llu,\"logical\":%llu,\"known_allocation\":%llu,\"filters\":true,"
        "\"search\":true,\"exact_membership\":true,\"group_bytes\":%llu,\"folders\":%d}\n",n,(uint64_t)g->count,total,paid,part,t->count[1]);
    return 0;
}
static int test_matrix(App *a,const wchar_t *out)
{
    sample_drives(a);
    int count=0;int sizes[][2]={{540,490},{815,670},{1060,740},{1290,900}};
    unsigned dpi[]={96,120,144,192};
    for(int theme=0;theme<4;theme++)for(int lang=1;lang<=2;lang++){
        a->prefs.language=lang;a->prefs.theme=theme%2+1;a->prefs.standard=theme>=2;
        CHECK(language_load(a));theme_apply(a);
        for(int scale=0;scale<4;scale++){
            RECT rect;GetWindowRect(a->hwnd,&rect);SendMessageW(a->hwnd,WM_DPICHANGED,MAKEWPARAM(dpi[scale],dpi[scale]),(LPARAM)&rect);
            for(int size=0;size<4;size++){
                resize(a,sizes[size][0],sizes[size][1]);
                CHECK(a->dpi==dpi[scale]&&all_fit(a));
                if(theme==0&&lang==2&&scale==0&&size==0)CHECK(png(a,out,L"12-narrow"));
                CHECK(click(a,RC_FOLDERS)&&all_fit(a));
                CHECK(click(a,RC_DRIVES)&&all_fit(a));
                CHECK(click(a,RC_QUICK)&&all_fit(a)&&click(a,RC_CLOSE));
                CHECK(click(a,NAV+4)&&all_fit(a)&&click(a,NAV)&&all_fit(a));
                ++count;
            }
        }
    }
    printf("{\"layouts\":%d,\"themes\":4,\"languages\":2,\"dpi\":4,\"widths\":4}\n",count);
    return 0;
}
static int deep_test(App *a,const wchar_t *sample,const wchar_t *out,const wchar_t *mode)
{
    CHECK(click(a,RC_QUICK)&&click(a,!wcscmp(mode,L"hub_cpu")?RC_CPU:RC_AUTO)&&click(a,RC_CLOSE));
    CHECK(click(a,SM_OPEN));SemPanel *p=a->sem;
    free(p->scope);p->scope=_wcsdup(sample);CHECK(p->scope&&p->has_lrm);
    CHECK(click(a,SM_MODE+SEM_DEEP)&&click(a,SM_START)&&trip(a,160000));
    RcLast last=a->hub.last;
    CHECK(!p->error&&last.seen&&last.calls&&last.calls==last.cpu+last.gpu&&last.adapter&&!last.error);
    if(!wcscmp(mode,L"hub_cpu"))CHECK(last.cpu&&!last.gpu&&last.attempts==1&&!last.problem);
    if(!wcscmp(mode,L"hub_fallback"))CHECK(last.cpu&&!last.gpu&&last.problem&&last.attempts==2);
    if(!wcscmp(mode,L"hub_cuda"))CHECK(last.gpu&&!last.cpu&&last.layers==last.total&&last.total>0&&last.attempts==1);
    CHECK(click(a,PR_CLOSE)&&click(a,NAV+4)&&click(a,RC_QUICK)&&all_fit(a)&&png(a,out,mode));
    CHECK(click(a,RC_CLOSE));
    printf("{\"ms\":%llu,\"calls\":%llu,\"gpu\":%llu,\"cpu\":%llu,\"layers\":%u,\"total\":%u,\"lora\":%d,"
        "\"attempts\":%u,\"reason\":%u,\"backend\":%u}\n",last.ms,last.calls,last.gpu,last.cpu,last.layers,last.total,last.adapter,last.attempts,last.problem,last.backend);
    return 0;
}
#include "stability.inc"
int wmain(int argc,wchar_t **argv)
{
    CHECK(argc==5&&SUCCEEDED(CoInitializeEx(NULL,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE)));
    CHECK(wcsstr(argv[2],L"Owned-RC-Sample")!=NULL);
    App *a=calloc(1,sizeof(*a));CHECK(a);
    CHECK(gui_create(a,GetModuleHandleW(NULL),argv[1])&&trip(a,20000));
    CHECK(!a->page&&!a->product->panel&&a->detail<0&&a->customSettings);
    a->prefs.language=1;a->prefs.theme=1;a->prefs.binary=0;
    CHECK(language_load(a));theme_apply(a);
    wchar_t caption[128];
    CHECK(GetWindowTextW(a->hwnd,caption,128)&&!wcscmp(caption,L"磁盘空间可视化管理工具（DSVM） · v1.1.0"));
    a->prefs.language=2;
    CHECK(language_load(a)&&GetWindowTextW(a->hwnd,caption,128)&&!wcscmp(caption,L"Disk Space Visualization & Management (DSVM) · v1.1.0"));
    a->prefs.language=1;CHECK(language_load(a));
    resize(a,1210,890);
    CHECK(click(a,SM_OPEN)&&a->sem&&click(a,PR_CLOSE));
    gui_action(a,ACK_RESULTS);gui_action(a,DISMISS);
    if(!wcscmp(argv[4],L"hub_hardware"))CHECK(!hardware_check(a));
    else{
        RECT r;GetWindowRect(a->hwnd,&r);SendMessageW(a->hwnd,WM_DPICHANGED,MAKEWPARAM(96,96),(LPARAM)&r);
        resize(a,1210,890);
        if(!wcscmp(argv[4],L"hub_drives")){
            CHECK(!test_drive_tabs(a,argv[3]));
            printf("{\"volumes\":4,\"shared\":2,\"ranked\":8,\"side\":true,\"settings\":true}\n");
        }
        else if(!wcscmp(argv[4],L"hub_cards"))CHECK(!card_fixture(a,argv[3]));
        else if(!wcscmp(argv[4],L"hub_stability"))CHECK(!stability(a,argv[2],argv[3]));
        else if(!wcscmp(argv[4],L"hub_explore"))CHECK(!explore_fixture(a,argv[2],argv[3]));
        else if(!wcscmp(argv[4],L"hub_media"))CHECK(!test_media(a));
        else if(!wcscmp(argv[4],L"hub_reopen"))CHECK(!test_reopen(a,argv[2]));
        else if(!wcscmp(argv[4],L"hub_groups"))CHECK(!test_group(a,argv[2],argv[3]));
        else if(!wcscmp(argv[4],L"hub_layout"))CHECK(!test_matrix(a,argv[3]));
        else CHECK(!deep_test(a,argv[2],argv[3],argv[4]));
    }
    CHECK(trip(a,20000));SendMessageW(a->hwnd,WM_CLOSE,0,0);
    ULONGLONG end=GetTickCount64()+15000;
    while(IsWindow(a->hwnd)&&GetTickCount64()<end){pump();Sleep(8);}
    CHECK(!IsWindow(a->hwnd));task_release(a);free(a->pending);free(a);CoUninitialize();return 0;
}
