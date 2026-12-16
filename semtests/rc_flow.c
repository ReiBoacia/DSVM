/* Private, disposable UI exercise. The sample is created by rc_cases.py. */
#define wmain rc_previous_ui
#include "ui.c"
#undef wmain

static int contracts(void)
{
    DsvmEntry rows[5]={0};
    DsvmAnalysis test={0};test.entries=rows;test.count=5;
    rows[0].file.allocated_known=true;rows[0].file.allocated_bytes=4096;rows[0].consistent=true;
    rows[1]=rows[0];rows[2].owner=2;rows[2].consistent=true;
    rows[3].owner=SIZE_MAX;rows[4].owner=4;rows[4].file.allocated_known=true;
    CHECK(sem_allocation(&test,0)==SA_ALLOCATED&&sem_charge(&test,0)==4096);
    CHECK(sem_allocation(&test,1)==SA_ALREADY_COUNTED&&!sem_charge(&test,1));
    for(unsigned k=2;k<5;k++)CHECK(sem_allocation(&test,k)==SA_ALLOCATION_UNKNOWN&&!sem_charge(&test,k));
    SemFile r={0};
    CHECK(sem_attribution(&r)==SA_UNRESOLVED);
    r.kind=SG_GAME;r.scope=1;r.facts[SL_SCOPE]=(SemFact){1,0,ST_HINT};
    CHECK(sem_attribution(&r)==SA_UNRESOLVED);
    r.facts[SL_SCOPE].state=ST_CHECKED;
    CHECK(sem_attribution(&r)==SA_LOCATION);
    r.owner_fact=(SemFact){1,0,ST_LIKELY};CHECK(sem_attribution(&r)==SA_CANDIDATE);
    r.owner_fact.state=ST_CHECKED;CHECK(sem_attribution(&r)==SA_VERIFIED);
    r.owner_fact.state|=ST_CONFLICT;CHECK(sem_attribution(&r)==SA_CONFLICT);
    SemDir d={0};d.summary_paths=1000;d.majority_use=2;d.majority_floor=500;
    CHECK(!sem_majority(&d));d.majority_floor++;CHECK(sem_majority(&d)==2);
    wchar_t str[]={L'A',0xd83d,0xdd0e,L'B',0},shorter[5];
    gui_copy(shorter,str,3);CHECK(!wcscmp(shorter,L"A"));
    gui_copy(shorter,str,4);CHECK(shorter[1]==0xd83d&&shorter[2]==0xdd0e&&!shorter[3]);
    return 0;
}
static int finish_test(App *a)
{
    SendMessageW(a->hwnd,WM_CLOSE,0,0);
    ULONGLONG until=GetTickCount64()+13000;
    while(IsWindow(a->hwnd)&&GetTickCount64()<until){pump();Sleep(8);}
    CHECK(!IsWindow(a->hwnd)&&!a->sem);task_release(a);free(a->pending);free(a);
    return 0;
}
/* Respond only to the test window's consent dialog, on this GUI thread,
   for a disposable scope whose full string is present in the prompt. */
