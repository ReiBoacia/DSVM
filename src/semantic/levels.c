#include "private.h"
#include <shlwapi.h>

/* Decisions are independent. Absence in one level is never a veto in a
   different level unless the underlying evidence for both is invalid. */
static SemFact fact(unsigned value,unsigned why,unsigned rank)
{
    return (SemFact){(uint16_t)value,(BYTE)why,(BYTE)(rank|(rank==ST_CHECKED?0:ST_REVIEW))};
}
static void weak(SemFact *f,unsigned why)
{
    *f=fact(0,why,ST_NONE);
}
static void conflict(SemFact *f)
{
    f->state=(BYTE)(ST_REVIEW|ST_CONFLICT|(f->value?ST_HINT:ST_NONE));
    f->basis=SB_INCOMPATIBLE;
}
static void pair(SemFile *r,unsigned ty,unsigned use,unsigned basis)
{
    if(ty)r->facts[SL_TYPE]=fact(ty,basis,ST_CHECKED);
    if(use)r->facts[SL_USE]=fact(use,basis,ST_CHECKED);
}
static bool named_setup(const wchar_t *n)
{
    if(StrStrIW(n,L"uninstall")||StrStrIW(n,L"unins0")||StrStrIW(n,L"卸载"))return false;
    static const wchar_t *terms[]={L"setup",L"installer",L"install",L"安装包",L"安装程序"};
    for(unsigned k=0;k<SEM_CAP(terms);k++){
        const wchar_t *p=StrStrIW(n,terms[k]);if(!p)continue;
        wchar_t c=p[wcslen(terms[k])];
        if((p==n||wcschr(L" -._()",p[-1])||k>2||*p=='S'||*p=='I')&&
           (!c||wcschr(L" -._()0123456789",c)))return true;
    }
    return false;
}
static void executable(const SRun *s,uint32_t i,SemFile *r)
{
    const DsvmFile *f=sf(s,i);
    bool win=r->kind==SG_WINDOWS&&s->out->dirs[sd(s,i)].loc.trust==ST_CHECKED;
    bool driver=eq(f->extension,L"sys")||eq(f->extension,L"drv");
    bool declaration=(r->extra&SX_SETUP)!=0;
    bool runtime=(r->extra&SX_RUNTIME)!=0;
    if(driver){
        pair(r,STY_LIBRARY,SU_COMPONENT,SB_SHAPE);
        if(win&&StrStrIW(f->path,L"\\System32\\drivers\\")){
            r->facts[SL_TYPE]=fact(STY_DRIVER,SB_CONTEXT,ST_LIKELY);
            r->facts[SL_USE]=fact(SU_DRIVER,SB_CONTEXT,ST_LIKELY);
        }
    }else if(r->evidence&SE_BINARY_DLL){
        pair(r,STY_LIBRARY,runtime?SU_RUNTIME:SU_COMPONENT,runtime?SB_PE:SB_SHAPE);
    }else if(r->evidence&SE_BINARY_EXE){
        bool by_name=named_setup(f->name);
        if((r->extra&SX_ARCHIVE)||(declaration&&by_name&&r->versioned)){
            pair(r,STY_INSTALLER,SU_INSTALL,SB_INSTALLER);
        }else{
            pair(r,STY_PROGRAM,SU_LAUNCH,SB_SHAPE);
            if(by_name||declaration)r->facts[SL_USE]=fact(SU_INSTALL,declaration?SB_PE:SB_PATH,ST_LIKELY);
        }
    }else pair(r,STY_PROGRAM,SU_COMPONENT,SB_SHAPE);
    if(win&&!driver&&sem_known(r->facts[SL_USE])&&
       (r->facts[SL_USE].value==SU_COMPONENT||r->facts[SL_USE].value==SU_LAUNCH)&&
       r->publisher&&eq(sem_product_name(s->out,r->publisher),L"Microsoft Corporation")&&
       (StrStrIW(f->path,L"\\System32\\")||StrStrIW(f->path,L"\\SysWOW64\\")||StrStrIW(f->path,L"\\WinSxS\\")))
        r->facts[SL_USE]=fact(SU_SYSTEM,SB_CONTEXT,ST_CHECKED);
}
static void structure(const SRun *s,uint32_t i,SemFile *r)
{
    const DsvmFile *f=sf(s,i);
    unsigned why=(r->peer||r->format==SF_VPK_DATA)&&(r->evidence&SE_INDEX)?SB_PAIR:
        r->format==SF_C_HEADER?SB_COMPILER:
        r->format==SF_PYTHON||r->format==SF_JS_SOURCE?SB_SOURCE:SB_SHAPE;
    r->facts[SL_FORMAT]=fact(r->format,why,ST_CHECKED);
    switch(r->format){
    case SF_PE:executable(s,i,r);break;
    case SF_PNG:case SF_JPEG:case SF_GIF:case SF_BMP:case SF_WEBP:case SF_ICO:
    case SF_TIFF:case SF_TGA:case SF_AVIF:case SF_HEIF:case SF_SVG:
        pair(r,STY_IMAGE,SU_IMAGE,why);break;
    case SF_DDS:pair(r,STY_IMAGE,SU_TEXTURE,why);break;
    case SF_MP4:case SF_MATROSKA:case SF_WEBM:case SF_ASF:case SF_OGG:
        if(r->extra&SX_VIDEO)pair(r,STY_VIDEO,SU_VIDEO,SB_TRACK);
        else if(r->extra&SX_AUDIO)pair(r,STY_AUDIO,SU_AUDIO,SB_TRACK);
        else pair(r,STY_MEDIA,SU_MEDIA,why);
        break;
    case SF_BINK:case SF_AVI:case SF_FLV:case SF_OGG_VIDEO:pair(r,STY_VIDEO,SU_VIDEO,why);break;
    case SF_FLAC:case SF_WAVE:case SF_MP3:case SF_ADTS:case SF_AIFF:case SF_OGG_AUDIO:case SF_MIDI:
        pair(r,STY_AUDIO,SU_AUDIO,why);break;
    case SF_PDF:pair(r,STY_PDF,SU_DOCUMENT,why);break;
    case SF_HTML:case SF_WORD:case SF_DOC:case SF_ODT:case SF_RTF:pair(r,STY_DOCUMENT,SU_DOCUMENT,why);break;
    case SF_EXCEL:case SF_XLS:case SF_ODS:pair(r,STY_SHEET,SU_SHEET,why);break;
    case SF_SLIDES:case SF_PPT:case SF_ODP:pair(r,STY_PRESENTATION,SU_SLIDES,why);break;
    case SF_EPUB:pair(r,STY_BOOK,SU_BOOK,why);break;
    case SF_OPENTYPE:case SF_WOFF:case SF_WOFF2:case SF_FONTSET:case SF_EOT:
        pair(r,STY_FONT,SU_FONT,why);break;
    case SF_BLEND:case SF_GLTF:case SF_PSD:pair(r,STY_PROJECT,SU_PROJECT,why);break;
    case SF_ZIP:case SF_7Z:case SF_RAR:case SF_XZ:case SF_GZIP:case SF_ZSTD:case SF_BZIP2:
    case SF_TAR:case SF_CAB:case SF_ASAR:
        /* A structurally plausible ZIP with a serialization suffix proves
           the outer format only. Its purpose requires a real member layout. */
        if(r->checks&SV_ARCHIVE_ONLY){
            pair(r,STY_ARCHIVE,SU_NONE,why);
            weak(r->facts+SL_USE,SB_DIAGNOSTIC);break;
        }
        pair(r,STY_ARCHIVE,SU_PACKAGE,why);
        if(r->hint==SF_BLEND)r->facts[SL_USE]=fact(SU_PROJECT,SB_CONTEXT,ST_LIKELY);
        if(eq(f->extension,L"appx")||eq(f->extension,L"msix")||eq(f->extension,L"msixbundle")||
           eq(f->extension,L"appxbundle"))r->facts[SL_USE]=fact(SU_INSTALL,SB_CONTEXT,ST_LIKELY);
        break;
    case SF_MSI:pair(r,STY_INSTALLER,SU_INSTALL,why);break;
    case SF_CFB:pair(r,STY_DATA,0,why);break;
    case SF_SQLITE:pair(r,STY_DATABASE,SU_DATABASE,why);break;
    case SF_UTOC:case SF_UCAS:case SF_VPK:case SF_VPK_DATA:case SF_UNITY:case SF_UNITY_STREAM:
    case SF_SOURCE2:case SF_SERIALIZED:case SF_PAK:case SF_GODOT:case SF_FEV:case SF_PGZP:
    case SF_UASSET:case SF_FASTFILE:case SF_CHROME_PACK:case SF_ICU:case SF_MO:case SF_FSB:
    case SF_KAPI:case SF_RPF:case SF_DCX:case SF_BHD:
        pair(r,STY_RESOURCE,SU_ASSET,why);break;
    case SF_LINK:pair(r,STY_LINK,SU_LINK,why);break;
    case SF_VMDK:case SF_VDI:case SF_VHDX:case SF_VHD:case SF_QCOW:pair(r,STY_DISK,SU_VIRTUAL,why);break;
    case SF_ISO:pair(r,STY_DISK,SU_IMAGE_DISK,why);break;
    case SF_PYC:pair(r,STY_BUILD,r->peer&&(r->evidence&SE_SOURCE)?SU_CACHE:SU_BUILD,r->peer?SB_PAIR:why);break;
    case SF_AR:case SF_COFF:case SF_PDB:pair(r,STY_BUILD,SU_BUILD,why);break;
    case SF_ELF:case SF_WASM:pair(r,STY_LIBRARY,SU_COMPONENT,why);break;
    case SF_C_HEADER:case SF_JS_SOURCE:case SF_PYTHON:pair(r,STY_CODE,SU_CODE,why);break;
    case SF_MDMP:pair(r,STY_LOG,SU_DIAGNOSTICS,why);break;
    case SF_GVAS:pair(r,STY_SAVE,SU_SAVE,why);break;
    case SF_RUNTIME_CONFIG:pair(r,STY_CONFIG,SU_SETTINGS,SB_PAIR);break;
    case SF_DEPENDENCIES:pair(r,STY_MANIFEST,SU_MANIFEST,SB_PAIR);break;
    case SF_XML:
        pair(r,STY_DATA,r->purpose==SEM_ASSETS?SU_ASSET:SU_NONE,r->purpose==SEM_ASSETS?SB_PAIR:why);break;
    case SF_TORCH:pair(r,STY_DATA,SU_SERIALIZATION,why);break;
    case SF_ONNX:case SF_TENSOR:case SF_GGUF:pair(r,STY_MODEL,SU_MODEL,why);break;
    default:break;
    }
}
/* Basic use remains empty for an unspecific .dat. A checked install location
   can still be shown. More specific suggestions need additional, positive
   context and a per-file exception check. */
