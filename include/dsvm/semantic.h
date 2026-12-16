#include "acceleration.h"
#ifndef DSVM_SEMANTIC_H
#define DSVM_SEMANTIC_H
#include "analysis.h"

/* Semantic observations belong to one immutable inventory. No API grants file
   modification or cleanup rights. Indices, including hard-link aliases, are
   path indices. Context and membership are deliberately separate. */
typedef enum { SEM_BASIC, SEM_SMART, SEM_DEEP } SemMode;
typedef enum {
    SEM_PREPARE, SEM_MANIFESTS, SEM_HEADERS, SEM_CONTEXT, SEM_FIRST_PASS,
    SEM_REASONING, SEM_VALIDATE, SEM_FINISHED
} SemStage;
typedef enum {
    SEM_RUNTIME, SEM_WEIGHTS, SEM_SETTINGS, SEM_SAVES, SEM_ASSETS, SEM_CODE,
    SEM_CACHE, SEM_LOGS, SEM_DISK, SEM_PACKAGE, SEM_DATABASE, SEM_MEDIA,
    SEM_DOCUMENT, SEM_ROLE_COUNT, SEM_UNKNOWN=255
} SemRole;
typedef enum {
    SF_NONE, SF_PE, SF_PNG, SF_JPEG, SF_GIF, SF_BMP, SF_DDS, SF_PDF, SF_ZIP,
    SF_7Z, SF_GZIP, SF_RAR, SF_XZ, SF_SQLITE, SF_FLAC, SF_OGG, SF_WAVE, SF_AVI,
    SF_WEBP, SF_MP4, SF_PYC, SF_GGUF, SF_TENSOR, SF_UTOC, SF_UCAS, SF_VPK,
    SF_UNITY, SF_BINK, SF_VMDK, SF_VHDX, SF_BLEND, SF_GODOT, SF_PAK, SF_VPK_DATA, SF_SERIALIZED, SF_PYTHON,
    SF_PGZP, SF_FEV, SF_XML, SF_MDMP, SF_GVAS, SF_RUNTIME_CONFIG, SF_WORD,
    SF_EXCEL, SF_SLIDES, SF_UNITY_STREAM, SF_DEPENDENCIES,
    SF_AR,SF_MP3,SF_ADTS,SF_MATROSKA,SF_WEBM,SF_TIFF,SF_ICO,SF_TGA,SF_OPENTYPE,
    SF_WOFF,SF_WOFF2,SF_EPUB,SF_ODT,SF_ODS,SF_ODP,SF_CFB,SF_MSI,SF_DOC,SF_XLS,SF_PPT,
    SF_VHD,SF_VDI,SF_QCOW,SF_RPF,SF_BHD,SF_DCX,SF_COFF,SF_PDB,SF_WASM,SF_ELF,SF_GLTF,
    SF_PSD,SF_LINK,SF_ISO,SF_CAB,SF_ZSTD,SF_AVIF,SF_HEIF,SF_EOT,SF_FONTSET,SF_TAR,
    SF_BZIP2,SF_FLV,SF_OGG_AUDIO,SF_OGG_VIDEO,SF_MIDI,SF_AIFF,SF_ASF,SF_SVG,SF_RTF,SF_KAPI,SF_UASSET,SF_FASTFILE,SF_CHROME_PACK,SF_ICU,SF_MO,SF_FSB,SF_HTML,SF_CACHE_INDEX,
    SF_STAGE,SF_UPLUGIN,SF_MTLX,SF_GLSL,SF_OSL,SF_METAL,SF_MDL,SF_INI,SF_JSON,SF_SRT,SF_UTF8,SF_ONNX,SF_TORCH,SF_SOURCE2,SF_C_HEADER,SF_JS_SOURCE,SF_ASAR,SF_COUNT
} SemFormat;
typedef enum {
    SR_MISSING, SR_VERIFIED, SR_CONFLICT, SR_UNREADABLE, SR_UNSUPPORTED,
    SR_OUTSIDE, SR_MIXED, SR_BUDGET, SR_WEAK, SR_CHANGED, SR_AMBIGUOUS, SR_COUNT
} SemReason;
enum {
    SE_EXT=1u<<0, SE_HEADER=1u<<1, SE_INDEX=1u<<2, SE_WHEEL=1u<<3,
    SE_STEAM=1u<<4, SE_PE_PRODUCT=1u<<5, SE_PATH=1u<<6, SE_NEIGHBOR=1u<<7,
    SE_MIXED=1u<<8, SE_EXCEPTION=1u<<9, SE_VENDOR=1u<<10, SE_CLASH=1u<<11,
    SE_ALIAS=1u<<12, SE_WEAK_ID=1u<<13, SE_LIMIT=1u<<14, SE_CHANGED=1u<<15,
    SE_SO=1u<<16, SE_LRM=1u<<17, SE_INVALID=1u<<18, SE_DENIED=1u<<19,
    SE_SOURCE=1u<<20, SE_OWNER_CLASH=1u<<21, SE_OVERRIDE=1u<<22,
    SE_BINARY_DLL=1u<<23, SE_BINARY_EXE=1u<<24, SE_REVIEW=1u<<25,
    SE_VERIFIED=1u<<26, SE_OPAQUE=1u<<27, SE_SIBLING=1u<<28, SE_LAYOUT=1u<<29, SE_SUBGROUP=1u<<30
};
#define SE_SO_PASS ((uint32_t)0x80000000u)
/* A fact is not a confidence average. Trust, conflict, and follow-up are
   properties of a single field. L3 identifies a location, never authorship. */
