#ifndef DSVM_REASON_PIN_H
#define DSVM_REASON_PIN_H
#include "analysis_internal.h"
#include <bcrypt.h>
#include <stdint.h>
#include <stdlib.h>
#include <wchar.h>
#include <stdio.h>
/* Keep a read-only, no-delete handle and all ancestor pins until the
   worker has stopped. Consume only files bound by the build's digests. */
static DWORD retain_file(DsGuard *g,const wchar_t *path,uint64_t length,const char *hex)
{
    DWORD error=ds_guard_open_share(path,GENERIC_READ,false,FILE_SHARE_READ,true,g);
    if(error)return error;
    LARGE_INTEGER size={0};BY_HANDLE_FILE_INFORMATION info;
    if(!GetFileSizeEx(g->h,&size)||size.QuadPart<=0||(length&&(uint64_t)size.QuadPart!=length)||
       !GetFileInformationByHandle(g->h,&info)||info.nNumberOfLinks!=1)return ERROR_BAD_LENGTH;
    BCRYPT_ALG_HANDLE alg=NULL;BCRYPT_HASH_HANDLE hash=NULL;
    BYTE *buf=malloc(1048576);
    if(!buf)return ERROR_OUTOFMEMORY;
    error=ERROR_INVALID_DATA;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,NULL,0)<0||
       BCryptCreateHash(alg,&hash,NULL,0,NULL,0,0)<0)goto end;
    uint64_t remain=(uint64_t)size.QuadPart;
    while(remain){
        DWORD take=(DWORD)(remain<1048576?remain:1048576),got=0;
        if(!ReadFile(g->h,buf,take,&got,NULL)||got!=take||BCryptHashData(hash,buf,got,0)<0)goto end;
        remain-=got;
    }
    BYTE digest[32];
    if(BCryptFinishHash(hash,digest,32,0)>=0){
        char encoded[65];const char *digits="0123456789abcdef";
        for(unsigned j=0;j<32;j++){
            encoded[j*2]=digits[digest[j]>>4];encoded[j*2+1]=digits[digest[j]&15];
        }
        encoded[64]=0;
        if(!strcmp(encoded,hex))error=0;
    }
end:
    if(hash)BCryptDestroyHash(hash);
    if(alg)BCryptCloseAlgorithmProvider(alg,0);
    free(buf);return error;
}
#endif
