#include "fixture.h"
#include "explorer.h"
#include <string.h>
static bool wait_view(App *a)
{
    ULONGLONG end=GetTickCount64()+10000;MSG m;
    do {
        while(PeekMessageW(&m,NULL,0,0,PM_REMOVE)) if(m.message!=WM_QUIT){TranslateMessage(&m);DispatchMessageW(&m);}
        if(!ex_busy(a))return true;
        Sleep(1);
    } while(GetTickCount64()<end);return false;
}
static void rebuild(App *a)
{
    ex_projection_free(a->browser->pages+a->page-1);ex_query(a);
}
int explorer_clipboard(void)
{
    HWINSTA station=CreateWindowStationW(NULL,0,WINSTA_ALL_ACCESS,NULL);
    CHECK(station && SetProcessWindowStation(station));
    HDESK desk=CreateDesktopW(L"DSVM-Clipboard-Test",NULL,NULL,0,GENERIC_ALL,NULL);
    CHECK(desk && SetThreadDesktop(desk));
    HWND window=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,1,1,NULL,NULL,GetModuleHandleW(NULL),NULL);
    const wchar_t *path=L"E:\\受控夹具\\图像.png";CHECK(window && ex_copy(window,path) && OpenClipboard(window));
    HANDLE h=GetClipboardData(CF_UNICODETEXT);const wchar_t *actual=h?GlobalLock(h):NULL;
    CHECK(actual && !wcscmp(actual,path));GlobalUnlock(h);CloseClipboard();DestroyWindow(window);
    /* The isolated non-interactive window station and desktop expire with the test process. */
    return 0;
}
int explorer_case(App *a,Fixture *f,const wchar_t *name)
{
    Browser *b=a->browser;
    wchar_t *root=fixture_dir(f,f->root,L"研究"),*sub=root?fixture_dir(f,root,L"models"):NULL;
    CHECK(sub && fixture_dir(f,root,L"empty"));
    CHECK(fixture_file(f,root,L"photo.PNG",8) && fixture_file(f,root,L"zero.txt",0));
    CHECK(fixture_file(f,sub,L"A.GGUF",100) && fixture_file(f,sub,L"B.gguf",100));
    if(!wcscmp(name,L"p2-unknown")) {
        const wchar_t *scopes[]={root};Inventory s={0};s.scope=_wcsdup(root);
        CHECK(s.scope && dsvm_analyze(scopes,1,NULL,&s.data)==DSVM_DONE && ex_index(&s)==0);
        ViewRequest *q=b->views;q->directory=s.first;q->allocationMap=true;Projection p={0};
        CHECK(!ex_project(b,&s,q,&p) && !p.tilesCount && p.unknown==4);ex_projection_free(&p);
        q=b->views+1;q->filter.allocated=true;q->filter.minimum=0;
        CHECK(!ex_project(b,&s,q,&p) && !p.count);ex_projection_free(&p);ex_inventory_free(&s);return 0;
    }
    if(!wcscmp(name,L"p2-overview-reuse")) {
        CHECK(job_start(a,f->root[4]-L'A',ex_path(root)));
        while(a->job.thread) {Sleep(2);job_collect(a);}
        CHECK(b->cache.scope && !b->cache.verified);DsvmEntry *entries=b->cache.data.entries;
        gui_action(a,NAV+1);CHECK(wait_view(a) && b->pages[0].ready && b->cache.data.entries==entries);
        gui_action(a,NAV+2);CHECK(wait_view(a) && b->pages[1].ready && b->cache.data.entries==entries);return 0;
    }
    if(!wcscmp(name,L"p2-partial")) {
        HANDLE locked=CreateFileW(sub,FILE_LIST_DIRECTORY,0,NULL,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,NULL);
        CHECK(locked!=INVALID_HANDLE_VALUE);gui_action(a,NAV+1);b->scope=_wcsdup(ex_path(root));
        CHECK(ex_scan(a) && wait_view(a));CloseHandle(locked);
        CHECK(b->cache.data.progress.phase==DSVM_INCOMPLETE && b->cache.status.code==ERROR_SHARING_VIOLATION && b->pages[0].directFiles==2);return 0;
    }
    if(!wcscmp(name,L"p2-hardlinks")) {
        wchar_t *file=fixture_file(f,sub,L"alias-source",77);CHECK(file && fixture_link(f,file));
        gui_action(a,NAV+3);b->scope=_wcsdup(ex_path(f->root));CHECK(ex_scan(a)&&wait_view(a));
        const DsvmAnalysis *d=&b->cache.data;CHECK(d->group_count==1 && d->progress.logical-d->unique_logical==77);
        CHECK(d->dirs[b->cache.first].directory.tree_bytes-d->dirs[b->cache.first].unique_logical==77);return 0;
    }
    b->views[0].allocationMap=false;b->views[0].filter.sort=0;b->views[0].filter.asc=true;
    bool closing=!wcscmp(name,L"p2-close");
    bool many=closing||!wcscmp(name,L"p2-pagination")||!wcscmp(name,L"p2-cancel");
    if(many) for(int i=0;i<90;i++){wchar_t n[32];swprintf(n,32,L"asset-%02d",i);CHECK(fixture_file(f,root,n,2));}
    int page=!wcscmp(name,L"p2-duplicates")?3:1;
    gui_action(a,NAV+page);b->scope=_wcsdup(ex_path(root));
    bool cancelling=!wcscmp(name,L"p2-cancel");
    /* Hold the worker at its first progress update until the GUI has sent cancel.
       A small hot-cache scan can otherwise finish while the theme is changing. */
    if(cancelling) AcquireSRWLockExclusive(&b->lock);
    bool started=b->scope && ex_scan(a) && !ex_scan(a);
    if(cancelling) {
        if(started) ex_action(a,EX_CANCEL);
        ReleaseSRWLockExclusive(&b->lock);
    }
    CHECK(started);
    if(closing) {
        for(int i=0;i<24;i++)gui_action(a,NAV+(i%8));
        gui_action(a,NAV+7);gui_action(a,LANG+2);gui_action(a,THEME+1);
        SendMessageW(a->hwnd,WM_CLOSE,0,0);CHECK(a->dialog==D_EXIT && !a->closing);
        gui_action(a,CONFIRM);CHECK(a->closing && wait_view(a));
        if(IsWindow(a->hwnd))SendMessageW(a->hwnd,WM_TIMER,1,0);
        CHECK(!IsWindow(a->hwnd) && !b->thread);return 0;
    }
    if(!wcscmp(name,L"p2-cancel")) {
        gui_action(a,NAV+7);gui_action(a,LANG+1);gui_action(a,THEME+2);
        gui_action(a,NAV+3);ex_action(a,EX_CANCEL);CHECK(wait_view(a));
        CHECK(b->cache.data.progress.phase==DSVM_STOPPED && !b->pages[2].ready);return 0;
    }
    CHECK(wait_view(a));Inventory *s=&b->cache;
    CHECK(s->data.progress.phase==DSVM_DONE && s->data.dir_count==3 && s->branches[s->first].files==s->data.count);
    if(page==3) {
        Projection *p=b->pages+2;CHECK(s->verified && p->ready && p->count==1 && p->rows[0].kind==ROW_GROUP);
        const DsvmGroup *g=s->data.groups+p->rows[0].index;
        CHECK(g->count==2 && g->paths==2 && g->redundant_logical==100 && !g->uncertain_objects);
        CHECK(g->reclaim_known==s->data.entries[g->members[1]].file.allocated_bytes);
        ex_action(a,EX_ROW);CHECK(wait_view(a) && p->count==2 && p->rows[0].kind==ROW_FILE);
        ex_action(a,EX_BACK);CHECK(wait_view(a) && p->rows[0].kind==ROW_GROUP);
        memcpy(b->views[2].filter.search,L"missing",sizeof(L"missing"));rebuild(a);CHECK(wait_view(a)&&!p->count);return 0;
    }
    Projection *p=b->pages;ViewRequest *q=b->views;
    CHECK(p->ready && !p->error && p->directDirs==2 && p->directFiles==(many?92u:2u));
    CHECK(s->data.dirs[s->first].directory.direct_bytes==(many?188u:8u) && s->data.dirs[s->first].directory.tree_bytes==(many?388u:208u));
    if(!wcscmp(name,L"p2-pagination")) {
        CHECK(p->count==94);ex_action(a,EX_NEXT);CHECK(p->offset==12);ex_action(a,EX_PREV);CHECK(!p->offset);
        CHECK(p->tilesCount==EX_TILES && p->tiles[EX_TILES-1].combined>1);return 0;
    }
    if(!wcscmp(name,L"p2-treemap")) {
        uint64_t bytes=0;for(size_t i=0;i<p->tilesCount;i++)bytes+=p->tiles[i].weight;
        CHECK(bytes==208 && p->zeros==2);
        RECT rects[EX_TILES];ex_layout(p->tiles,p->tilesCount,rects,(RECT){0,0,997,229});
        long area=0;for(size_t i=0;i<p->tilesCount;i++){RECT r=rects[i];area+=(r.right-r.left)*(r.bottom-r.top);}
        CHECK(area==997*229);CHECK(p->tiles[0].row.kind==ROW_DIR);
        ex_action(a,EX_MAP);ex_action(a,EX_TILE);CHECK(wait_view(a)&&p->directFiles==2);
        ex_action(a,EX_METRIC);CHECK(wait_view(a)&&q->allocationMap);
        ex_action(a,EX_UP);CHECK(wait_view(a)&&q->directory==s->first);return 0;
    }
    if(!wcscmp(name,L"p2-directory")) {
        CHECK(p->rows[0].modified && q->directory==s->first);
        q->filter.sort=1;q->filter.asc=false;rebuild(a);CHECK(wait_view(a)&&p->rows[0].logical==200);
        ex_action(a,EX_ROW);CHECK(wait_view(a)&&p->directFiles==2);
        q->filter.sort=3;memcpy(q->filter.format,L"image",sizeof(L"image"));rebuild(a);CHECK(wait_view(a)&&!p->count);
        ex_action(a,EX_UP);CHECK(wait_view(a)&&p->count==3);
        return 0;
    }
    DsvmEntry *entries=s->data.entries;gui_action(a,NAV+2);CHECK(wait_view(a));q=b->views+1;p=b->pages+1;
    CHECK(q->filter.minimum==(100ULL<<20)&&p->count==0);
    q->filter.minimum=0;memcpy(q->filter.search,L"gguf",sizeof(L"gguf"));q->filter.asc=true;q->filter.sort=0;q->filter.top=1;
    rebuild(a);CHECK(wait_view(a)&&p->matched==2&&p->count==1&&!wcscmp(p->rows[0].name,L"A.GGUF"));
    q->filter.asc=false;rebuild(a);CHECK(wait_view(a)&&!wcscmp(p->rows[0].name,L"B.gguf"));
    lstrcpynW(q->filter.within,ex_path(sub),32768);memcpy(q->filter.format,L"ai-model",sizeof(L"ai-model"));memcpy(q->filter.extension,L".gguf",sizeof(L".gguf"));
    q->filter.allocated=true;rebuild(a);CHECK(wait_view(a)&&p->matched==2&&s->data.entries==entries);
    CHECK(!ex_date_filter(L"2026-02-30",&q->filter.after) && ex_date_filter(L"2099-01-31",&q->filter.after));
    rebuild(a);CHECK(wait_view(a) && p->count==0);
    gui_action(a,NAV+3);CHECK(!ex_busy(a) && !b->pages[2].ready && !s->verified);
    ex_mark_stale(a);CHECK(s->stale);return 0;
}
/* Dedicated external acceptance harness. Its two caller-supplied roots are read-only. */
int explorer_cross(const wchar_t *left,const wchar_t *right)
{
    DsvmAnalysis data;const wchar_t *roots[]={left,right,left};DsvmTaskOptions options={0};
    options.deep=options.duplicates=true;CHECK(dsvm_analyze(roots,3,&options,&data)==DSVM_DONE);
    Inventory s={0};s.scope=_wcsdup(left);s.verified=true;s.data=data;CHECK(ex_index(&s)==0);
    Browser *b=calloc(1,sizeof(*b));CHECK(b);ViewRequest *q=b->views;q->page=3;q->group=SIZE_MAX;
    Projection p={0};CHECK(!ex_project(b,&s,q,&p)&&s.data.volume_count==2&&s.data.count==3&&p.count==1);
    const DsvmGroup *g=s.data.groups+p.rows[0].index;
    CHECK(g->count==2 && g->paths==2 && g->redundant_logical==215 && !g->uncertain_objects);
    const DsvmFile *x=&s.data.entries[g->members[0]].file,*y=&s.data.entries[g->members[1]].file;
    CHECK(_wcsicmp(x->volume_guid,y->volume_guid) && _wcsicmp(x->name,y->name) && x->identity_known && y->identity_known && y->allocated_known && g->reclaim_known==y->allocated_bytes);
    wprintf(L"objects=%zu paths=%llu logical=%llu reclaim=%llu\n%ls %ls\n%ls %ls\n",g->count,(unsigned long long)g->paths,(unsigned long long)g->redundant_logical,(unsigned long long)g->reclaim_known,x->volume_guid,x->path,y->volume_guid,y->path);
    ex_projection_free(&p);q->group=0;CHECK(!ex_project(b,&s,q,&p)&&p.count==2);
    ex_projection_free(&p);ex_inventory_free(&s);free(b);return 0;
}