enum { SL_TYPE,SL_FORMAT,SL_SCOPE,SL_USE,SL_DETAIL,SL_COUNT };
enum { ST_NONE,ST_HINT,ST_LIKELY,ST_CHECKED,ST_MASK=3,ST_CONFLICT=4,ST_REVIEW=8 };
enum {
    SB_NO_BASIS,SB_SUFFIX,SB_SHAPE,SB_TRACK,SB_PAIR,SB_DECLARATION,SB_REGISTERED,
    SB_STEAM,SB_EPIC,SB_XBOX,SB_APP_LAYOUT,SB_KNOWN_FOLDER,SB_PE,SB_PATH,
    SB_CONTEXT,SB_MODEL,SB_REASON,SB_INSTALLER,SB_COMPILER,SB_CHANGED,
    SB_INCOMPATIBLE,SB_LIMIT,SB_UNREADABLE,SB_DIAGNOSTIC,SB_METADATA,
    SB_SOURCE,SB_DLC,SB_DISTRIBUTION,SB_UV,SB_RESOURCE_RANGE,SB_STREAM_CACHE,
    SB_STAGE,SB_PLUGIN,SB_MATERIAL,SB_RECORD_HASH,SB_UNITY_SET,SB_SETTINGS,SB_IDENTITY,SB_CATALOG,
    SB_COMPONENT_SET,SB_DESCRIPTOR,SB_ASSET_SET,SB_TEXT_SHAPE,SB_COUNT
};
enum {
    STY_NONE,STY_MEDIA,STY_VIDEO,STY_IMAGE,STY_AUDIO,STY_TEXT,STY_DOCUMENT,STY_SHEET,
    STY_PRESENTATION,STY_PDF,STY_BOOK,STY_ARCHIVE,STY_FONT,STY_PROJECT,STY_PROGRAM,
    STY_LIBRARY,STY_INSTALLER,STY_DRIVER,STY_CONFIG,STY_CACHE,STY_LOG,STY_DATABASE,
    STY_CODE,STY_BUILD,STY_RESOURCE,STY_MODEL,STY_DISK,STY_BACKUP,STY_SAVE,STY_LINK,
    STY_SYSTEM,STY_DATA,STY_MANIFEST,STY_COUNT
};
enum {
    SU_NONE,SU_MEDIA,SU_VIDEO,SU_IMAGE,SU_AUDIO,SU_DOCUMENT,SU_SHEET,SU_SLIDES,
    SU_BOOK,SU_PACKAGE,SU_FONT,SU_PROJECT,SU_LAUNCH,SU_COMPONENT,SU_INSTALL,SU_DRIVER,
    SU_SETTINGS,SU_CACHE,SU_DIAGNOSTICS,SU_DATABASE,SU_CODE,SU_BUILD,SU_ASSET,
    SU_MODEL,SU_VIRTUAL,SU_IMAGE_DISK,SU_BACKUP,SU_SAVE,SU_LINK,SU_SYSTEM,SU_MANIFEST,
    SU_GAME_DATA,SU_APP_DATA,SU_MOD,SU_DLC,SU_VM_CONFIG,SU_USER_DATA,SU_EXTENSION,
    SU_RUNTIME,SU_TEXTURE,SU_SERIALIZATION,SU_COUNT
};
enum { SDETAIL_NONE,
    SDETAIL_PYC,SDETAIL_PY,SDETAIL_DEPS,SDETAIL_DOTNET,SDETAIL_DECLARED,SDETAIL_MODEL,SDETAIL_SHARD,SDETAIL_UE,SDETAIL_UCAS,SDETAIL_VPK,SDETAIL_STREAM,SDETAIL_SAVE,SDETAIL_MINI,SDETAIL_ASSET,SDETAIL_DOTLIB,SDETAIL_SOUND,SDETAIL_TENSORCFG,SDETAIL_INDEX,SDETAIL_CACHE_MAP,SDETAIL_CACHE_BYTES,
    SDETAIL_NONUFS,SDETAIL_UFS,SDETAIL_DEBUGLIST,SDETAIL_ENGINE,SDETAIL_PLUGIN,SDETAIL_BUNDLED,
    SDETAIL_DEBUGFILE,SDETAIL_ENGINE_INI,SDETAIL_SHADER,SDETAIL_MATERIAL,SDETAIL_MOD_DEF,
    SDETAIL_MOD_INDEX,SDETAIL_MOD_PACK,SDETAIL_MOD_DATA,SDETAIL_MOD_LIST,SDETAIL_MOD_INI,
    SDETAIL_PLUGIN_DEF,SDETAIL_UNITY_LIB,SDETAIL_UNITY_DATA,SDETAIL_WHEEL,SDETAIL_APP_PLUGIN,
    SDETAIL_APP_SETTINGS,SDETAIL_APP_COMPONENT,SDETAIL_APP_CACHE,SDETAIL_BUILD_RECORD,SDETAIL_BUNDLE,
    SDETAIL_PROJECT_CONFIG,SDETAIL_TEXT,SDETAIL_CAPTION,SDETAIL_README,SDETAIL_MOD_ICON,SDETAIL_MOD_ASSETS,
    SDETAIL_APP_LIST,SDETAIL_ONNX,SDETAIL_TORCH,SDETAIL_COMPILED,SDETAIL_VPK_DIR,SDETAIL_VPK_CHUNK,SDETAIL_BINK_VIDEO,SDETAIL_GODOT,SDETAIL_HEADER,SDETAIL_JS,SDETAIL_SHARD_MAP,SDETAIL_COUNT };
