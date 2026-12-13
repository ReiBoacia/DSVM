#include "../../benchmarks/quality_stats.h"
#include "cadence.inc"
static double intervals[100000];
static int interval_compare(const void *l,const void *r){
    double a=*(const double *)l,b=*(const double *)r;return (a>b)-(a<b);
}
static bool quality_wait(App *a,const char *label,double start){
    double t=start,now,total=0,peak=0;size_t n=0,ticks=0;
    do {
        MSG m;
        while(PeekMessageW(&m,NULL,0,0,PM_REMOVE)){
            if(m.message==WM_QUIT)return false;
            if(m.message==EX_NOTIFY)ticks++;
            TranslateMessage(&m);DispatchMessageW(&m);
        }
        if(!ex_busy(a) && !a->history->thread && !a->enumeration.thread && !im_busy(a)){
            if(!paint(a))return false;
        }else Sleep(2);
        now=q_ms();if(now-start>1100000)return false;
        double dt=now-t;t=now;
        if(dt>peak)peak=dt;
        if(n<sizeof(intervals)/sizeof(*intervals)){intervals[n++]=dt;total+=dt;}
    }while(ex_busy(a)||a->history->thread||a->enumeration.thread||im_busy(a));
    qsort(intervals,n,sizeof(double),interval_compare);
    printf("{\"action\":\"%s\",\"ms\":%.3f,\"samples\":%zu,\"avg\":%.3f,\"p95\":%.3f,\"max\":%.3f,\"notifications\":%zu}\n",
        label,now-start,n,total/n,intervals[(n-1)*95/100],peak,ticks);fflush(stdout);
    return true;
}
static WNDPROC quality_original;
static LRESULT CALLBACK quality_messages(HWND h,UINT msg,WPARAM w,LPARAM l){
    if(msg==WM_DEVICECHANGE || msg==WM_CLOSE){
        printf("{\"message\":%u,\"event\":%llu}\n",msg,(unsigned long long)w);fflush(stdout);
    }
    return CallWindowProcW(quality_original,h,msg,w,l);
}
static int quality_gui(App *a){
    wchar_t root[1024];DWORD len=GetEnvironmentVariableW(L"DSVM_QUALITY_ROOT",root,1024);
    CHECK(len && len<1024 && wcsstr(root,L"\\quality-100\\lab\\million"));
    Browser *b=a->browser;gui_action(a,NAV+1);CHECK(ix_drain(a));free(b->scope);b->scope=_wcsdup(root);CHECK(b->scope);
    q_stats("window",0);
    quality_original=(WNDPROC)(LONG_PTR)SetWindowLongPtrW(a->hwnd,GWLP_WNDPROC,(LONG_PTR)quality_messages);
    CHECK(quality_original);
    double start=q_ms();CHECK(ex_scan(a) && quality_wait(a,"scan",start));
    SetWindowLongPtrW(a->hwnd,GWLP_WNDPROC,(LONG_PTR)quality_original);
    DsvmAnalysis *result=&b->cache.data;
    printf("{\"phase\":%u,\"files\":%zu,\"error\":%lu,\"issues\":%llu,\"code\":%lu,\"stale\":%d,\"page\":%d,\"ready\":%d}\n",
        (unsigned)result->progress.phase,result->count,result->error,result->progress.errors,b->cache.status.code,
        (int)b->cache.stale,a->page,(int)b->pages[0].ready);fflush(stdout);
    CHECK(b->cache.data.progress.phase==DSVM_DONE && b->pages[0].ready);
    if(!wcscmp(wcsrchr(root,L'\\'),L"\\million"))CHECK(result->count==1000000 && result->objects==1000000 && result->progress.logical==47490000);
    DsvmEntry *initial=b->cache.data.entries;
    q_stats("scanned",0);
    ViewFilter *f=&b->views[1].filter;f->minimum=0;f->top=100;
    lstrcpynW(f->size,L"0",64);lstrcpynW(f->limit,L"100",32);
    for(int i=0;i<8;i++){
        char label[20];snprintf(label,20,"page%d",i);
        start=q_ms();gui_action(a,NAV+i);CHECK(quality_wait(a,label,start) && a->page==i && initial==b->cache.data.entries);
        if(i!=2)continue;
        Projection *p=&b->pages[1];CHECK(p->ready && p->count==100 && p->matched==b->cache.data.count);
        printf("{\"files\":%zu,\"capacity\":%zu,\"row_size\":%zu}\n",p->matched,p->capacity,sizeof(ViewRow));
        q_stats("top100",0);
        for(int j=0;j<3;j++){
            f->asc=!f->asc;start=q_ms();CHECK(pr_key(a,VK_F5,false,false) && quality_wait(a,"top",start));
            CHECK(p->count==100 && p->rows[0].logical==(f->asc?32:63));
        }
        lstrcpynW(f->search,L"资料",256);start=q_ms();CHECK(pr_key(a,VK_F5,false,false) && quality_wait(a,"search",start));
        CHECK(p->matched==b->cache.data.count/10);
        *f->search=0;f->top=0;*f->limit=0;start=q_ms();
        CHECK(pr_key(a,VK_F5,false,false) && quality_wait(a,"sortAll",start) && p->count==b->cache.data.count);
        q_stats("sorted",0);
        for(int j=0;j<12;j++){
            start=q_ms();ex_action(a,EX_NEXT);CHECK(quality_wait(a,"scroll",start));
            start=q_ms();gui_scroll(a,gui_scale(a,50));
            CHECK(SetWindowPos(a->hwnd,NULL,0,0,gui_scale(a,1040+j*7),gui_scale(a,740),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE));
            CHECK(quality_wait(a,"resize",start));
        }
        if(GetEnvironmentVariableW(L"DSVM_QUALITY_SHOT",NULL,0)){
            CHECK(!render(a,L"million.bmp"));ShowWindow(a->hwnd,SW_HIDE);
        }
    }
    for(int i=0;i<6;i++){
        start=q_ms();gui_action(a,THEME+1+i%2);CHECK(quality_wait(a,"theme",start));
    }
    gui_action(a,NAV+1);CHECK(quality_wait(a,"back",q_ms()));
    ex_action(a,EX_MAP);
    for(int i=0;i<12;i++){start=q_ms();CHECK(quality_wait(a,"map",start));}
    ex_action(a,EX_MIX);CHECK(quality_wait(a,"split",q_ms()) && initial==b->cache.data.entries);
    q_stats("end",0);
    /* Match 0.9.1 up to this point, then measure the independent save path. */
    if(result->count==1000000){
        a->prefs.noResults=false;
        uint64_t last=0;
        for(int i=1;i<=2;i++){
            start=q_ms();recent_save(a,false);CHECK(recent_busy(a));
            while(recent_busy(a) && q_ms()-start<120000){recent_poll(a);Sleep(2);}
            printf("{\"save\":%d,\"ms\":%.2f,\"bytes\":%llu,\"error\":%lu}\n",i,q_ms()-start,a->resultBytes,a->resultError);
            fflush(stdout);CHECK(!recent_busy(a) && !a->resultError && a->resultBytes);
            if(last)CHECK(a->resultBytes<last+1048576);
            last=a->resultBytes;q_stats("saved",i);
        }
        gui_action(a,NAV);CHECK(ix_drain(a));
        ex_release(a);CHECK(ex_init(a));b=a->browser;
        for(int k=0;k<26;k++)summary_free(a->results+k);
        a->catalogRead=a->hasResults=false;
        start=q_ms();recent_init(a);CHECK(ix_drain(a) && paint(a));
        printf("{\"catalog_ms\":%.3f,\"loaded\":%zu,\"error\":%lu}\n",q_ms()-start,b->cache.data.count,a->resultError);
        CHECK(!b->cache.data.count && a->hasResults && !a->resultError);q_stats("catalog",0);
        start=q_ms();gui_action(a,NAV+1);
        while((recent_busy(a)||ex_busy(a)) && q_ms()-start<120000){
            MSG m;while(PeekMessageW(&m,NULL,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}
            recent_poll(a);ex_collect(a);Sleep(2);
        }
        CHECK(paint(a));printf("{\"restore_ms\":%.3f,\"files\":%zu,\"error\":%lu}\n",q_ms()-start,b->cache.data.count,a->resultError);
        q_stats("restored",0);
        CHECK(b->cache.restored && b->cache.data.count==1000000 && b->cache.data.progress.logical==47490000 &&
              b->cache.data.objects==1000000 && b->pages[0].ready && !b->pages[0].error);
        if(GetEnvironmentVariableW(L"DSVM_CADENCE",NULL,0)){
            CHECK(!profile_window(a));gui_action(a,NAV+1);CHECK(ix_drain(a));
            a->prefs.noResults=true;
            wchar_t *sub=ds_join(root,L"p0");CHECK(sub);free(b->scope);b->scope=sub;
            CHECK(ex_scan(a) && sample_frames(a,4,"scanning"));ex_cancel(a);
            CHECK(ix_drain(a));ShowWindow(a->hwnd,SW_HIDE);
        }
    }
    return 0;
}
/* Compare bounded results against an independent full projection. */
static int quality_projection(App *a,const wchar_t *name){
    Browser *b=a->browser;Inventory *s=&b->cache;DsvmAnalysis *d=&s->data;
    d->progress.phase=DSVM_DONE;s->scope=_wcsdup(L"fixture");
    if(CASE("unknown")){
        d->dirs=calloc(3,sizeof(*d->dirs));CHECK(d->dirs);d->dir_count=3;
        for(size_t i=0;i<3;i++){
            DsvmAnalysisDir *v=d->dirs+i;v->directory.parent=SIZE_MAX;
            v->directory.path=_wcsdup(i==0?L"unmeasured":i==1?L"zero":L"mixed");
            v->unknown_allocation=i==1?0:1;v->unique_allocated=v->path_allocated=i==2?88:0;
        }
        CHECK(!ex_index(s));s->branches[0].files=1;s->branches[1].files=1;s->branches[2].files=2;
        ViewRequest *q=b->views;q->allocationMap=true;
        Projection *p=b->pages;CHECK(!ex_project(b,s,q,p) && p->count==3);
        for(size_t i=0;i<3;i++)CHECK(p->rows[i].known==(p->rows[i].index!=0));
        CHECK(p->zeros==1 && p->unknown==2 && p->tilesCount==1 && p->tiles[0].weight==88);
        ex_projection_free(p);q->filter.allocated=true;
        CHECK(!ex_project(b,s,q,p) && p->count==2);return 0;
    }
    d->entries=calloc(4097,sizeof(*d->entries));CHECK(d->entries);
    for(size_t i=0;i<4097;i++){
        wchar_t path[100];swprintf(path,100,L"item-%04zu.%ls",i*757%4097,i%4?L"dat":L"文");
        DsvmFile *f=&d->entries[d->count++].file;f->name=f->path=_wcsdup(path);CHECK(f->path);
        f->extension=wcsrchr(f->path,L'.')+1;f->logical_bytes=i%53;f->allocated_bytes=i%11;
        f->allocated_known=i%7!=0;f->modified.dwLowDateTime=(DWORD)(i%19);
    }
    ViewRequest *q=b->views+1;Projection *full=b->pages,*part=b->pages+1;
    q->filter.minimum=0;
    if(CASE("project-cancel")){
        b->event=CreateEventW(NULL,TRUE,TRUE,NULL);CHECK(b->event);
        DWORD e=ex_project(b,s,q,part);CloseHandle(b->event);b->event=NULL;
        CHECK(e==ERROR_CANCELLED && !part->count);return 0;
    }
    size_t limits[]={1,7,64,101,4096,4097,SIZE_MAX};
    for(int k=0;k<10;k++){
        q->filter.sort=k/2;q->filter.asc=(k%2)!=0;q->filter.top=0;
        if(k==9)lstrcpynW(q->filter.extension,L"文",80);
        CHECK(!ex_project(b,s,q,full) && full->count==(k==9?1025:4097));
        for(size_t j=0;j<sizeof(limits)/sizeof(limits[0]);j++){
            q->filter.top=limits[j];CHECK(!ex_project(b,s,q,part));
            CHECK(part->count==(limits[j]<full->count?limits[j]:full->count) && part->matched==full->count);
            for(size_t i=0;i<part->count;i++)CHECK(part->rows[i].index==full->rows[i].index);
            if(CASE("bounded") && limits[j]<=101)CHECK(part->capacity<=128);
            ex_projection_free(part);
        }
        ex_projection_free(full);
    }
    return 0;
}
static int quality_cycles(App *a,Fixture *f,int rounds){
    Browser *b=a->browser;HUI *h=a->history;
    wchar_t *dir=fixture_dir(f,f->root,L"QA");
    CHECK(dir && fixture_file(f,dir,L"first.txt",123) && fixture_file(f,dir,L"second.txt",123));
    free(b->scope);b->scope=_wcsdup(dir+4);CHECK(b->scope);
    q_stats("start",0);
    int64_t first=0;double worst=0;
    for(int i=0;i<=rounds;i++){
        gui_action(a,NAV+3);CHECK(ix_drain(a));
        if(i){
            CHECK(ex_scan(a));double t=q_ms();ex_cancel(a);CHECK(ix_drain(a));
            CHECK(b->cache.data.progress.phase==DSVM_STOPPED || b->cache.data.progress.phase==DSVM_DONE);
            double dt=q_ms()-t;if(dt>worst)worst=dt;
            printf("{\"cancel\":%d,\"phase\":%u,\"ms\":%.3f}\n",i,(unsigned)b->cache.data.progress.phase,dt);
        }
        CHECK(ex_scan(a) && ix_drain(a) && b->cache.data.group_count==1 && b->cache.data.count==2);
        hu_request(a,HW_SAVE);CHECK(ix_drain(a) && !h->error.code && h->lastSaved>first);
        if(!i){first=h->lastSaved;continue;}
        int64_t last=h->lastSaved;
        gui_action(a,NAV+5);CHECK(ix_drain(a));h->a=first;h->b=last;h->view=H_SUMMARY;
        hu_request(a,HW_LOAD);CHECK(ix_drain(a) && !h->error.code && h->grid.rows==1);
        wchar_t out[60];swprintf(out,60,L"round-%03d.%ls",i,i%2?L"csv":L"json");
        CHECK(owned(f,out));wchar_t *path=ds_join(f->root,out);CHECK(path);
        bool started=rp_start(a,RP_FILES,i%2==0,false,true,path+4,false);free(path);
        CHECK(started && finished(a,0));
        for(int j=0;j<10;j++){
            int page=(j+6)%8;gui_action(a,NAV+page);CHECK(ix_drain(a) && a->page==page);
            if(page==7){gui_action(a,LANG+1+i%2);gui_action(a,THEME+1+i%2);}
        }
        CHECK(paint(a) && ix_drain(a) && !a->scanGate && !a->report && !ex_busy(a) && !h->thread);
        if(i%10==0 || i==1 || i==rounds)q_stats("cycles",i);
    }
    printf("{\"rounds\":%d,\"worst_cancel_ms\":%.3f}\n",rounds,worst);return 0;
}
int quality_case(App *a,Fixture *f,const wchar_t *name){
    CHECK(owned(f,L"automation.dat") && owned(f,L"history.db") && owned(f,L"history.db-wal") &&
        owned(f,L"history.db-shm") && owned(f,L"history.db-journal"));
    if(CASE("gui"))CHECK(owned(f,L"results.db") && owned(f,L"results.db-journal"));
    int status=CASE("gui")?quality_gui(a):
        (CASE("unknown") || CASE("bounded") || CASE("top-order") || CASE("project-cancel"))?quality_projection(a,name):
        CASE("cycles")?quality_cycles(a,f,3):CASE("stress")?quality_cycles(a,f,100):1;
    rp_release(a);am_stop(a);hu_cancel(a);cu_ui_cancel(a);ex_cancel(a);job_cancel(a);
    CHECK(ix_drain(a));return status;
}