static void contextual(const SRun *s,uint32_t i,SemFile *r)
{
    const SemDir *dir=s->out->dirs+sd(s,i);uint32_t a=dir->loc.attributes;
    bool installed=sem_known(r->facts[SL_SCOPE])&&
        (r->kind==SG_APP||r->kind==SG_GAME||r->kind==SG_PLATFORM);
    const DsvmFile *f=sf(s,i);const wchar_t *x=f->extension;
    SemFact *ty=r->facts+SL_TYPE,*use=r->facts+SL_USE;
    if(sem_cache_pair(s,i)){pair(r,STY_CACHE,SU_CACHE,SB_STREAM_CACHE);return;}
    if((r->extra&SX_TYPED)&&!r->format){pair(r,STY_CODE,SU_CODE,SB_SOURCE);return;}
    if((r->extra&SX_SOURCE)&&!r->format){pair(r,STY_CODE,SU_CODE,SB_COMPILER);return;}
    if(r->format||!f->logical_bytes)return;
    if((r->evidence&SE_WHEEL)&&(r->evidence&SE_LAYOUT)&&r->member&&eq(x,L"js")){
        pair(r,STY_CODE,SU_CODE,SB_SOURCE);return;
    }
    if(r->purpose==SEM_SETTINGS&&r->evidence&SE_LAYOUT){pair(r,STY_CONFIG,SU_SETTINGS,SB_CONTEXT);return;}
    if((r->evidence&SE_INVALID)&&!(r->evidence&SE_OPAQUE))return;
    if(r->distribution&&installed&&r->platform==SP_STEAM&&!(a&(SD_VENDOR|SD_MOD|SD_SAVE))){
        pair(r,r->distribution==1?STY_DATA:STY_RESOURCE,r->distribution==1?SU_DLC:SU_GAME_DATA,SB_DISTRIBUTION);
        return;
    }
    if(r->partial_stream&&installed&&r->peer&&r->peer<=s->out->count&&
       !(a&(SD_MOD|SD_SAVE|SD_VENDOR|SD_EXCLUDE))&&!sem_bad(r)&&eq(x,L"ress")&&
       suffix(dname(s,sd(s,i)),L"_Data")){
        const SemFile *index=s->out->rows+r->peer-1;
        uint32_t parent=sem_parent(s,sd(s,i)),player=sem_find(s,parent,L"UnityPlayer.dll");
        if(index->format==SF_SERIALIZED&&!sem_bad(index)&&player!=SEM_NO&&
           s->out->rows[player].format==SF_PE&&!sem_bad(s->out->rows+player)&&
           sem_find(s,sd(s,i),L"globalgamemanagers")!=SEM_NO){
            pair(r,STY_RESOURCE,SU_ASSET,SB_RESOURCE_RANGE);
            return;
        }
    }
    if(eq(x,L"dat")&&installed&&(r->extra&SX_GENERIC)&&
       !(a&(SD_VENDOR|SD_MOD|SD_SAVE))&&!(r->evidence&SE_MIXED)){
        if((a&SD_DLC)||((a&SD_ASSETS)&&dir->cohorts>=2)){
            unsigned basis=(a&SD_DLC)?SB_DLC:SB_CONTEXT;
            *ty=fact(STY_DATA,basis,ST_LIKELY);
            *use=fact((a&SD_DLC)?SU_DLC:r->kind==SG_GAME?SU_GAME_DATA:SU_APP_DATA,basis,ST_LIKELY);
        }
    }else if((r->extra&SX_INSTALLED)&&installed&&eq(x,L"bdt")){
        *ty=fact(STY_RESOURCE,SB_CONTEXT,ST_LIKELY);*use=fact(SU_GAME_DATA,SB_CONTEXT,ST_LIKELY);
    }else if((a&SD_VM)&&(eq(x,L"vmx")||eq(x,L"vbox")||eq(x,L"vmxf"))){
        *ty=fact(STY_CONFIG,SB_CONTEXT,ST_LIKELY);*use=fact(SU_VM_CONFIG,SB_CONTEXT,ST_LIKELY);
    }else if((installed||r->kind==SG_APPDATA||r->kind==SG_WINDOWS)&&!(a&(SD_MOD|SD_VENDOR))){
        if((a&SD_SAVE)&&(eq(x,L"sav")||eq(x,L"save"))) *use=fact(SU_SAVE,SB_PATH,ST_LIKELY);
        else if((a&SD_CONFIG)&&(eq(x,L"json")||eq(x,L"xml")||eq(x,L"ini")||eq(x,L"cfg")||
             eq(x,L"config")||eq(x,L"toml")||eq(x,L"yaml"))) *use=fact(SU_SETTINGS,SB_PATH,ST_LIKELY);
        else if(eq(f->name,L"settings.json")||eq(f->name,L"config.ini")||
              eq(f->name,L"preferences.ini")||eq(f->name,L"GameUserSettings.ini")||
              suffix(f->name,L".exe.config"))*use=fact(SU_SETTINGS,SB_PATH,ST_LIKELY);
        else if((a&SD_LOG)&&(eq(x,L"log")||eq(x,L"etl")||eq(x,L"txt")||eq(x,L"trace")))
            *use=fact(SU_DIAGNOSTICS,SB_PATH,ST_LIKELY);
        else if((a&SD_CACHE)&&(eq(x,L"cache")||eq(x,L"tmp")||eq(x,L"bin")||eq(x,L"dat")||
            !_wcsnicmp(f->name,L"data_",5)||!_wcsnicmp(f->name,L"f_",2)))
            *use=fact(SU_CACHE,SB_PATH,ST_LIKELY);
        else if(r->kind==SG_WINDOWS&&(eq(x,L"dll")||eq(x,L"exe")||eq(x,L"sys")||eq(x,L"mui")||eq(x,L"cat"))&&
            (StrStrIW(f->path,L"\\System32\\")||StrStrIW(f->path,L"\\WinSxS\\")||StrStrIW(f->path,L"\\SysWOW64\\")))
            *use=fact(SU_SYSTEM,SB_PATH,ST_LIKELY);
    }else if((a&SD_MOD)&&installed&&ty->value==STY_RESOURCE)*use=fact(SU_MOD,SB_PATH,ST_LIKELY);
    else if((a&SD_PLUGIN)&&installed&&ty->value==STY_LIBRARY)*use=fact(SU_EXTENSION,SB_PATH,ST_LIKELY);
    if(r->member&&(r->evidence&SE_WHEEL)&&eq(f->name,L"RECORD"))
        pair(r,STY_MANIFEST,SU_MANIFEST,SB_DECLARATION);
}
/* The legacy role is retained for comparison. Publish a specific purpose
   only if the file has a corroborated function or a verified relationship.
   A standalone PDF, disk, PE or media track is not a detailed role. */
