#include "private.h"
#define Z(a,b) (zh?L##a:L##b)
typedef struct { const wchar_t *zh,*en; } Bilingual;
const wchar_t *sem_type_name(unsigned k,bool zh)
{
    static const Bilingual labels[]={
        {L"未知",L"Unknown"},
        {L"媒体",L"Media"},
        {L"视频",L"Video"},
        {L"图片",L"Image"},
        {L"音频",L"Audio"},
        {L"文本",L"Text"},
        {L"文档",L"Document"},
        {L"表格",L"Spreadsheet"},
        {L"演示文稿",L"Presentation"},
        {L"PDF 文档",L"PDF"},
        {L"电子书",L"E-book"},
        {L"压缩包",L"Archive"},
        {L"字体",L"Font"},
        {L"工程文件",L"Project"},
        {L"应用程序",L"Program"},
        {L"程序模块",L"Library"},
        {L"安装包",L"Installer"},
        {L"驱动映像",L"Driver"},
        {L"配置文件",L"Configuration"},
        {L"缓存",L"Cache"},
        {L"日志与诊断",L"Logs & diagnostics"},
        {L"数据库",L"Database"},
        {L"源代码",L"Source"},
        {L"编译产物",L"Build output"},
        {L"资源文件",L"Resource"},
        {L"模型与张量",L"Models & tensors"},
        {L"磁盘映像",L"Disk image"},
        {L"备份文件",L"Backup"},
        {L"存档",L"Save"},
        {L"快捷方式",L"Shortcut"},
        {L"系统组件",L"System component"},
        {L"数据文件",L"Data file"},
        {L"清单与索引",L"Manifest or index"},
    };
    _Static_assert(SEM_CAP(labels)==STY_COUNT,"Label table");
    if(k>=STY_COUNT)k=0;
    return zh?labels[k].zh:labels[k].en;
}
const wchar_t *sem_use_name(unsigned k,bool zh)
{
    static const Bilingual labels[]={
        {L"未知",L"Unknown"},
        {L"媒体文件",L"Media file"},
        {L"视频文件",L"Video"},
        {L"图片文件",L"Picture"},
        {L"音频文件",L"Audio"},
        {L"文档",L"Document"},
        {L"电子表格",L"Spreadsheet"},
        {L"演示文稿",L"Presentation"},
        {L"电子书",L"E-book"},
        {L"压缩与分发包",L"Archive or package"},
        {L"显示字体",L"Font"},
        {L"工程与创作素材",L"Creative project"},
        {L"可执行程序",L"Executable"},
        {L"程序组件",L"Program component"},
        {L"安装程序",L"Installer"},
        {L"系统驱动",L"Device driver"},
        {L"配置文件",L"Configuration"},
        {L"缓存文件",L"Cache"},
        {L"日志与诊断记录",L"Log or diagnostics"},
        {L"数据库文件",L"Database"},
        {L"开发源文件",L"Development source"},
        {L"编译与调试文件",L"Build or debug file"},
        {L"资源文件",L"Resource"},
        {L"模型与张量数据",L"Model and tensor data"},
        {L"虚拟磁盘",L"Virtual disk"},
        {L"光盘或磁盘映像",L"Disk image"},
        {L"备份文件",L"Backup"},
        {L"存档文件",L"Save data"},
        {L"快捷方式",L"Shortcut"},
        {L"Windows 系统组件",L"Windows component"},
        {L"清单与索引",L"Manifest or index"},
        {L"游戏目录数据",L"Game directory data"},
        {L"软件目录数据",L"Application data"},
        {L"模组文件",L"Mod file"},
        {L"附加内容目录数据",L"Add-on folder data"},
        {L"虚拟机配置",L"Virtual machine settings"},
        {L"个人应用数据",L"User application data"},
        {L"插件文件",L"Extension"},
        {L"运行库",L"Runtime library"},
        {L"图像与纹理",L"Texture or image"},
        {L"序列化数据",L"Serialized data"},
    };
    _Static_assert(SEM_CAP(labels)==SU_COUNT,"Label table");
    if(k>=SU_COUNT)k=0;
    return zh?labels[k].zh:labels[k].en;
}
const wchar_t *sem_basis_name(unsigned k,bool zh)
{
    static const Bilingual labels[]={
        {L"暂无可靠证据",L"No reliable evidence"},
        {L"仅按扩展名",L"Suffix only"},
        {L"文件签名与结构",L"File structure"},
        {L"容器和轨道声明",L"Media tracks"},
        {L"对应索引和文件边界",L"Companion and bounds"},
        {L"分发清单",L"Distribution record"},
        {L"安装登记与位置",L"Registered location"},
        {L"Steam 清单和安装目录",L"Steam manifest and folder"},
        {L"Epic 清单和启动项目",L"Epic record and launcher"},
        {L"Xbox 配置和程序映像",L"Xbox config and executable"},
        {L"同级程序与目录结构",L"Application layout"},
        {L"Windows 登记的实际目录",L"Known folder"},
        {L"Windows 版本资源自述",L"Windows version metadata"},
        {L"目录与名称",L"Folder and name"},
        {L"目录与单项证据一致",L"Corroborated context"},
        {L"轻量模型建议经校验",L"Verified model proposal"},
        {L"深度模型建议经校验",L"Verified deep proposal"},
        {L"安装程序结构或说明",L"Installer structure or description"},
        {L"开发工具链与文件头",L"Toolchain and header"},
        {L"分析时发生变化",L"Changed during analysis"},
        {L"证据不一致",L"Conflicting evidence"},
        {L"达到检查限额",L"Check limit reached"},
        {L"当前无法核对",L"Could not verify"},
        {L"异常或未支持的变体",L"Unrecognised variant"},
        {L"文件属性",L"Attributes"},
        {L"受限的源码结构特征",L"Bounded source signature"},
        {L"安装清单与附加内容子目录",L"Installed add-on directory"},
        {L"已安装版本、公开路径与容量区间",L"Installed revision, published path and size range"},
        {L"包清单和两处文件身份一致",L"Wheel manifest and both file identities agree"},
        {L"资源索引多处引用，未核实全部区段",L"Multiple resource references, not all ranges verified"},
        {L"缓存索引、区段边界与配套文件长度",L"Cache index, page bounds and companion size"},
        {L"清单逐行核对与实体匹配",L"Validated staging manifest and physical matches"},
        {L"描述文件与同目录资源组合",L"Descriptor and companion resource set"},
        {L"材质库目录、源码结构及配套文件",L"Material library, source structure and peers"},
        {L"RECORD 路径、长度与 SHA-256",L"RECORD path, size and SHA-256"},
        {L"同名数据目录、程序与 Unity 运行库",L"Executable, matching data folder and Unity runtime"},
        {L"有效设置结构与配套目录",L"Configuration structure and context"},
        {L"产品标识与程序版本信息",L"Product identity and PE metadata"},
        {L"本机清单与公开标识相符",L"Installation and public identifier"},
        {L"受验证的文件集合与组件结构",L"Verified file set and component structure"},
        {L"目录入口和插件描述",L"Plug-in layout and descriptor"},
        {L"资源分包、索引及配套目录",L"Package, index and content layout"},
        {L"文档结构与编码",L"Document structure and encoding"},
    };
    _Static_assert(SEM_CAP(labels)==SB_COUNT,"Label table");
    if(k>=SB_COUNT)k=0;
    return zh?labels[k].zh:labels[k].en;
}
const wchar_t *sem_group_name(unsigned k,bool zh)
{
    static const Bilingual labels[]={
        {L"未确定归属",L"Unknown"},
        {L"应用程序",L"Apps"},
        {L"游戏",L"Games"},
        {L"用户文件",L"User files"},
        {L"Windows 系统目录",L"Windows folder"},
        {L"应用数据",L"Application data"},
        {L"平台内容",L"Platform content"},
    };
    _Static_assert(SEM_CAP(labels)==SG_COUNT,"Label table");
    if(k>=SG_COUNT)k=0;
    return zh?labels[k].zh:labels[k].en;
}

