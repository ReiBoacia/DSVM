#include "private.h"
typedef struct {const wchar_t *en,*zh;} Name;
static const Name role_names[]={
    {L"Runtime",L"运行组件"},{L"Model weights",L"模型权重"},{L"Settings",L"参数设置"},
    {L"Save data",L"存档"},{L"Application assets",L"应用资源"},{L"Source code",L"源代码"},
    {L"Cache",L"缓存"},{L"Diagnostics",L"诊断记录"},{L"Virtual disk",L"虚拟磁盘"},
    {L"Package",L"归档包"},{L"Database",L"数据库"},{L"Media",L"影音图像"},{L"Document",L"文档"}
};
static const wchar_t *formats[]={
    L"—",L"PE",L"PNG",L"JPEG",L"GIF",L"BMP",L"DDS",L"PDF",L"ZIP",L"7-Zip",L"GZip",L"RAR",
    L"XZ",L"SQLite",L"FLAC",L"Ogg",L"WAVE",L"AVI",L"WebP",L"ISO BMFF",L"Python bytecode",L"GGUF",
    L"Safetensors",L"IoStore TOC",L"IoStore data",L"VPK",L"UnityFS",L"Bink",L"VMDK sparse",
    L"VHDX",L"Blender",L"Godot PCK",L"Unreal PAK",L"VPK data",L"Unity serialized file",L"Python source",
    L"PGZP MiniZip",L"FMOD FEV bank",L"XML",L"Windows minidump",L"Unreal GVAS",
    L".NET runtime settings",L"Word Open XML",L"Excel Open XML",L"PowerPoint Open XML",L"Unity stream",L".NET dependencies",
    L"ar library",L"MP3",L"AAC (ADTS)",L"Matroska",L"WebM",L"TIFF"
    ,L"ICO",L"TGA",L"OpenType / TrueType",L"WOFF",L"WOFF2",L"EPUB"
    ,L"OpenDocument Text",L"OpenDocument Spreadsheet",L"OpenDocument Presentation",L"Compound File",L"Windows Installer",L"Word Binary"
    ,L"Excel Binary",L"PowerPoint Binary",L"VHD",L"VDI",L"QCOW",L"RPF7"
    ,L"BHD5",L"DCX",L"COFF",L"PDB",L"WebAssembly",L"ELF"
    ,L"GLB",L"Photoshop",L"Windows Shell Link",L"ISO 9660",L"Microsoft Cabinet",L"Zstandard"
    ,L"AVIF",L"HEIF",L"EOT",L"TrueType Collection",L"TAR",L"BZip2"
    ,L"FLV",L"Ogg audio",L"Ogg video",L"MIDI",L"AIFF",L"ASF"
    ,L"SVG",L"RTF",L"KAPI v23",L"Unreal asset package",L"IW FastFile",L"Chromium DataPack",L"ICU CmnD",L"GNU MO",L"FMOD FSB5",L"HTML",L"KAPI v23 cache index"
    ,L"Unreal staging manifest",L"Unreal plugin descriptor",L"MaterialX",L"GLSL",L"OSL",L"Metal",L"MDL",
    L"INI",L"JSON",L"SubRip",L"UTF-8 text",L"ONNX",L"PyTorch ZIP",L"Source 2 compiled resource",
    L"C family header",L"JavaScript source",L"ASAR"
};
_Static_assert(sizeof(formats)/sizeof(*formats)==SF_COUNT,"Update all format names");
static const Name reasons[]={
    {L"Insufficient evidence",L"证据不足"},{L"Supported",L"证据通过"},
    {L"Conflicting evidence",L"证据冲突"},{L"Not readable",L"未能复核"},
    {L"Unknown format",L"格式未知"},{L"Outside taxonomy",L"分类体系外"},
    {L"Mixed context",L"混合目录"},{L"Budget reached",L"已达预算"},
    {L"Metadata only",L"仅有元数据"},{L"File changed",L"状态已变化"},
    {L"Ambiguous",L"具体用途尚不明确"}
};
static const Name stages[]={
    {L"Preparing",L"准备清单"},{L"Matching manifests",L"核对清单"},{L"Checking formats",L"校验格式"},
    {L"Building context",L"归纳目录"},{L"Scoring candidates",L"初步推理"},
    {L"Deep reasoning",L"深度推理"},{L"Checking evidence",L"核验证据"},{L"Complete",L"已完成"}
};
static const Name requests[]={{L"—",L"—"},{L"Check peers",L"需同级证据"},{L"Check membership",L"需安装清单"},
    {L"Check signature",L"需格式签名"},{L"Abstain",L"保留未知"}};
