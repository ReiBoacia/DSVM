/* Upstream proof flags apply to one direct directory, not the subtree.
   Both adapters may reuse this decision without sharing product strings.
   No file-count, number of executables or ISO counts are input features. */
#ifndef DSVM_DKL_ANCHORS_H
#define DSVM_DKL_ANCHORS_H
#include <stdbool.h>
enum DklInstall { DK_NO_APP, DK_WORKSTATION, DK_CPYTHON, DK_VIRTUAL_ENV, DK_AMBIGUOUS };
typedef struct {
    unsigned registration; /* exact directory only, never vendor parent */
    bool trusted,work_entry,work_peer,py_entry,py_peer,py_stdlib;
    bool env_entry,env_config,env_site;
} DklInstallProof;
static inline unsigned dkl_install(DklInstallProof f)
{
    if(!f.trusted||f.registration>DK_CPYTHON)return DK_NO_APP;
    bool workstation=f.work_entry && (f.work_peer||f.registration==DK_WORKSTATION);
    bool interpreter=f.py_entry && f.py_stdlib && (f.py_peer||f.registration==DK_CPYTHON);
    bool environment=f.env_entry && f.env_config && f.env_site;
    if((workstation&&interpreter)||(environment&&(workstation||interpreter)))return DK_AMBIGUOUS;
    if(f.registration&&((workstation&&f.registration!=DK_WORKSTATION)||
        (interpreter&&f.registration!=DK_CPYTHON)||environment))return DK_AMBIGUOUS;
    if(workstation)return DK_WORKSTATION;
    if(interpreter)return DK_CPYTHON;
    return environment?DK_VIRTUAL_ENV:DK_NO_APP;
}
#endif
