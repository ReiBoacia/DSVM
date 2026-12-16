#ifndef DSVM_HARDWARE_H
#define DSVM_HARDWARE_H
#include "dsvm/dsvm.h"
enum { DISK_UNCERTAIN, DISK_SOLID, DISK_ROTATING, DISK_VIRTUAL };
typedef struct { DWORD number,error;unsigned bus,medium;wchar_t model[160]; uint64_t capacity; } DiskInfo;
typedef struct { DiskInfo *items;size_t count;DWORD error; } DiskSet;
void disk_clear(DiskSet *);
void disk_query(const DsvmVolume *,DiskSet *,const DiskSet *,size_t);
const wchar_t *disk_bus(unsigned);
unsigned disk_medium(unsigned,int);
bool disk_add(DiskSet *,const DiskInfo *);
bool disk_descriptor(DiskInfo *,const void *,DWORD);
#endif