enum { SG_NONE,SG_APP,SG_GAME,SG_USER,SG_WINDOWS,SG_APPDATA,SG_PLATFORM,SG_COUNT };
enum { SP_NONE,SP_STEAM,SP_EPIC,SP_XBOX,SP_ROCKSTAR,SP_GOG,SP_OTHER,SP_COUNT };
enum { SX_VIDEO=1u,SX_AUDIO=2u,SX_SETUP=4u,SX_ORIGINAL=8u,SX_SOURCE=16u,SX_MISMATCH=32u,
       SX_ARCHIVE=64u,SX_RUNTIME=128u,SX_GENERIC=256u,SX_DLL=512u,SX_TEXT=1024u,
       SX_TYPED=2048u,SX_CORE=4096u,SX_INSTALLED=8192u,SX_CACHED=16384u,SX_BMFF=32768u };
enum { SD_INSTALL=1u,SD_PORTABLE=2u,SD_EXCLUDE=4u,SD_MIX=8u,SD_MOD=16u,SD_VENDOR=32u,
       SD_DLC=64u,SD_ASSETS=128u,SD_RUNTIME=256u,SD_GAME=512u,SD_SOURCE=1024u,SD_LOG=2048u,
       SD_CACHE=4096u,SD_CONFIG=8192u,SD_SAVE=16384u,SD_DEV=32768u,SD_USERDATA=65536u,
       SD_VM=131072u,SD_PLUGIN=262144u,SD_SYSTEM=524288u,SD_TOOL=1048576u,SD_ACTIVITY=2097152u,
       SD_STEAM_LIVE=4194304u,SD_EXACT=8388608u,SD_PROTECTED=16777216u };
