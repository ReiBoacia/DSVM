#include "private.h"
/* Explicit parameters are bound even for numbers. No user text becomes SQL. */
static int pair_sql(History *h,const char *sql,int64_t a,int64_t b)
{
    Stmt *st=NULL;int rc=h_prepare(h,sql,&st);
    if(!rc)rc=sqlite3_bind_int64(st,1,a);
    if(!rc && sqlite3_bind_parameter_count(st)>1)rc=sqlite3_bind_int64(st,2,b);
    if(!rc)rc=h_done(st);
    sqlite3_finalize(st);return rc;
}
static int compatible(History *h,int64_t old,int64_t newer,bool *full,HistError *e)
{
    const char *sql="SELECT a.resolved AND b.resolved,a.policy=b.policy AND (a.mode>0)=(b.mode>0) AND a.data_version=b.data_version,"
    "a.rules=b.rules,a.complete AND b.complete,a.phase,b.phase,"
    "NOT EXISTS(SELECT key,volume FROM roots WHERE s=a.id EXCEPT SELECT key,volume FROM roots WHERE s=b.id) AND "
    "NOT EXISTS(SELECT key,volume FROM roots WHERE s=b.id EXCEPT SELECT key,volume FROM roots WHERE s=a.id),a.start<=b.start "
    "FROM snapshots a,snapshots b WHERE a.id=? AND b.id=?";
    Stmt *st=NULL;int rc=h_prepare(h,sql,&st);const wchar_t *why=NULL;
    if(!rc){sqlite3_bind_int64(st,1,old);sqlite3_bind_int64(st,2,newer);rc=sqlite3_step(st);
        if(rc==SQLITE_DONE){rc=SQLITE_NOTFOUND;why=L"Snapshot no longer exists";}
        else if(rc==SQLITE_ROW){
            rc=0;*full=sqlite3_column_int(st,3)!=0;
            if(old==newer)why=L"Select two different snapshots";
            else if(!sqlite3_column_int(st,7))why=L"Baseline must precede comparison";
            else if(!sqlite3_column_int(st,0)||!sqlite3_column_int(st,6))why=L"Different or unresolved volumes / scan roots";
            else if(!sqlite3_column_int(st,1))why=L"Incompatible scan mode or traversal policy";
            else if(!sqlite3_column_int(st,2))why=L"Classification rule fingerprints differ";
            else if(sqlite3_column_int(st,4)>DSVM_INCOMPLETE||sqlite3_column_int(st,5)>DSVM_INCOMPLETE)why=L"Cancelled or failed snapshot has summary only";
            if(why)rc=SQLITE_MISMATCH;
        }
    }
    sqlite3_finalize(st);return rc?h_error(h,e,rc,why):0;
}
/* Keep one canonical key per observation. Strong identity is already indexed
 * in the persistent schema. Resolve display paths only for emitted events.
 * Retain comparison fields in temp so later queries keep their original values. */
static const char setup[]=
"DROP TABLE IF EXISTS temp.ev;DROP TABLE IF EXISTS temp.pairs;DROP TABLE IF EXISTS temp.obs;DROP TABLE IF EXISTS temp.plus;"
"CREATE TEMP TABLE obs(s INTEGER,n INTEGER,logical,alloc,mtime,attrs,links,strong,k,d,usage,format,paths INTEGER,PRIMARY KEY(s,n)) WITHOUT ROWID;"

