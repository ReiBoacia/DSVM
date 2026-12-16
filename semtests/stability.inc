/* A double click is two button sequences at ONE client coordinate. Never
   look up the new row centre for the second half. All files are fixtures. */
static int stability(App *a,const wchar_t *sample,const wchar_t *out)
{
    int k=sample[0]-L'A';CHECK(k>=0&&k<26&&a->present[k]);
    CHECK(click(a,RC_MODE+SEM_SMART)&&gui_prompt(a,k,sample));
    gui_action(a,CONFIRM);CHECK(trip(a,60000)&&sm_same(a));
    CHECK(click(a,NAV+1)&&trip(a,12000)&&click(a,RC_TREE)&&trip(a,12000));
    CHECK(click(a,RC_MODE+SEM_DEEP)&&!sm_busy(a)&&sm_same(a));
    Browser *b=a->browser;Projection *p=b->pages;
    size_t folder=0,file=0;
    while(folder<p->count&&p->rows[folder].kind!=ROW_DIR)folder++;
    while(file<p->count&&p->rows[file].kind!=ROW_FILE)file++;
    CHECK(folder<p->count&&folder<EX_BATCH&&file<p->count&&file<EX_BATCH);
    int row=EX_ROW+(int)folder,other=EX_ROW+(int)file;
    size_t wanted=p->rows[folder].index,root=b->views->directory;
    int scales[]={192,144,120,96},widths[]={1175,800,540},cases=0;
    for(int i=0;i<4;i++){
        RECT frame;GetWindowRect(a->hwnd,&frame);
        SendMessageW(a->hwnd,WM_DPICHANGED,MAKEWPARAM(scales[i],scales[i]),(LPARAM)&frame);
        for(int j=0;j<3;j++)for(int expanded=0;expanded<2;expanded++){
            b->views->expanded=expanded!=0;p->selection=0;
            resize(a,widths[j],j==0?830:645);
            RECT before,after,head,tool,now;
            CHECK(paint(a)&&hit_id(a,row,&before));
            if(j||expanded)gui_scroll(a,a->scroll+MulDiv(before.top,96,a->dpi)-185);
            CHECK(paint(a)&&hit_id(a,row,&before)&&hit_id(a,EX_SORT_NAME,&head)&&hit_id(a,SM_DIR_USES,&tool));
            int scroll=a->scroll;
            POINT pt={(before.left+before.right)/2,(before.top+before.bottom)/2};
            CHECK(pt.y>=0&&pt.y<gui_scale(a,a->height-24));
            LPARAM pos=MAKELPARAM(pt.x,pt.y);
            if(i==3&&!j&&!expanded)CHECK(png(a,out,L"selection-before"));
            SendMessageW(a->hwnd,WM_LBUTTONDOWN,MK_LBUTTON,pos);
            SendMessageW(a->hwnd,WM_LBUTTONUP,0,pos);
            CHECK(paint(a)&&p->selection==folder+1&&hit_id(a,row,&after));
            if(i==3&&!j&&!expanded)CHECK(png(a,out,L"selection-after"));
            CHECK(hit_id(a,EX_SORT_NAME,&now));
            if(!EqualRect(&before,&after)||!EqualRect(&head,&now)){
                fprintf(stderr,"dpi=%u width=%d expanded=%d row_delta=%ld height=%ld header_delta=%ld same_hit=%d scroll_delta=%d\n",
                    (unsigned)a->dpi,a->width,expanded,after.top-before.top,before.bottom-before.top,now.top-head.top,
                    PtInRect(&after,pt),a->scroll-scroll);
                SendMessageW(a->hwnd,WM_LBUTTONDBLCLK,MK_LBUTTON,pos);
                SendMessageW(a->hwnd,WM_LBUTTONUP,0,pos);
                CHECK(trip(a,12000));
                fprintf(stderr,"same_point_opened_target=%d\n",b->views->directory==wanted);
                return 1;
            }
            CHECK(scroll==a->scroll&&has_id(a,EX_PICK)&&hit_id(a,SM_DIR_USES,&now)&&EqualRect(&now,&tool));
            CHECK(click(a,other)&&paint(a)&&p->selection==file+1&&has_id(a,SM_DIR_INFO));
            CHECK(hit_id(a,SM_DIR_USES,&now)&&EqualRect(&now,&tool));
            CHECK(hit_id(a,row,&now)&&EqualRect(&before,&now));
            CHECK(click(a,row)&&paint(a)&&p->selection==folder+1&&b->views->directory==root);
            CHECK(hit_id(a,row,&now)&&EqualRect(&before,&now)&&scroll==a->scroll&&all_fit(a));
            cases++;
        }
    }
    b->views->expanded=false;
    int tileCases=0,plainCases=0;
    for(int j=0;j<2;j++){
        resize(a,widths[j],850);
        for(int m=0;m<2;m++){
            CHECK(click(a,m?EX_MIX:EX_MAP)&&trip(a,12000));
            p->selection=0;a->scroll=0;
            RECT tile,after,hitRow;
            CHECK(paint(a)&&hit_id(a,EX_TILE,&tile));
            CHECK(!m||hit_id(a,row,&hitRow));
            int scroll=a->scroll;
            CHECK(click(a,EX_TILE)&&paint(a)&&p->selection==p->tilePos[0]+1);
            CHECK(hit_id(a,EX_TILE,&after)&&EqualRect(&tile,&after)&&scroll==a->scroll);
            CHECK(!m||(hit_id(a,row,&after)&&EqualRect(&hitRow,&after)));
            tileCases++;
        }
        CHECK(click(a,EX_LIST)&&trip(a,12000)&&sm_same(a));
        a->sem->display.ready=false;p->selection=0;a->scroll=0;
        RECT base,after;
        CHECK(paint(a)&&hit_id(a,row,&base)&&click(a,row)&&paint(a)&&p->selection==folder+1);
        CHECK(hit_id(a,row,&after)&&EqualRect(&base,&after));
        a->sem->display.ready=true;plainCases++;
    }
    for(int i=0;i<4;i++){
        RECT frame;GetWindowRect(a->hwnd,&frame);
        SendMessageW(a->hwnd,WM_DPICHANGED,MAKEWPARAM(scales[i],scales[i]),(LPARAM)&frame);
        p->selection=0;resize(a,1175,830);
        RECT first;CHECK(paint(a)&&hit_id(a,row,&first));
        LPARAM pos=MAKELPARAM((first.left+first.right)/2,(first.top+first.bottom)/2);
        SendMessageW(a->hwnd,WM_LBUTTONDOWN,MK_LBUTTON,pos);
        SendMessageW(a->hwnd,WM_LBUTTONUP,0,pos);
        CHECK(paint(a)&&p->selection==folder+1);
        SendMessageW(a->hwnd,WM_LBUTTONDBLCLK,MK_LBUTTON,pos);
        SendMessageW(a->hwnd,WM_LBUTTONUP,0,pos);
        CHECK(trip(a,12000)&&b->views->directory==wanted);
        CHECK(click(a,EX_UP)&&trip(a,12000)&&b->views->directory==root);
    }
    CHECK(click(a,row)&&click(a,EX_PICK)&&trip(a,12000)&&b->views->directory==wanted);
    printf("{\"list_cases\":%d,\"tile_cases\":%d,\"without_semantics\":%d,\"max_shift_px\":0,\"double_click\":4,\"open_button\":true}\n",cases,tileCases,plainCases);
    return 0;
}
