#include "private.h"
#include <stdio.h>

int main(void)
{
    CuResult r={0};CuTask t={0};CuCandidate rows[3]={0};CuHit hits[3]={0};
    t.out=&r;t.hits=hits;t.hit_count=3;r.items=rows;r.count=3;r.internal=&t;
    for(size_t i=0;i<3;i++){
        rows[i].rule=cu_builtin[0];hits[i].path=L"fixture";hits[i].row=i;
        hits[i].file.links=1;hits[i].file.logical_bytes=400;hits[i].file.identity_known=true;
        hits[i].file.file_id[0]=7;hits[i].file.volume_serial=123;
        hits[i].volume[0]=(wchar_t)(i==2?L'B':L'A');
    }
    rows[2].rule.group=CU_EDGE;rows[2].rule.category=CU_APPLICATIONS;
    hits[2].file.allocated_known=true;hits[2].file.allocated_bytes=4096;
    if(cu_group(&t))return 1;
    CuTotals s={0};
    bool passed=!cu_summary(&r,CU_ALL,CU_GROUPS,&s) && s.files==2 && s.logical==800 &&
        s.unknown==1 && s.allocated==4096 && s.incomplete;
    passed &= !cu_summary(&r,CU_SYSTEM,CU_GROUPS,&s) && s.files==1 && s.unknown==1 && s.incomplete;
    passed &= !cu_summary(&r,CU_APPLICATIONS,CU_EDGE,&s) && s.files==1 && !s.unknown && s.allocated==4096 && !s.incomplete;
    passed &= cu_summary(&r,4,CU_GROUPS,&s)==ERROR_INVALID_PARAMETER;
    free(t.ends);return passed?0:1;
}