enum { SV_LIST=1u,SV_DECLARED=2u,SV_UE=4u,SV_MOD=8u,SV_PLUGIN=16u,SV_THIRD=32u,
    SV_DEBUG=64u,SV_MATERIAL=128u,SV_HASH=256u,SV_UNITY=512u,SV_CONF=1024u,SV_PEER=2048u,
    SV_DESCRIPTOR=4096u,SV_PROJECT=8192u,SV_STAGED_CONFLICT=16384u,SV_CHECKED=32768u,
    SV_APP=65536u,SV_WINGET=131072u,SV_STEAM=262144u,SV_UE_FAMILY=524288u,SV_FALLBACK=1048576u,
    SV_MODEL_LAYOUT=2097152u,SV_COMPILED=4194304u,SV_SOURCE=8388608u,SV_PACK_PAIR=16777216u,SV_CONFIRMED_ROOT=33554432u,SV_ARCHIVE_ONLY=67108864u,SV_APP_HINT=134217728u,
    SV_ENGINE_MATCH=268435456u,SV_ENGINE_REVIEW=536870912u,SV_ASAR_MANIFEST=1073741824u };
/* Store subtypes refine installation scope only, never a file's role. */
enum { SPK_NONE,SPK_GAME,SPK_APP,SPK_TOOL,SPK_DEMO,SPK_DLC,SPK_SHARED,SPK_LAUNCHER,
       SPK_ADDON,SPK_BUNDLE,SPK_EXPANSION,SPK_COUNT };
