#include "private.h"
#include <sddl.h>

const wchar_t *ix_mode(unsigned i,bool zh)
{
    static const wchar_t *en[]={L"full",L"incremental",L"auto"};
    static const wchar_t *cn[]={L"完整扫描",L"增量扫描",L"自动选择"};
    return i<=IX_AUTO?(zh?cn[i]:en[i]):L"—";
}
const wchar_t *ix_state(unsigned i,bool zh)
{
    static const wchar_t *en[]={L"absent",L"building",L"valid",L"updating",L"partial",L"stale",L"incompatible",L"rebuild",L"failed"};
    static const wchar_t *cn[]={L"未建立",L"建立中",L"有效",L"更新中",L"部分完成",L"已过期",L"不兼容",L"需要重建",L"更新失败"};
    return i<=IX_FAILED?(zh?cn[i]:en[i]):L"—";
}
const wchar_t *ix_reason(unsigned i,bool zh)
{
    static const wchar_t *en[]={L"journal verified",L"indexing off",L"no valid baseline",L"full requested",
        L"unsupported filesystem",L"journal access denied",L"journal unavailable or disabled",L"journal ID changed",
        L"journal gap",L"invalid journal record",L"multiple or overlapping roots",L"rules or options changed",
        L"periodic verification",L"index I/O or integrity error",L"index busy",L"scope still changing",L"cancelled",
        L"identity mismatch",L"access context changed",L"incomplete coverage",L"index inside scope",L"whole root affected",L"schema changed"};
    static const wchar_t *cn[]={L"日志连续，已复核",L"索引已关闭",L"无有效基线",L"指定完整扫描",L"文件系统不支持",
        L"无日志读取权限",L"变更日志不可用或已禁用",L"日志标识已变",L"日志不连续",L"日志记录不兼容",L"多根或重叠范围",
        L"规则或选项变化",L"定期完整验证",L"索引读写或完整性异常",L"索引被占用",L"范围仍在变化",L"已取消",
        L"身份无法确认",L"访问上下文已变",L"覆盖不完整",L"索引库位于范围内",L"整个范围受影响",L"索引结构变化"};
    return i<IX_REASONS?(zh?cn[i]:en[i]):L"—";
}
static unsigned storage(int rc)
{
    if(rc==SQLITE_INTERRUPT)return IX_CANCEL;
    if(rc==SQLITE_BUSY || rc==SQLITE_LOCKED)return IX_BUSY;
    if(rc==SQLITE_SCHEMA)return IX_SCHEMA;
    return IX_STORAGE;
}
static bool context_key(wchar_t key[128])
{
    HANDLE h=NULL;
    if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&h))return false;
    TOKEN_STATISTICS stats;DWORD n=0;TOKEN_ELEVATION elev;
    union {TOKEN_USER u;BYTE room[sizeof(TOKEN_USER)+SECURITY_MAX_SID_SIZE];} user;
    LPWSTR sid=NULL;
    bool ok=GetTokenInformation(h,TokenStatistics,&stats,sizeof(stats),&n) &&
        GetTokenInformation(h,TokenElevation,&elev,sizeof(elev),&n) &&
        GetTokenInformation(h,TokenUser,&user,sizeof(user),&n) &&
        ConvertSidToStringSidW(user.u.User.Sid,&sid) &&
        swprintf(key,128,L"%ls-%lx-%lx-%lu-%lx-%lx",sid,(DWORD)stats.AuthenticationId.HighPart,
            stats.AuthenticationId.LowPart,elev.TokenIsElevated,(DWORD)stats.ModifiedId.HighPart,stats.ModifiedId.LowPart)>0;
    LocalFree(sid);CloseHandle(h);return ok;
}
static bool query_rules(IxRun *r)
{
    DsRules *rules=NULL;size_t line=0;
    DWORD rc=ds_rules_load(r->options->rules_file,&rules,&line,r->digest);
    ds_rules_free(rules);return !rc;
}
static bool continuous(const IxMark *p,const IxMark *n)
{
    return n->id==p->id && p->next>=n->lowest && p->next>=n->first && p->next<=n->next;
}
static unsigned catch_up(IxRun *r,IxMark *point,bool delta)
{
    if(delta){
        sqlite3_stmt *q=NULL;
        int err=ix_prepare(&r->store,"UPDATE dirs SET dirty=1 WHERE s=? AND hot=1",&q);
        if(!err)err=sqlite3_bind_int64(q,1,r->store.sid);
        if(!err)err=ix_step(q);
        sqlite3_finalize(q);if(err)return storage(err);
    }
    for(int pass=0;pass<5;pass++){
        if(ix_stopped(r->req->cancel))return IX_CANCEL;
        IxMark end={0};ULONGLONG start=ix_millis();
        unsigned why=r->source.query(r->source.context,&end,&r->info.system_error);
        if(!why)why=ix_events(r,point,&end);
        r->info.journal_ms+=ix_millis()-start;
        if(why)return why;
        bool touched=false;
        why=ix_refresh(r,delta,&touched);
        if(why)return why;
        if(!touched)return IX_OK;
    }
    return IX_UNSTABLE;
}
static unsigned update(IxRun *r,DsvmAnalysis *a,IxMark *point,bool delta)
{
    unsigned why=catch_up(r,point,delta);
    if(why)return why;
    if(delta || r->changed){
        dsvm_analysis_free(a);
        ULONGLONG t=ix_millis();int rc=ix_materialize(r,a);
        r->info.load_ms+=ix_millis()-t;
        if(rc)return storage(rc);
    }
    IxMark latest={0};
    why=r->source.query(r->source.context,&latest,&r->info.system_error);
    if(why)return why;
    if(point->id!=latest.id)return IX_CHANGED;
    if(!continuous(point,&latest))return IX_TRUNCATED;
    /* Newer changes remain pending. Never advance past the last inspected boundary. */
    point->first=latest.first;point->lowest=latest.lowest;
    return IX_OK;
}
static bool ready(IxRun *r,const DsvmAnalysis *a)
{
    return hist_complete(a) && !a->unknown_identity && a->root_count==1 && a->dir_count &&
        a->dirs[0].directory.identified && !memcmp(&r->identity,&a->dirs[0].directory.identity,sizeof(r->identity)) &&
        !_wcsicmp(a->roots[0].volume.guid,r->volume.guid) && !memcmp(a->rule_digest,r->digest,32);
}
static unsigned run_index(IxRun *r,DsvmAnalysis *a,unsigned journal)
{
    IxDb *x=&r->store;IxReport *info=&r->info;unsigned why=0;
    int rc=ix_open(x,r->req->database,true,r->req->cancel);
    if(rc)return storage(rc);
    if((rc=ix_exec(x,"BEGIN IMMEDIATE")) || (rc=ix_look(r,&why)))return storage(rc);
    IxMark start={0};
    if(!journal)journal=r->source.query(r->source.context,&start,&info->system_error);
    if(journal)why=journal;
    else if(r->req->mode==IX_FULL)why=IX_FORCED;
    else if(!why && !continuous(&r->saved,&start))why=r->saved.id!=start.id?IX_CHANGED:IX_TRUNCATED;
    if(!why){
        info->actual=IX_DELTA;
        IxMark checkpoint=r->saved;
        why=update(r,a,&checkpoint,true);
        if(!why){
            /* Count untouched final paths, even when several passes visited one folder. */
            if(!info->reused && a->count && a->dir_count==1){
                info->actual=IX_FULL;info->reason=IX_SUBTREE;
            }
            ULONGLONG t=ix_millis();
            rc=ix_publish(r,a,&checkpoint,IX_VALID);
            info->write_ms+=ix_millis()-t;
            return rc?storage(rc):IX_OK;
        }
        dsvm_analysis_free(a);
        if(why==IX_CANCEL || ix_stopped(x->cancel))return IX_CANCEL;
        info->reused=0;
        if((rc=ix_exec(x,"ROLLBACK;BEGIN IMMEDIATE")))return storage(rc);
        unsigned ignored=0;x->sid=0;
        if((rc=ix_look(r,&ignored)))return storage(rc);
        journal=r->source.query(r->source.context,&start,&info->system_error);
        r->changed=false;
    }
    info->actual=IX_FULL;info->reused=0;info->reason=why;
    if(ix_stopped(x->cancel))return IX_CANCEL;
    ULONGLONG read_start=ix_millis();
    dsvm_analyze(&r->root,1,r->options,a);info->examined+=a->count;
    info->metadata_ms+=ix_millis()-read_start;
    if(a->progress.phase==DSVM_STOPPED)return IX_CANCEL;
    if(!ready(r,a))return IX_INCOMPLETE;
    ULONGLONG t=ix_millis();
    if((rc=ix_reset(r)) || (rc=ix_write(r,a,0,false)))return storage(rc);
    info->write_ms+=ix_millis()-t;
    if(!journal){
        why=update(r,a,&start,false);
        if(why)return why;
    }
    t=ix_millis();
    rc=ix_publish(r,a,&start,journal?IX_STALE:IX_VALID);
    info->write_ms+=ix_millis()-t;
    return rc?storage(rc):IX_OK;
}
DsvmPhase ix_run(const wchar_t *path,const DsvmTaskOptions *options,const IxRequest *req,DsvmAnalysis *out,
                 const IxSource *source,const IxScope *expected)
{
    IxRun r={0};DsvmTaskOptions opt=*options;opt.deep=true;opt.direct_only=false;
    ULONGLONG began=ix_millis();r.started=ix_ticks();r.options=&opt;r.req=req;r.info.requested=req->mode;
    wchar_t *root=NULL,*database=NULL;DsGuard guard={0};HANDLE volume=NULL;
    unsigned why=IX_IDENTITY;*out=(DsvmAnalysis){0};
    if(ix_stopped(req->cancel)){why=IX_CANCEL;goto finish;}
    if(ds_path(path,&root) || ds_guard_open(root,0,true,&guard) || !guard.h || guard.h==INVALID_HANDLE_VALUE ||
       !GetFileInformationByHandleEx(guard.h,FileIdInfo,&r.identity,sizeof(r.identity)))goto finish;
    r.root=root;
    wchar_t drive[]={root[4],L':',L'\\',0};
    ds_volume_sample(drive,&r.volume);
    if(!r.volume.guid[0] || r.volume.info_error ||
       (opt.accept_root && !opt.accept_root(0,r.volume.guid,opt.context)))goto finish;
    if(expected && (wcscmp(expected->guid,r.volume.guid) || memcmp(&expected->identity,&r.identity,sizeof(r.identity))))goto finish;
    if(!context_key(r.token)){why=IX_ACCESS;goto finish;}
    if(!query_rules(&r)){why=IX_RULES;goto finish;}
    if(!req->database || ds_path(req->database,&database)){why=IX_STORAGE;goto finish;}
    if(ds_within(root,database,true)){why=IX_SELF;goto finish;}
    unsigned journal=0;
    if(source)r.source=*source;
    else if(_wcsicmp(r.volume.filesystem,L"NTFS"))journal=IX_FS;
    else journal=ix_native(root[4],&volume,&r.source,&r.info.system_error);
    why=run_index(&r,out,journal);
finish:
    ix_close(&r.store);
    if(volume)CloseHandle(volume);
    if(why){
        r.info.reason=why;
        r.info.state=why==IX_SCHEMA?IX_INCOMPATIBLE:why==IX_INCOMPLETE || why==IX_UNSTABLE?IX_PARTIAL:IX_FAILED;
        if(why==IX_CANCEL || ix_stopped(req->cancel)){
            r.info.reused=0;
            dsvm_analysis_free(out);r.info.reason=IX_CANCEL;out->error=ERROR_CANCELLED;out->progress.phase=DSVM_STOPPED;
        }else if(expected && why==IX_IDENTITY){
            dsvm_analysis_free(out);out->error=ERROR_MEDIA_CHANGED;out->progress.phase=DSVM_ERROR;
        }else{
            if(!out->progress.phase || r.info.actual==IX_DELTA || (why!=IX_INCOMPLETE && (!hist_complete(out) || r.changed))){
                dsvm_analysis_free(out);r.info.actual=IX_FULL;r.info.reused=0;
                ULONGLONG read_start=ix_millis();
                dsvm_analyze(&path,1,&opt,out);r.info.examined+=out->count;
                r.info.metadata_ms+=ix_millis()-read_start;
            }
            if((why==IX_UNSTABLE || (why==IX_INCOMPLETE && r.changed)) && out->progress.phase==DSVM_DONE){
                out->progress.phase=DSVM_INCOMPLETE;out->progress.complete=false;
            }
        }
    }
    ds_guard_close(&guard);free(root);free(database);
    if(out->progress.phase==DSVM_STOPPED){r.info.state=IX_FAILED;r.info.reason=IX_CANCEL;}
    r.info.elapsed_ms=ix_millis()-began;out->index=r.info;
    return out->progress.phase;
}
DsvmPhase ix_scan(const wchar_t *const *roots,size_t n,const DsvmTaskOptions *options,const IxRequest *req,DsvmAnalysis *a)
{
    if(req && req->enabled && roots && n==1 && options && !options->duplicates)
        return ix_run(*roots,options,req,a,NULL,NULL);
    ULONGLONG t=ix_millis();
    DsvmPhase phase=dsvm_analyze(roots,n,options,a);
    a->index.requested=req?req->mode:IX_FULL;
    a->index.reason=req && req->enabled && n!=1?IX_SCOPE:IX_OFF;
    a->index.examined=a->count;a->index.elapsed_ms=ix_millis()-t;a->index.metadata_ms=a->index.elapsed_ms;
    return phase;
}
DsvmPhase ix_rebuild(const IxScope *s,const DsvmTaskOptions *opt,const IxRequest *req,DsvmAnalysis *a)
{
    IxRequest q=*req;q.mode=IX_FULL;
    if(!q.enabled){*a=(DsvmAnalysis){0};a->progress.phase=DSVM_ERROR;return DSVM_ERROR;}
    return ix_run(s->path,opt,&q,a,NULL,s);
}