static const wchar_t *test_scope;
static int responded;
static void CALLBACK confirm_owned(HWND owner,UINT msg,UINT_PTR id,DWORD at)
{
    (void)msg;(void)at;
    HWND h=GetLastActivePopup(owner);
    if(!h||h==owner||GetWindow(h,GW_OWNER)!=owner||GetWindowThreadProcessId(h,NULL)!=GetCurrentThreadId())return;
    if(!GetDlgItem(h,IDYES)||!GetDlgItem(h,IDNO))return;
    wchar_t buf[2048];bool exact=false;
    for(HWND x=FindWindowExW(h,NULL,L"Static",NULL);x;x=FindWindowExW(h,x,L"Static",NULL)){
        if(GetWindowTextW(x,buf,2048)&&wcsstr(buf,test_scope))exact=true;
    }
    KillTimer(owner,id);responded=exact?1:-1;PostMessageW(h,WM_COMMAND,exact?IDYES:IDNO,0);
}
static bool scan_owned(App *a)
{
    if(!a->browser->scope||wcscmp(a->browser->scope,test_scope))return false;
    responded=0;if(!SetTimer(a->hwnd,776,35,confirm_owned))return false;
    bool ok=click(a,EX_SCAN);KillTimer(a->hwnd,776);
    return ok&&responded==1;
}
static bool ready_flow(App *a)
{
    ULONGLONG end=GetTickCount64()+30000;
    do{
        pump();SendMessageW(a->hwnd,WM_TIMER,1,0);
        if(!a->job.thread&&!sm_busy(a)&&!recent_busy(a)&&!ex_busy(a)&&!a->browser->cache.insightsPending&&!a->enumeration.thread)return true;
        Sleep(5);
    }while(GetTickCount64()<end);
    return false;
}
static int layout_grid(App *a)
{
    UINT saved=a->dpi;
    unsigned scales[]={96,120,144,192};
    for(unsigned j=0;j<4;j++){
        a->prefs.theme=j%2+1;a->prefs.standard=j>=2;
        theme_apply(a);
        for(int lang=1;lang<=2;lang++){
            a->prefs.language=lang;CHECK(language_load(a));
            for(int k=0;k<4;k++){
                RECT box;GetWindowRect(a->hwnd,&box);
                SendMessageW(a->hwnd,0x02E0,MAKEWPARAM(scales[k],scales[k]),(LPARAM)&box);
                CHECK(a->dpi==scales[k]);
                resize(a,560,580);CHECK(in_bounds(a)&&a->sem->shown>=3);
                resize(a,1240,960);CHECK(in_bounds(a)&&a->sem->shown>=12);
            }
        }
    }
    RECT box;GetWindowRect(a->hwnd,&box);
    SendMessageW(a->hwnd,0x02E0,MAKEWPARAM(saved,saved),(LPARAM)&box);
    a->prefs.language=1;a->prefs.standard=false;a->prefs.theme=1;
    CHECK(language_load(a));theme_apply(a);resize(a,1240,952);
    return 0;
}
int wmain(int argc,wchar_t **argv)
{
    CHECK(argc==5&&!contracts());
    CHECK(SUCCEEDED(CoInitializeEx(NULL,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE)));
    App *a=calloc(1,sizeof(*a));CHECK(a);
    CHECK(gui_create(a,GetModuleHandleW(NULL),argv[1])&&settle(a,22000));
    test_scope=argv[2];CHECK(wcsstr(test_scope,L"Owned-RC-Sample")!=NULL);
    a->prefs.language=1;a->prefs.theme=1;CHECK(language_load(a));theme_apply(a);
    resize(a,1240,952);
    if(a->product->panel==PR_GUIDE)CHECK(click(a,PR_CLOSE));
    gui_action(a,ACK_RESULTS);
    CHECK(click(a,NAV+1)&&ready_flow(a));
    Browser *b=a->browser;CHECK(!a->prefs.noResults);
    if(!wcscmp(argv[4],L"resume")){
        CHECK(b->cache.restored&&b->cache.data.count&&a->prefs.skipInsights);
        CHECK(!sm_same(a)&&!sm_busy(a)&&!b->cache.insightsPending&&!sm_can_use(a));
        CHECK(!wcscmp(b->scope,test_scope));
        size_t count=b->cache.data.count;
        CHECK(click(a,RC_QUICK)&&click(a,RC_ADVANCED)&&a->page==7&&click(a,PREF_TAB+1)&&click(a,AUTO_INSIGHTS)&&!a->prefs.skipInsights);
        CHECK(click(a,NAV+1)&&ready_flow(a)&&b->cache.restored&&!sm_same(a));
        b->cache.insightsPending=true;CHECK(!sm_auto_poll(a)&&!b->cache.insightsPending);
        CHECK(click(a,SM_RECHECK)&&ready_flow(a)&&sm_same(a)&&sm_active(a));
        CHECK(!b->cache.restored&&a->sem->display.result.count==count+1);
        CHECK(click(a,PR_CLOSE)&&click(a,NAV)&&ready_flow(a));
        int slot=-1;for(int j=0;j<26;j++)if(a->present[j]&&a->volumes[j].accessible&&
            !_wcsnicmp(test_scope,a->volumes[j].root,3)){slot=j;break;}
        CHECK(slot>=0&&gui_prompt(a,slot,test_scope)&&a->dialog==D_SCAN);
        gui_action(a,CONFIRM);
        CHECK(ready_flow(a)&&sm_same(a)&&a->sem->display.borrowed&&a->sem->background);
        CHECK(a->sem->display.result.count==count+1&&a->sem->display.scan_ms==0);
        CHECK(!finish_test(a));CoUninitialize();
        printf("{\"stored\":%llu,\"reread_after_click\":1,\"restored_without_read\":true,\"overview_reuse\":true}\n",(uint64_t)count);
        return 0;
    }
    CHECK(!a->prefs.skipInsights&&!b->cache.data.count);
    free(b->scope);b->scope=_wcsdup(test_scope);CHECK(b->scope);
    CHECK(scan_owned(a)&&ready_flow(a));
    SemPanel *p=a->sem;
    CHECK(sm_same(a)&&p&&p->background&&!sm_active(a)&&!p->error&&a->page==1);
    CHECK(p->display.ready&&p->display.borrowed&&!p->display.scan_ms&&p->display.owners==b->cache.owners);
    CHECK(p->display.result.mode==SEM_SMART&&p->display.result.so&&p->display.result.dkb);
    CHECK(p->display.inventory.entries==b->cache.data.entries&&b->pages[0].ready);
    size_t count=p->view.count;CHECK(count==b->cache.data.count&&count>=30);
    CHECK(click(a,RC_TREE)&&ready_flow(a));
    if(b->views[0].allocationMap&&!b->views[0].relative)CHECK(click(a,EX_METRIC)&&ready_flow(a));
    CHECK(b->views[0].relative&&in_bounds(a)&&png(a,argv[3],L"folder-auto"));
    CHECK(click(a,SM_OPEN)&&sm_active(a)&&!sm_busy(a));
    CHECK(!layout_grid(a));
    CHECK(click(a,SM_DIM+SM_PROGRAMS)&&ready_flow(a));
    for(int k=0;k<2;k++){
        unsigned g=k?SG_GAME:SG_APP;
        CHECK(click(a,k?SM_GAME_RANK:SM_APP_RANK)&&ready_flow(a));
        CHECK(p->view.count>0&&p->view.spec.group==g+1&&p->view.buckets);
        CHECK(p->view.files==p->display.result.groups[g].files);
        for(size_t i=0;i<p->view.count;i++)CHECK(p->view.buckets[i].group==g);
        if(k)CHECK(png(a,argv[3],L"game-ranking"));
        CHECK(click(a,SM_ROW)&&ready_flow(a)&&p->view.count>0&&p->view.ids);
        if(k)CHECK(png(a,argv[3],L"resources"));
        CHECK(click(a,SM_BACK)&&ready_flow(a)&&p->view.buckets);
    }
    CHECK(click(a,SM_RANK_ALL)&&ready_flow(a)&&!p->view.spec.group&&p->view.files==count);
    for(int k=SM_DETAILS;k<=SM_ATTRIBUTION;k++){
        CHECK(click(a,SM_DIM+k)&&ready_flow(a)&&p->view.count>=2&&p->view.files==count);
        CHECK(click(a,SM_CHARGE)&&ready_flow(a)&&p->view.alias==1);
        CHECK(p->view.bytes==p->display.result.eligible.charged);
        if(k==SM_ATTRIBUTION)CHECK(png(a,argv[3],L"allocation"));
        size_t n=p->view.count;CHECK(n<=p->shown);
        for(size_t i=0;i<n;i++){
            uint64_t expected=p->view.buckets[i].files;
            uint32_t key=p->view.buckets[i].key;
            CHECK(click(a,SM_ROW+(int)i)&&ready_flow(a)&&p->view.count==expected);
            for(size_t j=0;j<p->view.count;j++){
                const SemFile *r=p->display.result.rows+sm_id(p,j);
                unsigned want=k==SM_DETAILS?(sem_known(r->facts[SL_DETAIL])?r->facts[SL_DETAIL].value:0):sem_attribution(r);
                CHECK(want==key);
            }
            CHECK(click(a,SM_BACK)&&ready_flow(a)&&p->view.buckets);
        }
        CHECK(click(a,SM_CHARGE)&&ready_flow(a));
    }
    CHECK(click(a,SM_RESET)&&ready_flow(a)&&p->view.count==count);
    CHECK(click(a,SM_SUMMARY)&&click(a,SM_CLEAR)&&!sm_same(a));
    CHECK(click(a,PR_CLOSE)&&ready_flow(a));
    b->cache.insightsPending=true;
    CHECK(sm_auto_poll(a)&&sm_background(a)&&!b->cache.insightsPending);
    gui_action(a,SM_CANCEL);CHECK(ready_flow(a)&&p->error==ERROR_CANCELLED&&!sm_same(a));
    CHECK(b->cache.data.count==count);
    b->cache.insightsPending=true;
    CHECK(sm_auto_poll(a)&&sm_background(a));b->cache.stale=true;
    CHECK(ready_flow(a)&&p->error==ERROR_CANCELLED&&!sm_same(a));b->cache.stale=false;
    CHECK(click(a,SM_USE_CACHE)&&ready_flow(a)&&sm_same(a)&&!p->background);
    CHECK(click(a,PR_CLOSE)&&click(a,NAV+2)&&ready_flow(a)&&a->page==2);
    SendMessageW(a->hwnd,WM_XBUTTONUP,MAKEWPARAM(0,XBUTTON1),0);
    CHECK(ready_flow(a)&&a->page==1);
    SendMessageW(a->hwnd,WM_XBUTTONUP,MAKEWPARAM(0,XBUTTON2),0);
    CHECK(ready_flow(a)&&a->page==2);
    CHECK(click(a,RC_QUICK)&&click(a,RC_ADVANCED)&&a->page==7&&click(a,PREF_TAB+1)&&click(a,AUTO_INSIGHTS)&&a->prefs.skipInsights);
    CHECK(click(a,NAV+1)&&ready_flow(a)&&scan_owned(a)&&ready_flow(a));
    CHECK(!sm_same(a)&&!b->cache.insightsPending&&b->cache.data.count==count&&a->hasResults);
    CHECK(sm_previous(a)&&click(a,SM_OPEN)&&in_bounds(a));
    RECT control;CHECK(hit_id(a,SM_USE_CACHE,&control)&&!hit_id(a,SM_FILE_DEEP,&control));
    CHECK(click(a,SM_USE_CACHE)&&ready_flow(a)&&!sm_previous(a)&&sm_same(a));
    CHECK(!finish_test(a));CoUninitialize();
    printf("{\"files\":%llu,\"borrowed\":true,\"dpi_theme_language_size\":64,\"auto_cancel\":true,"
           "\"stale_cancel\":true,\"side_buttons\":true,\"facets\":2,\"ranking\":2,\"optout\":true}\n",(uint64_t)count);
    return 0;
}