enum { SCAT_NONE,SCAT_TITLE,SCAT_CODE,SCAT_AMBIGUOUS,SCAT_MISMATCH,SCAT_EXTRA,SCAT_DUPLICATE,SCAT_ALTERNATE };
enum { SUF_NONE,SUF_PROFILE,SUF_DOCUMENTS,SUF_PICTURES,SUF_VIDEOS,SUF_MUSIC,SUF_DESKTOP,SUF_DOWNLOADS,SUF_SAVES };
typedef struct { uint16_t value; uint8_t basis,state; } SemFact;
typedef struct { uint64_t files,bytes,charged; } SemVolume;
typedef struct {
    SemVolume checked,likely,hint,missing,conflict,review;
} SemCoverage;
typedef struct {
    uint32_t scope,user,scope_root,attributes;
    uint8_t group,platform,basis,trust;
    uint16_t specificity;
    uint8_t known_folder;
} SemLocation;
static inline unsigned sem_trust(SemFact f){return f.state&ST_MASK;}
static inline bool sem_known(SemFact f){return sem_trust(f)==ST_CHECKED&&!(f.state&ST_CONFLICT);}
static inline bool sem_conflict(SemFact f){return (f.state&ST_CONFLICT)!=0;}
typedef struct {
    uint32_t evidence;
    uint32_t member, context, product; /* One-based offsets into the bounded product table, 0 absent. */
    uint32_t peer; /* index+1 if a checked, same-directory relationship exists */
    uint32_t representative; /* zero-based, no shared final classifications */
    uint16_t candidates, rule, score; /* candidate mask; rule is one based; model confidence per mille */
    uint8_t format, hint, purpose, reason, proposal, request;
    uint16_t lrm_score;
    uint8_t lrm_role, lrm_pass, requested, origin; /* 1 structure, 2 directory, 3 SO, 4 LRM */
    uint32_t file_ms,file_ls;
    bool versioned,dependency;
    SemFact facts[SL_COUNT];
    SemFact owner_fact,module_fact; /* scoped labels in the product table, never OS file ownership */
    uint32_t checks;
    uint8_t artifact,encoding,known_folder,public_hint,directory_hint,store_kind;
    uint32_t scope,user,publisher;
    uint16_t extra,layout_rule; /* independent directory candidate, never a model feature */
    uint8_t platform,kind,assessed; /* mode used for this row, including a retained observation */
    uint8_t distribution; /* catalogue class checked at the installed revision */
    uint32_t cache_copy; /* complete, observed package cache pair only */
    bool pair_checked;
    bool partial_stream; /* multiple named ranges; neither full format nor integrity */
    bool managed; /* physical CLI header and metadata root, never loaded */
} SemFile;
typedef struct {
    uint32_t context, flags, direct, isolated, root, support, subtree_files;
    uint16_t candidates, signals;
    uint8_t depth, scene, hint, sibling, local, ancestor, python_level,layout_kind,local_source,app_layout;
    SemLocation loc;
    uint16_t layout_rule;
    uint32_t verified_pe,resources,cohorts,manifest_row;
    uint16_t shard_count;
    bool library_checked,wheel_complete,shards_verified,shard_table_bound;
    uint64_t distributions; /* exact public depot versions on this root only */
    uint32_t type_mask,dominant_scope;
    uint64_t known_count,known_bytes,unresolved_bytes;
    /* Presentation only. A residual majority is a lower bound, never a source of labels. */
    uint32_t summary_paths,majority_floor;
    uint8_t majority_use;
} SemDir;
enum { SA_UNRESOLVED,SA_VERIFIED,SA_CANDIDATE,SA_LOCATION,SA_CONFLICT,SA_COUNT };
enum { SA_ALLOCATED,SA_ALREADY_COUNTED,SA_ALLOCATION_UNKNOWN };
static inline unsigned sem_allocation(const DsvmAnalysis *a,size_t i)
{
    const DsvmEntry *e=a->entries+i;
    if(e->owner!=i&&e->owner<a->count&&a->entries[e->owner].owner==e->owner)return SA_ALREADY_COUNTED;
    return e->owner==i&&e->consistent&&e->file.allocated_known?SA_ALLOCATED:SA_ALLOCATION_UNKNOWN;
}
static inline unsigned sem_attribution(const SemFile *r)
{
    SemFact owner=r->owner_fact;
    if(sem_conflict(owner))return SA_CONFLICT;
    if(owner.value&&sem_known(owner))return SA_VERIFIED;
    if(owner.value&&(sem_trust(owner)==ST_HINT||sem_trust(owner)==ST_LIKELY))return SA_CANDIDATE;
    if(r->scope&&sem_known(r->facts[SL_SCOPE])&&(r->kind==SG_APP||r->kind==SG_GAME||r->kind==SG_PLATFORM))
        return SA_LOCATION;
    return SA_UNRESOLVED;
}
static inline unsigned sem_majority(const SemDir *d){
    return d->majority_floor>d->summary_paths/2?d->majority_use:0;
}
const wchar_t *sem_attribution_text(unsigned,bool);
const wchar_t *sem_allocation_text(unsigned,bool);
typedef struct { wchar_t label[112],title[112]; uint32_t source; bool ambiguous; uint8_t platform_type,catalog,catalog_kind,store_kind,public_engine; } SemProduct;
typedef struct { uint64_t files, bytes; } SemAmount;
typedef struct {
    SemStage stage;
    uint64_t done,total,probes,bytes,so_calls,lrm_calls;
} SemProgress;
typedef struct {
    SemMode mode;
    ULONGLONG deadline; /* absolute GetTickCount64 deadline. Zero chooses the mode default. */
    const wchar_t *base_dir; /* trusted application directory, NULL = executable directory */
    bool disable_so,disable_lrm,no_cache,metadata_only,disable_public,legacy_layers,inventory_only;
    SemAccelerator accelerator;
    bool focus_file,focus_dir;
    uint32_t focus;
    const struct SemHistory *history;
    uint64_t max_read_bytes;
    uint32_t max_probes,max_lrm;
    void (*projection)(uint32_t,const BYTE *,size_t,void *); /* local categorical features only */
    bool (*progress)(const SemProgress *,void *);
    void *context;
} SemOptions;
typedef struct {
    SemMode mode;
    SemFile *rows;
    SemDir *dirs;
    SemProduct *products;
    size_t count,dir_count,product_count;
    bool dkb,so,lrm,limited,cancelled,lrm_limited;
    uint32_t lrm_backend;
    SemAccelerator accelerator;
    SemDeviceInfo lrm_device,lrm_cuda_info;
    uint32_t lrm_gpu_load_ms,lrm_cpu_load_ms;
    uint32_t lrm_fallback,lrm_gpu_error,lrm_attempts,lrm_gpu_calls,lrm_cpu_calls;
    uint64_t lrm_retry_ms;
    DWORD error,dkb_error,so_error,lrm_error;
    SemAmount format_hint,role_hint,folder_hint,application;
    SemAmount format,member,product,purpose,unresolved,conflict,mixed,aliases,shared;
    SemCoverage levels[SL_COUNT];
    SemVolume attribution[SA_COUNT],allocation[3];
    SemVolume groups[SG_COUNT],types[STY_COUNT],uses[SU_COUNT],eligible,scope_confirmed;
    SemVolume use_basis[SB_COUNT],format_volume[SF_COUNT],scope_basis[SB_COUNT];
    SemVolume any_conflict,unclassified,scoped_data,media_tracks,legacy_usage,legacy_format;
    SemCoverage owners,modules;
    uint64_t stage_valid,stage_rejected,stage_lines,stage_matches,stage_virtual,stage_collisions;
    uint64_t mod_checked,material_checked,unity_sets,wheel_hash_checked,wheel_digest_mismatch;
    uint64_t suffix_public,suffix_ambiguous,directory_public,directory_hints,layout_large,layout_broad_rejected,layout_weak_rejected;
    uint64_t public_ids,public_agree,public_disagree,public_ambiguous,winget_matches,winget_codes,public_new,application_hints;
    uint64_t engine_proposals,engine_multiple,engine_agree,engine_review;
    DWORD public_error,layout_error;
    struct DklIndex *layout_index;
    uint64_t layout_directories,layout_files,layout_locations,layout_ties,layout_unresolved,layout_documents,layout_bytes;
    bool public_loaded,inventory_only;
    uint64_t wheel_hash_bytes,wheel_equivalent,wheel_mismatch;
    uint64_t parent_reuses,focus_retained;
    uint64_t root_matches,registry_matches,root_overrides,scope_conflicts,
             shared_scopes,peer_checks,history_hits,history_skipped,scope_lookups;
    SemAmount roles[SEM_ROLE_COUNT], reasons[SR_COUNT];
    uint64_t bytes_read,probes,denied,skipped,mixed_dirs,overrides,isolated;
    uint64_t grouped, bottom_up, barriers, dir_supported, context_accepted;
    uint64_t so_candidates,so_calls,so_accepted,so_pass,lrm_candidates,lrm_calls,lrm_accepted;
    uint64_t lrm_planned,lrm_scored,lrm_pass,lrm_requests,lrm_checked,lrm_new_evidence,lrm_load_ms,lrm_tokens;
    uint64_t lrm_ms,lrm_peak_bytes,stage_ms[SEM_FINISHED+1],elapsed_ms;
} DsvmSemantic;
typedef struct SemHistory {
    const DsvmAnalysis *inventory;
    const DsvmSemantic *result;
} SemHistory;
/* analysis must remain alive and unmodified for the duration of this call.
   Dispose the output on every path, including cancellation or error. */