"CREATE TEMP TABLE pairs(a INTEGER PRIMARY KEY,b INTEGER UNIQUE,verified INTEGER);"
"CREATE TEMP TABLE ev(kind TEXT,confidence TEXT,a INTEGER,b INTEGER,oldpath TEXT,newpath TEXT,oldkey TEXT,newkey TEXT);"
"CREATE TEMP TABLE plus(d INTEGER PRIMARY KEY,n INTEGER);";
static const char observations[]=
"INSERT INTO obs SELECT o.s,o.n,o.logical,o.alloc,o.mtime,o.attrs,o.links,o.strong,p.key,p.d,p.usage,p.format,"
"(SELECT count(*) FROM paths WHERE s=o.s AND n=o.n) FROM objects o JOIN paths p ON p.s=o.s AND p.key="
"(SELECT key FROM paths WHERE s=o.s AND n=o.n ORDER BY key LIMIT 1) JOIN dirs d ON d.s=p.s AND d.n=p.d WHERE o.s IN (?1,?2)";
static const char matches[]=
"INSERT INTO pairs SELECT x.n,y.n,1 FROM objects x JOIN objects y ON y.volume=x.volume AND y.id=x.id AND y.birth=x.birth "
"WHERE x.s=?1 AND y.s=?2 AND x.strong=1 AND y.strong=1";
static const char weak[]=
"INSERT INTO pairs SELECT x.n,y.n,0 FROM obs x JOIN paths ref ON ref.s=?2 AND ref.key=x.k "
"JOIN obs y ON y.s=?2 AND y.n=ref.n AND x.k=y.k WHERE x.s=?1 AND (x.strong=0 OR y.strong=0) "
"AND EXISTS(SELECT 1 FROM obs WHERE strong=0) "
"AND NOT EXISTS(SELECT 1 FROM pairs WHERE a=x.n) AND NOT EXISTS(SELECT 1 FROM pairs WHERE b=y.n)";
static const char matched_events[]=
"WITH m AS (SELECT p.a,p.b,p.verified,x.k ok,y.k nk,x.d od,y.d nd,"
"x.logical ol,y.logical nl,x.alloc oa,y.alloc na,x.mtime ot,y.mtime nt,x.attrs oflags,y.attrs nflags,x.links ox,y.links nx,"
"x.usage ou,y.usage nu,x.format ofmt,y.format nfmt,x.paths oc,y.paths nc FROM pairs p JOIN obs x ON x.s=?1 AND x.n=p.a JOIN obs y ON y.s=?2 AND y.n=p.b),"
 "flags(tag) AS (VALUES('location'),('size'),('metadata'),('uncertain-match')) "
 "INSERT INTO ev SELECT CASE WHEN tag<>'location' THEN tag "
 "WHEN (SELECT key FROM dirs WHERE s=?1 AND n=m.od)=(SELECT key FROM dirs WHERE s=?2 AND n=m.nd) THEN 'renamed' "
 "WHEN (SELECT name FROM paths WHERE s=?1 AND key=m.ok)=(SELECT name FROM paths WHERE s=?2 AND key=m.nk) THEN 'moved' ELSE 'moved-renamed' END,"
 "CASE WHEN verified THEN 'identity' ELSE 'path-only' END,m.a,m.b,"
 "(SELECT path FROM paths WHERE s=?1 AND key=m.ok),(SELECT path FROM paths WHERE s=?2 AND key=m.nk),ok,nk FROM m CROSS JOIN flags WHERE CASE tag "
 "WHEN 'location' THEN verified AND ok<>nk AND max(ox,nx,oc,nc)<=1 WHEN 'size' THEN ol<>nl WHEN 'uncertain-match' THEN NOT verified "
 "ELSE ot<>nt OR oflags<>nflags OR oa IS NOT na OR ou IS NOT nu OR ofmt IS NOT nfmt "
 "OR ((oc>1 OR nc>1) AND EXISTS(SELECT 1 FROM paths x CROSS JOIN paths y WHERE x.s=?1 AND x.n=m.a AND y.s=?2 AND y.key=x.key AND y.n=m.b AND (x.format IS NOT y.format OR x.usage IS NOT y.usage))) END";
