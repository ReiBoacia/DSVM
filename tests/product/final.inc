#include "cache_plan.h"
static int map_bounds(const wchar_t *name)
{
    Projection p={0};
    for(size_t n=1;n<=EX_TILES;n++){
        p.tilesCount=n;p.areaBytes=0;p.laidOut=false;
        for(size_t j=0;j<n;j++){
            p.tiles[j].weight=CASE("small") && j?1:1000000-j;
            p.tiles[j].combined=1;p.areaBytes+=p.tiles[j].weight;p.tilePos[j]=n-1-j;
        }
        p.tailFirst=0;
        for(int w=16;w<=1800;w+=37){
            RECT rect={15,3,w+15,w%419+19};ex_arrange(&p,rect,false);
            size_t m=p.shown+(p.grouped.combined!=0);LONG area=0;
            CHECK(p.shown+p.grouped.combined==n);
            uint64_t total=p.grouped.weight;
            for(size_t j=0;j<m;j++){
                RECT tile=p.rects[j],tmp;
                CHECK(tile.right-tile.left>=16 && tile.bottom-tile.top>=16 && IntersectRect(&tmp,&rect,&tile) && EqualRect(&tile,&tmp));
                area+=(tile.right-tile.left)*(tile.bottom-tile.top);
                for(size_t i=0;i<j;i++)CHECK(!IntersectRect(&tmp,&tile,p.rects+i));
                if(j<p.shown)total+=p.tiles[j].weight;
            }
            CHECK(area==w*(rect.bottom-3) && total==p.areaBytes);
            RECT precise[EX_TILES];ex_layout(p.tiles,n,precise,rect);
            ex_arrange(&p,rect,true);CHECK(!memcmp(precise,p.rects,n*sizeof(RECT)));
        }
    }
    return 0;
}
static bool pop_seen;
static BOOL CALLBACK popup93(HWND h,LPARAM window)
{
    wchar_t cls[80];
    if(GetWindow(h,GW_OWNER)!=(HWND)window || !GetClassNameW(h,cls,80) || wcscmp(cls,L"#32770"))return TRUE;
    pop_seen=true;
    if(GetEnvironmentVariableW(L"DSVM_PICTURES",NULL,0))save_client(h,L"file-detail.bmp");
    PostMessageW(h,WM_CLOSE,0,0);return FALSE;
}
static void CALLBACK end_popup(HWND h,UINT msg,UINT_PTR id,DWORD tick)
{
    (void)msg;(void)tick;
    if(!EnumThreadWindows(GetCurrentThreadId(),popup93,(LPARAM)h))KillTimer(h,id);
}
static int capture_rail(App *a)
{
    RECT work;CHECK(SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0));
    int width=gui_scale(a,1040),height=gui_scale(a,755);
    if(width>work.right-work.left)width=work.right-work.left;
    if(height>work.bottom-work.top)height=work.bottom-work.top;
    CHECK(SetWindowPos(a->hwnd,HWND_TOPMOST,work.left+(work.right-work.left-width)/2,work.top+(work.bottom-work.top-height)/2,width,height,SWP_NOACTIVATE|SWP_SHOWWINDOW));
    const int ids[]={SOLID_LIGHT,SOLID_DARK,THEME+1,THEME+2};
    wchar_t file[64];
    for(int theme=0;theme<4;theme++){
        gui_action(a,NAV+7);gui_action(a,ids[theme]);gui_action(a,NAV+4);
        CHECK(wait_recent(a) && paint(a));
        swprintf(file,64,L"cleanup-%d.bmp",theme);CHECK(!save_client(a->hwnd,file));
        for(int step=0;step<5;step++){
            if(step==1 || step==3)rail_to(a,step==1);
            if(step){a->product->railAt=gui_now()-(step%2?100.:205.);rail_step(a);}
            swprintf(file,64,L"rail-%d-%d.bmp",theme,step);
            CHECK(!save_client(a->hwnd,file));int type=-1;
            HRESULT queried=DwmGetWindowAttribute(a->hwnd,38,&type,sizeof(type));
            printf("theme=%d frame=%d width=%d backdrop=%d result=%ld\n",theme,step,rail_width(a),type,(long)queried);
        }
    }
    SetWindowPos(a->hwnd,HWND_NOTOPMOST,0,0,0,0,SWP_NOACTIVATE|SWP_NOSIZE|SWP_NOMOVE);
    gui_action(a,NAV+7);gui_action(a,SOLID_LIGHT);gui_action(a,NAV+4);
    return 0;
}
static int test_run(App *a,Fixture *f,const wchar_t *name)
{
    CHECK(result_paths(f) && GetEnvironmentVariableW(L"DSVM_VERIFY93",NULL,0));
    bool photos=GetEnvironmentVariableW(L"DSVM_PICTURES",NULL,0)!=0;
    if(photos){
        gui_action(a,NAV+7);gui_action(a,LANG+1);gui_action(a,SOLID_LIGHT);
        SetWindowPos(a->hwnd,NULL,0,0,gui_scale(a,1040),gui_scale(a,755),SWP_NOACTIVATE|SWP_NOZORDER);
        for(int j=0;j<8;j++){
            wchar_t path[40];swprintf(path,40,L"page-%d.bmp",j);gui_action(a,NAV+j);
            CHECK(wait_recent(a) && a->page==j && !save_client(a->hwnd,path));
        }
    }
    if(CASE("retire")){
        a->prefs.noResults=false;
        sqlite3 *db=NULL;CHECK(!sqlite3_open16(ex_path(a->indexes->db),&db));
        char *sql=sqlite3_mprintf("PRAGMA application_id=1146308952; PRAGMA user_version=2; CREATE TABLE scopes(path TEXT,state INT);"
            "INSERT INTO scopes VALUES('%c:\\sample',2),('Z:\\separate',2)",(int)f->root[4]);
        CHECK(sql && !sqlite3_exec(db,sql,NULL,NULL,NULL));sqlite3_free(sql);sqlite3_close(db);
        CHECK(owned(f,L"index.db-journal"));
    }
    gui_action(a,NAV+4);CHECK(control(a,RC_TOOLS));gui_action(a,RC_TOOLS);gui_action(a,CU_START);CHECK(wait_recent(a) && paint(a));
    CleanupPage *page=a->cleanup;CachePlan *p=page->plan;
    CHECK(p && p->stage==REVIEW && !page->restored && !page->result.error);
    CacheSum *sum=p->sums+CU_GROUPS;
    printf("recognized=%zu eligible=%zu\n",p->count,sum->possible);
    for(size_t j=0;j<p->count;j++)printf("file=%zu group=%d kind=%u reason=%d links=%u\n",j,p->items[j].group,
        page->result.items[p->items[j].hit->row].rule.kind,p->items[j].reason,(unsigned)p->items[j].hit->file.links);
    fflush(stdout);
    CHECK(!sum->count && !sum->logical && !sum->allocated && !cache_start(a,page,MOVING));
    if(CASE("reparse") || CASE("hardlink") || CASE("streams") || CASE("marker") || CASE("readonly")){
        CHECK(!p->sums[CU_EDGE].possible && sum->possible==2);return 0;
    }
    if(CASE("duplicate")){CHECK(((CuTask *)page->result.internal)->hit_count==p->count+1 && sum->possible==4);return 0;}
    CHECK(sum->possible==5 && p->sums[CU_EDGE].possible==3);
    if(photos && CASE("success"))CHECK(!capture_rail(a));
    gui_action(a,CU_EXPAND+CU_EDGE);CHECK(paint(a) && p->shown>=3);
    if(photos)CHECK(!save_client(a->hwnd,L"expanded.bmp"));
    gui_action(a,CP_FILE);CHECK(paint(a) && sum->count==1 && sum->logical==p->items[p->visible[0]].hit->file.logical_bytes &&
        sum->allocated==p->items[p->visible[0]].hit->file.allocated_bytes && sum->allocated>0);
    if(photos){
        gui_scroll(a,100);CHECK(!save_client(a->hwnd,L"partial.bmp"));
        CHECK(SetTimer(a->hwnd,183,120,end_popup));gui_action(a,CP_INFO);CHECK(pop_seen);gui_scroll(a,0);
    }
    gui_action(a,CP_GROUP+CU_EDGE);CHECK(sum->count==3);
    gui_action(a,CP_TOGGLE);CHECK(sum->count==5);gui_action(a,CP_CLEAR_SELECTION);CHECK(!sum->count && !sum->allocated);
    gui_action(a,CP_ALL);CHECK(sum->count==5 && sum->allocated>0);
    if(photos)CHECK(!save_client(a->hwnd,L"all.bmp"));
    gui_action(a,CP_FILE+1);CHECK(sum->count==4);
    CacheItem *first=p->items+p->visible[0];CuHit *h=first->hit;
    if(CASE("select"))return 0;
    if(CASE("external")){
        gui_action(a,CP_BIN);CHECK(a->banner==T_scanError);
        gui_action(a,CU_STORAGE);CHECK(a->banner==T_cancelled);
        CHECK(!p->moved && !p->selected && !p->batch && p->stage==REVIEW);return 0;
    }
    HANDLE held=NULL;
    if(CASE("busy")){
        held=CreateFileW(h->path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);CHECK(held!=INVALID_HANDLE_VALUE);
    }else if(CASE("identity"))h->file.identity_known=false;
    else if(CASE("parent"))h->parent.FileId.Identifier[0]^=1;
    else if(CASE("missing"))CHECK(DeleteFileW(h->path));
    else if(CASE("changed"))CHECK(SetFileAttributesW(h->path,FILE_ATTRIBUTE_HIDDEN));
    gui_action(a,CP_START);CHECK(wait_recent(a) && paint(a) && p->stage==ASK && !p->moved);
    if(held)CloseHandle(held);
    if(photos)CHECK(!save_client(a->hwnd,L"confirmation.bmp"));
    if(CASE("back")){gui_action(a,CP_BACK);CHECK(p->stage==REVIEW && !p->batch);return 0;}
    if(CASE("busy") || CASE("parent") || CASE("identity") || CASE("missing") || CASE("changed")){
        CHECK(p->rejected==1 && sum->count==3 && !first->selected);return 0;
    }
    if(CASE("denied"))p->denyOne=true;
    if(CASE("late"))CHECK(SetFileAttributesW(h->path,FILE_ATTRIBUTE_READONLY|FILE_ATTRIBUTE_ARCHIVE));
    HANDLE paused=CreateEventW(NULL,TRUE,FALSE,NULL),proceed=CreateEventW(NULL,TRUE,FALSE,NULL);
    CHECK(paused && proceed);p->pause=paused;p->proceed=proceed;
    gui_action(a,CP_ACCEPT);HANDLE ready[]={paused,page->thread};
    CHECK(page->thread && WaitForMultipleObjects(2,ready,FALSE,12000)==WAIT_OBJECT_0);
    if(photos)CHECK(!save_client(a->hwnd,L"progress.bmp"));
    if(CASE("crash"))ExitProcess(93);
    if(CASE("close")){
        SendMessageW(a->hwnd,WM_CLOSE,0,0);CHECK(a->dialog==D_EXIT);gui_action(a,CONFIRM);
    }else if(CASE("cancel"))gui_action(a,CU_CANCEL);
    SetEvent(proceed);CHECK(wait_recent(a));CloseHandle(paused);CloseHandle(proceed);
    if(CASE("close")){CHECK(!IsWindow(a->hwnd));return 0;}
    CHECK(p->stage==FINISHED && p->invalidated && p->beforeKnown && p->afterKnown && a->browser->cache.stale);
    CHECK(p->moved==(CASE("cancel")?1:(CASE("late") || CASE("denied"))?3:4));
    CHECK(p->cancelled==CASE("cancel") && (p->rejected!=0)==(CASE("late") || CASE("denied")));
    if(CASE("retire")){
        sqlite3 *db=NULL;sqlite3_stmt *st=NULL;
        CHECK(!sqlite3_open16(ex_path(p->recentPath),&db));
        CHECK(!sqlite3_prepare_v2(db,"SELECT full FROM results WHERE kind=4",-1,&st,NULL));
        CHECK(sqlite3_step(st)==SQLITE_ROW && sqlite3_column_int(st,0)==-1);
        sqlite3_finalize(st);sqlite3_close(db);
        CHECK(!sqlite3_open16(ex_path(p->indexPath),&db));
        CHECK(!sqlite3_prepare_v2(db,"SELECT state FROM scopes ORDER BY rowid",-1,&st,NULL));
        CHECK(sqlite3_step(st)==SQLITE_ROW && sqlite3_column_int(st,0)==IX_STALE);
        CHECK(sqlite3_step(st)==SQLITE_ROW && sqlite3_column_int(st,0)==IX_VALID);
        sqlite3_finalize(st);sqlite3_close(db);
    }
    if(photos){
        CHECK(!save_client(a->hwnd,CASE("cancel")?L"cancelled.bmp":L"result.bmp"));
        gui_action(a,NAV);CHECK(wait_recent(a) && !save_client(a->hwnd,L"refreshed.bmp"));ShowWindow(a->hwnd,SW_HIDE);
    }
    return 0;
}
int final_case(App *a,Fixture *f,const wchar_t *name)
{
    if(CASE("small") || CASE("bounds"))return map_bounds(name);
    int result=test_run(a,f,name);
    if(IsWindow(a->hwnd)){cu_ui_cancel(a);CHECK(wait_recent(a));}
    return result;
}
