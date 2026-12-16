#include <winioctl.h>
#include <stddef.h>
static int hardware_tests(App *a,const wchar_t *name)
{
    DiskSet one={0},two={0};DiskInfo unit={0};unit.number=42;unit.bus=17;
    if(CASE("single-disk") || CASE("shared-disk") || CASE("extent-set") || CASE("reconnect")){
        memcpy(unit.model,L"Same",sizeof(L"Same"));
        CHECK(disk_add(&one,&unit) && disk_add(&one,&unit) && one.count==1 && one.items->number==42);
        CHECK(disk_add(&two,&unit) && two.count==1 && two.items!=one.items && two.items->number==one.items->number);
        unit.number=63;CHECK(disk_add(&two,&unit) && two.count==2 && two.items[1].number!=two.items[0].number);
        CHECK(!wcscmp(two.items[1].model,two.items->model));
        disk_clear(&one);CHECK(!one.count && !one.items && disk_add(&one,&unit) && one.items->number==63);
        disk_clear(&one);disk_clear(&two);
        if(CASE("reconnect")){
            volume_start(a);volume_start(a);CHECK(ix_drain(a) && !a->refreshing);
        }
    }else if(CASE("bus")){
        CHECK(!wcscmp(disk_bus(17),L"NVMe") && !wcscmp(disk_bus(11),L"SATA") && !wcscmp(disk_bus(7),L"USB"));
        CHECK(!wcscmp(disk_bus(10),L"SAS") && !disk_bus(0xFFFF));
    }else if(CASE("medium")){
        CHECK(disk_medium(17,0)==DISK_SOLID && disk_medium(11,1)==DISK_ROTATING);
        CHECK(disk_medium(11,-1)==DISK_UNCERTAIN && disk_medium(7,0)==DISK_UNCERTAIN);
    }else if(CASE("abstraction")){
        CHECK(disk_medium(14,1)==DISK_VIRTUAL && disk_medium(15,0)==DISK_VIRTUAL);
        CHECK(disk_medium(8,0)==DISK_UNCERTAIN && disk_medium(16,1)==DISK_UNCERTAIN);
        CHECK(!wcscmp(disk_bus(8),L"RAID") && !wcscmp(disk_bus(16),L"Storage Spaces"));
    }else if(CASE("descriptor") || CASE("missing-model")){
        union { STORAGE_DEVICE_DESCRIPTOR d; unsigned char raw[256]; } block={0};
        block.d.Size=sizeof(block);block.d.ProductIdOffset=80;
        memcpy(block.raw+80,"  Test Model  ",15);
        CHECK(disk_descriptor(&unit,&block,sizeof(block)) && !wcscmp(unit.model,L"Test Model"));
        block.d.ProductIdOffset=0;CHECK(disk_descriptor(&unit,&block,sizeof(block)) && !unit.model[0]);
        block.d.ProductIdOffset=254;block.raw[254]=block.raw[255]='x';
        CHECK(!disk_descriptor(&unit,&block,sizeof(block)) && !disk_descriptor(&unit,&block,7));
    }else if(CASE("hardware-error")){
        DsvmVolume empty={0};disk_query(&empty,&one,NULL,0);CHECK(one.error && !one.count && !one.items);
    }else if(CASE("long-model")){
        union { STORAGE_DEVICE_DESCRIPTOR d;unsigned char raw[300]; } block={0};
        block.d.Size=sizeof(block);block.d.ProductIdOffset=80;memset(block.raw+80,'M',159);
        CHECK(disk_descriptor(&unit,&block,sizeof(block)) && wcslen(unit.model)==159);
        block.raw[239]='M';CHECK(disk_descriptor(&unit,&block,sizeof(block)) && !unit.model[0]);
    }else if(CASE("disk-live")){
        int seen=0;
        for(int k=0;k<26;k++)if(a->present[k]){
            DiskSet *set=a->hardware+k;seen++;CHECK(set->count||set->error);
            printf("volume=%c count=%zu status=%lu\n",'A'+k,set->count,set->error);
            for(size_t i=0;i<set->count;i++){
                DiskInfo *d=set->items+i;
                printf("disk=%lu bus=%u medium=%u model=%ls status=%lu\n",d->number,d->bus,d->medium,d->model,d->error);
            }
        }
        CHECK(seen);
    }else return -1;
    return 0;
}
static int progress_tests(App *a,Fixture *f,const wchar_t *name)
{
    Snapshot s={0};s.reference=230;s.counts.phase=DSVM_SCANNING;s.counts.logical=138;
    if(CASE("normal-progress")){CHECK(scan_percent(&s,true)==60);s.counts.phase=DSVM_DONE;CHECK(scan_percent(&s,false)==100);}
    else if(CASE("no-reference")){s.reference=0;CHECK(scan_percent(&s,true)==-1);}
    else if(CASE("overflow")){s.counts.logical=231;CHECK(scan_percent(&s,true)==99);}
    else if(CASE("boundary")){
        for(unsigned i=0;i<=100;i++){
            s.reference=100;s.counts.logical=i;CHECK(scan_percent(&s,true)==(int)(i<100?i:99));
        }
        s.reference=s.counts.logical=UINT64_MAX;CHECK(scan_percent(&s,true)==99);
        s.reference=UINT64_MAX-1;s.counts.logical=s.reference/2;CHECK(scan_percent(&s,true)==50);
        s.counts.logical=0;CHECK(!scan_percent(&s,true));
    }else if(CASE("partial") || CASE("cancel") || CASE("failed")){
        s.counts.phase=CASE("partial")?DSVM_INCOMPLETE:CASE("cancel")?DSVM_STOPPED:DSVM_ERROR;
        CHECK(scan_percent(&s,false)<0 && scan_percent(&s,true)<0);
    }else if(CASE("incremental")){
        s.counts.reused=100;CHECK(scan_percent(&s,true)<0);
        s.counts.reused=0;s.counts.phase=DSVM_HASHING;CHECK(scan_percent(&s,true)<0);
    }else if(CASE("folder")){
        int k=f->root[4]-L'A';wchar_t *dir=fixture_dir(f,f->root,L"folder");
        CHECK(dir && fixture_file(f,dir,L"test",9) && job_start(a,k,dir+4) && ix_drain(a));
        CHECK(!a->results[k].last.reference && a->results[k].last.counts.logical==9);
    }else return -1;
    return 0;
}
static int million_projection(App *a)
{
    /* Synthetic rows test virtual rendering only. Real NTFS runs are separate. */
    Browser *b=a->browser;Projection *p=b->pages;Inventory *s=&b->cache;
    s->scope=_wcsdup(L"example");b->scope=_wcsdup(L"example");
    CHECK(s->scope && b->scope);s->data.progress.phase=DSVM_DONE;
    p->count=p->matched=p->capacity=p->denominator=1000000;p->rows=calloc(p->count,sizeof(ViewRow));CHECK(p->rows);
    p->ready=true;p->offset=p->count-10;
    for(size_t j=p->offset;j<p->count;j++){
        p->rows[j].path=p->rows[j].name=L"Last";p->rows[j].logical=1;p->rows[j].kind=ROW_FILE;
    }
    gui_action(a,NAV+1);CHECK(paint(a) && a->hitCount<100 && control(a,EX_ROW+9) && !control(a,EX_NEXT));
    CHECK(ex_select(a,EX_ROW+9) && p->selection==1000000 && !ex_busy(a));return 0;
}
static int visual_model(App *a,Fixture *f,const wchar_t *name)
{
    if(CASE("colors")||CASE("contrast")){
        Theme t=a->theme;t.contrast=false;t.dark=false;
        COLORREF system=semantic(&t,L"system");t.accent=RGB(255,0,0);
        CHECK(semantic(&t,L"system")==system && system!=semantic(&t,L"user") && semantic(&t,L"image")!=semantic(&t,L"archive"));
        t.dark=true;CHECK(system!=semantic(&t,L"system"));t.contrast=true;
        CHECK(semantic(&t,L"audio")==t.ink && chart_ink(&t,t.ink)==t.surface);return 0;
    }
    if(CASE("million"))return million_projection(a);
    Browser *b=a->browser;Projection *p=b->pages;ViewRequest *q=b->views;
    /* Explicit legacy view exercises logical denominators and natural ordering. */
    q->allocationMap=false;q->filter.sort=0;q->filter.asc=true;
    wchar_t *dir=fixture_dir(f,f->root,L"natural");CHECK(dir);
    wchar_t *folder=fixture_dir(f,dir,L"Folder");
    CHECK(dir && folder && fixture_file(f,folder,L"inside.txt",95));
    wchar_t *file=fixture_file(f,dir,L"File2.txt",30);CHECK(file && fixture_file(f,dir,L"File10.txt",65));
    CHECK(fixture_file(f,dir,L"零.png",0));
    if(CASE("aggregate"))for(int i=0;i<64;i++){wchar_t n[48];swprintf(n,48,L"Entry%d",i);CHECK(fixture_file(f,dir,n,2));}
    if(CASE("aliases")){
        wchar_t *alias=ds_join(dir,L"link.txt");CHECK(alias && CreateHardLinkW(alias,file,NULL));
        f->owned[f->count++]=(OwnedPath){alias,false};
    }
    gui_action(a,NAV+1);b->scope=_wcsdup(dir+4);CHECK(b->scope && ex_scan(a) && ix_drain(a));
    CHECK(p->ready && !p->error && p->denominator==b->cache.data.progress.logical && !q->map && !q->mixed);
    DsvmEntry *entries=b->cache.data.entries;
    if(CASE("arrival-race")){
        CHECK(ex_scan(a) && WaitForSingleObject(b->thread,5000)==WAIT_OBJECT_0);
        ex_mark_stale(a);CHECK(ex_collect(a) && b->cache.stale && !p->ready && !rp_available(a,RP_FILES));
        CHECK(ex_scan(a) && ix_drain(a) && p->ready && !b->cache.stale);return 0;
    }
    if(CASE("appearance")){
        gui_action(a,NAV+7);
        for(int i=0;i<4;i++){
            gui_action(a,LANG+1+i%2);gui_action(a,THEME+1+i%2);
            gui_action(a,NAV+1);CHECK(ix_drain(a) && paint(a) && b->cache.data.entries==entries);
            ex_action(a,EX_MIX);CHECK(control(a,EX_ROW) && control(a,EX_TILE));gui_action(a,NAV+7);
        }
        return 0;
    }
    if(CASE("refresh")){
        ex_mark_stale(a);CHECK(b->cache.stale && !ex_select(a,EX_ROW));
        CHECK(ex_scan(a) && ix_drain(a) && p->ready && !b->cache.stale);return 0;
    }
    if(CASE("switching")){
        int k=f->root[4]-L'A';gui_action(a,NAV);CHECK(control(a,RC_MORE));gui_action(a,RC_MORE);CHECK(ix_drain(a) && control(a,CARD_FORMAT+k));
        gui_action(a,CARD_FORMAT+k);CHECK(a->view==1 && paint(a));gui_action(a,CARD_USAGE+k);CHECK(!a->view);
    }else if(CASE("natural")){
        CHECK(q->filter.sort==0 && q->filter.asc && !wcscmp(p->rows[0].name,L"File2.txt") && !wcscmp(p->rows[1].name,L"File10.txt"));
        ex_action(a,EX_SORT_NAME);CHECK(ix_drain(a) && !wcscmp(p->rows[p->count-1].name,L"File2.txt"));
    }else if(CASE("ordering")){
        ex_action(a,EX_SORT_SIZE);CHECK(ix_drain(a) && p->rows->logical==95 && p->rows->kind==ROW_DIR);
        ex_action(a,EX_SORT_SIZE);CHECK(ix_drain(a) && !p->rows->logical);
        ex_action(a,EX_SORT_TIME);CHECK(ix_drain(a) && q->filter.sort==3);
    }else if(CASE("share")){
        CHECK(p->denominator==190 && ratio_of(95,p->denominator)==.5);
        ex_action(a,EX_METRIC);CHECK(ix_drain(a) && p->denominator==b->cache.data.dirs[q->directory].path_allocated);
    }else if(CASE("filtering")){
        wcscpy_s(q->filter.search,256,L"File10");ex_projection_free(p);ex_query(a);
        CHECK(ix_drain(a) && p->count==1 && p->denominator==190 && p->rows->logical==65);
    }else if(CASE("zero")){
        CHECK(p->zeros==1 && !ratio_of(7,0) && !ratio_of(0,0) && p->tilesCount==3);
    }else if(CASE("aliases")){
        CHECK(b->cache.data.unique_logical==190 && p->denominator==220 && p->directFiles==4);
    }else if(CASE("aggregate")){
        CHECK(p->tilesCount==EX_TILES && p->tiles[EX_TILES-1].combined==20 && p->tiles[EX_TILES-1].weight==40);
        ex_action(a,EX_MAP);CHECK(paint(a) && control(a,EX_MORE));ex_action(a,EX_MORE);
        CHECK(!q->map && p->selection && p->rows[p->selection-1].logical==2);
    }else if(CASE("linked")){
        ex_action(a,EX_MIX);CHECK(q->mixed && paint(a));
        CHECK(ex_select(a,EX_TILE) && p->selection==p->tilePos[0]+1);
        CHECK(ex_select(a,EX_ROW+(int)p->tilePos[0]) && p->rows[p->selection-1].kind==ROW_DIR);
        ex_action(a,EX_PICK);CHECK(ix_drain(a) && p->count==1 && p->denominator==95);
        ex_action(a,EX_UP);CHECK(ix_drain(a) && p->denominator==190);
    }else if(CASE("menu-layout")){
        ex_action(a,EX_MIX);CHECK(paint(a) && control(a,EX_LIST) && control(a,EX_TILE) && control(a,EX_ROW));
        CHECK(pr_command(a,EX_ROW,PR_FOLDER) && ix_drain(a));
    }else return 1;
    CHECK(b->cache.data.entries==entries && !ex_busy(a));return 0;
}


