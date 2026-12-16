#include "so.h"
#include <math.h>
#define REQUIRE(test) do{if(!(test)){fprintf(stderr,"native numerical mismatch at line %d, vector %u\n",__LINE__,i);return 1;}}while(0)
int wmain(int argc,wchar_t **argv)
{
    unsigned i=0;
    REQUIRE(argc==3);
    wchar_t *base=NULL;REQUIRE(ds_path(argv[1],&base)==0);
    SNet *m=NULL;DWORD error=sem_net(base,&m);free(base);
    if(error)fprintf(stderr,"SO load error %lu, expected %u bytes\n",error,(unsigned)sizeof(SNet));
    REQUIRE(error==0);
    FILE *fp=_wfopen(argv[2],L"rb");REQUIRE(fp!=NULL);
    float diff=0,prob=0,dx=0,dd=0;
    for(i=0;i<2048;i++){
        SView view;
        SInput in={0};float ref[25],z[25],q[4];BYTE a[3];
        REQUIRE(sizeof(view)==16&&fread(&view,1,sizeof(view),fp)==sizeof(view));
        REQUIRE(fread(in.x,4,127,fp)==127&&fread(in.evidence,4,9,fp)==9);
        REQUIRE(fread(ref,4,25,fp)==25&&fread(q,4,4,fp)==4&&fread(a,1,3,fp)==3);
        in.proof=a[0];
        if(i>=1024){
            SInput test;sem_vector(&view,&test);
            for(unsigned k=0;k<127;k++){
                float v=fabsf(test.x[k]-in.x[k]);if(v>dx)dx=v;
                if(v>.00001f)fprintf(stderr,"slot %u actual %.6f expected %.6f\n",k,test.x[k],in.x[k]);
                REQUIRE(v<.00001f);
            }
            for(unsigned k=0;k<9;k++)REQUIRE(fabsf(test.evidence[k]-in.evidence[k])<.00001f);
            REQUIRE(test.proof==in.proof);in=test;
        }
        SScore score=sem_forward(m,&in,z);
        for(unsigned k=0;k<25;k++){float v=fabsf(z[k]-ref[k]);REQUIRE(v<.0002f);if(v>diff)diff=v;}
        float v=fabsf(score.score-q[0]);if(v>prob)prob=v;
        float d=fabsf(score.dist-q[2]);if(d>dd)dd=d;
        REQUIRE(v<.0002f&&fabsf(score.rank-q[1])<.0002f&&d<.0002f&&fabsf(score.gate-q[3])<.00001f);
        REQUIRE(score.choice==a[1]&&score.accept==(bool)a[2]);
    }
    REQUIRE(fgetc(fp)==EOF);fclose(fp);free(m);
    printf("{\"inputs\":2048,\"max_feature_delta\":%.10g,\"max_logit_delta\":%.10g,\"max_probability_delta\":%.10g,\"max_distance_delta\":%.10g,\"changed\":0}\n",dx,diff,prob,dd);
    return 0;
}
