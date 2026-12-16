#ifndef DSVM_RELATIONSHIP_H
#define DSVM_RELATIONSHIP_H
#include "private.h"
#include "dkl/dkl.h"
/* Transient tree state, separate from final per-file judgements. */
typedef struct {
    uint32_t engine;       /* verified installation root + 1 */
    uint32_t mod;          /* mod descriptor parent + 1 */
    uint32_t module;       /* spelling declared by the descriptor */
    uint32_t descriptor;   /* descriptor row + 1 */
    uint32_t unity_data;   /* exact _Data child + 1 on the executable parent */
    uint32_t player;       /* confirmed Unity executable row + 1 */
    uint32_t flags;
    unsigned stage;
    uint32_t dkl_root;
    BYTE dkl_type,dkl_aux,extra_family,extra_depth;
} SBranch;
enum { B_ENGINE=1u,B_THIRD=2u,B_PLUGIN=4u,B_MATERIAL=8u,B_MODS=16u,B_CONFIG=32u,
       B_ASSETS=64u,B_UNITY=128u,B_DOCS=256u,B_DEV=512u,B_USER=1024u };
static inline bool b3_usable(const SRun *s,uint32_t i)
{
    if(i==SEM_NO||i>=s->out->count)return false;
    const DsvmFile *f=sf(s,i);
    return f->logical_bytes&&f->identity_known&&f->change_known&&f->links==1&&ds_policy(f->attributes)==DSVM_IO&&
        !(f->attributes&FILE_ATTRIBUTE_ENCRYPTED)&&!sem_bad(s->out->rows+i)&&!sem_skip_row(s,i);
}
bool b3_observed_root(SRun *,SBranch *,uint32_t);
void b3_observed_gates(const SRun *,const SBranch *,uint32_t,DklMask *);
bool b3_electron_node(const SRun *,const SBranch *,uint32_t);
bool b3_observed_member(const SRun *,const SBranch *,uint32_t,DklMask *);
bool b3_layout_barrier(const SRun *,uint32_t);
bool b3_mod_manifest(SRun *,uint32_t);
bool b3_public_extra(SRun *,SBranch *,uint32_t,bool);
void b3_extra_proofs(const SBranch *,DklMask *);
bool b3_extra_file(SRun *,const SBranch *,uint32_t,DklMask *);
void sem_layout_pass(SRun *,SBranch *);
void b3_stage(SRun *,SBranch *,uint32_t);
void b3_role(SemFile *,unsigned,unsigned,unsigned,unsigned,unsigned);
#endif
