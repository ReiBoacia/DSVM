#ifndef DSVM_SEM_PRIVATE_H
#define DSVM_SEM_PRIVATE_H
#include "dsvm/semantic.h"
#include "analysis_internal.h"
#include "sqlite3.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <limits.h>
#define SEM_CAP(a) (sizeof(a)/sizeof((a)[0]))
#define SBIT(n) ((uint16_t)(1u<<(n)))
#define SEM_NO UINT32_MAX
#define SEM_META_MAX (2u*1024u*1024u)
#define SEM_MAX_PRODUCTS 32768
typedef struct {
    wchar_t suffix[20];
    uint16_t mask;
    uint8_t fmt,kind,type,basic;
} SRule;
typedef struct {
    wchar_t token[40];
    uint8_t role,scene,stop;
} SPath;
typedef struct { char app[16],depot[16],revision[24]; } SRelease;
typedef struct { BYTE digest[32];uint64_t low,high;BYTE build,kind; } SDistRule;
typedef struct {
    SRelease releases[64];
    SDistRule constraints[512];
    unsigned versions,records;
    SRule rules[512];
    SPath paths[192];
    int table[1024];
    unsigned n,nd;
} SKnowledge;
/* Canonical projection has no pointers, names, user values or padding.
   Every byte participates in cache equality. */
typedef struct {
    BYTE ext,stem,pattern,parent,ancestor,peer,app,sig,kind,bucket;
    BYTE manifest,reference,sibling,mixed,repeat,conflict;
} SView;
typedef struct {
    const DsvmAnalysis *a;
    SView *views;
    SemOptions opt;
    DsvmSemantic *out;
    SKnowledge *kb;
    sqlite3 *json,*public_db;
    BYTE *public_data;
    wchar_t *base;
    struct B3Profiles *profiles;
    uint32_t *offset,*order,*child,*next;
    size_t cap,origins;
    uint32_t *roots;
    struct SPin *pins;
    BYTE *review,*branch,*metadata_flags;
    SemStage stage;
    ULONGLONG start,stage_start,last_tick;
    bool timed;
} SRun;
enum { SC_NONE, SC_GAME, SC_AI, SC_DEV, SC_BROWSER, SC_WINDOWS, SC_VM, SC_MEDIA };
enum { SK_NONE, SK_LIB, SK_EXE, SK_TEXT, SK_SHARD, SK_ASSET };
typedef struct {
    DsGuard guard,companion;
    const DsvmFile *other,*source;
    SRun *run;
    uint32_t id;
} SReader;
static inline const DsvmFile *sf(const SRun *s,uint32_t i){return &s->a->entries[i].file;}
static inline uint32_t sd(const SRun *s,uint32_t i){return (uint32_t)s->a->entries[i].directory;}
static inline bool eq(const wchar_t *a,const wchar_t *b){return CompareStringOrdinal(a,-1,b,-1,TRUE)==CSTR_EQUAL;}
static inline const wchar_t *leaf(const wchar_t *s){const wchar_t *p=wcsrchr(s,L'\\');return p?p+1:s;}
static inline const wchar_t *dname(const SRun *s,uint32_t d){return leaf(s->a->dirs[d].directory.path);}
static inline bool suffix(const wchar_t *s,const wchar_t *x){size_t n=wcslen(s),k=wcslen(x);return n>=k&&eq(s+n-k,x);}
static inline uint16_t le16(const BYTE *p){return (uint16_t)(p[0]|(p[1]<<8));}
static inline uint32_t le32(const BYTE *p){return (uint32_t)le16(p)|((uint32_t)le16(p+2)<<16);}
static inline uint64_t le64(const BYTE *p){return le32(p)|((uint64_t)le32(p+4)<<32);}
static inline uint32_t be32(const BYTE *p){return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}
static inline uint16_t be16(const BYTE *p){return (uint16_t)((p[0]<<8)|p[1]);}
bool b3_description(const DsvmSemantic *,const SemFile *,bool,wchar_t *,size_t);
void sem_relationships(SRun *);
void sem_development_files(SRun *);
void sem_relation_result(SRun *,uint32_t,SemFile *);
void sem_public_begin(SRun *);
void sem_public_end(SRun *);
void sem_public_steam(SRun *,SemProduct *,bool);
unsigned sem_public_program(SRun *,const wchar_t *,const wchar_t *,const wchar_t *);
bool sem_tick(SRun *,SemStage,uint64_t,uint64_t);
bool sem_time(SRun *);
bool sem_skip_content(const DsvmFile *);
/* One byte per immutable inventory row for repeated metadata questions
   within this one serialized analysis. Never consulted to authorize I/O.
   reader_open performs a fresh, complete policy check for every open. */