static const Name evidence[]={
    {L"Suffix",L"后缀"},{L"Structure",L"结构校验"},{L"Companion index",L"配套索引"},
    {L"Distribution record",L"安装记录"},{L"Steam context",L"Steam 范围"},{L"Product info",L"产品信息"},
    {L"Folder",L"父级目录"},{L"Peers",L"同级关联"},{L"Mixed",L"混合用途"},{L"Isolated",L"单独判定"},
    {L"Dependency",L"第三方组件"},{L"Conflict",L"冲突"},{L"Multiple links",L"多链接"},{L"Weak identity",L"身份不完整"},
    {L"Budget",L"预算限制"},{L"Changed",L"文件变化"},{L"SO",L"SO"},{L"LRM",L"LRM"},
    {L"Invalid structure",L"结构未通过"},{L"Read blocked",L"读取受限"},{L"Source pair",L"源码配对"},
    {L"Owner conflict",L"归属冲突"},{L"Local override",L"下级覆盖"},{L"DLL",L"动态库"},
    {L"Executable",L"可执行映像"},{L"Needs review",L"需复核"},{L"Validated",L"已核验"},{L"Unsupported variant",L"未支持变体"},
    {L"Sibling membership",L"同级成员"},{L"Structural metadata",L"专用结构"},{L"Verified subset",L"结构一致子组"},{L"SO threshold",L"SO 过阈"}
};
static const wchar_t *label(const Name *a,size_t n,unsigned i,bool zh)
{
    if(i>=n)return zh?L"未知":L"Unknown";
    return zh?a[i].zh:a[i].en;
}
const wchar_t *sem_role_name(unsigned k,bool z){return label(role_names,SEM_CAP(role_names),k,z);}
const wchar_t *sem_format_name(unsigned k){return k<SEM_CAP(formats)?formats[k]:L"—";}
const wchar_t *sem_reason_name(unsigned k,bool z){return label(reasons,SEM_CAP(reasons),k,z);}
const wchar_t *sem_stage_name(unsigned k,bool z){return label(stages,SEM_CAP(stages),k,z);}
const wchar_t *sem_request_name(unsigned k,bool z){return label(requests,SEM_CAP(requests),k,z);}
const wchar_t *sem_product_name(const DsvmSemantic *r,uint32_t id)
{
    return r&&id&&id<=r->product_count?r->products[id-1].label:L"";
}
void sem_evidence_text(uint32_t b,bool zh,wchar_t *out,size_t cap)
{
    if(!out||!cap)return;
    out[0]=0;size_t n=0;
    for(unsigned j=0;j<SEM_CAP(evidence);++j)if(b&(1u<<j)){
        const wchar_t *s=zh?evidence[j].zh:evidence[j].en;size_t k=wcslen(s);
        if(n+3+k>=cap)break;
        if(n){out[n++]=L' ';out[n++]=L'·';out[n++]=L' ';}
        memcpy(out+n,s,(k+1)*sizeof(*out));n+=k;
    }
    if(!n&&cap>=2){out[0]=L'—';out[1]=0;}
}

const wchar_t *sem_app_title(const DsvmSemantic *s,uint32_t id)
{
    return s&&id&&id<=s->product_count&&s->products[id-1].source==SE_STEAM?s->products[id-1].title:L"";
}
#define LOCAL(zh,en) (chinese?L##zh:L##en)
/* Evidence strength is qualitative and field-specific. A model score is
   never a probability for a format, owner, application or final role. */