DWORD dsvm_semantic(const DsvmAnalysis *analysis,const SemOptions *options,DsvmSemantic *out);
void dsvm_semantic_free(DsvmSemantic *result);
const wchar_t *sem_gpu_issue(unsigned code,bool chinese);
const wchar_t *sem_role_name(unsigned role,bool chinese);
const wchar_t *sem_format_name(unsigned format);
const wchar_t *sem_reason_name(unsigned reason,bool chinese);
const wchar_t *sem_stage_name(unsigned stage,bool chinese);
const wchar_t *sem_request_name(unsigned request,bool chinese);
const wchar_t *sem_product_name(const DsvmSemantic *,uint32_t id);
enum { SEM_FORMAT_FIELD, SEM_OWNER_FIELD, SEM_SCOPE_FIELD, SEM_ROLE_FIELD };
const wchar_t *sem_app_title(const DsvmSemantic *,uint32_t id);
const wchar_t *sem_field_basis(const SemFile *,unsigned field,bool chinese);
const wchar_t *sem_component_name(const SemFile *,const SemDir *,bool chinese);
const wchar_t *sem_role_guide(unsigned role,bool chinese);
/* Labels take no untrusted format strings. Empty titles never imply ownership. */
bool sem_layout_location(const DsvmSemantic *,const SemFile *);
const wchar_t *sem_layout_label(const DsvmSemantic *,unsigned,bool);
const wchar_t *sem_layout_basis(const DsvmSemantic *,unsigned,bool);
const char *sem_layout_id(const DsvmSemantic *,unsigned);
const wchar_t *sem_type_name(unsigned,bool);
const wchar_t *sem_detail_name(unsigned,bool);
const wchar_t *sem_use_name(unsigned,bool);
const wchar_t *sem_group_name(unsigned,bool);
const wchar_t *sem_basis_name(unsigned,bool);
const wchar_t *sem_platform_name(unsigned);
const wchar_t *sem_level_name(unsigned,bool);
const wchar_t *sem_strength(SemFact,bool);
const wchar_t *sem_scope_title(const DsvmSemantic *,uint32_t);
const wchar_t *sem_fact_name(const DsvmSemantic *,const SemFile *,unsigned,bool);
const wchar_t *sem_format_friendly(unsigned,bool);
const wchar_t *sem_suffix_hint(unsigned,bool);
const wchar_t *sem_directory_hint(unsigned,bool);
const wchar_t *sem_store_kind(unsigned,bool);
const wchar_t *sem_need(const SemFile *,bool);
const wchar_t *sem_relation_name(const DsvmSemantic *,SemFact,bool);
const wchar_t *sem_engine_note(const SemFile *,bool);
const wchar_t *sem_catalog_note(const DsvmSemantic *,const SemFile *,bool);
const wchar_t *sem_special(const SemFile *,bool);
void sem_description(const DsvmSemantic *,const SemFile *,bool,wchar_t *,size_t);
static inline uint64_t sem_charge(const DsvmAnalysis *a,size_t i){
    const DsvmEntry *e=a->entries+i;
    return e->owner==i&&e->consistent&&e->file.allocated_known?e->file.allocated_bytes:0;
}
static inline bool sem_any_conflict(const SemFile *r){
    if(sem_conflict(r->owner_fact)||sem_conflict(r->module_fact))return true;
    for(unsigned k=0;k<SL_COUNT;k++)if(sem_conflict(r->facts[k]))return true;
    return false;
}
void sem_evidence_text(uint32_t bits,bool chinese,wchar_t *buffer,size_t capacity);
#endif