static inline bool sem_skip_row(const SRun *s,uint32_t i)
{
    if(i>=s->out->count)return true;
    BYTE *memo=s->metadata_flags;
    if(memo&&memo[i])return memo[i]!=1;
    bool restricted=sem_skip_content(sf(s,i));
    if(memo)memo[i]=(BYTE)(restricted?2:1);
    return restricted;
}
bool sem_open(SRun *,uint32_t,SReader *);
bool sem_open_attributes(SRun *,uint32_t,SReader *);
bool sem_cache_index(SReader *,uint32_t *);
bool sem_cache_pair(const SRun *,uint32_t);
bool sem_read(SReader *,uint64_t,void *,DWORD);
bool sem_close(SReader *);
char *sem_metadata(SRun *,uint32_t,DWORD,size_t *);
bool sem_digest(const BYTE *,size_t,BYTE[32]);
DWORD sem_blob(const wchar_t *,size_t,const BYTE[32],BYTE **,size_t *);
DWORD sem_kb(SRun *);
void sem_package_pairs(SRun *);
bool sem_pair_eligible(const SRun *,uint32_t);
void sem_pair_observations(SRun *);
void sem_compiler_header(SRun *,uint32_t);
void sem_named_icu(SRun *,uint32_t);
void sem_asar(SRun *,uint32_t);
void sem_package_text(SRun *,uint32_t,bool);
unsigned sem_rule(const SKnowledge *,const wchar_t *);
const SPath *sem_path(const SKnowledge *,const wchar_t *);
uint32_t sem_find(const SRun *,uint32_t,const wchar_t *);
uint32_t sem_child(const SRun *,uint32_t,const wchar_t *);
uint32_t sem_product(SRun *,const wchar_t *,uint32_t);
void sem_claim(SemFile *,uint32_t,uint32_t);
void sem_manifests(SRun *);
void sem_shards_finish(SRun *);
bool sem_library_member(const char *,const wchar_t *,const wchar_t *);
bool sem_pgzp(SReader *,const BYTE *,DWORD,uint32_t *);
bool sem_fev(SReader *,const BYTE *,DWORD,uint32_t *);
bool sem_pdf(SReader *);
bool sem_disk(const BYTE *,DWORD,uint64_t,uint32_t *);
bool sem_wave(SReader *,uint32_t *);
bool sem_gif(SReader *,const BYTE *,uint32_t *);
bool sem_unity(const BYTE *,DWORD,uint64_t,bool,uint32_t *);
bool sem_png_chunks(SReader *,const BYTE *,uint32_t *);
bool sem_jpeg_markers(SReader *,uint32_t *);
bool sem_ogg_page(SReader *,const BYTE *);
bool sem_gzip(const BYTE *,DWORD,uint64_t,uint32_t *);
bool sem_pe(SReader *,const BYTE *,uint32_t *,wchar_t [112]);
bool sem_tensor(SReader *,const BYTE *,uint32_t *);
bool sem_gguf(SReader *,const BYTE *,uint32_t *);
bool sem_supplement(SRun *,uint32_t);
void sem_sources(SRun *);
void sem_audio_metadata(SRun *);
bool sem_gvas(SReader *,const BYTE *,DWORD,uint32_t *);
bool sem_minidump(SReader *,const BYTE *,DWORD,uint32_t *);
void sem_deps(SRun *);
void sem_dotnet(SRun *);
void sem_unity_streams(SRun *);
bool sem_pck(SReader *,uint32_t *);
unsigned sem_torch(SReader *,const BYTE *,uint32_t *);
bool sem_more_candidate(const DsvmFile *);
void sem_more_container(SRun *,uint32_t);
void sem_public_hints(SRun *);
void sem_headers(SRun *);
unsigned sem_direct(const SRun *,uint32_t);
unsigned sem_supported(const SRun *,uint32_t);
bool sem_bad(const SemFile *);
const char *sem_ext_word(unsigned index);
const char *sem_stem_word(unsigned index);
const char *sem_path_word(unsigned role);
const char *sem_peer_word(unsigned role);
const char *sem_sig_word(unsigned fmt);
const char *sem_app_word(unsigned scene);
void sem_context(SRun *);
bool sem_permitted(const SRun *,uint32_t,unsigned);
void sem_predict(SRun *);
void sem_reason(SRun *);
void sem_validate(SRun *);
void sem_scope_prepare(SRun *);
enum {SLY_NONE,SLY_UNITY,SLY_UE,SLY_SOURCE};
bool sem_broad_location(const wchar_t *);
const wchar_t *sem_layout_relative(const wchar_t *,const wchar_t *);
void sem_layout_begin(SRun *);
void sem_layout_end(DsvmSemantic *);
void sem_layout_collect(DsvmSemantic *,SemFile *);
bool sem_family_member(const SRun *,uint32_t,unsigned);
bool sem_office_pair(const SRun *,uint32_t);
bool sem_vendor_resolve(SRun *,uint32_t);
void sem_install_proof(SRun *,uint32_t,uint32_t,bool);
void sem_scope_resolve(SRun *);
void sem_finalize(SRun *);
void sem_probe_extra(SRun *);
unsigned sem_media_more(SReader *,const BYTE *,DWORD,unsigned,uint32_t *);
unsigned sem_extended(SReader *,const BYTE *,DWORD,unsigned,uint32_t *);
unsigned sem_iso_media(SReader *,const BYTE *,DWORD,uint32_t *);
unsigned sem_zip_kind(SReader *,const BYTE *);
void sem_collect(SRun *);
bool sem_resolved_basic(const SRun *,uint32_t);
bool sem_focused(const SRun *,uint32_t);
bool sem_scope_game(const SRun *,uint32_t);
bool sem_source_evidence(SRun *,uint32_t);
void sem_probe_dat(SRun *);
void sem_external_steam(SRun *);
char *sem_read_fixed_meta(SRun *,const wchar_t *,DWORD,size_t *);
bool sem_meta_begin(SRun *,const wchar_t *,DsGuard *,uint64_t *);
void sem_shader_header(SRun *,uint32_t,bool);
void sem_script_header(SRun *,uint32_t);
void sem_help_header(SRun *,uint32_t);
unsigned sem_pack_header(SReader *,const BYTE *,DWORD,unsigned);
unsigned sem_generic_header(SRun *,uint32_t);
uint64_t sem_installed_releases(const SRun *,const char *,const char *);
bool sem_steam_fields(const char *,char [16],char [512],wchar_t [112],bool *);
unsigned sem_store_code(const char *);
void sem_platforms(SRun *);
bool sem_program_target(SRun *,uint32_t);
void sem_registry(SRun *);
bool sem_clean_title(const wchar_t *);
uint32_t sem_locate(const SRun *,uint32_t,const wchar_t *);
void sem_bind_steam(SRun *,uint32_t,uint32_t,bool);
DWORD sem_prepare_review(SRun *);
void sem_restore_review(SRun *);
void sem_history_apply(SRun *);
void sem_release_pins(SRun *);
void sem_observe_cache(SRun *);
void sem_attach(SRun *,uint32_t,const wchar_t *,unsigned,unsigned,unsigned,unsigned,unsigned);
void sem_mark_locations(SRun *);
uint32_t sem_parent(const SRun *,uint32_t);
void sem_check_paired(SRun *);
void sem_sum(SemVolume *,uint64_t,uint64_t);
#endif