const wchar_t *sem_field_basis(const SemFile *r,unsigned field,bool chinese)
{
    switch(field){
    case SEM_FORMAT_FIELD:
        if(r->format==SF_PYTHON)return LOCAL("有界源码特征","Source prefix");
        if(r->format==SF_UCAS||r->format==SF_VPK_DATA||r->format==SF_UNITY_STREAM)return LOCAL("配套索引与文件范围","Companion index and ranges");
        if(r->format==SF_ZIP&&(r->evidence&SE_REVIEW))return LOCAL("旧版本标记，已核对两组目录项","Legacy marker, two entries checked");
        if(r->format==SF_XML||r->format==SF_RUNTIME_CONFIG||r->format==SF_DEPENDENCIES)return LOCAL("结构与配套文件","Structure and companion");
        if(r->format)return LOCAL("文件结构","File structure");
        if(r->hint)return LOCAL("仅后缀提示","Suffix hint only");
        break;
    case SEM_OWNER_FIELD:
        if(r->evidence&SE_OWNER_CLASH)return LOCAL("归属声明冲突","Conflicting claims");
        if(r->dependency&&r->member)return LOCAL("依赖清单、原名及文件版本","Dependency record, original name and version");
        if(r->member)return LOCAL("安装记录声明","Declared in installation record");
        break;
    case SEM_ROLE_FIELD:
        if(r->purpose==SEM_UNKNOWN)break;
        switch(r->origin){
        case 1:return LOCAL("结构直接支持","Direct structure");
        case 2:return LOCAL("多项证据相符","Corroborated observations");
        case 3:return LOCAL("SO 建议经独立核验","Validated SO proposal");
        case 4:return LOCAL("LRM 建议经独立核验","Validated LRM proposal");
        default:break;
        }
        break;
    case SEM_SCOPE_FIELD:
        if(r->context&&(r->evidence&SE_STEAM))return LOCAL("平台清单与目录一致","Platform manifest and folder");
        break;
    default:break;
    }
    return LOCAL("未确认","Unverified");
}
const wchar_t *sem_component_name(const SemFile *r,const SemDir *d,bool chinese)
{
    switch(r->format){
    case SF_PE:
        if(r->managed)return LOCAL(".NET 程序集",".NET assembly");
        if(r->evidence&SE_BINARY_DLL)return LOCAL("动态库","Dynamic library");
        if(r->evidence&SE_BINARY_EXE)return LOCAL("程序映像","Executable image");
        break;
    case SF_GGUF:case SF_TENSOR:case SF_ONNX:return LOCAL("模型数据容器","Model data container");
    case SF_PYTHON:
        if(r->member)return LOCAL("分发包内源码","Source in a distribution");
        if(d->python_level)return LOCAL("Python 库目录中的源码","Source in a Python library tree");
        return LOCAL("源码模块","Source module");
    case SF_PYC:return LOCAL("Python 字节码模块","Python bytecode module");
    case SF_UTOC:return LOCAL("资源索引","Resource index");
    case SF_UCAS:case SF_VPK_DATA:case SF_UNITY_STREAM:return LOCAL("资源数据分区","Resource data part");
    case SF_PGZP:case SF_PAK:case SF_VPK:case SF_GODOT:case SF_UNITY:case SF_SERIALIZED:
        return LOCAL("引擎资源容器","Engine asset container");
    case SF_FEV:return LOCAL("互动音频库","Interactive audio bank");
    case SF_XML:if(r->peer)return LOCAL("配套音频元数据","Audio metadata companion");break;
    case SF_BINK:return LOCAL("视频流","Video stream");
    case SF_DEPENDENCIES:return LOCAL("运行依赖清单","Runtime dependency manifest");
    case SF_RUNTIME_CONFIG:return LOCAL("运行时设置","Runtime settings");
    case SF_MDMP:return LOCAL("调试转储","Diagnostic dump");
    case SF_GVAS:return LOCAL("存档容器","Save container");
    case SF_VMDK:case SF_VHDX:return LOCAL("磁盘映像","Disk image");
    case SF_WORD:case SF_EXCEL:case SF_SLIDES:return LOCAL("办公文档包","Office document package");
    default:break;
    }
    return L"";
}
const wchar_t *sem_role_guide(unsigned role,bool chinese)
{
    switch(role){
    case SEM_RUNTIME:return LOCAL("供程序加载或运行。大小可能包含代码和内嵌资源。","Code or resources intended for execution or loading.");
    case SEM_WEIGHTS:return LOCAL("保存模型数值参数。容量与张量数量和精度有关。","Holds model parameters. Size depends on tensor counts and precision.");
    case SEM_SETTINGS:return LOCAL("记录程序启动和运行所需的选项。","Options used to start or run a program.");
    case SEM_SAVES:return LOCAL("保存应用或游戏进度。只核对存档结构。","Stores application or game progress. Only its layout was checked.");
    case SEM_ASSETS:return LOCAL("应用可加载的素材或配套数据，可能包含多个资源。","Assets or companion data an application can load, possibly in a bundle.");
    case SEM_CODE:return LOCAL("供开发或解释器使用的源代码。分析时未执行。","Source for development or interpretation. It was never executed.");
    case SEM_CACHE:return LOCAL("便于后续复用的中间结果。能否重建仍需另行确认。","Intermediate data for reuse. Rebuildability is unverified.");
    case SEM_LOGS:return LOCAL("运行诊断记录，可能含敏感信息，请勿公开。","Runtime diagnostics may contain sensitive data. Keep them private.");
    case SEM_DISK:return LOCAL("作为虚拟磁盘使用的映像。逻辑大小和实际分配可能不同。","Disk image. Logical and allocated sizes may differ.");
    case SEM_PACKAGE:return LOCAL("用于归档或分发。没有展开包内数据。","Container for storage or distribution. Contents were not extracted.");
    case SEM_DATABASE:return LOCAL("用于结构化存储。未查询用户数据表。","Structured data storage. User tables were not queried.");
    case SEM_MEDIA:return LOCAL("用于展示或播放的媒体。容量可能受分辨率和时长影响。","Media for display or playback. Resolution and duration can affect size.");
    case SEM_DOCUMENT:return LOCAL("可承载文字、图像或其他嵌入内容的文档。未提取正文。","Document that can contain text, images or embedded items. Body content was not parsed.");
    default:return LOCAL("没有足够依据确认用途，请参看各字段与拒判原因。","No verified purpose. See the individual observations and abstention reason.");
    }
}
#undef LOCAL

