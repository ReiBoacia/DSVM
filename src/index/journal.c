#include "private.h"
#include <winioctl.h>

/* Wire offsets from Windows SDK 10.0.22621.0. Do not cast variable records or
   assume natural alignment. MinGW 9 ships only the older typedefs. */
typedef struct {
    int64_t start;
    DWORD mask,close_only;
    uint64_t timeout,wait,id;
    WORD minimum,maximum;
} ReadArgs;
typedef struct {
    uint64_t id;
    int64_t first,next,lowest,max;
    uint64_t size,delta;
} JournalInfo;
_Static_assert(sizeof(ReadArgs)==48 && offsetof(ReadArgs,minimum)==40 && sizeof(JournalInfo)==56,"USN ABI");
#ifdef _MSC_VER
_Static_assert(sizeof(ReadArgs)==sizeof(READ_USN_JOURNAL_DATA_V1) &&
               sizeof(JournalInfo)==sizeof(USN_JOURNAL_DATA_V0),"SDK query ABI");
_Static_assert(offsetof(USN_RECORD_V2,Usn)==24 && offsetof(USN_RECORD_V2,FileName)==60 &&
               offsetof(USN_RECORD_V3,Usn)==40 && offsetof(USN_RECORD_V3,FileName)==76,"SDK record ABI");
#endif
static WORD word_at(const BYTE *p){WORD x;memcpy(&x,p,2);return x;}
static DWORD dword_at(const BYTE *p){DWORD x;memcpy(&x,p,4);return x;}
static int64_t usn_at(const BYTE *p){int64_t x;memcpy(&x,p,8);return x;}
unsigned ix_parse(const BYTE *buf,size_t bytes,int64_t start,int64_t stop,IxSink visit,void *ctx,int64_t *next)
{
    if(!buf || bytes<8 || !visit || !next || start<0 || stop<=start)return IX_RECORD;
    int64_t resume=usn_at(buf);
    if(resume<=start)return IX_TRUNCATED;
    bytes-=8;buf+=8;
    int64_t prior=start;
    while(bytes){
        if(bytes<8)return IX_RECORD;
        DWORD len=dword_at(buf);
        WORD version=word_at(buf+4);
        if((version!=2 && version!=3) || word_at(buf+6)!=0)return IX_RECORD;
        unsigned width=version==2?8:16,usn=8+2*width,header=usn+36;
        if(len>bytes || len<header || (len&7))return IX_RECORD;
        WORD name=word_at(buf+header-4),offset=word_at(buf+header-2);
        if(!name || (name&1) || (offset&1) || offset<header || offset>len || name>len-offset)return IX_RECORD;
        IxEvent event={0};
        event.usn=usn_at(buf+usn);
        if(event.usn<prior || event.usn>=resume)return IX_RECORD;
        prior=event.usn;
        if(event.usn<stop){
            memcpy(event.file,buf+8,width);memcpy(event.parent,buf+8+width,width);
            event.reason=dword_at(buf+usn+16);event.attr=dword_at(buf+usn+28);
            if(!visit(&event,ctx))return IX_STORAGE;
        }
        buf+=len;bytes-=len;
    }
    *next=resume<stop?resume:stop;return IX_OK;
}
static unsigned failure(DWORD *error)
{
    *error=GetLastError();
    if(*error==ERROR_ACCESS_DENIED || *error==ERROR_PRIVILEGE_NOT_HELD)return IX_DENIED;
    if(*error==ERROR_JOURNAL_ENTRY_DELETED)return IX_TRUNCATED;
    return IX_NOLOG;
}
static unsigned query(void *ctx,IxMark *m,DWORD *error)
{
    JournalInfo data={0};DWORD got=0;
    if(!DeviceIoControl(ctx,FSCTL_QUERY_USN_JOURNAL,NULL,0,&data,sizeof(data),&got,NULL))return failure(error);
    if(got<sizeof(data) || data.first<0 || data.lowest<0 || data.next<data.first || data.next<data.lowest)return IX_TRUNCATED;
    *m=(IxMark){data.id,data.first,data.next,data.lowest};return IX_OK;
}
/* This release only checks whether the journal can be queried.
   Do not publish a reusable baseline or consume native journal events. */
unsigned ix_native(wchar_t letter,HANDLE *handle,IxSource *source,DWORD *error)
{
    wchar_t name[]=L"\\\\.\\A:";name[4]=letter;
    HANDLE f=CreateFileW(name,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                         NULL,OPEN_EXISTING,0,NULL);
    if(f==INVALID_HANDLE_VALUE)return failure(error);
    *handle=f;*source=(IxSource){0};
    IxMark mark={0};
    unsigned status=query(f,&mark,error);
    return status?status:IX_NOLOG;
}
