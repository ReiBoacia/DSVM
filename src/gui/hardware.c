#include "hardware.h"
#include <winioctl.h>
#include <stdlib.h>
#include <stddef.h>
#include <string.h>
#include <wchar.h>

/* STORAGE_BUS_TYPE values shared by the Windows SDK and older MinGW headers. */
const wchar_t *disk_bus(unsigned bus)
{
    switch(bus){
        case 1:return L"SCSI";
        case 2:return L"ATAPI";
        case 3:return L"ATA";
        case 4:return L"IEEE 1394";
        case 6:return L"Fibre Channel";
        case 7:return L"USB";
        case 8:return L"RAID";
        case 9:return L"iSCSI";
        case 10:return L"SAS";
        case 11:return L"SATA";
        case 12:return L"SD";
        case 13:return L"MMC";
        case 14:return L"Virtual";
        case 15:return L"File-backed";
        case 16:return L"Storage Spaces";
        case 17:return L"NVMe";
        case 18:return L"SCM";
        case 19:return L"UFS";
        default:return NULL;
    }
}
unsigned disk_medium(unsigned bus,int seek)
{
    /* Seek penalty is an estimate for direct disks. Bridges and arrays may
       describe the controller instead of its backing store. */
    if(bus==14 || bus==15)return DISK_VIRTUAL;
    if(bus!=3 && bus!=10 && bus!=11 && bus!=17)return DISK_UNCERTAIN;
    return seek==1?DISK_ROTATING:seek==0?DISK_SOLID:DISK_UNCERTAIN;
}
void disk_clear(DiskSet *set)
{
    free(set->items);*set=(DiskSet){0};
}
bool disk_add(DiskSet *set,const DiskInfo *info)
{
    for(size_t i=0;i<set->count;i++)if(set->items[i].number==info->number)return true;
    if(set->count>=SIZE_MAX/sizeof(*info))return false;
    DiskInfo *more=realloc(set->items,(set->count+1)*sizeof(*info));
    if(!more)return false;
    set->items=more;set->items[set->count++]=*info;return true;
}
static BOOL property(HANDLE h,STORAGE_PROPERTY_ID id,void *out,DWORD bytes,DWORD *used)
{
    STORAGE_PROPERTY_QUERY q={0};q.PropertyId=id;q.QueryType=PropertyStandardQuery;
    return DeviceIoControl(h,IOCTL_STORAGE_QUERY_PROPERTY,&q,sizeof(q),out,bytes,used,NULL);
}
bool disk_descriptor(DiskInfo *item,const void *bytes,DWORD length)
{
    const STORAGE_DEVICE_DESCRIPTOR *d=bytes;
    if(length<offsetof(STORAGE_DEVICE_DESCRIPTOR,RawDeviceProperties) ||
       d->Size>length || d->Size<offsetof(STORAGE_DEVICE_DESCRIPTOR,RawDeviceProperties))return false;
    item->bus=(unsigned)d->BusType;item->model[0]=0;
    DWORD offset=d->ProductIdOffset;
    if(offset>=offsetof(STORAGE_DEVICE_DESCRIPTOR,RawDeviceProperties) && offset<d->Size){
        const char *p=(const char *)bytes+offset,*end=memchr(p,0,d->Size-offset);
        if(!end)return false;
        while(p<end && *p==' ')p++;
        while(p<end && end[-1]==' ')end--;
        if(end-p>0 && end-p<(ptrdiff_t)ARRAYSIZE(item->model)){
            for(const char *c=p;c<end;c++)if((unsigned char)*c<32 || (unsigned char)*c>=127)return false;
            for(size_t i=0;i<(size_t)(end-p);i++)item->model[i]=(wchar_t)(unsigned char)p[i];
            item->model[end-p]=0;
        }
    }
    return true;
}
static HANDLE attributes(const wchar_t *path)
{
    return CreateFileW(path,0,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,0,NULL);
}
static DiskInfo describe(DWORD number)
{
    wchar_t path[64];DiskInfo out={0};out.number=number;
    swprintf(path,64,L"\\\\.\\PhysicalDrive%lu",number);
    HANDLE h=attributes(path);
    if(h==INVALID_HANDLE_VALUE){out.error=GetLastError();return out;}
    DWORD n=0;STORAGE_DESCRIPTOR_HEADER header={0};
    if(property(h,StorageDeviceProperty,&header,sizeof(header),&n) && n>=sizeof(header) &&
       header.Size>=sizeof(STORAGE_DEVICE_DESCRIPTOR) && header.Size<=1024*1024){
        void *data=calloc(1,header.Size);
        if(!data)out.error=ERROR_OUTOFMEMORY;
        else if(!property(h,StorageDeviceProperty,data,header.Size,&n))out.error=GetLastError();
        else if(n>header.Size || !disk_descriptor(&out,data,n))out.error=ERROR_INVALID_DATA;
        free(data);
    }else out.error=ERROR_NOT_SUPPORTED;
    /* Zero-access, read-only metadata on the physical device. A partition
       length must never be used as the capacity of its underlying drive. */
    DISK_GEOMETRY_EX geometry={0};
    if(DeviceIoControl(h,IOCTL_DISK_GET_DRIVE_GEOMETRY_EX,NULL,0,&geometry,sizeof(geometry),&n,NULL) &&
       n>=offsetof(DISK_GEOMETRY_EX,Data) && geometry.DiskSize.QuadPart>0)
        out.capacity=(uint64_t)geometry.DiskSize.QuadPart;
    DEVICE_SEEK_PENALTY_DESCRIPTOR penalty={0};
    int seek=-1;
    if(property(h,StorageDeviceSeekPenaltyProperty,&penalty,sizeof(penalty),&n) &&
       n>=sizeof(penalty) && penalty.Size>=sizeof(penalty))seek=penalty.IncursSeekPenalty?1:0;
    out.medium=disk_medium(out.bus,seek);
    CloseHandle(h);return out;
}
static DWORD extents(HANDLE volume,DiskSet *set,const DiskSet *cached,size_t count)
{
    DWORD cap=sizeof(VOLUME_DISK_EXTENTS),n=0,err=ERROR_SUCCESS;
    for(;;){
        VOLUME_DISK_EXTENTS *list=calloc(1,cap);
        if(!list)return ERROR_OUTOFMEMORY;
        BOOL ok=DeviceIoControl(volume,IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS,NULL,0,list,cap,&n,NULL);
        DWORD code=ok?0:GetLastError();
        if(code==ERROR_MORE_DATA && cap<=8*1024*1024){free(list);cap*=2;continue;}
        if(!ok){free(list);return code;}
        size_t start=offsetof(VOLUME_DISK_EXTENTS,Extents);
        if(n<start || n>cap || !list->NumberOfDiskExtents || list->NumberOfDiskExtents>(n-start)/sizeof(DISK_EXTENT)){
            free(list);return ERROR_INVALID_DATA;
        }
        for(DWORD i=0;i<list->NumberOfDiskExtents;i++){
            DWORD id=list->Extents[i].DiskNumber;
            const DiskInfo *found=NULL;
            for(size_t j=0;j<set->count;j++)if(set->items[j].number==id)found=&set->items[j];
            if(found)continue;
            for(size_t k=0;k<count && !found;k++)
                for(size_t j=0;j<cached[k].count;j++)if(cached[k].items[j].number==id){found=&cached[k].items[j];break;}
            DiskInfo item=found?*found:describe(id);
            if(!disk_add(set,&item)){err=ERROR_OUTOFMEMORY;break;}
        }
        free(list);return err;
    }
}
void disk_query(const DsvmVolume *v,DiskSet *set,const DiskSet *cached,size_t count)
{
    disk_clear(set);
    if(!v->accessible || !v->guid[0]){set->error=ERROR_NOT_READY;return;}
    wchar_t path[64];size_t len=wcslen(v->guid);
    if(len<2 || len>=ARRAYSIZE(path) || v->guid[len-1]!=L'\\'){set->error=ERROR_INVALID_NAME;return;}
    memcpy(path,v->guid,len*sizeof(wchar_t));path[len-1]=0;
    HANDLE h=attributes(path);
    if(h==INVALID_HANDLE_VALUE){set->error=GetLastError();return;}
    DWORD code=extents(h,set,cached,count);CloseHandle(h);
    wchar_t now[64];
    if(!GetVolumeNameForVolumeMountPointW(v->root,now,64) || _wcsicmp(now,v->guid))code=ERROR_MEDIA_CHANGED;
    if(code){disk_clear(set);set->error=code;}
}
