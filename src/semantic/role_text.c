#include "private.h"
#define T(a,b) (zh?L##a:L##b)
const wchar_t *sem_relation_name(const DsvmSemantic *o,SemFact f,bool zh)
{
    if(sem_conflict(f))return T("证据冲突","Conflicting evidence");
    if(!f.value||f.value>o->product_count)return T("尚未确认","Unconfirmed");
    return sem_scope_title(o,f.value);
}
const wchar_t *sem_store_kind(unsigned k,bool zh)
{
    switch(k){
    case SPK_GAME:return T("游戏","Game");
    case SPK_APP:return T("应用程序","Application");
    case SPK_TOOL:return T("工具","Tool");
    case SPK_DEMO:return T("试玩或测试版","Demo or playtest");
    case SPK_DLC:return T("可下载附加内容","Downloadable content");
    case SPK_SHARED:return T("共享依赖","Shared dependency");
    case SPK_LAUNCHER:return T("启动器","Launcher");
    case SPK_ADDON:return T("附加项目","Supplementary item");
    case SPK_BUNDLE:return T("组合包","Bundle");
    case SPK_EXPANSION:return T("扩展包","Expansion");
    default:return L"";
    }
}
const wchar_t *sem_directory_hint(unsigned k,bool zh)
{
    switch(k){
    case 1:return T("引擎或运行库目录词","Engine or runtime term");
    case 2:return T("游戏平台或模组目录词","Game platform or mod term");
    case 3:return T("素材或资源目录词","Media or asset term");
    case 4:return T("开发项目目录词","Development project term");
    case 5:return T("个人分类、设置或数据目录词","Personal, settings or data term");
    case 6:return T("机器学习目录词","Machine learning term");
    case 7:return T("专业工具或工程目录词","Professional tool or engineering term");
    default:return L"";
    }
}
const wchar_t *sem_suffix_hint(unsigned tag,bool zh)
{
    switch(tag){
    case 1:return T("后缀提示为程序源码，仍需语法证据","Suffix suggests source code. Syntax unverified");
    case 2:return T("后缀提示为数据文件，仍需结构证据","Possible data file. Structure unverified");
    case 3:return T("后缀提示为标记语言，仍需结构证据","Possible markup. Structure unverified");
    case 4:return T("后缀提示为文本，仍需编码证据","Possible text. Encoding unverified");
    case 5:return T("可能是模型相关数据，尚未验证结构","Possible model artifact. Structure unverified");
    case 6:return T("可能是引擎资源，还缺资源头或配套索引","Possible engine asset. Need a header or index");
    case 7:return T("可能是图形项目或素材，还缺结构证据","Possible graphics asset. Structure unverified");
    case 8:return T("可能是开发工具文件，还缺清单或结构证据","Possible tool file. Need a manifest or structure");
    case 9:return T("公开词表有后缀记录，尚未验证内部格式","Listed suffix. Internal format unverified");
    case 10:return T("该后缀有多种含义，还缺格式或配套证据","Ambiguous suffix. Need a header or companion");
    default:return L"";
    }
}
const wchar_t *sem_catalog_note(const DsvmSemantic *s,const SemFile *r,bool zh)
{
    if(!s||!r||!r->scope||r->scope>s->product_count)return L"";
    const SemProduct *p=s->products+r->scope-1;
    if(p->catalog==SCAT_MISMATCH)
        return T("公开名称或类别与本机清单不同。归属只看本机证据。","Catalog name or type differs. Membership uses local evidence only.");
    if(p->catalog==SCAT_AMBIGUOUS)
        return T("公开目录中有多个候选，未选用。","Multiple catalog entries. None selected.");
    return L"";
}
const wchar_t *sem_engine_note(const SemFile *r,bool zh)
{
    if(r->checks&SV_ENGINE_REVIEW)return T("公开引擎记录与本机布局不同，需核对游戏版本","Public engine and local layout differ. Check the installed edition");
    if(r->checks&SV_ENGINE_MATCH)return T("公开引擎家族与本机布局相符","Public engine family agrees with local layout");
    return L"";
}
const wchar_t *sem_special(const SemFile *r,bool zh)
{
    if(r->artifact==SDETAIL_SHARD_MAP)return T("索引中的每个张量名称均与所列分片的头部记录对应","Index keys agree with every declared shard header");
    if(r->checks&SV_STAGED_CONFLICT)return T("多份清单的文件分组发生冲突","Conflicting staging groups");
    if((r->checks&SV_MOD)&&!r->artifact)return T("位于已核对的模组目录，尚不能证明是模组成员","In a mod directory. Individual membership is unverified");
    if(r->checks&SV_MOD)return T("模组与描述文件相符，不能据此认定为游戏本体","Mod descriptor and archive context, separate from the base game");
    if(r->checks&SV_MATERIAL)return T("第三方材质库，已核对清单、目录和源码结构","Third-party material library with staging, layout and syntax evidence");
    if(r->checks&SV_SOURCE)return T("引擎运行库、游戏配置和 VPK 结构相互印证","Engine runtime, game configuration and VPK structure agree");
    if(r->checks&SV_CONFIRMED_ROOT)return T("程序版本信息与独立引擎布局相符","Executable metadata corroborated by the engine layout");
    if(r->checks&SV_MODEL_LAYOUT)return T("只核对计算图或归档结构，未加载模型，内容和用途需另证","Graph or archive layout only. No model loaded. Contents and task unverified");
    if(r->checks&SV_PACK_PAIR)return T("资源包结构与同名程序相符，未加载资源或运行程序","Pack structure and a versioned sibling executable checked. Neither was run");
    if(r->checks&SV_COMPILED)return T("资源头版本和区块范围均匹配，未解包资源","Resource header and block bounds checked without unpacking");
    if(r->checks&SV_LIST)return T("清单已逐行验证，虚拟条目不计入实体文件","Validated stage list. Virtual entries do not count as physical files");
    if(r->checks&SV_DEBUG)return T("调试文件清单中有对应实体","Listed in the debug inventory");
    if((r->checks&(SV_THIRD|SV_DECLARED))==(SV_THIRD|SV_DECLARED))return T("随产品安装的第三方文件，来源与安装产品分开记录","Bundled third-party file. Origin and installation are separate");
    if(r->checks&SV_DECLARED)return T("安装目录和清单相对路径均匹配","Installation and relative manifest path agree");
    if(r->checks&SV_HASH)return T("Python 安装记录中的大小及 SHA-256 一致","Python RECORD size and SHA-256 agree");
    if(r->checks&SV_UNITY)return T("程序、同名数据目录与 Unity 运行库相符","Executable, data folder and Unity runtime agree");
    if(r->checks&SV_APP_HINT)return T("公开的程序名与开发者信息相符，仅作参考","Public name and developer agree. Hint only");
    if(r->checks&SV_WINGET)return T("公开软件身份与安装登记交叉核对","Registration cross-checked against public metadata");
    if(r->checks&SV_STEAM)return T("已核对本地安装清单、位置及公开 Steam ID","Local installation manifest, location and public Steam ID agree");
    return L"";
}
const wchar_t *sem_need(const SemFile *r,bool zh)
{
    if(r->evidence&SE_CHANGED)return T("文件在分析时发生变化，需重新核对","File changed during analysis. Rescan to verify");
    if(r->evidence&SE_OPAQUE)return T("内容受保护或结构暂不支持，已停止检查","Protected content or unsupported structure. Inspection stopped");
    if(r->evidence&SE_WEAK_ID)return T("无法安全确认唯一文件身份","A safe, unique file identity is unavailable");
    if(r->evidence&SE_DENIED)return T("当前权限或文件占用限制了结构检查","Access or sharing prevented a structure check");
    if(r->checks&SV_ARCHIVE_ONLY)return T("仅核对到 ZIP 外层结构，尚缺一致的序列化清单和存储区证据","Only the outer ZIP is verified. Missing consistent serialization and storage records");
    if(r->evidence&SE_LIMIT)return T("已达检查限额，可对本项深度复核","Budget reached. Deep review is available for this item");
    if((r->evidence&SE_CLASH)&&sem_known(r->facts[SL_FORMAT])&&r->facts[SL_TYPE].value==STY_IMAGE)
        return T("图片结构已核实，但与后缀冲突。需独立证据确认用途","Image structure conflicts with the suffix. Additional evidence is required for purpose");
    if(r->evidence&SE_CLASH||sem_conflict(r->facts[SL_FORMAT]))return T("文件内容与声明矛盾，保留无冲突的安装证据","Incompatible content and format claim. Unaffected location is retained");
    if(r->checks&SV_STAGED_CONFLICT||sem_conflict(r->owner_fact))return T("归属证据不一致，需独立清单或发布方佐证","Conflicting affiliation. Independent manifest or publisher evidence is needed");
    if(r->public_hint&&!sem_known(r->facts[SL_FORMAT]))return sem_suffix_hint(r->public_hint,zh);
    if(!sem_known(r->facts[SL_USE])){
        if(sem_known(r->owner_fact))return T("已核对归属，还缺功能说明或配套结构","Affiliation verified. A role declaration or companion structure is missing");
        if(sem_known(r->facts[SL_SCOPE]))return T("目录位置已知，还缺文件结构、配套项或安装清单","Location known. Need a structural match, companion or file listing");
        if(sem_known(r->facts[SL_FORMAT]))return T("已知格式，还缺实际使用场景","Format known. Usage evidence is missing");
        return T("尚缺有效文件头、配套文件或可信清单","Missing a verifiable header, companion or trusted inventory");
    }
    if((r->checks&SV_MOD)&&r->artifact&&!sem_known(r->module_fact))return T("缺少可核实的模组名称","No verified mod title");
    if((r->kind==SG_GAME||r->kind==SG_APP)&&!sem_known(r->owner_fact))
        return T("安装位置不能单独证明文件归属","Installation location alone cannot establish membership");
    if(!sem_known(r->facts[SL_DETAIL]))return T("基本用途已知，暂无进一步功能说明","Basic use is known. No more specific function is verified");
    return T("现有证据已核对","Available evidence checked");
}
const wchar_t *sem_attribution_text(unsigned k,bool zh)
{
    switch(k){
    case SA_VERIFIED:return T("已核实归属","Verified membership");
    case SA_CANDIDATE:return T("候选归属","Possible membership");
    case SA_LOCATION:return T("仅知安装位置","Install location only");
    case SA_CONFLICT:return T("归属证据冲突","Conflicting membership");
    default:return T("归属未定","Unattributed");
    }
}
const wchar_t *sem_allocation_text(unsigned k,bool zh)
{
    switch(k){
    case SA_ALLOCATED:return T("已知实际占用","Known allocation");
    case SA_ALREADY_COUNTED:return T("硬链接，已在另一处计入","Hard link, counted at another path");
    default:return T("实际占用未知","Allocation unknown");
    }
}
static const wchar_t *folder(unsigned f,bool zh)
{
    switch(f){
    case SUF_VIDEOS:return T("当前用户视频目录","Current user's Videos folder");
    case SUF_DOCUMENTS:return T("当前用户文档目录","Current user's Documents folder");
    case SUF_PICTURES:return T("当前用户图片目录","Current user's Pictures folder");
    case SUF_MUSIC:return T("当前用户音乐目录","Current user's Music folder");
    case SUF_DESKTOP:return T("当前用户桌面","Current user's Desktop");
    case SUF_DOWNLOADS:return T("当前用户下载目录","Current user's Downloads folder");
    case SUF_SAVES:return T("当前用户存档目录","Current user's Saved Games folder");
    default:return T("当前用户目录","Current user's folder");
    }
}
bool b3_description(const DsvmSemantic *o,const SemFile *r,bool zh,wchar_t *out,size_t cap)
{
    SemFact use=r->facts[SL_USE],loc=r->facts[SL_SCOPE],detail=r->facts[SL_DETAIL];
    if(sem_conflict(use)||sem_conflict(r->facts[SL_TYPE]))return false;
    const wchar_t *where=sem_scope_title(o,r->scope),*owner=sem_relation_name(o,r->owner_fact,zh);
    const wchar_t *what=sem_known(detail)&&detail.value>=SDETAIL_NONUFS?sem_detail_name(detail.value,zh):
        sem_known(use)?sem_use_name(use.value,zh):sem_known(r->facts[SL_TYPE])?sem_type_name(r->facts[SL_TYPE].value,zh):T("用途未定的文件","File of unknown use");
    if(!sem_known(use)&&!sem_known(r->facts[SL_TYPE])&&sem_known(r->facts[SL_FORMAT])&&r->format)
        what=sem_format_friendly(r->format,zh);
    int n=-1;
    if(sem_known(loc)&&loc.value==SG_USER&&!(r->checks&SV_HASH)){
        if(!sem_known(use)&&!sem_known(r->facts[SL_TYPE])&&use.value)return false;
        n=swprintf(out,cap,T("%ls中的%ls","%ls · %ls"),folder(r->known_folder,zh),what);
    }else if((r->checks&SV_MOD)&&r->artifact&&sem_known(loc)){
        if(sem_known(r->module_fact))
            n=swprintf(out,cap,T("《%ls》模组「%ls」· %ls","%ls mod “%ls” · %ls"),where,sem_relation_name(o,r->module_fact,zh),what);
        else n=swprintf(out,cap,T("《%ls》的%ls","%ls · %ls"),where,what);
    }else if((r->checks&SV_MOD)&&sem_known(loc)){
        n=swprintf(out,cap,T("《%ls》模组目录中的%ls","%ls mod folder · %ls"),where,what);
    }else if(sem_known(r->owner_fact)&&r->owner_fact.basis==SB_RECORD_HASH){
        if(!sem_known(use))what=T("已核对的发行包文件","Verified distribution file");
        else what=sem_use_name(use.value,zh);
        n=swprintf(out,cap,T("Python 包 %ls · %ls","Python package %ls · %ls"),owner,what);
    }else if(sem_known(r->owner_fact)&&sem_known(loc)&&!r->distribution){
        if(loc.value==SG_GAME){
            if(r->checks&SV_MATERIAL)n=swprintf(out,cap,T("《%ls》随附的%ls","%ls · bundled %ls"),owner,what);
            else if(!sem_known(use))n=swprintf(out,cap,T("《%ls》的游戏文件 · 具体用途未定","%ls game file · specific use unknown"),owner);
            else if(use.value==SU_ASSET&&sem_known(detail)&&detail.value==SDETAIL_UCAS)
                n=swprintf(out,cap,T("《%ls》的游戏资源数据","Game resource data for %ls"),owner);
            else if(use.value==SU_ASSET&&sem_known(detail)&&(detail.value==SDETAIL_UE||detail.value==SDETAIL_VPK_DIR))
                n=swprintf(out,cap,T("《%ls》的游戏资源索引","Game resource index for %ls"),owner);
            else if(use.value==SU_ASSET&&sem_known(detail)&&detail.value==SDETAIL_BINK_VIDEO)
                n=swprintf(out,cap,T("《%ls》的游戏视频","Game video for %ls"),owner);
            else if(use.value==SU_ASSET&&!(r->checks&SV_UNITY))
                n=swprintf(out,cap,T("《%ls》的游戏资源文件","Game resource for %ls"),owner);
            else n=swprintf(out,cap,T("《%ls》的%ls","%ls · %ls"),owner,what);
        }else n=swprintf(out,cap,T("%ls 的%ls","%ls · %ls"),owner,what);
    }else if(sem_known(detail)&&detail.value>=SDETAIL_NONUFS){
        if(sem_known(loc)&&*where&&loc.value!=SG_APPDATA)n=swprintf(out,cap,T("%ls 目录中的%ls","%ls folder · %ls"),where,what);
        else n=swprintf(out,cap,L"%ls",what);
    }else if(!sem_known(loc)&&sem_known(r->owner_fact)&&*owner){
        n=swprintf(out,cap,T("%ls 的%ls","%ls · %ls"),owner,what);
    }else if(!use.value&&!r->facts[SL_TYPE].value&&sem_known(r->facts[SL_FORMAT])&&r->format){
        n=swprintf(out,cap,T("%ls 文件 · 尚未确定用途","%ls file · purpose not established"),sem_format_friendly(r->format,zh));
    }else if(!use.value&&!r->facts[SL_TYPE].value&&!r->member&&!loc.value){
        n=swprintf(out,cap,T("未知文件 · 缺少结构证据","Unknown file · missing structure evidence"));
    }else return false;
    if(n<0&&cap)out[cap-1]=0;
    return true;
}
