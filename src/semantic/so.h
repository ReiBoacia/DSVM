#ifndef DSVM_NATIVE_SO_H
#define DSVM_NATIVE_SO_H
#include "private.h"
typedef struct {
    char magic[8];uint32_t version,features,width,outputs,support,params;
    float par[19],w0[127][96],b0[96],w2[96][25],b2[25],norm[4370],reference[127][4370];
} SNet;
typedef struct {
    float x[127],evidence[9],votes[8];
    BYTE candidates[4],proof;
} SInput;
typedef struct {uint8_t choice;bool accept;float score,rank,dist,gate;} SScore;
void sem_vector(const SView *,SInput *);
DWORD sem_net(const wchar_t *,SNet **);
SScore sem_forward(const SNet *,const SInput *,float logits[25]);
#endif