static bool sample_file(Fixture *f,const wchar_t *dir,const wchar_t *leaf,int mib)
{
    if(!dir)return false;
    wchar_t *file=fixture_file(f,dir,leaf,0);if(!file)return false;
    HANDLE h=CreateFileW(file,GENERIC_WRITE,0,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)return false;
    LARGE_INTEGER size;size.QuadPart=mib*1048576LL;
    bool ok=SetFilePointerEx(h,size,NULL,FILE_BEGIN) && SetEndOfFile(h);CloseHandle(h);return ok;
}
/* Manual only. Requires an explicit drive letter, private settings and no persistence. */
static int progress_shot(App *a)
{
    wchar_t drive[3]={0};
    CHECK(GetEnvironmentVariableW(L"DSVM_ALLOW_BRIEF_METADATA",drive,3)==1 && *drive>=L'A' && *drive<=L'Z');
    int k=*drive-L'A';CHECK(a->present[k] && a->automation->custom && !a->prefs.autoHistory &&
        !a->prefs.historyConsent && !a->prefs.indexed && !a->automation->model.h.count && !a->showPath);
    CHECK(gui_prompt(a,k,a->volumes[k].root));
    double t=q_ms();gui_action(a,CONFIRM);
    Snapshot seen={0};ScanJob *j=&a->job;int rc=1;
    if(j->thread && !j->index.enabled){
        do{
            AcquireSRWLockShared(&j->lock);seen=j->live;ReleaseSRWLockShared(&j->lock);
            if(scan_percent(&seen,true)>=0 && ratio_of(seen.counts.logical,seen.reference)>=.005)break;
        }while(WaitForSingleObject(j->thread,15)==WAIT_TIMEOUT && q_ms()-t<2300);
        if(scan_percent(&seen,true)>=0 && seen.counts.files && WaitForSingleObject(j->thread,0)==WAIT_TIMEOUT)
            rc=render(a,L"progress.bmp");
    }
    job_cancel(a);
    double cancel=q_ms();seen=a->display;
    CHECK(ix_drain(a));
    printf("requested_ms=%.2f cancel_ms=%.2f phase=%d logical=%llu reference=%llu files=%llu estimate=%.2f index=%d saved=%lld\n",
        cancel-t,q_ms()-cancel,(int)a->results[k].phase,seen.counts.logical,seen.reference,
        seen.counts.files,100*ratio_of(seen.counts.logical,seen.reference),(int)j->index.enabled,(long long)a->history->lastSaved);
    CHECK(!rc && !j->index.enabled && !a->history->lastSaved && GetFileAttributesW(a->indexes->db)==INVALID_FILE_ATTRIBUTES && a->results[k].phase==DSVM_STOPPED &&
        GetFileAttributesW(a->history->database)==INVALID_FILE_ATTRIBUTES);
    return 0;
}
static int visual_shots(App *a,Fixture *f,const wchar_t *name)
{
    int k=f->root[4]-L'A';CHECK(k>=0 && k<26 && a->present[k]);
    gui_action(a,NAV+7);gui_action(a,LANG+1);gui_action(a,THEME+1);gui_action(a,NAV);
    CHECK(ix_drain(a));
    CHECK(SetWindowPos(a->hwnd,NULL,0,0,gui_scale(a,1210),gui_scale(a,880),SWP_NOZORDER|SWP_NOACTIVATE));
    if(CASE("progress"))return progress_shot(a);
    CHECK(!render(a,L"overview-light.bmp"));
    gui_action(a,NAV+7);gui_action(a,THEME+2);gui_action(a,NAV);CHECK(ix_drain(a) && !render(a,L"overview-dark.bmp"));
    gui_action(a,NAV+7);gui_action(a,THEME+1);gui_action(a,NAV);CHECK(ix_drain(a));
    gui_action(a,DETAILS+k);CHECK(!render(a,L"hardware.bmp"));gui_action(a,BACK);
    wchar_t *dir=fixture_dir(f,f->root,L"Studio");CHECK(dir);
    wchar_t *apps=fixture_dir(f,dir,L"Apps"),*photo=fixture_dir(f,dir,L"Photos"),*tmp=fixture_dir(f,dir,L"Temp");
    CHECK(sample_file(f,apps,L"Studio.exe",16) && sample_file(f,apps,L"Runtime.dll",10) &&
        sample_file(f,photo,L"晨光.png",18) && sample_file(f,photo,L"夜景.jpg",14) && sample_file(f,tmp,L"Build.zip",11));
    CHECK(sample_file(f,dir,L"File2.pdf",7) && sample_file(f,dir,L"File10.docx",4) &&
        sample_file(f,dir,L"Archive.zip",13) && sample_file(f,dir,L"Ocean.mp4",17) &&
        sample_file(f,dir,L"Poster.png",6) && sample_file(f,dir,L"深圳湾 · 冬季录音工程 — 历史混音与母带整理文件 — 最终修订版.flac",5));
    wchar_t *config=fixture_dir(f,f->root,L"config");CHECK(config);
    wchar_t *rules=fixture_file(f,config,L"classification.rules",0);CHECK(rules && SetEnvironmentVariableW(L"DSVM_STUDIO",dir+4));
    FILE *out=_wfopen(rules,L"wb");CHECK(out);
    CHECK(fputs("on|10|usage|user|%DSVM_STUDIO%\non|30|usage|application|%DSVM_STUDIO%\\Apps\non|30|usage|temporary|%DSVM_STUDIO%\\Temp\n",out)>=0);
    CHECK(!fclose(out));
    wchar_t *saved=_wcsdup(a->baseDir);CHECK(saved && !wcscpy_s(a->baseDir,32768,f->root+4));
    CHECK(gui_prompt(a,k,dir+4));gui_action(a,CONFIRM);CHECK(!wcscpy_s(a->baseDir,32768,saved));free(saved);
    CHECK(a->job.thread && ix_drain(a) && a->results[k].phase==DSVM_DONE && a->results[k].last.counts.files==11 && !a->results[k].last.reference);
    printf("files=%llu bytes=%llu usage=%zu formats=%zu dpi=%u\n",a->results[k].last.counts.files,
        a->results[k].last.counts.logical,a->results[k].usages,a->results[k].formats,a->dpi);
    gui_action(a,NAV);CHECK(ix_drain(a) && paint(a));gui_scroll(a,a->scrollMax);
    gui_action(a,CARD_USAGE+k);CHECK(!render(a,L"usage.bmp"));gui_action(a,CARD_FORMAT+k);CHECK(!render(a,L"format.bmp"));
    gui_action(a,DETAILS+k);CHECK(paint(a));gui_scroll(a,a->scrollMax);CHECK(!render(a,L"legend.bmp"));
    gui_action(a,PR_DRIVE+k);CHECK(ix_drain(a) && !render(a,L"default.bmp"));
    gui_action(a,EX_SORT_NAME);CHECK(ix_drain(a) && !render(a,L"name.bmp"));
    gui_action(a,EX_SORT_SIZE);CHECK(ix_drain(a) && !render(a,L"size.bmp"));
    gui_action(a,EX_MAP);CHECK(!render(a,L"treemap.bmp"));
    gui_action(a,EX_MIX);CHECK(ex_select(a,EX_TILE) && !render(a,L"mixed.bmp"));
    gui_action(a,NAV+7);gui_action(a,LANG+2);gui_action(a,THEME+2);gui_action(a,NAV+1);
    CHECK(ix_drain(a) && !render(a,L"english.bmp"));
    ShowWindow(a->hwnd,SW_MAXIMIZE);CHECK(IsZoomed(a->hwnd) && !render(a,L"maximized.bmp") && IsZoomed(a->hwnd));
    ShowWindow(a->hwnd,SW_RESTORE);
    CHECK(SetWindowPos(a->hwnd,NULL,0,0,gui_scale(a,540),gui_scale(a,490),SWP_NOZORDER|SWP_NOACTIVATE) && !render(a,L"minimum.bmp"));
    RECT r={0,0,1100,780};SendMessageW(a->hwnd,WM_DPICHANGED,MAKEWPARAM(96,96),(LPARAM)&r);
    gui_action(a,EX_LIST);CHECK(a->dpi==96 && !render(a,L"dpi96.bmp"));
    return 0;
}

int visual_case(App *a,Fixture *f,const wchar_t *name)
{
    CHECK(owned(f,L"automation.dat") && owned(f,L"history.db") && owned(f,L"history.db-wal") &&
          owned(f,L"history.db-shm") && owned(f,L"history.db-journal"));
    int status=CASE("capture")||CASE("progress")?visual_shots(a,f,name):hardware_tests(a,name);
    if(status<0)status=progress_tests(a,f,name);
    if(status<0)status=visual_model(a,f,name);
    rp_release(a);am_stop(a);hu_cancel(a);cu_ui_cancel(a);ex_cancel(a);job_cancel(a);CHECK(ix_drain(a));
    return status;
}