static void specific(const SRun *s,uint32_t i,SemFile *r)
{
    if(r->purpose>=SEM_ROLE_COUNT||sem_bad(r)||!sem_known(r->facts[SL_USE]))return;
    unsigned role=0,why=SB_SHAPE;
    uint32_t b=r->evidence;
    switch(r->purpose){
    case SEM_CACHE:
        if(r->format==SF_PYC&&r->peer&&(b&SE_SOURCE)){role=SDETAIL_PYC;why=SB_PAIR;}
        else if(sem_cache_pair(s,i)){
            role=r->format==SF_CACHE_INDEX?SDETAIL_CACHE_MAP:SDETAIL_CACHE_BYTES;
            why=SB_STREAM_CACHE;
        }
        break;
    case SEM_CODE:
        if(r->format==SF_PYTHON&&((b&SE_SOURCE)||r->member||s->out->dirs[sd(s,i)].python_level)){
            role=SDETAIL_PY;why=r->member?SB_DECLARATION:(b&SE_SOURCE)?SB_PAIR:SB_CONTEXT;
        }
        break;
    case SEM_RUNTIME:
        if(r->dependency&&r->member&&(b&SE_INDEX)){role=SDETAIL_DOTLIB;why=SB_PAIR;}
        else if(r->member&&(b&SE_WHEEL)){role=SDETAIL_DECLARED;why=SB_DECLARATION;}
        break;
    case SEM_SETTINGS:
        if(r->format==SF_RUNTIME_CONFIG){role=SDETAIL_DOTNET;why=SB_PAIR;}
        else if(r->format==SF_DEPENDENCIES){role=SDETAIL_DEPS;why=SB_PAIR;}
        else if(b&SE_LAYOUT){role=SDETAIL_TENSORCFG;why=SB_CONTEXT;}
        break;
    case SEM_WEIGHTS:
        if(r->format==SF_TENSOR&&(b&SE_INDEX)){role=SDETAIL_SHARD;why=SB_PAIR;}
        else if(r->format==SF_GGUF&&(b&SE_LAYOUT))role=SDETAIL_MODEL;
        else if(r->format==SF_TENSOR&&r->origin==2){role=SDETAIL_MODEL;why=SB_CONTEXT;}
        break;
    case SEM_ASSETS:
        if(r->format==SF_UCAS&&r->peer){role=SDETAIL_UCAS;why=SB_PAIR;}
        else if(r->format==SF_UTOC&&r->peer){role=SDETAIL_UE;why=SB_PAIR;}
        else if(r->format==SF_VPK_DATA){role=SDETAIL_VPK;why=SB_PAIR;}
        else if(r->format==SF_UNITY_STREAM){role=SDETAIL_STREAM;why=SB_PAIR;}
        else if(r->format==SF_XML&&r->peer){role=SDETAIL_INDEX;why=SB_PAIR;}
        else if(r->format==SF_FEV)role=SDETAIL_SOUND;
        else if((b&SE_PATH)&&(r->member||sem_known(r->facts[SL_SCOPE]))&&
            (r->facts[SL_TYPE].value==STY_IMAGE||r->format==SF_BINK)){
            role=SDETAIL_ASSET;why=SB_CONTEXT;
        }
        break;
    case SEM_SAVES:if(r->format==SF_GVAS){role=SDETAIL_SAVE;why=SB_CONTEXT;}break;
    case SEM_LOGS:if(r->format==SF_MDMP)role=SDETAIL_MINI;break;
    default:break;
    }
    if(role)r->facts[SL_DETAIL]=fact(role,r->origin==3?SB_MODEL:r->origin==4?SB_REASON:why,ST_CHECKED);
}
bool sem_resolved_basic(const SRun *s,uint32_t i)
{
    const SemFile *row=s->out->rows+i;
    if(!row->format)return (row->extra&(SX_SOURCE|SX_TYPED))!=0;
    SemFile r=*row;
    structure(s,i,&r);
    if(!sem_known(r.facts[SL_USE]))return false;
    /* A checked media container does not need a general-purpose classifier.
       Leave genuinely undecided, individually verifiable relations eligible. */
    for(unsigned k=0;k<8;k++)if(sem_permitted(s,i,k))return false;
    return true;
}
static void resolve(const SRun *s,uint32_t i,SemFile *r)
{
    const SemDir *dir=s->out->dirs+sd(s,i);
    const SemLocation *l=&dir->loc;uint32_t b=r->evidence;
    for(unsigned k=0;k<SL_COUNT;k++)weak(r->facts+k,SB_NO_BASIS);
    if(b&SE_CHANGED){
        for(unsigned k=0;k<SL_COUNT;k++)weak(r->facts+k,SB_CHANGED);
        r->publisher=0;r->scope=r->user=0;r->kind=SG_NONE;r->platform=SP_NONE;return;
    }
    if(l->scope&&l->group)r->facts[SL_SCOPE]=fact(l->group,l->basis,l->trust);
    if((dir->flags&SE_OWNER_CLASH)||(l->scope&&l->basis==SB_STEAM&&
       s->out->products[l->scope-1].ambiguous))conflict(r->facts+SL_SCOPE);
    if(b&SE_OWNER_CLASH)conflict(r->facts+SL_DETAIL);
    if(r->rule&&s->kb){
        const SRule *rule=s->kb->rules+r->rule-1;
        if(rule->type)r->facts[SL_TYPE]=fact(rule->type,SB_SUFFIX,ST_HINT);
        if(r->hint)r->facts[SL_FORMAT]=fact(r->hint,SB_SUFFIX,ST_HINT);
        if(rule->basic)r->facts[SL_USE]=fact(rule->basic,SB_SUFFIX,ST_HINT);
    }
    if((b&SE_CLASH)||(r->extra&SX_MISMATCH)){
        if(r->format)r->facts[SL_FORMAT]=fact(r->format,SB_SHAPE,ST_HINT);
        else weak(r->facts+SL_FORMAT,SB_INCOMPATIBLE);
        weak(r->facts+SL_TYPE,SB_INCOMPATIBLE);weak(r->facts+SL_USE,SB_INCOMPATIBLE);
        conflict(r->facts+SL_TYPE);conflict(r->facts+SL_FORMAT);conflict(r->facts+SL_USE);
        /* A .dll actually marked as a program (or the reverse) conflicts
           on function and kind. Both still share the same verified PE format. */
        if(r->hint==SF_PE&&r->format==SF_PE&&(b&SE_HEADER)&&(b&(SE_BINARY_DLL|SE_BINARY_EXE)))
            r->facts[SL_FORMAT]=fact(SF_PE,SB_SHAPE,ST_CHECKED);
        /* Keep format and image type only for cross-checked interchanged
           image suffixes. Never rescue use, role, owner or module from this. */
        if(!s->opt.legacy_layers&&(b&(SE_LAYOUT|SE_HEADER))==(SE_LAYOUT|SE_HEADER)&&
           !(b&(SE_INVALID|SE_DENIED|SE_CHANGED|SE_LIMIT|SE_ALIAS|SE_OPAQUE|SE_WEAK_ID))&&
           ((r->hint==SF_PNG&&r->format==SF_JPEG)||(r->hint==SF_JPEG&&r->format==SF_PNG))){
            r->facts[SL_FORMAT]=fact(r->format,SB_SHAPE,ST_CHECKED);
            r->facts[SL_TYPE]=fact(STY_IMAGE,SB_SHAPE,ST_CHECKED);
        }
        return;
    }
    if(b&SE_INVALID){
        /* An unsupported or damaged variant is not proof of a second
           incompatible format. Leave the suffix only as an explicit hint. */
        weak(r->facts+SL_FORMAT,SB_DIAGNOSTIC);weak(r->facts+SL_USE,SB_DIAGNOSTIC);
        return;
    }
    if(!sf(s,i)->logical_bytes){
        weak(r->facts+SL_USE,SB_METADATA);weak(r->facts+SL_FORMAT,SB_METADATA);return;
    }
    if(r->format)structure(s,i,r);
    else if(b&(SE_LIMIT|SE_DENIED|SE_WEAK_ID|SE_ALIAS)){
        unsigned reason=(b&SE_LIMIT)?SB_LIMIT:SB_UNREADABLE;
        if(!r->hint)weak(r->facts+SL_FORMAT,reason);
    }
    contextual(s,i,r);
    if(r->pair_checked&&!r->cache_copy&&r->peer&&(b&SE_ALIAS)&&(b&SE_NEIGHBOR))
        r->facts[SL_USE]=fact(SU_CACHE,SB_UV,ST_CHECKED);
    specific(s,i,r);
}
void sem_sum(SemVolume *v,uint64_t bytes,uint64_t charged)
{
    v->files++;v->bytes+=bytes;v->charged+=charged;
}
/* Cancel unequal votes, merging children in reverse topological order. A residual
   count greater than half of ALL paths proves a majority even if all pending
   files served a different purpose. This is a display summary, not inheritance. */