static const char link_add[]=
"INSERT INTO ev SELECT CASE WHEN (SELECT min(complete) FROM snapshots WHERE id IN (?1,?2)) THEN 'link-added' ELSE 'link-observed' END,'identity',p.a,p.b,NULL,y.path,NULL,y.key FROM pairs p JOIN obs x ON x.s=?1 AND x.n=p.a "
"JOIN obs z ON z.s=?2 AND z.n=p.b CROSS JOIN paths y ON y.s=?2 AND y.n=p.b "
"WHERE p.verified AND max(x.links,z.links,x.paths,z.paths)>1 AND NOT EXISTS(SELECT 1 FROM paths WHERE s=?1 AND n=p.a AND key=y.key)";
static const char link_removed[]=
"INSERT INTO ev SELECT CASE WHEN (SELECT min(complete) FROM snapshots WHERE id IN (?1,?2)) THEN 'link-removed' ELSE 'link-unobserved' END,'identity',p.a,p.b,y.path,NULL,y.key,NULL "
"FROM pairs p JOIN obs x ON x.s=?1 AND x.n=p.a JOIN obs z ON z.s=?2 AND z.n=p.b CROSS JOIN paths y ON y.s=?1 AND y.n=p.a "
"WHERE p.verified AND max(x.links,z.links,x.paths,z.paths)>1 AND NOT EXISTS(SELECT 1 FROM paths WHERE s=?2 AND n=p.b AND key=y.key)";
static int unmatched(History *h,int64_t a,int64_t b,bool full)
{
    const char *sql="WITH checks(ok) AS (SELECT ?3 AND NOT EXISTS(SELECT 1 FROM obs WHERE s=?1 AND strong=0)) "
    "INSERT INTO ev SELECT CASE WHEN x.strong AND ok THEN 'added' ELSE 'observed-only' END,"
    "CASE WHEN x.strong AND ok THEN 'identity' ELSE 'uncertain' END,NULL,x.n,NULL,(SELECT path FROM paths WHERE s=?2 AND key=x.k),NULL,x.k FROM obs x,checks "
    "WHERE x.s=?2 AND NOT EXISTS(SELECT 1 FROM pairs WHERE b=x.n)";
    const char *missing="WITH checks(ok) AS (SELECT ?3 AND NOT EXISTS(SELECT 1 FROM obs WHERE s=?2 AND strong=0)) "
    "INSERT INTO ev SELECT CASE WHEN x.strong AND ok THEN 'removed' ELSE 'unobserved' END,"
    "CASE WHEN x.strong AND ok THEN 'identity' ELSE 'uncertain' END,x.n,NULL,(SELECT path FROM paths WHERE s=?1 AND key=x.k),NULL,x.k,NULL FROM obs x,checks "
    "WHERE x.s=?1 AND NOT EXISTS(SELECT 1 FROM pairs WHERE a=x.n)";
    const char *queries[]={sql,missing};
    for(int i=0;i<2;i++){Stmt *st=NULL;int rc=h_prepare(h,queries[i],&st);
        if(!rc){sqlite3_bind_int64(st,1,a);sqlite3_bind_int64(st,2,b);sqlite3_bind_int(st,3,full);rc=h_done(st);}
        sqlite3_finalize(st);if(rc)return rc;}
    return 0;
}
int hist_compare(History *h,int64_t a,int64_t b,HistError *e)
{
    h->old_id=h->new_id=0;bool full=false;int rc=h_exec(h,"SAVEPOINT comparison");
    if(!rc){rc=compatible(h,a,b,&full,e);if(rc){h_exec(h,"ROLLBACK TO comparison;RELEASE comparison");return rc;}}
    if(!rc)rc=h_exec(h,setup);
    if(!rc)rc=pair_sql(h,observations,a,b);
    if(!rc)rc=h_coverage(h,a,b,true);
    const char *steps[]={matches,weak,matched_events,link_add,link_removed};
    for(unsigned i=0;!rc&&i<sizeof(steps)/sizeof(*steps);i++)rc=pair_sql(h,steps[i],a,b);
    if(!rc)rc=unmatched(h,a,b,full);
    if(!rc)rc=pair_sql(h,"WITH RECURSIVE seeds(d,n) AS (SELECT o.d,count(*) FROM ev JOIN obs o ON o.s=?1 AND o.n=ev.b WHERE ev.kind='added' GROUP BY o.d),"
        "tree(d,n) AS (SELECT d,n FROM seeds UNION ALL SELECT dirs.parent,tree.n FROM tree JOIN dirs ON s=?1 AND dirs.n=tree.d WHERE dirs.parent IS NOT NULL) "
        "INSERT INTO plus SELECT d,sum(n) FROM tree GROUP BY d",b,0);
    if(!rc)rc=h_exec(h,"CREATE INDEX temp.ev_kind ON ev(kind);RELEASE comparison");
    if(rc){h_error(h,e,rc,rc==SQLITE_CORRUPT?L"Snapshot records are inconsistent. Comparison stopped.":NULL);h_exec(h,"ROLLBACK TO comparison;RELEASE comparison");return rc;}
    h->old_id=a;h->new_id=b;h->full=full;return 0;
}
