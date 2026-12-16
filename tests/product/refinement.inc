#include "product.h"
static bool control(App *a,int id)
{
    if(!paint(a))return false;
    for(size_t i=0;i<a->hitCount;i++)if(a->hits[i].id==id && a->hits[i].enabled)return true;
    return false;
}
static int layout_case(App *a,const wchar_t *name)
{
    if(CASE("maximize")){
        ShowWindow(a->hwnd,SW_MAXIMIZE);CHECK(IsZoomed(a->hwnd) && paint(a));
        ShowWindow(a->hwnd,SW_RESTORE);CHECK(!IsZoomed(a->hwnd) && paint(a));ShowWindow(a->hwnd,SW_HIDE);return 0;
    }
    RECT start;CHECK(GetWindowRect(a->hwnd,&start));
    for(int dpi=96;dpi<=192;dpi+=24){
        RECT area={0,0,MulDiv(CASE("narrow")?540:1040,dpi,96),MulDiv(CASE("narrow")?490:740,dpi,96)};
        SendMessageW(a->hwnd,0x02e0,MAKEWPARAM(dpi,dpi),(LPARAM)&area);
        CHECK(a->dpi==(UINT)dpi);
        for(int page=0;page<8;page++){
            gui_action(a,NAV+page);CHECK(ix_drain(a) && control(a,PR_TASKS) && control(a,PR_EXPORT));
            for(size_t i=0;i<a->hitCount;i++){
                Hit *v=a->hits+i;
                CHECK(v->rect.left>=0 && v->rect.left<v->rect.right && v->rect.right<=gui_scale(a,a->width)+2);
                for(size_t j=0;j<i;j++){
                    RECT overlap;
                    if(IntersectRect(&overlap,&v->rect,&a->hits[j].rect)){
                        fprintf(stderr,"page %d, dpi %d, ids %d %d\n",page,dpi,v->id,a->hits[j].id);return 1;
                    }
                }
            }
        }
    }
    return 0;
}
static bool finished(App *a,DWORD expected)
{
    Report *r=a->report;
    if(!r || WaitForSingleObject(r->thread,12000)!=WAIT_OBJECT_0)return false;
    DWORD code=r->error;
    if(expected!=code)fprintf(stderr,"report %u expected %lu got %lu\n",r->type,expected,code);
    return rp_collect(a) && !a->scanGate && expected==code;
}
static int reports(App *a)
{
    Browser *b=a->browser;HUI *h=a->history;
    /* This harness owns the nine legacy data sources but no semantic
       inventory. The paired semantic.ui harness exercises both positive paths. */
    CHECK(!rp_available(a,RP_SEMANTIC));
    for(unsigned i=0;i<RP_TYPES;i++)for(int j=0;j<2;j++){
        if(i==RP_SEMANTIC)continue;
        wchar_t file[96];swprintf(file,96,L"报告 %u.%ls",i,j?L"json":L"csv");
        if(!rp_available(a,i))fprintf(stderr,"unavailable %u\n",i);
        CHECK(rp_start(a,i,j!=0,false,true,file,false) && finished(a,0));
    }
    lstrcpynW(b->views[1].filter.search,L"=表",256);
    CHECK(rp_start(a,RP_FILES,true,true,false,L"current.json",false) && finished(a,0));
    h->only=h->a;
    CHECK(rp_start(a,RP_HISTORY,true,true,false,L"selected.json",false) && finished(a,0));
    lstrcpynW(h->search,L"新增",256);
    CHECK(rp_start(a,RP_CHANGES,true,true,false,L"matched.json",false) && finished(a,0));
    /* Controlled boundary values, kept separate from the real scan above. */
    DsvmFile *v=&b->cache.data.entries[0].file,save=*v;
    v->name=L" =1,\"引号\"\r\n第二行";v->logical_bytes=UINT64_MAX;v->allocated_known=false;
    CHECK(rp_start(a,RP_FILES,true,false,true,L"edge.json",false) && finished(a,0));
    CHECK(rp_start(a,RP_FILES,false,false,true,L"edge.csv",false) && finished(a,0));
    *v=save;return 0;
}
static int snapshot_pair(App *a,Fixture *f,const wchar_t *dir)
{
    HUI *h=a->history;hu_request(a,HW_SAVE);CHECK(ix_drain(a) && h->lastSaved>0);int64_t first=h->lastSaved;
    CHECK(fixture_file(f,dir,L"新增.txt",38));CHECK(ex_scan(a) && ix_drain(a));
    hu_request(a,HW_SAVE);CHECK(ix_drain(a) && h->lastSaved>first);
    gui_action(a,NAV+6);CHECK(ix_drain(a) && h->grid.rows==2 && h->grid.matched==2);
    gui_action(a,HV_ROWS);gui_action(a,HV_ROWS+1);CHECK(h->count==2);
    gui_action(a,HV_CMP);CHECK(ix_drain(a) && a->page==5 && h->a==first && h->b>first && !h->error.code);
    gui_action(a,HV_FILES);CHECK(ix_drain(a) && h->view==H_EVENTS && h->grid.rows>0);return 0;
}
static bool sawExport,sawMenu;
static void CALLBACK observe_dialog(HWND h,UINT msg,UINT_PTR id,DWORD tick)
{
    (void)msg;(void)tick;
    HWND dialog=GetLastActivePopup(h);
    if(dialog!=h && GetDlgItem(dialog,106)){
        sawExport=IsDlgButtonChecked(dialog,106)==BST_CHECKED &&
            SendDlgItemMessageW(dialog,102,CB_GETCOUNT,0,0)==RP_TYPES &&
            SendDlgItemMessageW(dialog,104,CB_GETCOUNT,0,0)==2;
        KillTimer(h,id);PostMessageW(dialog,WM_COMMAND,IDCANCEL,0);
    }else if(id==203){
        GUITHREADINFO state={0};state.cbSize=sizeof(state);
        if(GetGUIThreadInfo(GetCurrentThreadId(),&state) && (state.flags&GUI_INMENUMODE)){
            sawMenu=true;KillTimer(h,id);EndMenu();
        }
    }
}
static int exercise(App *a,Fixture *f,const wchar_t *name)
{
    Browser *b=a->browser;Product *p=a->product;Automation *u=a->automation;HUI *h=a->history;
    CHECK(p && u && u->custom && u->owner && !u->failed);
    CHECK(owned(f,L"automation.dat") && owned(f,L"history.db") && owned(f,L"history.db-wal") &&
        owned(f,L"history.db-shm") && owned(f,L"history.db-journal"));
    int k=f->root[4]-L'A';CHECK(k>=0 && k<26 && a->present[k]);
    bool captureMode=CASE("capture");
    if(CASE("first")){
        CHECK(p->first&&!p->panel&&control(a,RC_DRIVES)&&control(a,PR_GUIDE));
        gui_action(a,PR_GUIDE);CHECK(p->first && p->panel==PR_GUIDE && control(a,PR_CLOSE));
        gui_action(a,PR_CLOSE);CHECK(!p->first && !p->panel && settings_load(a));
        CHECK(!a->prefs.indexed && !a->prefs.autoHistory && !u->model.h.options && !u->model.h.count);return 0;
    }
    CHECK(!p->first && !p->panel);
    if(CASE("defaults")){
        CHECK(!a->prefs.indexed && !a->prefs.autoHistory && !u->model.h.options && !u->model.h.count && !u->model.h.disks && !u->tray);
        CHECK(!rp_available(a,RP_FILES) && !rp_available(a,RP_CHANGES) && !rp_available(a,RP_CACHE));return 0;
    }
    if(CASE("icons")){
        int sizes[]={16,24,32,48,64,128,256};
        for(int i=0;i<7;i++)CHECK(LoadImageW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(101),IMAGE_ICON,sizes[i],sizes[i],LR_SHARED));
        CHECK(GetClassLongPtrW(a->hwnd,GCLP_HICON) && GetClassLongPtrW(a->hwnd,GCLP_HICONSM));
        CHECK(FindResourceW(NULL,MAKEINTRESOURCEW(5400),RT_DIALOG));return 0;
    }
    if(CASE("legacy")){
        const char data[]="[DSVM]\nversion=1\ntheme=2\nlanguage=1\ncustom=0\naccent=000000\nbinary=1\nwelcome=0\nremember=0\nwindow=0,0,0,0,0\n";
        FILE *out=_wfopen(a->settingsPath,L"wb");CHECK(out && fwrite(data,1,sizeof(data)-1,out)==sizeof(data)-1 && !fclose(out));
        CHECK(settings_load(a) && a->prefs.theme==2 && !a->prefs.indexed && !a->prefs.autoHistory);return 0;
    }
    if(CASE("dpi") || CASE("narrow") || CASE("maximize"))return layout_case(a,name);
    gui_action(a,NAV+7);gui_action(a,LANG+1);gui_action(a,THEME+1);CHECK(ix_drain(a));
    if(CASE("replay") || CASE("about")){
        int id=CASE("replay")?PR_GUIDE:PR_ABOUT;CHECK(control(a,PREF_TAB+2));gui_action(a,PREF_TAB+2);CHECK(control(a,id));gui_action(a,id);
        CHECK(p->panel==id && control(a,PR_CLOSE) && pr_key(a,VK_ESCAPE,false,false) && !p->panel && a->page==7);return 0;
    }
    if(CASE("bilingual") || CASE("themes")){
        for(int j=1;j<=2;j++){
            gui_action(a,NAV+7);gui_action(a,(CASE("themes")?THEME:LANG)+j);
            if(CASE("themes"))CHECK(a->theme.dark==(j==2));
            for(int i=0;i<8;i++){
                gui_action(a,NAV+i);CHECK(ix_drain(a) && control(a,PR_EXPORT));
                if(CASE("bilingual"))CHECK((*pr_subtitle(a)>127)==(j==1));
                CHECK(*tr(a,(TextId)(T_overview+i)));
            }
            gui_action(a,PR_GUIDE);CHECK(paint(a));gui_action(a,PR_CLOSE);gui_action(a,PR_ABOUT);CHECK(paint(a));gui_action(a,PR_CLOSE);
        }return 0;
    }
    if(captureMode){
        gui_action(a,PR_GUIDE);CHECK(!render(a,L"guide.bmp"));gui_action(a,PR_CLOSE);
        CHECK(!render(a,L"settings.bmp"));
    }
    gui_action(a,NAV);CHECK(ix_drain(a));
    if(CASE("dialog")){
        CHECK(SetTimer(a->hwnd,202,65,observe_dialog));gui_action(a,PR_EXPORT);
        CHECK(sawExport && !a->report && !a->scanGate);return 0;
    }
    if(CASE("drive")){
        for(int i=0;i<5;i++){
            gui_action(a,NAV);CHECK(control(a,RC_LEGEND+k));gui_action(a,RC_LEGEND+k);
            CHECK(a->hub.drawer==RC_VOLUME&&control(a,DETAILS+k));gui_action(a,DETAILS+k);
            CHECK(control(a,PR_DRIVE+26*i+k));gui_action(a,PR_DRIVE+26*i+k);
            CHECK(ix_drain(a) && !a->job.thread && !b->cache.scope && a->page==(i<3?i+1:i+2));
            if(i<3)CHECK(!wcscmp(a->volumes[k].root,b->scope));else CHECK(!wcscmp(h->volume,a->volumes[k].guid));
        }
        gui_action(a,AM_CARD+k);CHECK(u->open && !_wcsicmp(u->filter,a->volumes[k].guid));return 0;
    }
    wchar_t *dir=fixture_dir(f,f->root,L"资料 归档"),*docs=dir?fixture_dir(f,dir,L"设计文档"):NULL;
    CHECK(docs && fixture_file(f,dir,L"=表,中文.txt",220) && fixture_file(f,docs,L"备份.txt",220));
    wchar_t *original=fixture_file(f,dir,L"protect.csv",99);CHECK(original && fixture_file(f,dir,L"照片.png",163));
    CHECK(gui_prompt(a,k,dir+4));gui_action(a,CONFIRM);CHECK(a->job.thread);
    if(captureMode){
        gui_action(a,PR_TASKS);CHECK(!render(a,L"tasks.bmp"));gui_action(a,PR_CLOSE);
    }
    if(CASE("tasks")){
        gui_action(a,NAV+4);gui_action(a,PR_TASKS);
        CHECK(control(a,PR_CANCEL+PJ_VOLUME) && p->panel==PR_TASKS && pr_key(a,VK_ESCAPE,false,false));
        CHECK(WaitForSingleObject(a->job.cancel,0)==WAIT_TIMEOUT);
        gui_action(a,PR_CANCEL+PJ_VOLUME);CHECK(WaitForSingleObject(a->job.cancel,0)==WAIT_OBJECT_0 && ix_drain(a));return 0;
    }
    CHECK(ix_drain(a) && b->cache.data.count==4 && a->results[k].phase==DSVM_DONE);
    DsvmEntry *initial=b->cache.data.entries;
    if(captureMode){
        gui_action(a,NAV);CHECK(ix_drain(a) && !render(a,L"overview.bmp"));
        gui_scroll(a,a->scrollMax);CHECK(!render(a,L"volume.bmp"));
    }
    if(CASE("reuse")){
        CHECK(gui_prompt(a,k,docs+4));gui_action(a,CONFIRM);CHECK(ix_drain(a) && b->cache.data.count==1);
        CHECK(ex_restore(a,dir+4) && b->cache.data.entries==initial && b->cache.data.count==4);return 0;
    }
    b->views[0].allocationMap=false;b->views[0].filter.sort=0;b->views[0].filter.asc=true;
    gui_action(a,PR_DRIVE+k);CHECK(ix_drain(a) && a->page==1 && b->pages[0].ready);
    if(CASE("scope")){
        CHECK(!wcscmp(b->scope,dir+4) && initial==b->cache.data.entries);
        gui_action(a,PR_DRIVE+26+k);CHECK(ix_drain(a) && a->page==2 && !wcscmp(b->scope,dir+4) && initial==b->cache.data.entries);
        gui_action(a,PR_DRIVE+78+k);CHECK(ix_drain(a) && a->page==5 && !wcscmp(h->path,dir+4));return 0;
    }
    if(CASE("stale")){
        ex_mark_stale(a);CHECK(!rp_available(a,RP_FILES) && !pr_command(a,EX_ROW,PR_FOLDER));return 0;
    }
    if(CASE("shortcuts")){
        CHECK(pr_key(a,VK_F5,false,false) && ix_drain(a) && initial==b->cache.data.entries);
        size_t root=b->views[0].directory,i=0;
        while(i<b->pages[0].count && b->pages[0].rows[i].kind!=ROW_DIR)i++;
        CHECK(i<b->pages[0].count);gui_action(a,EX_ROW+(int)i);CHECK(ix_drain(a) && root!=b->views[0].directory);
        CHECK(pr_key(a,VK_LEFT,false,true) && ix_drain(a) && root==b->views[0].directory);
        CHECK(pr_key(a,VK_OEM_COMMA,true,false) && a->page==7);return 0;
    }
    if(CASE("map") || captureMode){
        gui_action(a,EX_MAP);CHECK(b->views[0].map && b->pages[0].tilesCount==4 && paint(a));
        if(!captureMode){CHECK(pr_command(a,EX_TILE,PR_FOLDER) && ix_drain(a));return 0;}
        CHECK(!render(a,L"directory.bmp"));gui_action(a,EX_MAP);
    }
    if(CASE("overwrite")){
        CHECK(!rp_start(a,RP_FILES,false,false,false,original,false) && GetLastError()==ERROR_FILE_EXISTS);
        CHECK(rp_start(a,RP_FILES,false,false,false,original,true) && finished(a,ERROR_ACCESS_DENIED));
        WIN32_FILE_ATTRIBUTE_DATA info;CHECK(GetFileAttributesExW(original,GetFileExInfoStandard,&info) && info.nFileSizeLow==99);return 0;
    }
    if(CASE("failure")){
        CHECK(!rp_start(a,RP_FILES,true,false,false,original,true));
        wchar_t *out=ds_join(dir,L"missing\\result.json");CHECK(out && !rp_start(a,RP_FILES,true,false,false,out,false));
        CHECK(GetFileAttributesW(out)==INVALID_FILE_ATTRIBUTES && !a->report && !a->scanGate);free(out);return 0;
    }
    if(CASE("publication")){
        wchar_t *out=fixture_file(f,f->root,L"preserved.json",71);CHECK(out);
        HANDLE lock=CreateFileW(out,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);CHECK(lock!=INVALID_HANDLE_VALUE);
        CHECK(rp_start(a,RP_FILES,true,false,false,out,true));Report *r=a->report;
        CHECK(WaitForSingleObject(r->thread,10000)==WAIT_OBJECT_0 && r->error && r->rows==4 && r->bytes>0);
        CHECK(rp_collect(a) && GetFileSize(lock,NULL)==71);CloseHandle(lock);return 0;
    }
    if(CASE("cancel")){
        wchar_t *out=fixture_file(f,f->root,L"existing.json",53);CHECK(out);
        Report *r=calloc(1,sizeof(*r));CHECK(r && !ds_path(out,&r->output));
        r->cancel=CreateEventW(NULL,TRUE,TRUE,NULL);r->type=RP_FILES;r->replace=true;r->inventory=&b->cache;r->json=true;
        CHECK(r->cancel && !rp_worker(r) && r->error==ERROR_CANCELLED);CloseHandle(r->cancel);free(r->output);free(r);
        WIN32_FILE_ATTRIBUTE_DATA info;CHECK(GetFileAttributesExW(out,GetFileExInfoStandard,&info) && info.nFileSizeLow==53);
        /* Wait for bytes to hit a real temporary file before cancelling the writer.
           Borrow a repeated test entry to avoid creating a large directory on disk. */
        DsvmAnalysis *d=&b->cache.data;DsvmEntry *saved=d->entries;size_t n=d->count;
        DsvmEntry *batch=calloc(32000,sizeof(*batch));CHECK(batch);
        for(size_t i=0;i<32000;i++)batch[i]=saved[i%n];
        d->entries=batch;d->count=32000;
        CHECK(rp_start(a,RP_FILES,true,false,true,out,true));
        ULONGLONG until=GetTickCount64()+10000;
        while(!InterlockedCompareExchange64(&a->report->bytes,0,0) && GetTickCount64()<until &&
              WaitForSingleObject(a->report->thread,0)==WAIT_TIMEOUT)Sleep(1);
        CHECK(a->report->bytes>0);
        gui_action(a,PR_CANCEL+PJ_REPORT);CHECK(finished(a,ERROR_CANCELLED));
        d->entries=saved;d->count=n;free(batch);
        CHECK(GetFileAttributesExW(out,GetFileExInfoStandard,&info) && info.nFileSizeLow==53);
        CHECK(rp_start(a,RP_FILES,true,false,true,out,true) && finished(a,0));return 0;
    }
    ViewFilter *filter=&b->views[1].filter;filter->minimum=0;lstrcpynW(filter->size,L"0",64);
    if(CASE("filters")){
        filter->minimum=180;filter->maximum=225;lstrcpynW(filter->maximumText,L"225",64);
        lstrcpynW(filter->extension,L".txt",80);lstrcpynW(filter->within,docs+4,32768);filter->after=1;
    }
    if(CASE("search"))lstrcpynW(filter->search,L"=表,中",256);
    gui_action(a,NAV+2);CHECK(ix_drain(a) && b->pages[1].ready);
    Projection *large=b->pages+1;
    if(CASE("filters") || CASE("search")){
        CHECK(large->count==1 && large->matched==1 && large->rows[0].logical==220);
        if(CASE("filters"))CHECK(!wcscmp(large->rows[0].name,L"备份.txt"));
        return 0;
    }
    if(CASE("order")){
        CHECK(large->count==4 && large->rows[0].logical==220);filter->asc=true;filter->top=2;
        CHECK(pr_key(a,VK_F5,false,false) && ix_drain(a) && large->matched==4 && large->count==2 && large->rows[0].logical==99);return 0;
    }
    if(CASE("menu")){
        CHECK(SetTimer(a->hwnd,203,65,observe_dialog));pr_context(a,(POINT){30,30},EX_ROW);
        CHECK(sawMenu && a->focus==EX_ROW && !b->modal && !h->modal);return 0;
    }
    if(CASE("context")){
        size_t parent=b->cache.data.entries[large->rows[0].index].directory;
        CHECK(!pr_command(a,EX_ROW,PR_GROUP) && pr_command(a,EX_ROW,PR_FOLDER) && ix_drain(a));
        CHECK(b->views[0].directory==parent && a->page==1 && !pr_command(a,EX_ROW+77,PR_SCOPE));return 0;
    }
    if(captureMode)CHECK(!render(a,L"large.bmp"));
    gui_action(a,NAV+3);CHECK(ix_drain(a) && ex_scan(a) && ix_drain(a) && b->cache.verified && b->cache.data.group_count==1);
    CHECK(a->results[k].verified && a->results[k].last.counts.files==4);
    if(CASE("duplicates")){
        gui_action(a,NAV+2);CHECK(ix_drain(a) && pr_command(a,EX_ROW,PR_GROUP) && ix_drain(a));
        CHECK(a->page==3 && b->views[2].group==0 && b->pages[2].count==2 && pr_command(a,EX_ROW,PR_FOLDER));return 0;
    }
    if(captureMode){CHECK(!render(a,L"groups.bmp"));gui_action(a,EX_ROW);CHECK(ix_drain(a) && !render(a,L"duplicates.bmp"));gui_action(a,EX_BACK);CHECK(ix_drain(a));}
    CHECK(!snapshot_pair(a,f,dir));
    if(CASE("changes")){
        CHECK(pr_command(a,HV_ROWS,PR_FOLDER) && a->page==1 && !a->job.thread && a->banner==T_welcomeText);
        CHECK(ix_drain(a) && b->cache.data.count==5);return 0;
    }
    if(captureMode){CHECK(!render(a,L"changes.bmp"));gui_action(a,HV_SUM);CHECK(ix_drain(a) && !render(a,L"summary.bmp"));}
    gui_action(a,NAV+6);CHECK(ix_drain(a) && h->grid.matched==2);
    if(CASE("history")){
        lstrcpynW(h->path,L"资料",1024);hu_request(a,HW_LOAD);CHECK(ix_drain(a) && h->grid.matched==2);
        lstrcpynW(h->path,L"absent",1024);hu_request(a,HW_LOAD);CHECK(ix_drain(a) && !h->grid.matched);
        gui_action(a,HV_RESET);CHECK(ix_drain(a) && h->grid.matched==2);return 0;
    }
    if(captureMode)CHECK(!render(a,L"history.bmp"));
    CHECK(add(&u->model,dir,NULL,AU_SNAPSHOT,L"归档检查") && au_enqueue(&u->model,0,true));u->refresh=0;
    am_collect(a,false);CHECK(ix_drain(a) && u->model.h.records && u->model.h.log[0].snapshot);
    gui_action(a,AM_LOG);CHECK(ix_drain(a) && control(a,PR_RESULT));
    if(CASE("activity")){
        gui_action(a,PR_RESULT);CHECK(ix_drain(a) && a->page==6 && h->only>0 && h->grid.matched==1);return 0;
    }
    if(captureMode)CHECK(!render(a,L"activity.bmp"));
    gui_action(a,NAV+4);CHECK(paint(a));gui_action(a,CU_START);
    ULONGLONG until=GetTickCount64()+8000;while(cu_ui_busy(a) && GetTickCount64()<until){cu_ui_collect(a);Sleep(5);}
    CHECK(a->cleanup && a->cleanup->completed && ix_drain(a));
    if(captureMode){
        CHECK(!render(a,L"cleanup.bmp"));gui_action(a,NAV+7);gui_action(a,THEME+2);gui_action(a,LANG+2);
        gui_action(a,PR_ABOUT);CHECK(ix_drain(a) && !render(a,L"about.bmp"));ShowWindow(a->hwnd,SW_HIDE);return 0;
    }
    CHECK(CASE("reports"));return reports(a);
}
int product_case(App *a,Fixture *f,const wchar_t *name)
{
    int status=exercise(a,f,name);
    rp_release(a);am_stop(a);hu_cancel(a);cu_ui_cancel(a);ex_cancel(a);job_cancel(a);
    CHECK(ix_drain(a));return status;
}