static void summarize_use(SemDir *d,unsigned k,uint32_t weight,uint32_t paths)
{
    d->summary_paths+=paths;
    if(!k||!weight)return;
    if(d->majority_use==k)d->majority_floor+=weight;
    else if(d->majority_floor>=weight)d->majority_floor-=weight;
    else{d->majority_floor=weight-d->majority_floor;d->majority_use=(uint8_t)k;}
}
static void combine(SemDir *dir,uint32_t scope,uint32_t types,uint64_t count,uint64_t bytes,uint64_t pending)
{
    if(scope){
        if(!dir->dominant_scope)dir->dominant_scope=scope;
        else if(dir->dominant_scope!=scope)dir->dominant_scope=SEM_NO;
    }
    dir->type_mask|=types;dir->known_count+=count;dir->known_bytes+=bytes;dir->unresolved_bytes+=pending;
}
void sem_collect(SRun *s)
{
    DsvmSemantic *o=s->out;const DsvmAnalysis *a=s->a;
    for(uint32_t i=0;i<o->count;i++){
        if(!(i%4096)&&!sem_tick(s,SEM_VALIDATE,i,o->count))return;
        const DsvmEntry *e=a->entries+i;SemFile *r=o->rows+i;
        uint64_t n=e->file.logical_bytes,charged=sem_charge(a,i);
        sem_layout_collect(o,r);
        sem_sum(&o->eligible,n,charged);
        sem_sum(&o->attribution[sem_attribution(r)],n,charged);
        sem_sum(&o->allocation[sem_allocation(a,i)],n,charged);
        for(unsigned k=0;k<SL_COUNT;k++){
            SemFact f=r->facts[k];SemCoverage *m=o->levels+k;
            SemVolume *v=sem_conflict(f)?&m->conflict:sem_known(f)?&m->checked:
                sem_trust(f)==ST_LIKELY?&m->likely:sem_trust(f)==ST_HINT?&m->hint:&m->missing;
            sem_sum(v,n,charged);
            if(f.state&ST_REVIEW)sem_sum(&m->review,n,charged);
        }
        SemFact links[]={r->owner_fact,r->module_fact};
        for(unsigned k=0;k<2;k++){
            SemFact f=links[k];SemCoverage *m=k?&o->modules:&o->owners;
            SemVolume *v=sem_conflict(f)?&m->conflict:sem_known(f)?&m->checked:
                sem_trust(f)==ST_LIKELY?&m->likely:sem_trust(f)==ST_HINT?&m->hint:&m->missing;
            sem_sum(v,n,charged);
            if(!sem_known(f))sem_sum(&m->review,n,charged);
        }
        unsigned kind=sem_known(r->facts[SL_SCOPE])?r->kind:0;
        unsigned type=sem_known(r->facts[SL_TYPE])?r->facts[SL_TYPE].value:0;
        unsigned use=sem_known(r->facts[SL_USE])?r->facts[SL_USE].value:0;
        sem_sum(&o->groups[kind],n,charged);sem_sum(&o->types[type],n,charged);sem_sum(&o->uses[use],n,charged);
        if(use&&r->facts[SL_USE].basis<SB_COUNT)sem_sum(&o->use_basis[r->facts[SL_USE].basis],n,charged);
        if(sem_known(r->facts[SL_SCOPE])&&r->facts[SL_SCOPE].basis<SB_COUNT)
            sem_sum(&o->scope_basis[r->facts[SL_SCOPE].basis],n,charged);
        if(sem_known(r->facts[SL_FORMAT])&&r->facts[SL_FORMAT].value<SF_COUNT)
            sem_sum(&o->format_volume[r->facts[SL_FORMAT].value],n,charged);
        if(kind==SG_GAME||kind==SG_APP||kind==SG_PLATFORM)sem_sum(&o->scope_confirmed,n,charged);
        if(!use)sem_sum(&o->unclassified,n,charged);
        if(!use&&(kind==SG_GAME||kind==SG_APP||kind==SG_PLATFORM))sem_sum(&o->scoped_data,n,charged);
        if(sem_any_conflict(r))sem_sum(&o->any_conflict,n,charged);
        if(sem_known(r->facts[SL_USE])&&r->facts[SL_USE].basis==SB_TRACK)sem_sum(&o->media_tracks,n,charged);
        if(a->usage&&e->usage<a->usage_count&&a->usage[e->usage].name&&!eq(a->usage[e->usage].name,L"unknown"))
            sem_sum(&o->legacy_usage,n,charged);
        if(a->format&&e->format<a->format_count&&a->format[e->format].name&&!eq(a->format[e->format].name,L"unknown"))
            sem_sum(&o->legacy_format,n,charged);
        summarize_use(o->dirs+sd(s,i),use,1,1);
        combine(o->dirs+sd(s,i),kind?r->scope:SEM_NO,type&&type<=32?1u<<(type-1):0,use!=0,use?n:0,use?0:n);
    }
    for(uint32_t i=(uint32_t)o->dir_count;i;i--){
        uint32_t p=sem_parent(s,i-1);if(p==SEM_NO)continue;
        const SemDir *d=o->dirs+i-1;
        summarize_use(o->dirs+p,d->majority_use,d->majority_floor,d->summary_paths);
        combine(o->dirs+p,d->dominant_scope,d->type_mask,d->known_count,d->known_bytes,d->unresolved_bytes);
    }
}
void sem_finalize(SRun *s)
{
    for(uint32_t i=0;i<s->out->count;i++){
        if(!(i%2048)&&!sem_tick(s,SEM_VALIDATE,i,s->out->count))return;
        if(s->review&&!sem_focused(s,i))continue;
        s->out->rows[i].assessed=(BYTE)s->opt.mode;
        resolve(s,i,s->out->rows+i);
        if(!s->opt.legacy_layers&&s->kb&&!s->opt.metadata_only)sem_relation_result(s,i,s->out->rows+i);
    }
    sem_restore_review(s);
    if(!s->out->cancelled&&!s->out->error)sem_collect(s);
}
