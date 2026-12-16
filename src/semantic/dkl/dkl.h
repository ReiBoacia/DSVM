/* Shared Windows C17 interface. Only relative metadata and provider facts.
   No paths are opened, recorded, hashed as identifiers or sent to a service. */
#ifndef DSVM_DKL_H
#define DSVM_DKL_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <wchar.h>
#include "dkl_ids.h"

typedef struct DklIndex DklIndex;
typedef struct { uint64_t w[2]; } DklMask;
typedef struct {
    uint16_t id;
    uint8_t root,kind,family,category,ceiling,depth;
    DklMask required;
    char name[64];
    wchar_t relative[128],zh[96],en[96];
} DklRule;
enum DklState { DKL_NONE,DKL_PATTERN,DKL_SUPPORTED,DKL_TIE };
enum DklScope { DKL_NO_SCOPE,DKL_FILE,DKL_DIR,DKL_TREE,DKL_LOCATION };
enum DklFlags {
    DKL_AUTHORIZED=1, DKL_ROOT_BOUND=2, DKL_IS_DIR=4, DKL_BLOCKED=8,
    DKL_CONFLICT=16, DKL_INTERRUPTED=32, DKL_CASE_SENSITIVE=64
};
typedef struct {
    const wchar_t *relative;  /* not NUL-dependent; length in UTF-16 code units */
    size_t length;
    DklMask evidence;         /* independent, target-specific, never inferred here */
    unsigned root,flags;
} DklRequest;
typedef struct {
    DklMask missing;
    uint16_t rule;
    uint8_t state,scope;
} DklResult;
static inline void dkl_add(DklMask *m,unsigned bit)
{
    if(m && bit<DKL_GATE_COUNT)m->w[bit>>6]|=(UINT64_C(1)<<(bit&63u));
}
static inline bool dkl_has(DklMask m,unsigned bit)
{
    return bit<DKL_GATE_COUNT && (m.w[bit>>6]&(UINT64_C(1)<<(bit&63u)))!=0;
}
/* A successful load verifies the immutable, version-bound copy. */
DklIndex *dkl_load(const void *data,size_t length);
void dkl_free(DklIndex *idx);
const DklRule *dkl_rule(const DklIndex *idx,unsigned id);
DklResult dkl_match(const DklIndex *idx,const DklRequest *request);
#endif
