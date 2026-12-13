#include "analysis_internal.h"
#include <string.h>

void ds_extra(HANDLE h, DsvmFile *f)
{
    FILE_STANDARD_INFO s;
    if (GetFileInformationByHandleEx(h, FileStandardInfo, &s, sizeof(s)) && !s.DeletePending) {
        f->links = s.NumberOfLinks;
        if (f->attributes & (FILE_ATTRIBUTE_COMPRESSED | FILE_ATTRIBUTE_SPARSE_FILE)) {
            FILE_COMPRESSION_INFO c;
            if (GetFileInformationByHandleEx(h, FileCompressionInfo, &c, sizeof(c)) &&
                c.CompressedFileSize.QuadPart >= 0) {
                f->allocated_known = true;
                f->allocated_bytes = (uint64_t)c.CompressedFileSize.QuadPart;
            }
        } else if (s.AllocationSize.QuadPart >= 0) {
            f->allocated_known = true;
            f->allocated_bytes = (uint64_t)s.AllocationSize.QuadPart;
        }
    }
    FILE_BASIC_INFO b;
    if (GetFileInformationByHandleEx(h, FileBasicInfo, &b, sizeof(b))) {
        f->change_known = true;
        f->change_time = b.ChangeTime.QuadPart;
    }
}

bool ds_same_id(const DsvmFile *a, const DsvmFile *b)
{
    return a->identity_known && b->identity_known && a->volume_serial == b->volume_serial &&
           (a->volume_guid == b->volume_guid ||
            (a->volume_guid && b->volume_guid && !wcscmp(a->volume_guid, b->volume_guid))) &&
           !memcmp(a->file_id, b->file_id, sizeof(a->file_id));
}

bool ds_same_state(const DsvmFile *a, const DsvmFile *b)
{
    return ds_same_id(a, b) && a->change_known && b->change_known && a->change_time == b->change_time &&
           a->logical_bytes == b->logical_bytes && !CompareFileTime(&a->modified, &b->modified) &&
           !CompareFileTime(&a->created, &b->created) && a->attributes == b->attributes &&
           a->links == b->links && a->allocated_known == b->allocated_known &&
           (!a->allocated_known || a->allocated_bytes == b->allocated_bytes);
}
