#include "semantic_ui.h"
#include <stdarg.h>
#define W(zh,en) ex_word(a,L##zh,L##en)
typedef struct {App *a;SmFilter *filter;uint32_t index;} Detail;
const wchar_t *sm_mode(const App *a,unsigned mode)
{
    return mode==SEM_SMART?W("智能","Smart"):mode==SEM_DEEP?W("深度","Deep"):W("基础","Basic");
}
const wchar_t *sm_origin(const App *a,unsigned origin)
{
    switch(origin){
    case 1:return W("结构证据","Direct evidence");
    case 2:return W("目录与成员","Directory and member");
    case 3:return W("SO 与独立校验","SO and validation");
    case 4:return W("LRM 与独立校验","LRM and validation");
    default:return W("未确定细分角色","No specific role assigned");
    }
}
const wchar_t *sm_filter(const App *a,unsigned filter)
{
    switch(filter){
    case SM_KNOWN:return W("用途已知","Known");
    case SM_UNKNOWN:return W("待确认","Pending");
    case SM_CONFLICT:return W("有冲突","Conflicts");
    case SM_MEMBER:return W("安装范围","Installed");
    case SM_MODEL:return W("模型参与","Model input");
    default:return W("全部","All");
    }
}
static void append(wchar_t *buffer,const wchar_t *fmt,...)
{
    size_t n=wcslen(buffer);if(n>=8190)return;
    va_list args;va_start(args,fmt);
    if(vswprintf(buffer+n,8192-n,fmt,args)<0)buffer[n]=0;
    va_end(args);
}
static void fill(HWND h,Detail *d)
{
    App *a=d->a;SemPanel *p=a->sem;SmSet *set=&p->display;
    DsvmSemantic *s=&set->result;const SemFile *r=s->rows+d->index;
    const DsvmEntry *entry=set->inventory.entries+d->index;
    const SemDir *dir=s->dirs+entry->directory;
    bool zh=*W("中","en")==L'中';
    wchar_t b[8192]={0},why[1024],size[64];
    size_text(a,entry->file.logical_bytes,size,64);sem_evidence_text(r->evidence,zh,why,1024);
    SetWindowTextW(h,W("文件语义与证据","File details and evidence"));
    SetDlgItemTextW(h,IDOK,W("关闭","Close"));
    SetDlgItemTextW(h,211,ex_path(entry->file.path));
    append(b,W("分析模式    %ls     ·     %ls  (%llu 字节)\r\n","Mode    %ls     ·     %ls  (%llu bytes)\r\n"),
           sm_mode(a,r->assessed),size,entry->file.logical_bytes);
    wchar_t short_text[520];sem_description(s,r,zh,short_text,520);
    append(b,L"%ls\r\n",short_text);
    unsigned allocation=sem_allocation(&set->inventory,d->index);
    if(allocation==SA_ALLOCATED){
        wchar_t physical[64];size_text(a,sem_charge(&set->inventory,d->index),physical,64);
        append(b,W("磁盘占用    %ls     ·     %ls\r\n","On disk    %ls     ·     %ls\r\n"),physical,sem_attribution_text(sem_attribution(r),zh));
    }else append(b,L"%ls     ·     %ls\r\n",sem_allocation_text(allocation,zh),sem_attribution_text(sem_attribution(r),zh));
    if(sem_known(r->owner_fact))append(b,W("归属依据    %ls     ·     %ls\r\n","Membership    %ls     ·     %ls\r\n"),
        sem_relation_name(s,r->owner_fact,zh),sem_basis_name(r->owner_fact.basis,zh));
    else if(sem_attribution(r)==SA_LOCATION)
        append(b,W("位置说明    在 %ls 的安装范围内，尚无文件归属证据。\r\n","Location    Inside the %ls installation. Individual membership is unverified.\r\n"),
            sem_scope_title(s,r->scope));
    if(sem_known(r->facts[SL_USE]))
        append(b,W("用途依据    %ls\r\n","Purpose evidence    %ls\r\n"),sem_basis_name(r->facts[SL_USE].basis,zh));
    append(b,W("核对说明    %ls\r\n\r\n","Review    %ls\r\n\r\n"),sem_need(r,zh));
    for(unsigned k=0;k<SL_COUNT;k++){
        SemFact f=r->facts[k];
        append(b,L"L%u   %ls     %ls     ·     %ls     ·     %ls%ls\r\n",k+1,sem_level_name(k,zh),
            sem_fact_name(s,r,k,zh),sem_strength(f,zh),sem_basis_name(f.basis,zh),
            f.state&ST_REVIEW?W("   /   需要复核","   /   Review"):L"");
    }
    SemFact links[2]={r->owner_fact,r->module_fact};
    for(int j=0;j<2;j++){
        SemFact f=links[j];
        append(b,L"%ls    %ls     ·     %ls     ·     %ls\r\n",j?W("模块或模组","Module or mod"):W("文件归属","File membership"),
              sem_relation_name(s,f,zh),sem_strength(f,zh),sem_basis_name(f.basis,zh));
    }
    if(r->layout_rule)append(b,sem_layout_location(s,r)?
        W("所在目录    %ls（仅位置，不证明文件归属或用途）\r\n","Folder    %ls (location only)\r\n"):
        W("公开模板    %ls（候选，不能单独确证）\r\n","Layout    %ls (candidate only)\r\n"),
        sem_layout_label(s,r->layout_rule,zh));
    if(r->layout_rule)append(b,W("匹配依据    %ls\r\n","Matching evidence    %ls\r\n"),sem_layout_basis(s,r->layout_rule,zh));
    if(r->store_kind)append(b,W("平台条目    %ls\r\n","Store entry    %ls\r\n"),sem_store_kind(r->store_kind,zh));
    if(r->directory_hint)append(b,W("本层目录    %ls（仅提示）\r\n","Folder    %ls (hint only)\r\n"),sem_directory_hint(r->directory_hint,zh));
    const wchar_t *catalog=sem_catalog_note(s,r,zh);
    if(*catalog)append(b,W("公开目录    %ls\r\n","Catalog    %ls\r\n"),catalog);
    const wchar_t *engine=sem_engine_note(r,zh);
    if(*engine)append(b,W("引擎记录    %ls\r\n","Engine    %ls\r\n"),engine);
    const wchar_t *support=sem_special(r,zh);
    if(*support)append(b,W("\r\n补充证据    %ls\r\n","\r\nAlso checked    %ls\r\n"),support);

    if(r->public_hint&&wcscmp(sem_need(r,zh),sem_suffix_hint(r->public_hint,zh)))
        append(b,W("公开词表    %ls\r\n","Public vocabulary    %ls\r\n"),sem_suffix_hint(r->public_hint,zh));
    append(b,W("\r\n格式标识    %ls     ·     后缀提示    %ls\r\n","\r\nFormat ID    %ls     ·     Suffix hint    %ls\r\n"),
           r->format?sem_format_name(r->format):L"—",r->hint?sem_format_name(r->hint):L"—");
    append(b,W("安装或用户范围    %ls\r\n记录平台    %ls\r\n用户目录    %ls\r\n","Location    %ls\r\nPlatform    %ls\r\nUser folder    %ls\r\n"),
           r->scope?sem_scope_title(s,r->scope):L"—",r->platform?sem_platform_name(r->platform):L"—",r->user?sem_scope_title(s,r->user):L"—");
    append(b,W("清单登记的文件成员    %ls\r\n文件声明的所属软件    %ls\r\n文件声明的发布者    %ls\r\n",
              "Manifest membership    %ls\r\nSelf-declared product    %ls\r\nSelf-declared publisher    %ls\r\n"),
           r->member?sem_product_name(s,r->member):L"—",r->product?sem_product_name(s,r->product):L"—",
           r->publisher?sem_product_name(s,r->publisher):L"—");
    const wchar_t *title=sem_app_title(s,r->context),*component=sem_component_name(r,dir,zh);
    if(*title)append(b,W("清单标题    %ls\r\n","Application title    %ls\r\n"),title);
    if(*component)append(b,W("功能组件    %ls\r\n","Component    %ls\r\n"),component);
    append(b,W("目录提示    %ls\r\n候选用途    ","Folder hint    %ls\r\nCandidate roles    "),sem_role_name(dir->hint,zh));
    unsigned listed=0;
    for(unsigned j=0;j<SEM_ROLE_COUNT;j++)if(r->candidates&(1u<<j))
        append(b,L"%ls%ls",listed++?L" / ":L"",sem_role_name(j,zh));
    if(!listed)append(b,L"—");
    append(b,W("\r\n\r\n严格细分角色    %ls\r\n判定结果    %ls   ·   %ls\r\n"," \r\n\r\nStrict role    %ls\r\nDecision    %ls   ·   %ls\r\n"),
           sem_role_name(r->purpose,zh),sm_origin(a,r->origin),sem_reason_name(r->reason,zh));
    if(r->purpose<SEM_ROLE_COUNT)append(b,L"%ls\r\n",sem_role_guide(r->purpose,zh));
    append(b,W("\r\n格式依据    %ls\r\n归属依据    %ls\r\n范围依据    %ls\r\n",
               "\r\nFormat basis    %ls\r\nMembership basis    %ls\r\nContext basis    %ls\r\n"),
           sem_field_basis(r,SEM_FORMAT_FIELD,zh),sem_field_basis(r,SEM_OWNER_FIELD,zh),
           sem_field_basis(r,SEM_SCOPE_FIELD,zh));
    append(b,W("证据摘要    %ls\r\n","Evidence    %ls\r\n"),why);
    if(r->peer&&r->peer<=s->count)append(b,W("关联文件    %.250ls\r\n","Related file    %.250ls\r\n"),
                                        set->inventory.entries[r->peer-1].file.name);
    if(r->evidence&SE_SO)append(b,W("SO 建议    %ls    %.1f%%  ·  %ls\r\n","SO proposal    %ls    %.1f%%  ·  %ls\r\n"),
        sem_role_name(r->proposal,zh),r->score/10.0,r->evidence&SE_SO_PASS?W("通过阈值","Threshold passed"):W("低于阈值","Below threshold"));
    if(r->evidence&SE_LRM){
        append(b,W("LRM 建议    %ls    %.1f%%\r\n","LRM proposal    %ls    %.1f%%\r\n"),
             r->request?sem_request_name(r->request,zh):sem_role_name(r->lrm_role,zh),r->lrm_score/10.0);
        if(r->request&&r->request<4)append(b,W("补证结果    %ls\r\n","Evidence request    %ls\r\n"),
             r->requested==3?W("已增加结构证据","New signature"):r->requested==2?W("已有证据","Evidence on file"):
             r->requested==1?W("查无充分依据","No support found"):W("超出允许范围或预算","Outside scope or budget"));
    }
    append(b,W("\r\n产品自述和应用范围不能证明文件归属。模型分数只对应建议。结果不授予清理权限。"," \r\nProduct metadata and context cannot establish membership. Scores are for proposals only. No cleanup is authorized."));
    SetDlgItemTextW(h,212,b);
    SendDlgItemMessageW(h,212,EM_SETSEL,0,0);
}
static INT_PTR CALLBACK dialog_proc(HWND h,UINT msg,WPARAM wp,LPARAM lp)
{
    Detail *d=(Detail *)GetWindowLongPtrW(h,DWLP_USER);
    if(msg==WM_INITDIALOG){d=(Detail *)lp;SetWindowLongPtrW(h,DWLP_USER,(LONG_PTR)d);}
    if(!d)return FALSE;
    App *a=d->a;SmFilter *filter=d->filter;
    if(msg==WM_CTLCOLORSTATIC||msg==WM_CTLCOLORDLG||msg==WM_CTLCOLOREDIT||msg==WM_CTLCOLORLISTBOX){
        HDC dc=(HDC)wp;COLORREF bg=msg==WM_CTLCOLOREDIT||msg==WM_CTLCOLORLISTBOX?a->theme.raised:a->theme.surface;
        SetTextColor(dc,a->theme.ink);SetBkColor(dc,bg);SetDCBrushColor(dc,bg);return (INT_PTR)GetStockObject(DC_BRUSH);
    }
    if(msg==WM_INITDIALOG){
        gui_dialog(a,h);if(!filter){fill(h,d);return TRUE;}
        SetWindowTextW(h,W("筛选语义结果","Find in results"));
        SetDlgItemTextW(h,201,W("文件名、路径、格式、软件或目录提示","File, path, format, product or layout"));
        SendDlgItemMessageW(h,202,EM_SETLIMITTEXT,179,0);SetDlgItemTextW(h,202,filter->term);
        SetDlgItemTextW(h,203,W("已核实的基本用途","Verified purpose"));
        SendDlgItemMessageW(h,204,CB_ADDSTRING,0,(LPARAM)W("不限","Any purpose"));
        for(int k=0;k<SU_COUNT;k++)
            SendDlgItemMessageW(h,204,CB_ADDSTRING,0,(LPARAM)sm_bucket(&a->sem->display.result,SM_USES,(unsigned)k,*W("中","en")==L'中'));
        SendDlgItemMessageW(h,204,CB_SETCURSEL,filter->role+1,0);
        SetDlgItemTextW(h,205,W("重置","Reset"));SetDlgItemTextW(h,IDOK,W("应用","Apply"));
        SetDlgItemTextW(h,IDCANCEL,tr(a,T_cancel));return TRUE;
    }
    if(msg==WM_COMMAND){
        int id=LOWORD(wp);
        if(filter&&id==205){SetDlgItemTextW(h,202,L"");SendDlgItemMessageW(h,204,CB_SETCURSEL,0,0);return TRUE;}
        if(id==IDOK&&filter){
            int i=(int)SendDlgItemMessageW(h,204,CB_GETCURSEL,0,0);
            filter->role=i>0&&i<=SU_COUNT?i-1:-1;
            GetDlgItemTextW(h,202,filter->term,180);
            if(filter->role>=0)filter->filter=SM_ALL;
        }
        if(id==IDOK||id==IDCANCEL){EndDialog(h,id);return TRUE;}
    }
    return FALSE;
}
static bool open_detail(Detail *d,int resource)
{
    App *a=d->a;
    a->browser->modal=true;
    INT_PTR choice=DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(resource),a->hwnd,dialog_proc,(LPARAM)d);
    a->browser->modal=false;if(choice<0){a->sem->error=GetLastError();gui_redraw(a);}
    return choice==IDOK;
}
bool sm_find(App *a,SmFilter *draft){Detail d={a,draft,0};return open_detail(&d,5110);}
void sm_details(App *a,uint32_t index)
{
    if(index>=a->sem->display.result.count)return;
    Detail d={a,NULL,index};open_detail(&d,5111);
}