const wchar_t *sem_platform_name(unsigned k)
{
    static const wchar_t *v[]={L"",L"Steam",L"Epic Games",L"Xbox",L"Rockstar Games",L"GOG",L""};
    return k<SEM_CAP(v)?v[k]:L"";
}
const wchar_t *sem_level_name(unsigned k,bool zh)
{
    static const Bilingual v[]={{L"文件类型",L"Type"},{L"具体格式",L"Format"},
        {L"所在范围",L"Location"},{L"基本用途",L"Basic use"},{L"具体用途",L"Detailed role"}};
    if(k>=SL_COUNT)return L"";
    return zh?v[k].zh:v[k].en;
}
const wchar_t *sem_strength(SemFact f,bool zh)
{
    if(sem_conflict(f))return Z("有冲突","Conflict");
    switch(sem_trust(f)){
    case ST_CHECKED:return Z("已核对","Checked");
    case ST_LIKELY:return Z("推断","Inferred");
    case ST_HINT:return Z("仅提示","Hint");
    default:return Z("待确认","Unknown");
    }
}
const wchar_t *sem_scope_title(const DsvmSemantic *s,uint32_t id)
{
    if(!id||id>s->product_count)return L"";
    const SemProduct *p=s->products+id-1;
    return *p->title&&!p->ambiguous?p->title:p->label;
}
const wchar_t *sem_format_friendly(unsigned fmt,bool zh)
{
    if(fmt==SF_MP4)return Z("MP4 等媒体使用的容器格式","ISO base media container");
    if(fmt==SF_PE)return Z("Windows 可执行文件格式","Windows executable format");
    if(fmt==SF_CFB)return Z("复合文档容器","Compound file");
    if(fmt==SF_VMDK)return Z("VMware 虚拟磁盘","VMware virtual disk");
    if(fmt==SF_UASSET)return Z("虚幻引擎资源包","Unreal Engine asset package");
    if(fmt==SF_CACHE_INDEX)return Z("流式资源缓存索引","Streaming cache index");
    if(fmt==SF_HTML)return Z("HTML 网页文档","HTML document");
    if(fmt==SF_CHROME_PACK)return Z("Chromium 界面资源包","Chromium resource pack");
    if(fmt==SF_ASAR)return Z("ASAR 资源归档","ASAR archive");
    if(fmt==SF_ICU)return Z("ICU 国际化资源","ICU locale resources");
    if(fmt==SF_MO)return Z("程序翻译文件（GNU MO）","GNU MO translation catalog");
    if(fmt==SF_FSB)return Z("音效资源库（FMOD FSB5）","FMOD FSB5 audio bank");
    if(fmt==SF_FASTFILE)return Z("游戏资源包（IW FastFile）","IW FastFile package");
    if(fmt==SF_KAPI)return Z("游戏资源包格式（KAPI）","KAPI game package");
    if(fmt==SF_GIF)return Z("GIF 图片","GIF image");
    return fmt?sem_format_name(fmt):Z("未知格式","Unknown format");
}
const wchar_t *sem_detail_name(unsigned k,bool zh)
{
    static const Bilingual labels[]={
        {L"具体用途尚不明确",L"Detail not determined"},
        {L"对应源文件的 Python 字节码缓存",L"Python bytecode cache paired with source"},
        {L"可核对的 Python 模块源文件",L"Corroborated Python module"},
        {L"托管程序的依赖清单",L"Managed application dependency manifest"},
        {L"托管程序的运行时配置",L"Managed runtime settings"},
        {L"清单登记的程序组件",L"Manifest-listed program component"},
        {L"已核对的模型权重",L"Verified model weights"},
        {L"索引列出的模型分片",L"Model shard listed in an index"},
        {L"虚幻引擎资源索引",L"Unreal Engine container index"},
        {L"虚幻引擎索引对应的数据文件",L"Indexed Unreal Engine container data"},
        {L"Source 资源分包",L"Source resource package member"},
        {L"Unity 序列化资源的配套数据",L"Companion data for a Unity object"},
        {L"虚幻引擎保存的游戏状态",L"Unreal Engine save data"},
        {L"崩溃诊断转储",L"Minidump diagnostics"},
        {L"应用资源目录内的素材",L"Corroborated application asset"},
        {L"应用依赖清单对应的运行组件",L"Runtime component listed by the application"},
        {L"音频事件资源",L"Audio event bank"},
        {L"模型目录的设置文件",L"Settings paired with a model"},
        {L"与资源包配套的索引",L"Index paired with a resource package"},
        {L"流式资源缓存的区段索引",L"Page index of streamed resources"},
        {L"区段索引引用的缓存数据",L"Cache data referenced by a page index"},
        {L"应用的安装文件清单",L"Staged file inventory"},
        {L"虚幻引擎资源清单",L"Unreal Engine asset inventory"},
        {L"调试文件清单",L"Debug file inventory"},
        {L"引擎运行组件",L"Engine runtime"},
        {L"引擎插件组件",L"Engine plug-in component"},
        {L"随附的第三方组件",L"Bundled third-party component"},
        {L"随附的调试文件",L"Staged debug file"},
        {L"引擎设置",L"Engine settings"},
        {L"材质库着色器源码",L"Material library shader source"},
        {L"材质定义与节点库",L"Material definitions and node library"},
        {L"模组描述文件",L"Mod descriptor"},
        {L"模组资源索引",L"Mod resource index"},
        {L"模组资源包",L"Mod resource package"},
        {L"模组资源数据",L"Mod resource data"},
        {L"模组文件清单",L"Mod file inventory"},
        {L"模组配置",L"Mod settings"},
        {L"插件描述文件",L"Plug-in descriptor"},
        {L"Unity 运行组件",L"Unity runtime"},
        {L"Unity 程序数据",L"Unity player data"},
        {L"Python 发行包成员",L"Python distribution member"},
        {L"程序插件",L"Application plug-in"},
        {L"应用设置",L"Application settings"},
        {L"应用的配套文件",L"Bundled application component"},
        {L"程序缓存数据",L"Application cache data"},
        {L"程序构建清单",L"Application build record"},
        {L"随附的资源文件",L"Bundled resource"},
        {L"用户项目配置",L"User project settings"},
        {L"文本文档",L"Text document"},
        {L"字幕文件",L"Subtitle track"},
        {L"程序附带的说明文档",L"Bundled documentation"},
        {L"模组图标资源",L"Mod icon asset"},
        {L"模组资源列表",L"Mod resource inventory"},
        {L"应用数据清单",L"Application data manifest"},
        {L"ONNX 计算图",L"ONNX computation graph"},
        {L"PyTorch 序列化存储",L"PyTorch serialized storage"},
        {L"Source 2 编译资源",L"Compiled Source 2 resource"},
        {L"VPK 资源索引",L"VPK resource index"},
        {L"VPK 资源分块",L"VPK resource segment"},
        {L"Bink 视频",L"Bink video"},
        {L"Godot 资源包",L"Godot resource pack"},
        {L"C 系列语言声明头文件",L"C family declaration header"},
        {L"JavaScript 脚本源码",L"JavaScript source script"},
        {L"模型权重分片索引",L"Model weight shard index"},
    };
    _Static_assert(SEM_CAP(labels)==SDETAIL_COUNT,"Detail labels");
    if(k>=SDETAIL_COUNT)k=0;
    return zh?labels[k].zh:labels[k].en;
}
const wchar_t *sem_fact_name(const DsvmSemantic *s,const SemFile *r,unsigned k,bool zh)
{
    const unsigned n=k<SL_COUNT?r->facts[k].value:0;
    if(!n)return Z("尚未确定","Not determined");
    switch(k){
    case SL_TYPE:return sem_type_name(n,zh);
    case SL_FORMAT:return sem_format_friendly(n,zh);
    case SL_SCOPE:return r->scope?sem_scope_title(s,r->scope):sem_group_name(n,zh);
    case SL_USE:return sem_use_name(n,zh);
    case SL_DETAIL:return sem_detail_name(n,zh);
    default:return L"";
    }
}
static const wchar_t *short_use(const SemFile *r,bool zh)
{
    unsigned v=r->facts[SL_USE].value;
    if(v==SU_CACHE&&r->facts[SL_USE].basis==SB_STREAM_CACHE)
        return r->format==SF_CACHE_INDEX?Z("资源缓存索引","resource cache index"):Z("资源缓存文件","resource cache file");
    if(v==SU_CODE&&(r->extra&SX_TYPED))return Z("程序脚本","application script");
    if(v==SU_CACHE&&r->facts[SL_USE].basis==SB_UV)return Z("与 Python 环境共享的 uv 包缓存","uv package cache shared with Python");
    if(v==SU_GAME_DATA||v==SU_APP_DATA)return Z("数据文件","data file");
    if(r->distribution==1&&v==SU_DLC)return Z("附加内容数据文件","add-on data");
    if(v==SU_DLC)return Z("附加内容目录中的数据文件","data in the add-on folder");
    if(v==SU_RUNTIME&&(r->evidence&SE_VENDOR))return Z("第三方运行库","third-party runtime");
    if(v==SU_COMPONENT&&(r->evidence&SE_VENDOR))return Z("依赖目录中的程序组件","component in a dependency folder");
    if(v==SU_SETTINGS||v==SU_CACHE||v==SU_DIAGNOSTICS)return sem_use_name(v,zh);
    if(v==SU_ASSET&&r->facts[SL_USE].basis==SB_RESOURCE_RANGE)return Z("资源文件（索引引用）","referenced resource");
    if(v==SU_ASSET&&r->facts[SL_SCOPE].value==SG_GAME)return Z("游戏资源文件","game resource");
    return v?sem_use_name(v,zh):Z("文件","file");
}
void sem_description(const DsvmSemantic *s,const SemFile *r,bool zh,wchar_t *out,size_t cap)
{
    if(!cap)return;
    out[0]=0;
    if(b3_description(s,r,zh,out,cap))return;
    SemFact scope=r->facts[SL_SCOPE],use=r->facts[SL_USE],ty=r->facts[SL_TYPE];
    SemFact show=use.value?use:ty;
    const wchar_t *note=sem_trust(show)==ST_LIKELY?Z("（推断）"," (inferred)"):
        sem_trust(show)==ST_HINT?Z("（仅按后缀）"," (suffix only)"):L"";
    const wchar_t *what=short_use(r,zh);
    if(!use.value&&ty.value)what=sem_type_name(ty.value,zh);
    const wchar_t *loc=sem_scope_title(s,r->scope);
    const wchar_t *app=sem_product_name(s,r->product);
    int n;
    if(sem_conflict(use)&&sem_known(ty)&&ty.value==STY_IMAGE&&sem_known(r->facts[SL_FORMAT])){
        n=swprintf(out,cap,Z("%ls 图片 · 后缀冲突，用途未定","%ls image · suffix conflict, purpose withheld"),sem_format_friendly(r->format,zh));
    }else if(sem_conflict(ty)||sem_conflict(use)){
        n=swprintf(out,cap,Z("格式待核对 · %ls", "Check format · %ls"),r->format?sem_format_friendly(r->format,zh):Z("用途未定","Purpose unknown"));
    }else if(use.value==SU_INSTALL&&*app){
        n=swprintf(out,cap,Z("%ls%ls · %ls","%ls%ls · %ls"),what,note,app);
    }else if(scope.value&&*loc&&!sem_conflict(scope)){
        const wchar_t *maybe=sem_known(scope)?L"":Z("可能位于 ","Possible location · ");
        if(scope.value==SG_GAME){
            if(use.value==SU_GAME_DATA&&r->distribution==2&&sem_known(use)&&sem_known(scope))
                n=swprintf(out,cap,Z("《%ls》的游戏文件（版本清单匹配）","Game file in %ls (matches release listing)"),loc);
            else if(!use.value&&!ty.value)n=swprintf(out,cap,Z("%ls《%ls》游戏目录中的文件","%lsFile in the %ls game folder"),maybe,loc);
            else if((r->facts[SL_DETAIL].value==SDETAIL_UE||r->facts[SL_DETAIL].value==SDETAIL_UCAS||
                      r->facts[SL_DETAIL].value==SDETAIL_VPK||r->facts[SL_DETAIL].value==SDETAIL_STREAM)&&
                     !(r->evidence&SE_VENDOR)&&sem_known(scope)&&sem_known(r->owner_fact))
                n=swprintf(out,cap,Z("《%ls》的游戏资源文件","Game resource for %ls"),loc);
            else n=swprintf(out,cap,Z("%ls《%ls》游戏目录中的%ls%ls","%ls%ls game folder · %ls%ls"),maybe,loc,what,note);
        }else if(scope.value==SG_USER){
            n=swprintf(out,cap,Z("%ls 的%ls%ls","%ls · %ls%ls"),loc,what,note);
        }else if(scope.value==SG_APPDATA){
            n=swprintf(out,cap,Z("%ls 的应用数据目录中的%ls%ls","%ls · App data · %ls%ls"),loc,what,note);
        }else if(scope.value==SG_WINDOWS){
            if(use.value==SU_SYSTEM)n=swprintf(out,cap,L"%ls%ls",what,note);
            else n=swprintf(out,cap,Z("Windows 目录中的%ls%ls","Windows folder · %ls%ls"),what,note);
        }else if(use.value==SU_DLC){
            n=swprintf(out,cap,Z("%ls%ls %ls%ls","%ls%ls · %ls%ls"),maybe,loc,what,note);
        }else{
            n=swprintf(out,cap,Z("%ls%ls 目录中的%ls%ls","%ls%ls folder · %ls%ls"),maybe,loc,what,note);
        }
    }else if(use.value||ty.value){
        n=swprintf(out,cap,L"%ls%ls",what,note);
    }else if(r->member){
        n=swprintf(out,cap,Z("%ls 声明的文件","Declared member of %ls"),sem_product_name(s,r->member));
    }else n=swprintf(out,cap,L"%ls",Z("未知文件","Unknown file"));
    if(n<0){out[cap-1]=0;if(cap>1&&out[cap-2]>=0xd800&&out[cap-2]<=0xdbff)out[cap-2]=0;}
}