const wchar_t *sem_gpu_issue(unsigned code,bool chinese)
{
    static const wchar_t *const text[][2]={
        {L"",L""},
        {L"No NVIDIA driver",L"未找到 NVIDIA 驱动"},
        {L"Driver not compatible",L"显卡驱动版本不兼容"},
        {L"No accessible NVIDIA GPU",L"未检测到可用的 NVIDIA 显卡"},
        {L"Unsupported GPU",L"显卡不支持此加速组件"},
        {L"Not enough free video memory",L"可用显存不足"},
        {L"GPU component missing",L"未安装显卡加速组件"},
        {L"GPU component not verified",L"显卡加速组件校验失败"},
        {L"GPU library could not load",L"显卡加速组件无法加载"},
        {L"GPU unavailable",L"显卡计算设备不可用"},
        {L"Model did not fit on GPU",L"模型未能完整载入显存"},
        {L"GPU context not available",L"显卡计算环境不可用"},
        {L"GPU helper stopped",L"显卡加速进程意外退出"},
        {L"GPU response timed out",L"显卡响应超时"},
        {L"GPU calculation interrupted",L"显卡计算中断"}
    };
    _Static_assert(sizeof(text)/sizeof(text[0])==SEM_GPU_COUNT,"GPU diagnostics");
    return code<SEM_GPU_COUNT?text[code][chinese?1:0]:(chinese?L"设备状态未知":L"Unknown device status");
}
