#include "console.h"
#include "../core/internal.h"
#include "dsvm/semantic.h"
#include <stdlib.h>
#include <wchar.h>

typedef struct {
    volatile LONG64 denied,busy,missing,other,reparse,placeholder,excluded;
} SemanticIssues;
static void watch_issue(const wchar_t *unused,const wchar_t *op,DWORD code,void *context)
{
    SemanticIssues *s=context;
    (void)unused;
    if(!code){
        if(!wcscmp(op,L"excluded"))InterlockedIncrement64(&s->excluded);
        else if(!wcscmp(op,L"reparse"))InterlockedIncrement64(&s->reparse);
        else if(!wcscmp(op,L"placeholder"))InterlockedIncrement64(&s->placeholder);
        return;
    }
    if(code==ERROR_ACCESS_DENIED)InterlockedIncrement64(&s->denied);
    else if(code==ERROR_SHARING_VIOLATION||code==ERROR_LOCK_VIOLATION)InterlockedIncrement64(&s->busy);
    else if(code==ERROR_FILE_NOT_FOUND||code==ERROR_PATH_NOT_FOUND)InterlockedIncrement64(&s->missing);
    else InterlockedIncrement64(&s->other);
}
static bool keep_scanning(const DsvmTaskProgress *p,const wchar_t *path,void *context)
{
    (void)p;(void)path;(void)context;return !cli_stopped();
}
static bool keep_semantic(const SemProgress *p,void *context)
{
    (void)p;(void)context;return !cli_stopped();
}
static void json_text(const wchar_t *s)
{
    wchar_t part[1024];size_t pos=0;
    print(STD_OUTPUT_HANDLE,L"\"");
    while(*s){
        wchar_t ch=*s++;
        if(ch==L'"'||ch==L'\\'){part[pos++]=L'\\';part[pos++]=ch;}
        else if(ch<32||ch>=127){
            swprintf(part+pos,8,L"\\u%04x",(unsigned)ch);
            pos+=6;
        }else part[pos++]=ch;
        if(pos>1000||!*s){part[pos]=0;print(STD_OUTPUT_HANDLE,L"%ls",part);pos=0;}
    }
    print(STD_OUTPUT_HANDLE,L"\"");
}
static bool number(const wchar_t *p,uint32_t max,uint32_t *dest)
{
    if(!*p)return false;
    uint64_t v=0;
    while(*p){
        if(*p<L'0'||*p>L'9')return false;
        v=v*10+(unsigned)(*p++-L'0');if(v>max)return false;
    }
    if(!v)return false;
    *dest=(uint32_t)v;return true;
}
static void quantity(const wchar_t *k,SemAmount a)
{
    print(STD_OUTPUT_HANDLE,L",\"%ls\":{\"files\":%llu,\"bytes\":%llu}",k,a.files,a.bytes);
}
static void volume(SemVolume v)
{
    print(STD_OUTPUT_HANDLE,L"{\"files\":%llu,\"bytes\":%llu,\"charged\":%llu}",v.files,v.bytes,v.charged);
}
static void totals(const wchar_t *k,SemVolume a)
{
    print(STD_OUTPUT_HANDLE,L",\"%ls\":",k);volume(a);
}
static void partition(const wchar_t *k,const SemVolume *d,unsigned n)
{
    print(STD_OUTPUT_HANDLE,L",\"%ls\":[",k);
    for(unsigned i=0;i<n;i++){if(i)print(STD_OUTPUT_HANDLE,L",");volume(d[i]);}
    print(STD_OUTPUT_HANDLE,L"]");
}
static void layers(const DsvmSemantic *o)
{
    static const wchar_t *names[]={L"type",L"format",L"location",L"use",L"detail"};
    print(STD_OUTPUT_HANDLE,L",\"relations_version\":3,\"public_loaded\":%u,\"public_error\":%lu,"
        L"\"public_ids\":%llu,\"public_agree\":%llu,\"public_disagree\":%llu,\"public_ambiguous\":%llu,"
        L"\"public_new\":%llu,\"winget_matches\":%llu,\"winget_codes\":%llu,"
        L"\"stage_valid\":%llu,\"stage_rejected\":%llu,\"stage_lines\":%llu,\"stage_matches\":%llu,"
        L"\"stage_virtual\":%llu,\"stage_collisions\":%llu,\"mod_checked\":%llu,"
        L"\"material_checked\":%llu,\"unity_sets\":%llu,\"wheel_hash_checked\":%llu,\"wheel_digest_mismatch\":%llu",
        (unsigned)o->public_loaded,(unsigned long)o->public_error,o->public_ids,o->public_agree,o->public_disagree,
        o->public_ambiguous,o->public_new,o->winget_matches,o->winget_codes,o->stage_valid,o->stage_rejected,
        o->stage_lines,o->stage_matches,o->stage_virtual,o->stage_collisions,o->mod_checked,o->material_checked,o->unity_sets,
        o->wheel_hash_checked,o->wheel_digest_mismatch);
    print(STD_OUTPUT_HANDLE,L",\"suffix_public\":%llu,\"suffix_ambiguous\":%llu,\"layout_large\":%llu,"
          L"\"layout_broad_rejected\":%llu,\"layout_weak_rejected\":%llu",
          o->suffix_public,o->suffix_ambiguous,o->layout_large,o->layout_broad_rejected,o->layout_weak_rejected);
    print(STD_OUTPUT_HANDLE,L",\"application_hints\":%llu",o->application_hints);
    print(STD_OUTPUT_HANDLE,L",\"directory_public\":%llu,\"directory_hints\":%llu",o->directory_public,o->directory_hints);
    print(STD_OUTPUT_HANDLE,L",\"engine_proposals\":%llu,\"engine_multiple\":%llu,\"engine_agree\":%llu,\"engine_review\":%llu",
        o->engine_proposals,o->engine_multiple,o->engine_agree,o->engine_review);
    static const wchar_t *parts[]={L"unattributed",L"verified",L"candidate",L"location_only",L"conflict"};
    print(STD_OUTPUT_HANDLE,L",\"membership_space\":{");
    for(unsigned j=0;j<SA_COUNT;j++){
        print(STD_OUTPUT_HANDLE,L"%ls\"%ls\":",j?L",":L"",parts[j]);volume(o->attribution[j]);
    }
    print(STD_OUTPUT_HANDLE,L"}");
    totals(L"allocation_known",o->allocation[SA_ALLOCATED]);
    totals(L"allocation_unknown",o->allocation[SA_ALLOCATION_UNKNOWN]);
    totals(L"allocation_alias",o->allocation[SA_ALREADY_COUNTED]);
    totals(L"owner_verified",o->owners.checked);totals(L"owner_inferred",o->owners.likely);
    totals(L"owner_conflict",o->owners.conflict);totals(L"owner_unresolved",o->owners.missing);
    totals(L"module_verified",o->modules.checked);totals(L"module_conflict",o->modules.conflict);
    print(STD_OUTPUT_HANDLE,L",\"wheel_hash_bytes\":%llu,\"wheel_equivalent\":%llu,\"wheel_mismatch\":%llu",
        o->wheel_hash_bytes,o->wheel_equivalent,o->wheel_mismatch);
    totals(L"all_paths",o->eligible);totals(L"confirmed_install",o->scope_confirmed);
    totals(L"any_conflict",o->any_conflict);totals(L"pending_use",o->unclassified);
    totals(L"location_without_use",o->scoped_data);totals(L"tracks",o->media_tracks);
    totals(L"legacy_usage",o->legacy_usage);totals(L"legacy_format",o->legacy_format);
    print(STD_OUTPUT_HANDLE,L",\"levels\":[");
    for(unsigned k=0;k<SL_COUNT;k++){
        const SemCoverage *c=o->levels+k;
        print(STD_OUTPUT_HANDLE,L"%ls{\"dimension\":\"%ls\"",k?L",":L"",names[k]);
        totals(L"checked",c->checked);totals(L"likely",c->likely);totals(L"hint",c->hint);
        totals(L"missing",c->missing);totals(L"conflict",c->conflict);totals(L"review",c->review);
        print(STD_OUTPUT_HANDLE,L"}");
    }
    print(STD_OUTPUT_HANDLE,L"],\"root_matches\":%llu,\"registry_matches\":%llu,\"root_overrides\":%llu,"
        L"\"location_conflicts\":%llu,\"shared_locations\":%llu,\"paired_checks\":%llu,"
        L"\"history_hits\":%llu,\"history_invalidated\":%llu,\"catalog_reads\":%llu,\"pinned_parent_reuse\":%llu,\"focus_retained\":%llu",
        o->root_matches,o->registry_matches,o->root_overrides,o->scope_conflicts,o->shared_scopes,o->peer_checks,
        o->history_hits,o->history_skipped,o->scope_lookups,o->parent_reuses,o->focus_retained);
    partition(L"use_basis",o->use_basis,SB_COUNT);partition(L"scope_basis",o->scope_basis,SB_COUNT);
    partition(L"format_volume",o->format_volume,SF_COUNT);
    print(STD_OUTPUT_HANDLE,L",\"inventory_only\":%u,\"layout_loaded\":%u,\"layout_error\":%lu,"
          L"\"layout_directories\":%llu,\"layout_files\":%llu,\"layout_locations\":%llu,"
          L"\"layout_ties\":%llu,\"layout_unresolved\":%llu,"
          L"\"layout_documents\":%llu,\"layout_bytes\":%llu",
          (unsigned)o->inventory_only,(unsigned)(o->layout_index!=NULL),(unsigned long)o->layout_error,
          o->layout_directories,o->layout_files,o->layout_locations,o->layout_ties,o->layout_unresolved,o->layout_documents,o->layout_bytes);
    partition(L"location_groups",o->groups,SG_COUNT);partition(L"types",o->types,STY_COUNT);partition(L"uses",o->uses,SU_COUNT);
}
static void fields(const DsvmAnalysis *a,const DsvmSemantic *s,uint32_t i,bool paths)
{
    const SemFile *r=s->rows+i;const SemLocation *loc=&s->dirs[a->entries[i].directory].loc;
    print(STD_OUTPUT_HANDLE,L",\"scope\":%u,\"user\":%u,\"publisher\":%u,\"group\":%u,"
          L"\"assessed_mode\":%u,\"source_platform\":%u,\"peer\":%u,\"extra\":%u,\"folder_flags\":%u,\"charged\":%llu,\"layers\":[",
          r->scope,r->user,r->publisher,(unsigned)r->kind,(unsigned)r->assessed,(unsigned)r->platform,r->peer,(unsigned)r->extra,loc->attributes,sem_charge(a,i));
    for(unsigned k=0;k<SL_COUNT;k++){
        SemFact f=r->facts[k];
        print(STD_OUTPUT_HANDLE,L"%ls{\"value\":%u,\"basis\":%u,\"trust\":%u,\"conflict\":%u,\"review\":%u}",
              k?L",":L"",(unsigned)f.value,(unsigned)f.basis,sem_trust(f),(unsigned)sem_conflict(f),(unsigned)((f.state&ST_REVIEW)!=0));
    }
    print(STD_OUTPUT_HANDLE,L"]");
    print(STD_OUTPUT_HANDLE,L",\"allocation_state\":%u,\"membership_state\":%u,\"directory_majority_use\":%u",
        sem_allocation(a,i),sem_attribution(r),sem_majority(s->dirs+a->entries[i].directory));
    print(STD_OUTPUT_HANDLE,L",\"suffix_hint\":%u,\"directory_hint_id\":%u,\"store_kind\":%u",
        (unsigned)r->public_hint,(unsigned)r->directory_hint,(unsigned)r->store_kind);
    print(STD_OUTPUT_HANDLE,L",\"evidence_flags\":%u,\"known_folder\":%u,\"specialization\":%u,\"catalog_state\":%u",
        r->checks,(unsigned)r->known_folder,(unsigned)r->artifact,(unsigned)(r->scope?s->products[r->scope-1].catalog:0));
    for(unsigned k=0;k<2;k++){
        SemFact f=k?r->module_fact:r->owner_fact;
        print(STD_OUTPUT_HANDLE,L",\"%ls\":{\"value\":%u,\"basis\":%u,\"trust\":%u,\"conflict\":%u}",
            k?L"module_evidence":L"product_evidence",(unsigned)f.value,(unsigned)f.basis,sem_trust(f),(unsigned)sem_conflict(f));
    }
    print(STD_OUTPUT_HANDLE,L",\"layout_candidate\":%u,\"layout_location_only\":%u",
          paths?(unsigned)r->layout_rule:0u,paths?(unsigned)sem_layout_location(s,r):0u);
    if(paths){
        print(STD_OUTPUT_HANDLE,L",\"layout_id\":\"%hs\",\"layout_hint\":",sem_layout_id(s,r->layout_rule));
        json_text(sem_layout_label(s,r->layout_rule,true));
        print(STD_OUTPUT_HANDLE,L",\"layout_evidence\":");json_text(sem_layout_basis(s,r->layout_rule,true));
        print(STD_OUTPUT_HANDLE,L",\"file_product\":");json_text(sem_relation_name(s,r->owner_fact,true));
        print(STD_OUTPUT_HANDLE,L",\"module_title\":");json_text(sem_relation_name(s,r->module_fact,true));
        print(STD_OUTPUT_HANDLE,L",\"store_type\":");json_text(sem_store_kind(r->store_kind,true));
        print(STD_OUTPUT_HANDLE,L",\"directory_word\":");json_text(sem_directory_hint(r->directory_hint,true));
        print(STD_OUTPUT_HANDLE,L",\"engine_check\":");json_text(sem_engine_note(r,true));
        print(STD_OUTPUT_HANDLE,L",\"catalog_note\":");json_text(sem_catalog_note(s,r,true));
        print(STD_OUTPUT_HANDLE,L",\"support\":");json_text(sem_special(r,true));
        print(STD_OUTPUT_HANDLE,L",\"need\":");json_text(sem_need(r,true));
        wchar_t desc[520];sem_description(s,r,true,desc,ARRAYSIZE(desc));
        print(STD_OUTPUT_HANDLE,L",\"description\":");json_text(desc);
        print(STD_OUTPUT_HANDLE,L",\"scope_title\":");json_text(sem_scope_title(s,r->scope));
        print(STD_OUTPUT_HANDLE,L",\"publisher_name\":");json_text(sem_product_name(s,r->publisher));
        print(STD_OUTPUT_HANDLE,L",\"platform_title\":");json_text(sem_platform_name(r->platform));
        print(STD_OUTPUT_HANDLE,L",\"layer_names\":[");
        for(unsigned k=0;k<SL_COUNT;k++){if(k)print(STD_OUTPUT_HANDLE,L",");json_text(sem_fact_name(s,r,k,true));}
        print(STD_OUTPUT_HANDLE,L"]");
    }
}
static bool set_focus(const DsvmAnalysis *a,const wchar_t *target,SemOptions *options)
{
    if(!target)return true;
    wchar_t *full=NULL;
    if(ds_path(target,&full))return false;
    size_t n=options->focus_file?a->count:a->dir_count;
    unsigned matches=0;
    for(uint32_t i=0;i<n;i++){
        const wchar_t *p=options->focus_file?a->entries[i].file.path:a->dirs[i].directory.path;
        if(CompareStringOrdinal(full,-1,p,-1,TRUE)==CSTR_EQUAL){options->focus=i;matches++;}
    }
    free(full);return matches==1;
}
static void row_json(const DsvmAnalysis *a,const DsvmSemantic *s,uint32_t i,bool paths)
{
    const DsvmFile *f=&a->entries[i].file;
    const SemFile *r=&s->rows[i];
    print(STD_OUTPUT_HANDLE,L"%ls{\"id\":%u,\"size\":%llu,\"flags\":%u,\"role_id\":%u,\"proposal\":%u,"
          L"\"confidence_permille\":%u,\"request\":%u,\"mask\":%u,\"dir\":%llu,\"reason\":",
          i?L",":L"",i,f->logical_bytes,r->evidence,(unsigned)r->purpose,(unsigned)r->proposal,
          (unsigned)r->score,(unsigned)r->request,(unsigned)r->candidates,(uint64_t)a->entries[i].directory);
    json_text(sem_reason_name(r->reason,false));
    print(STD_OUTPUT_HANDLE,L",\"lrm_role\":%u,\"lrm_confidence\":%u,\"lrm_pass\":%u,\"request_state\":%u,\"origin\":%u",
          (unsigned)r->lrm_role,(unsigned)r->lrm_score,(unsigned)r->lrm_pass,(unsigned)r->requested,(unsigned)r->origin);
    print(STD_OUTPUT_HANDLE,L",\"representative\":%u,\"directory_hint\":%u,\"scene\":%u,\"direct_mask\":%u",r->representative,
          (unsigned)s->dirs[a->entries[i].directory].hint,(unsigned)s->dirs[a->entries[i].directory].scene,
          (unsigned)s->dirs[a->entries[i].directory].signals);
    print(STD_OUTPUT_HANDLE,L",\"format\":");json_text(r->format?sem_format_name(r->format):L"");
    print(STD_OUTPUT_HANDLE,L",\"hint\":");json_text(r->hint?sem_format_name(r->hint):L"");
    print(STD_OUTPUT_HANDLE,L",\"purpose\":");json_text(sem_role_name(r->purpose,false));
    print(STD_OUTPUT_HANDLE,L",\"member\":%u,\"context\":%u,\"product\":%u",r->member,r->context,r->product);
    print(STD_OUTPUT_HANDLE,L",\"platform\":");json_text(r->context&&(r->evidence&SE_STEAM)?L"Steam":L"");
    print(STD_OUTPUT_HANDLE,L",\"component\":");json_text(sem_component_name(r,s->dirs+a->entries[i].directory,false));
    print(STD_OUTPUT_HANDLE,L",\"basis\":{\"format\":");json_text(sem_field_basis(r,SEM_FORMAT_FIELD,false));
    print(STD_OUTPUT_HANDLE,L",\"membership\":");json_text(sem_field_basis(r,SEM_OWNER_FIELD,false));
    print(STD_OUTPUT_HANDLE,L",\"context\":");json_text(sem_field_basis(r,SEM_SCOPE_FIELD,false));
    print(STD_OUTPUT_HANDLE,L",\"purpose\":");json_text(sem_field_basis(r,SEM_ROLE_FIELD,false));
    print(STD_OUTPUT_HANDLE,L"}");
    fields(a,s,i,paths);
    if(paths){
        print(STD_OUTPUT_HANDLE,L",\"application_title\":");json_text(sem_app_title(s,r->context));
        print(STD_OUTPUT_HANDLE,L",\"path\":");json_text(f->path);
        print(STD_OUTPUT_HANDLE,L",\"member_name\":");json_text(sem_product_name(s,r->member));
        print(STD_OUTPUT_HANDLE,L",\"context_name\":");json_text(sem_product_name(s,r->context));
        print(STD_OUTPUT_HANDLE,L",\"product_name\":");json_text(sem_product_name(s,r->product));
    }
    print(STD_OUTPUT_HANDLE,L"}");
}
int semantic_cli(int argc,wchar_t **argv)
{
    if(argc<3||!*argv[2]||!wcsncmp(argv[2],L"--",2))return 2;
    SemOptions options={0};options.progress=keep_semantic;
    const wchar_t *roots[64]={argv[2]};size_t nroots=1;
    bool rows=false,paths=false,reuse=false,device_set=false;
    const wchar_t *focus=NULL;
    uint32_t budget=0,cap=0;
    for(int i=3;i<argc;i++){
        if(!wcscmp(argv[i],L"--root")&&i+1<argc){
            if(nroots>=64||!*argv[i+1]||!wcsncmp(argv[i+1],L"--",2))return 2;
            roots[nroots++]=argv[++i];
        }else if(!wcscmp(argv[i],L"--mode")&&i+1<argc){
            const wchar_t *mode=argv[++i];
            if(!wcscmp(mode,L"basic"))options.mode=SEM_BASIC;
            else if(!wcscmp(mode,L"smart"))options.mode=SEM_SMART;
            else if(!wcscmp(mode,L"deep"))options.mode=SEM_DEEP;
            else return 2;
        }else if((!wcscmp(argv[i],L"--backend")||!wcscmp(argv[i],L"--accelerator"))&&i+1<argc&&!device_set){
            device_set=true;
            const wchar_t *preference=argv[++i];
            if(!wcscmp(preference,L"auto"))options.accelerator=SEM_AUTO;
            else if(!wcscmp(preference,L"cpu"))options.accelerator=SEM_CPU;
            else if(!wcscmp(preference,L"cuda"))options.accelerator=SEM_CUDA;
            else return 2;
        }else if(!wcscmp(argv[i],L"--rows"))rows=true;
        else if(!wcscmp(argv[i],L"--paths"))paths=rows=true;
        else if(!wcscmp(argv[i],L"--metadata-only"))options.metadata_only=true;
        else if(!wcscmp(argv[i],L"--reuse"))reuse=true;
        else if(!wcscmp(argv[i],L"--focus-file")&&i+1<argc&&!focus){focus=argv[++i];options.focus_file=true;}
        else if(!wcscmp(argv[i],L"--focus-dir")&&i+1<argc&&!focus){focus=argv[++i];options.focus_dir=true;}
        else if(!wcscmp(argv[i],L"--inventory-only"))options.inventory_only=true;
        else if(!wcscmp(argv[i],L"--no-public"))options.disable_public=true;
        else if(!wcscmp(argv[i],L"--legacy-layers"))options.legacy_layers=true;
        else if(!wcscmp(argv[i],L"--no-so"))options.disable_so=true;
        else if(!wcscmp(argv[i],L"--no-lrm"))options.disable_lrm=true;
        else if(!wcscmp(argv[i],L"--no-cache"))options.no_cache=true;
        else if(!wcscmp(argv[i],L"--budget-ms")&&i+1<argc){if(!number(argv[++i],86400000,&budget))return 2;}
        else if(!wcscmp(argv[i],L"--probes")&&i+1<argc){if(!number(argv[++i],10000000,&options.max_probes))return 2;}
        else if(!wcscmp(argv[i],L"--max-lrm")&&i+1<argc){if(!number(argv[++i],4096,&options.max_lrm))return 2;}
        else if(!wcscmp(argv[i],L"--read-mib")&&i+1<argc){if(!number(argv[++i],4096,&cap))return 2;}
        else return 2;
    }
    if((focus&&options.mode!=SEM_DEEP)||(reuse&&options.no_cache))return 2;
    if(options.metadata_only)options.disable_so=options.disable_lrm=true;
    ULONGLONG start=GetTickCount64();
    options.deadline=start+(budget?budget:(options.mode==SEM_DEEP?900000u:600000u));
    if(cap)options.max_read_bytes=(uint64_t)cap<<20;
    DsvmAnalysis a={0};
    DsvmTaskOptions scan={0};scan.deep=true;scan.parallel_metadata=true;scan.progress=keep_scanning;
    SemanticIssues issues={0};scan.issue=watch_issue;scan.context=&issues;
    DsvmPhase phase=dsvm_analyze(roots,nroots,&scan,&a);
    ULONGLONG scan_time=GetTickCount64()-start;
    if(phase!=DSVM_DONE&&phase!=DSVM_INCOMPLETE){
        print(STD_ERROR_HANDLE,L"semantic scan incomplete: %lu\n",a.error);
        dsvm_analysis_free(&a);return phase==DSVM_STOPPED?130:1;
    }
    DsvmSemantic s={0};
    if(!set_focus(&a,focus,&options)){dsvm_analysis_free(&a);return 2;}
    DsvmSemantic history={0};SemHistory prior={&a,&history};
    DWORD error=0;
    if(reuse){
        SemOptions initial=options;
        if(initial.mode==SEM_DEEP)initial.mode=SEM_SMART;
        initial.focus_file=false;initial.focus_dir=false;
        error=dsvm_semantic(&a,&initial,&history);options.history=&prior;
    }
    if(!error)error=dsvm_semantic(&a,&options,&s);
    dsvm_semantic_free(&history);
    if(error){
        print(STD_ERROR_HANDLE,L"semantic analysis failed: %lu\n",error);
        dsvm_semantic_free(&s);dsvm_analysis_free(&a);return error==ERROR_CANCELLED?130:1;
    }
    print(STD_OUTPUT_HANDLE,L"{\"version\":1,\"mode\":\"%ls\",\"files\":%llu,\"dirs\":%llu,\"logical\":%llu,"
          L"\"objects\":%llu,\"allocated\":%llu,\"partial\":%u,\"scan_errors\":%llu,\"skipped_paths\":%llu,"
          L"\"scan_ms\":%llu,\"semantic_ms\":%llu,\"wall_ms\":%llu,\"limited\":%u,"
          L"\"dkb\":%u,\"so\":%u,\"lrm\":%u,\"dkb_error\":%lu,\"so_error\":%lu,\"lrm_error\":%lu,"
          L"\"probes\":%llu,\"read_bytes\":%llu,\"denied\":%llu,\"skipped\":%llu,"
          L"\"mixed_dirs\":%llu,\"overrides\":%llu,\"isolated\":%llu,"
          L"\"so_candidates\":%llu,\"so_calls\":%llu,\"so_accepted\":%llu,"
          L"\"lrm_candidates\":%llu,\"lrm_calls\":%llu,\"lrm_accepted\":%llu,"
          L"\"lrm_ms\":%llu,\"lrm_peak_bytes\":%llu,\"stages_ms\":[",
          s.mode==SEM_DEEP?L"deep":s.mode==SEM_SMART?L"smart":L"basic",
          (uint64_t)s.count,(uint64_t)s.dir_count,a.progress.logical,a.objects,a.unique_allocated,
          (unsigned)(phase!=DSVM_DONE),a.progress.errors,a.progress.skipped_dirs+a.progress.skipped_files,
          scan_time,s.elapsed_ms,GetTickCount64()-start,(unsigned)s.limited,(unsigned)s.dkb,(unsigned)s.so,(unsigned)s.lrm,
          s.dkb_error,s.so_error,s.lrm_error,s.probes,s.bytes_read,s.denied,s.skipped,s.mixed_dirs,s.overrides,s.isolated,
          s.so_candidates,s.so_calls,s.so_accepted,s.lrm_candidates,s.lrm_calls,s.lrm_accepted,s.lrm_ms,s.lrm_peak_bytes);
    for(unsigned k=0;k<SEM_FINISHED;k++)print(STD_OUTPUT_HANDLE,L"%ls%llu",k?L",":L"",s.stage_ms[k]);
    print(STD_OUTPUT_HANDLE,L"]");
    print(STD_OUTPUT_HANDLE,L",\"groups\":%llu,\"bottom_up\":%llu,\"boundaries\":%llu,\"directory_supported\":%llu,\"context_accepted\":%llu",
          s.grouped,s.bottom_up,s.barriers,s.dir_supported,s.context_accepted);
    print(STD_OUTPUT_HANDLE,L",\"so_pass\":%llu",s.so_pass);
    print(STD_OUTPUT_HANDLE,L",\"lrm_backend\":%u,\"lrm_limited\":%u,\"lrm_load_ms\":%llu,\"lrm_scored\":%llu,"
        L"\"lrm_pass\":%llu,\"lrm_requests\":%llu,\"lrm_checked\":%llu,\"lrm_new_evidence\":%llu,\"lrm_tokens\":%llu",
        s.lrm_backend,(unsigned)s.lrm_limited,s.lrm_load_ms,s.lrm_scored,s.lrm_pass,s.lrm_requests,s.lrm_checked,s.lrm_new_evidence,s.lrm_tokens);
    print(STD_OUTPUT_HANDLE,L",\"roots\":%llu,\"reasons\":[",(uint64_t)a.root_count);
    for(unsigned k=0;k<SR_COUNT;k++){
        print(STD_OUTPUT_HANDLE,L"%ls{\"id\":%u,\"files\":%llu,\"bytes\":%llu,\"reason\":",k?L",":L"",k,s.reasons[k].files,s.reasons[k].bytes);
        json_text(sem_reason_name(k,false));print(STD_OUTPUT_HANDLE,L"}");
    }
    print(STD_OUTPUT_HANDLE,L"]");
    print(STD_OUTPUT_HANDLE,L",\"scan_issues\":{\"access_denied\":%lld,\"sharing_or_lock\":%lld,\"missing\":%lld,\"other_errors\":%lld,"
          L"\"reparse\":%lld,\"placeholder\":%lld,\"skipped_files\":%llu,\"skipped_dirs\":%llu}",
          issues.denied,issues.busy,issues.missing,issues.other,issues.reparse,issues.placeholder,
          a.progress.skipped_files,a.progress.skipped_dirs);
    quantity(L"format_hint",s.format_hint);quantity(L"role_hint",s.role_hint);
    quantity(L"folder_hint",s.folder_hint);quantity(L"application",s.application);
    quantity(L"format",s.format);quantity(L"member",s.member);quantity(L"product",s.product);quantity(L"purpose",s.purpose);
    quantity(L"unresolved",s.unresolved);quantity(L"conflict",s.conflict);quantity(L"aliases",s.aliases);
    quantity(L"mixed",s.mixed);quantity(L"shared",s.shared);
    print(STD_OUTPUT_HANDLE,L",\"roles\":[");
    for(unsigned k=0;k<SEM_ROLE_COUNT;k++)
        print(STD_OUTPUT_HANDLE,L"%ls{\"role\":\"%ls\",\"files\":%llu,\"bytes\":%llu}",k?L",":L"",sem_role_name(k,false),s.roles[k].files,s.roles[k].bytes);
    print(STD_OUTPUT_HANDLE,L"]");
    print(STD_OUTPUT_HANDLE,L",\"research_exclusions\":%lld,\"product_version\":\"1.1.0\",\"layer_schema\":2",issues.excluded);
    print(STD_OUTPUT_HANDLE,L",\"lrm_preference\":\"%ls\",\"lrm_execution\":\"%ls\",\"lrm_device\":",
          s.accelerator==SEM_CPU?L"cpu":s.accelerator==SEM_CUDA?L"cuda":L"auto",
          s.lrm_gpu_calls&&s.lrm_cpu_calls?L"mixed":s.lrm_gpu_calls?L"cuda":s.lrm_cpu_calls?L"cpu":L"none");
    wchar_t device[96]={0};
    for(unsigned k=0;k<95&&s.lrm_device.device[k];++k)device[k]=(wchar_t)(unsigned char)s.lrm_device.device[k];
    json_text(device);
    wchar_t gpu_name[96]={0};
    for(unsigned k=0;k<95&&s.lrm_cuda_info.device[k];++k)gpu_name[k]=(wchar_t)(unsigned char)s.lrm_cuda_info.device[k];
    print(STD_OUTPUT_HANDLE,L",\"lrm_gpu_load_ms\":%u,\"lrm_cpu_load_ms\":%u,\"lrm_gpu_device\":",
          s.lrm_gpu_load_ms,s.lrm_cpu_load_ms);
    json_text(gpu_name);
    print(STD_OUTPUT_HANDLE,L",\"lrm_gpu_layers\":%u,\"lrm_total_layers\":%u,\"lrm_lora\":%u,\"lrm_cuda_driver\":%u,"
          L"\"lrm_compute\":%u,\"lrm_gpu_free_mib\":%u,\"lrm_gpu_total_mib\":%u,"
          L"\"lrm_attempts\":%u,\"lrm_gpu_calls\":%u,\"lrm_cpu_calls\":%u,\"lrm_retry_ms\":%llu,"
          L"\"lrm_gpu_error\":%u,\"lrm_fallback\":%u,\"lrm_fallback_reason\":",
          s.lrm_cuda_info.layers,s.lrm_device.total_layers,s.lrm_device.adapter,s.lrm_cuda_info.driver,
          s.lrm_cuda_info.cc,s.lrm_cuda_info.free_mib,s.lrm_cuda_info.total_mib,s.lrm_attempts,s.lrm_gpu_calls,
          s.lrm_cpu_calls,s.lrm_retry_ms,s.lrm_gpu_error,s.lrm_fallback);
    json_text(sem_gpu_issue(s.lrm_fallback,false));
    layers(&s);
    if(rows){
        print(STD_OUTPUT_HANDLE,L",\"rows\":[");
        for(uint32_t i=0;i<s.count&&!cli_stopped()&&!cli_output_failed();i++)row_json(&a,&s,i,paths);
        print(STD_OUTPUT_HANDLE,L"]");
    }
    print(STD_OUTPUT_HANDLE,L"}\n");
    dsvm_semantic_free(&s);dsvm_analysis_free(&a);
    return cli_stopped()?130:cli_output_failed()?1:phase==DSVM_DONE?0:3;
}
