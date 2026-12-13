#include "private.h"
static const char list[]=
"SELECT id,strftime('%Y-%m-%d %H:%M:%S',start/10000000-11644473600,'unixepoch','localtime') AS time,scope,phase,complete,files,dirs,logical,allocation,unknown_alloc,"
"(finish-start)/10000 AS duration_ms,(SELECT group_concat(drive||' '||label,' / ') FROM (SELECT DISTINCT drive,label FROM roots WHERE s=id)) AS drives,"
"(SELECT group_concat(DISTINCT volume) FROM roots WHERE s=id) AS volumes,errors,skips,mode,start AS start_utc_filetime,finish AS finish_utc_filetime "
"FROM snapshots WHERE (:a=0 OR id=:a) AND (:q='' OR instr(lower(scope),lower(:q))>0) AND (:v='' OR EXISTS(SELECT 1 FROM roots WHERE s=id AND (volume=:v OR drive=:v))) "
"ORDER BY CASE WHEN :o=1 THEN start END ASC,start DESC,id DESC LIMIT :lim OFFSET :off";
static const char roots[]="SELECT drive,label,volume,fs,path,key,total,used,free FROM roots WHERE s=:a ORDER BY key LIMIT :lim OFFSET :off";
static const char inspect[]=
"SELECT id,scope,version,data_version,phase,complete,resolved,mode,policy,hex(rules) AS rules_sha256,start AS start_utc_filetime,finish AS end_utc_filetime,"
"files AS paths,(SELECT count(*) FROM objects WHERE s=id) AS observed_objects,dirs,logical AS path_logical,allocation AS path_known_allocation,unknown_alloc,errors,skips,created AS created_utc_filetime FROM snapshots WHERE id=:a";
static const char summary[]=
"WITH totals AS(SELECT s,sum(logical) sz,sum(alloc) al,count(*) objects,sum(alloc IS NULL) missing,sum(NOT strong) weak FROM obs GROUP BY s),"
"counts AS(SELECT count(*) FILTER(WHERE kind='added') added,count(*) FILTER(WHERE kind='removed') removed,count(*) FILTER(WHERE kind IN ('renamed','moved','moved-renamed')) moved,"
"count(*) FILTER(WHERE kind='size') resized,count(*) FILTER(WHERE kind='metadata') meta,count(*) FILTER(WHERE confidence<>'identity' OR kind IN ('link-unobserved','link-observed')) uncertain,"
"count(*) FILTER(WHERE kind='link-added') link_add,count(*) FILTER(WHERE kind='link-removed') link_remove FROM ev) "
"SELECT :full AS coverage_complete,added,CASE WHEN :full THEN removed END AS removed,moved,resized,meta AS metadata,uncertain,link_add,link_remove,"
"CASE WHEN :full THEN coalesce((SELECT sum(o.logical) FROM ev JOIN obs o ON o.s=:b AND o.n=ev.b WHERE kind='added'),0) END AS added_bytes,"
"CASE WHEN :full THEN coalesce((SELECT sum(o.logical) FROM ev JOIN obs o ON o.s=:a AND o.n=ev.a WHERE kind='removed'),0) END AS removed_bytes,"
"CASE WHEN :full AND coalesce(x.weak,0)+coalesce(y.weak,0)=0 THEN coalesce(y.sz,0)-coalesce(x.sz,0) END AS net_logical,"
"CASE WHEN :full AND coalesce(x.weak,0)+coalesce(y.weak,0)+coalesce(x.missing,0)+coalesce(y.missing,0)=0 THEN coalesce(y.al,0)-coalesce(x.al,0) END AS net_allocation,"
"coalesce(x.missing,0) old_unknown_alloc,coalesce(y.missing,0) new_unknown_alloc,coalesce(x.objects,0) old_objects,coalesce(y.objects,0) new_objects,"
"(SELECT files FROM snapshots WHERE id=:a) old_paths,(SELECT files FROM snapshots WHERE id=:b) new_paths,"
"CASE WHEN :full AND coalesce(x.weak,0)+coalesce(y.weak,0)=0 THEN coalesce(y.al,0)-coalesce(x.al,0) END AS known_allocation_subtotal_delta "
"FROM counts LEFT JOIN totals x ON x.s=:a LEFT JOIN totals y ON y.s=:b";
static const char events[]=
"SELECT e.kind,e.confidence,e.oldpath,e.newpath,x.logical old_bytes,y.logical new_bytes,y.logical-x.logical size_delta,x.alloc old_alloc,y.alloc new_alloc,"
"x.mtime old_mtime,y.mtime new_mtime,x.attrs old_attrs,y.attrs new_attrs,x.usage old_usage,y.usage new_usage,x.format old_format,y.format new_format "
"FROM ev e LEFT JOIN obs x ON x.s=:a AND x.n=e.a LEFT JOIN obs y ON y.s=:b AND y.n=e.b "
"WHERE (:d='' OR substr(e.oldkey,1,length(rtrim(:d,'\\'))+1)=rtrim(:d,'\\')||'\\' OR substr(e.newkey,1,length(rtrim(:d,'\\'))+1)=rtrim(:d,'\\')||'\\') "
"AND (:q='' OR e.kind=:q) AND (:find='' OR instr(lower(e.oldpath),lower(:find)) OR instr(lower(e.newpath),lower(:find)) OR instr(e.kind,lower(:find))) "
"ORDER BY CASE WHEN :o=1 THEN abs(y.logical-x.logical) END DESC,CASE WHEN :o=2 THEN coalesce(e.newpath,e.oldpath) END,e.rowid LIMIT :lim OFFSET :off";
static const char dirs[]=
"WITH x AS(SELECT * FROM dirs WHERE s=:a),y AS(SELECT * FROM dirs WHERE s=:b),"
"diff AS(SELECT coalesce(y.path,x.path) path,coalesce(y.key,x.key) key,CASE WHEN NOT EXISTS(SELECT 1 FROM objects WHERE s IN (:a,:b) AND NOT strong) THEN coalesce(y.unique_size,0)-coalesce(x.unique_size,0) END unique_growth,"
"coalesce(y.logical,0)-coalesce(x.logical,0) path_growth,coalesce(y.files,0)-coalesce(x.files,0) file_delta,"
"coalesce(y.unique_alloc,0)-coalesce(x.unique_alloc,0) known_alloc_growth,coalesce(x.unknown_alloc,0)+coalesce(y.unknown_alloc,0) unknown_alloc,coalesce(p.n,0) added "
"FROM x FULL OUTER JOIN y ON x.key=y.key LEFT JOIN plus p ON p.d=y.n) "
"SELECT path,key,unique_growth,path_growth,file_delta,known_alloc_growth,unknown_alloc,added FROM diff WHERE :full AND (:find='' OR instr(lower(path),lower(:find))) "
"ORDER BY CASE WHEN :o=0 THEN unique_growth END DESC,CASE WHEN :o=1 THEN unique_growth END ASC,CASE WHEN :o=2 THEN added END DESC,key LIMIT :lim OFFSET :off";
static const char trend[]=
"SELECT t.id,t.start,t.complete,t.logical,t.allocation,t.unknown_alloc,"
"(SELECT CASE WHEN count(total)=count(*) THEN sum(total) END FROM(SELECT max(total) total FROM roots WHERE s=t.id GROUP BY volume)) total,"
"(SELECT CASE WHEN count(used)=count(*) THEN sum(used) END FROM(SELECT max(used) used FROM roots WHERE s=t.id GROUP BY volume)) used,"
"(SELECT CASE WHEN count(free)=count(*) THEN sum(free) END FROM(SELECT max(free) free FROM roots WHERE s=t.id GROUP BY volume)) free "
"FROM snapshots t JOIN snapshots base ON base.id=:a WHERE t.resolved AND base.resolved AND base.policy=t.policy AND (base.mode>0)=(t.mode>0) AND base.rules=t.rules AND base.data_version=t.data_version "
"AND NOT EXISTS(SELECT key,volume FROM roots WHERE s=t.id EXCEPT SELECT key,volume FROM roots WHERE s=base.id) AND NOT EXISTS(SELECT key,volume FROM roots WHERE s=base.id EXCEPT SELECT key,volume FROM roots WHERE s=t.id) "
"ORDER BY t.start,t.id LIMIT :lim OFFSET :off";
static const char overview[]=
"WITH fullvol AS(SELECT s.*,r.volume FROM snapshots s JOIN roots r ON r.s=s.id AND r.key=r.volume WHERE s.complete AND s.resolved AND (SELECT count(*) FROM roots WHERE roots.s=s.id)=1),"
"series AS(SELECT volume,id,start,scope,logical-lag(logical) OVER w logical_delta,"
"CASE WHEN unknown_alloc=0 AND lag(unknown_alloc) OVER w=0 THEN allocation-lag(allocation) OVER w END allocation_delta "
"FROM fullvol WINDOW w AS(PARTITION BY volume,policy,data_version,(mode>0),rules ORDER BY start,id)),"
"latest AS(SELECT *,row_number() OVER(PARTITION BY volume ORDER BY start DESC,id DESC) n FROM series) "
"SELECT volume,start,logical_delta,allocation_delta,scope FROM latest WHERE n=1 LIMIT :lim OFFSET :off";
void hist_grid_free(HistGrid *g)
{
    for(size_t i=0;i<g->cols*g->rows;i++)free(g->cells[i]);
    for(size_t i=0;i<g->cols;i++)free(g->names[i]);
    free(g->cells);free(g->names);*g=(HistGrid){0};
}
static int rows(History *h,HistTable t,const HistQuery *q,HistGrid *g,HistVisitor visitor,void *context,HistError *error)
{
    *g=(HistGrid){0};const char *sqls[]={list,inspect,summary,events,dirs,trend,roots,overview,"SELECT max(id),count(*) FROM snapshots"};
    if((size_t)t>=sizeof(sqls)/sizeof(*sqls)||!q||q->limit>INT_MAX-1 || q->offset>INT64_MAX)return h_error(h,error,SQLITE_MISUSE,NULL);
    if(t==H_SUMMARY||t==H_EVENTS||t==H_DIRS){
        if(!h->old_id||h->old_id!=q->a||h->new_id!=q->b)return h_error(h,error,SQLITE_MISUSE,L"Compare snapshots first");
    }
    Stmt *st=NULL;
    bool count=q->totals && (t==H_LIST || t==H_EVENTS || t==H_DIRS);
    char *query=NULL;
    if(count){
        const char *end=strstr(sqls[t],"LIMIT :lim");
        if(!end)return h_error(h,error,SQLITE_MISUSE,NULL);
        query=sqlite3_mprintf("SELECT v.*,count(*) OVER () FROM (%.*s) AS v LIMIT :lim OFFSET :off",(int)(end-sqls[t]),sqls[t]);
        if(!query)return h_error(h,error,SQLITE_NOMEM,NULL);
    }
    int rc=h_prepare(h,count?query:sqls[t],&st);sqlite3_free(query);size_t cap=0,limit=q->limit?q->limit:100;
    const char *labels[]={":a",":b",":lim",":off",":o",":full",":q",":v",":d",":find"};
    int64_t nums[]={q->a,q->b,visitor?-1:(int64_t)limit+1,(int64_t)q->offset,q->order,h->full};
    const wchar_t *strings[]={q->path,q->volume,q->directory,q->search};
    for(int i=0;!rc&&i<10;i++){int ix=sqlite3_bind_parameter_index(st,labels[i]);if(ix)rc=i<6?sqlite3_bind_int64(st,ix,nums[i]):h_text(st,ix,strings[i-6]?strings[i-6]:L"");}
    if(!rc){
        g->cols=(size_t)sqlite3_column_count(st)-(count?1:0);g->names=calloc(g->cols,sizeof(*g->names));if(!g->names){g->cols=0;rc=SQLITE_NOMEM;}
        for(size_t i=0;!rc&&i<g->cols;i++){const wchar_t *v=sqlite3_column_name16(st,(int)i);if(!v||!(g->names[i]=_wcsdup(v)))rc=SQLITE_NOMEM;}
    }
    const wchar_t **values=NULL;
    if(!rc && visitor){
        values=calloc(g->cols,sizeof(*values));
        if(!values)rc=SQLITE_NOMEM;
        else if(h_cancel(h) || !visitor(context,(const wchar_t *const *)g->names,NULL,g->cols))rc=SQLITE_INTERRUPT;
    }
    while(!rc){
        int step=sqlite3_step(st);if(step==SQLITE_DONE)break;if(step!=SQLITE_ROW){rc=step;break;}
        if(visitor){
            for(size_t i=0;i<g->cols;i++){
                if(sqlite3_column_type(st,(int)i)==SQLITE_NULL)values[i]=NULL;
                else if(!(values[i]=sqlite3_column_text16(st,(int)i))){rc=SQLITE_NOMEM;break;}
            }
            if(!rc && (h_cancel(h) || !visitor(context,(const wchar_t *const *)g->names,values,g->cols)))rc=SQLITE_INTERRUPT;
            continue;
        }
        if(count)g->matched=(uint64_t)sqlite3_column_int64(st,(int)g->cols);
        if(g->rows==limit){g->more=true;break;}
        if(g->rows==cap){size_t n=cap?cap*2:8;if(n>SIZE_MAX/g->cols/sizeof(*g->cells)){rc=SQLITE_NOMEM;break;}
            wchar_t **p=realloc(g->cells,n*g->cols*sizeof(*p));if(!p){rc=SQLITE_NOMEM;break;}g->cells=p;cap=n;}
        wchar_t **row=g->cells+g->rows++*g->cols;memset(row,0,g->cols*sizeof(*row));
        for(size_t i=0;i<g->cols;i++){
            if(sqlite3_column_type(st,(int)i)==SQLITE_NULL)continue;
            const wchar_t *v=sqlite3_column_text16(st,(int)i);if(!v||!(row[i]=_wcsdup(v))){rc=SQLITE_NOMEM;break;}
        }
    }
    free(values);sqlite3_finalize(st);if(rc){hist_grid_free(g);h_error(h,error,rc,NULL);}return rc;
}
int hist_query(History *h,HistTable t,const HistQuery *q,HistGrid *g,HistError *error)
{
    return rows(h,t,q,g,NULL,NULL,error);
}
int hist_stream(History *h,HistTable t,const HistQuery *q,HistVisitor visitor,void *context,HistError *error)
{
    if(!q || !visitor)return h_error(h,error,SQLITE_MISUSE,NULL);
    HistQuery all=*q;all.totals=false;all.limit=all.offset=0;
    HistGrid g={0};int rc=rows(h,t,&all,&g,visitor,context,error);
    hist_grid_free(&g);return rc;
}
