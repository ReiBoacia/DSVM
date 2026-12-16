#ifndef DSVM_B3_VERSION3_H
#define DSVM_B3_VERSION3_H
/* Three bounded ASCII numeric components. No package manager is started,
   paths are not followed, and unknown syntax supplies no affirmative fact. */
static inline bool sem_triplet(const char *s,size_t len,unsigned out[3])
{
    if(!s||len<5||len>23)return false;
    size_t p=0;
    for(unsigned k=0;k<3;k++){
        if(p>=len||s[p]<'0'||s[p]>'9')return false;
        size_t start=p;unsigned n=0;
        do{
            if(p-start>=7||(p>start&&s[start]=='0'))return false;
            n=n*10+(unsigned)(s[p]-'0');p++;
        }while(p<len&&s[p]>='0'&&s[p]<='9');
        out[k]=n;
        if(k<2&&(p>=len||s[p++]!='.'))return false;
    }
    return p==len;
}
#endif
