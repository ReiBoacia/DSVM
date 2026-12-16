#include "report.h"
#include "analysis_internal.h"
#include <string.h>

static const wchar_t *const keys[]={L"schema",L"dsvm_version",L"report",L"exported_utc",L"observed_from_utc",
    L"observed_to_utc",L"scope",L"scan_mode",L"coverage",L"accounting",L"selection",L"paths"};
static const wchar_t *const types[]={L"volumes",L"categories",L"directories",L"files",L"duplicates",L"snapshots",L"changes",L"cache",L"activity",L"semantics"};
static const wchar_t *const basis[]={L"system_volume_bytes",L"logical_per_path_by_dimension",L"subtree_per_path_and_unique",
    L"file_path_bytes",L"verified_groups_estimate_not_freed",L"saved_path_totals",L"historical_observations",
    L"candidate_estimates_not_freed",L"recorded_path_totals",L"semantic_per_path_and_charged"};
_Static_assert(ARRAYSIZE(basis)==RP_TYPES&&ARRAYSIZE(types)==RP_TYPES,"report metadata");
static const wchar_t *iso(FILETIME ft,wchar_t out[48])
{
    SYSTEMTIME s;
    if(!ex_time(ft) || !FileTimeToSystemTime(&ft,&s))return NULL;
    swprintf(out,48,L"%04u-%02u-%02uT%02u:%02u:%02u.%03uZ",s.wYear,s.wMonth,s.wDay,s.wHour,s.wMinute,s.wSecond,s.wMilliseconds);
    return out;
}
bool rp_stopped(Report *r)
{
    if(!r->error && WaitForSingleObject(r->cancel,0)!=WAIT_TIMEOUT)r->error=ERROR_CANCELLED;
    return r->error!=0;
}
static void flush(Report *r)
{
    if(rp_stopped(r) || !r->used)return;
    DWORD n=0;
    if(!WriteFile(r->file,r->buffer,(DWORD)r->used,&n,NULL) || n!=r->used){r->error=ERROR_WRITE_FAULT;return;}
    InterlockedExchangeAdd64(&r->bytes,n);r->used=0;
}
static void put_byte(Report *r,BYTE c)
{
    if(r->error)return;
    if(r->used==sizeof(r->buffer))flush(r);
    if(r->error)return;
    if(r->used>=sizeof(r->buffer)){r->error=ERROR_BUFFER_OVERFLOW;return;}
    r->buffer[r->used++]=c;
}
static void raw(Report *r,const char *s){while(*s)put_byte(r,(BYTE)*s++);}
static void value(Report *r,const wchar_t *s)
{
    if(!s){if(r->json)raw(r,"null");return;}
    int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s,-1,NULL,0,NULL,NULL);
    if(!n){r->error=ERROR_NO_UNICODE_TRANSLATION;return;}
    if((size_t)n>r->capacity){
        char *p=realloc(r->utf,(size_t)n);
        if(!p){r->error=ERROR_OUTOFMEMORY;return;}r->utf=p;r->capacity=(size_t)n;
    }
    if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s,-1,r->utf,n,NULL,NULL)){r->error=ERROR_NO_UNICODE_TRANSLATION;return;}
    put_byte(r,'"');
    if(!r->json){
        const wchar_t *p=s+wcsspn(s,L" \t\r\n\v\f\xfeff\x00a0\x3000");
        if((*s && *s<32) || (*p && wcschr(L"=+-@＝＋－＠",*p)))put_byte(r,'\'');
    }
    for(int i=0;i<n-1;i++){
        BYTE b=(BYTE)r->utf[i];
        if(r->json && b<32){
            const char hex[]="0123456789abcdef";raw(r,"\\u00");put_byte(r,hex[b>>4]);put_byte(r,hex[b&15]);continue;
        }
        if(b=='"' || (r->json && b=='\\'))put_byte(r,r->json?'\\':'"');
        put_byte(r,b);
    }
    put_byte(r,'"');
}
static void fields(Report *r,const wchar_t *const *names,const wchar_t *const *data,size_t n)
{
    for(size_t i=0;i<n;i++){
        if(i)put_byte(r,',');
        if(r->json){value(r,names[i]);put_byte(r,':');}
        value(r,data?data[i]:NULL);
    }
}
bool rp_columns(Report *r,const wchar_t *const *names,size_t n)
{
    if(r->json){
        put_byte(r,'{');fields(r,keys,r->meta,ARRAYSIZE(keys));raw(r,",\"rows\":[");
    }else{
        raw(r,"\xef\xbb\xbf");const wchar_t *header[ARRAYSIZE(keys)];
        for(size_t i=0;i<ARRAYSIZE(keys);i++)header[i]=keys[i];
        header[6]=L"report_scope";header[11]=L"report_paths";
        fields(r,NULL,header,ARRAYSIZE(header));raw(r,",\"row_type\",");
        fields(r,NULL,names,n);raw(r,"\r\n");
        /* An empty result still carries its data source and coverage. */
        fields(r,NULL,r->meta,ARRAYSIZE(keys));raw(r,",\"metadata\",");fields(r,NULL,NULL,n);raw(r,"\r\n");
    }
    return !rp_stopped(r);
}
bool rp_row(Report *r,const wchar_t *const *names,const wchar_t *const *values,size_t n)
{
    if(rp_stopped(r))return false;
    if(r->json){if(r->rows)put_byte(r,',');put_byte(r,'{');}
    else{fields(r,NULL,r->meta,ARRAYSIZE(keys));raw(r,",\"data\",");}
    fields(r,names,values,n);
    raw(r,r->json?"}":"\r\n");InterlockedIncrement64(&r->rows);return !r->error;
}
DWORD rp_existing(const wchar_t *path,BY_HANDLE_FILE_INFORMATION *info,bool *exists)
{
    *exists=false;
    HANDLE f=CreateFileW(path,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,
        OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_OPEN_NO_RECALL,NULL);
    if(f==INVALID_HANDLE_VALUE){DWORD e=GetLastError();return e==ERROR_FILE_NOT_FOUND?0:e;}
    DWORD e=GetFileInformationByHandle(f,info)?0:GetLastError();CloseHandle(f);
    if(e)return e;
    if(info->nNumberOfLinks!=1 || (info->dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_READONLY)) ||
       ds_policy(info->dwFileAttributes)!=DSVM_IO)return ERROR_ACCESS_DENIED;
    *exists=true;return 0;
}
static bool same_target(Report *r)
{
    BY_HANDLE_FILE_INFORMATION now={0},*then=&r->target;bool exists;
    r->error=rp_existing(r->output,&now,&exists);
    if(r->error)return false;
    if(exists!=r->replace || (exists && (now.dwVolumeSerialNumber!=then->dwVolumeSerialNumber ||
       now.nFileIndexHigh!=then->nFileIndexHigh || now.nFileIndexLow!=then->nFileIndexLow ||
       CompareFileTime(&now.ftLastWriteTime,&then->ftLastWriteTime))))r->error=ERROR_FILE_EXISTS;
    return !r->error;
}
static void metadata(Report *r)
{
    FILETIME ft;GetSystemTimeAsFileTime(&ft);
    r->meta[0]=L"1";r->meta[1]=DSVM_VERSION_W;r->meta[2]=types[r->type];r->meta[3]=iso(ft,r->when);
    r->meta[6]=r->hide?NULL:r->scope;r->meta[8]=L"per_row";r->meta[9]=basis[r->type];
    r->meta[10]=r->filtered?L"filtered":L"all";r->meta[11]=r->hide?L"hidden":L"included";
    if(r->type==RP_CACHE && (r->cleanup->cancelled || r->cleanup->error || r->cleanup->partial))r->meta[8]=L"partial";
    if((r->type>=RP_CLASSES && r->type<=RP_GROUPS)||r->type==RP_SEMANTIC){
        const DsvmAnalysis *d=&r->inventory->data;
        r->meta[4]=iso(d->started,r->began);r->meta[5]=iso(d->finished,r->ended);
        r->meta[7]=d->duplicates?L"full_with_verification":ix_mode(d->index.actual,false);
        r->meta[8]=hist_complete(d)?L"complete":L"partial";
    }else if(r->type==RP_CHANGES){
        swprintf(r->sequence,96,L"snapshots %lld / %lld",r->a,r->b);r->meta[6]=r->sequence;
    }
}
DWORD WINAPI rp_worker(void *arg)
{
    Report *r=arg;DsGuard parent={0};wchar_t *temp=NULL,*dir=_wcsdup(r->output);
    if(!dir){r->error=ERROR_OUTOFMEMORY;return 0;}
    wchar_t *end=wcsrchr(dir,L'\\');
    if(!end || end-dir<6){r->error=ERROR_INVALID_NAME;goto done;}
    end[end-dir==6?1:0]=0;
    r->error=ds_guard_open(dir,0,true,&parent);
    if(rp_stopped(r) || !same_target(r))goto done;
    /* Check aliases as well as the displayed paths in both live inventories. */
    FILE_ID_INFO id={0};bool identity=false;
    if(r->replace){
        HANDLE original=CreateFileW(r->output,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
            NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_OPEN_NO_RECALL,NULL);
        if(original==INVALID_HANDLE_VALUE){r->error=GetLastError();goto done;}
        identity=GetFileInformationByHandleEx(original,FileIdInfo,&id,sizeof(id))!=0;
        CloseHandle(original);
    }
    for(int k=0;r->replace && k<2;k++){
        const Inventory *inv=k?r->parked:r->inventory;
        if(!inv)continue;
        const DsvmAnalysis *d=&inv->data;
        for(size_t i=0;i<d->count;i++){
            if((i&1023)==0 && rp_stopped(r))goto done;
            const DsvmFile *f=&d->entries[i].file;
            if(!_wcsicmp(ex_path(f->path),ex_path(r->output)) || (identity && f->identity_known && f->volume_serial==id.VolumeSerialNumber && !memcmp(f->file_id,id.FileId.Identifier,16))){r->error=ERROR_ACCESS_DENIED;goto done;}
        }
    }
    wchar_t leaf[96];swprintf(leaf,96,L".dsvm-%lu-%llu.tmp",GetCurrentProcessId(),GetTickCount64());
    temp=ds_join(dir,leaf);if(!temp){r->error=ERROR_OUTOFMEMORY;goto done;}
    r->file=CreateFileW(temp,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(r->file==INVALID_HANDLE_VALUE){r->error=GetLastError();goto done;}
    metadata(r);
    if(!rp_data(r) && !r->error)r->error=ERROR_INVALID_DATA;
    if(r->json)raw(r,"]}\n");
    flush(r);
    if(!r->error && !FlushFileBuffers(r->file))r->error=GetLastError();
    if(!CloseHandle(r->file) && !r->error)r->error=ERROR_WRITE_FAULT;
    if(!rp_stopped(r) && same_target(r) && !rp_stopped(r) && !MoveFileExW(temp,r->output,
        MOVEFILE_WRITE_THROUGH|(r->replace?MOVEFILE_REPLACE_EXISTING:0)))r->error=GetLastError();
    if(r->error)DeleteFileW(temp);
done:
    ds_guard_close(&parent);free(dir);free(temp);free(r->utf);r->utf=NULL;return 0;
}
