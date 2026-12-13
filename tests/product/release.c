/* Exercise exactly the cache model and actions linked into the release GUI.
   Only synthetic metadata is needed. No file is opened. */
#include "cache_plan.h"
#define TEST(x) do{if(!(x))return __LINE__;}while(0)
int main(int argc,char **argv)
{
    TEST(argc==2);
    if(!strcmp(argv[1],"bad-provider")){
        CuResult result={0};
        CuTask *bad=calloc(1,sizeof(*bad));TEST(bad);
        result.internal=bad;bad->out=&result;
        CuRule rule={0};rule.provider=ROOT_COUNT;rule.process=L"";rule.target=L"unsupported";
        cu_provide(bad,&rule);
        TEST(result.count==1 && result.items[0].error==ERROR_INVALID_PARAMETER);
        cu_dispose(&result);return 0;
    }
    CleanupPage *page=calloc(1,sizeof(*page));
    App *a=calloc(1,sizeof(*a));TEST(a && page);
    CuCandidate candidate={0};CuHit hit={0};CuTask task={0};size_t end=1;
    task.hit_count=1;task.hits=&hit;task.ends=&end;
    candidate.status=CU_FOUND;candidate.running=CU_NO;
    candidate.rule.kind=WEB_CACHE;candidate.rule.group=CU_EDGE;
    hit.file.logical_bytes=5000;hit.file.allocated_bytes=8192;hit.file.links=1;
    hit.file.identity_known=hit.file.allocated_known=true;
    bool unknown=!strcmp(argv[1],"unknown"),links=!strcmp(argv[1],"alias");
    if(unknown)hit.file.allocated_known=false;
    if(links)hit.file.links=2;
    page->scope=CU_ALL;page->result.internal=&task;page->result.items=&candidate;page->result.count=1;
    page->cancel=CreateEventW(NULL,TRUE,FALSE,NULL);TEST(page->cancel);
    cache_prepare(page);
    CachePlan *p=page->plan;TEST(p && p->count==1);
    CacheSum *s=p->sums+CU_GROUPS;
    TEST(cache_action(a,page,CP_ALL));
    TEST(!cache_action(a,page,CP_ACCEPT) && !page->thread && !p->moved);
    if(unknown || links){TEST(!s->possible && !s->count && !s->allocated);}
    else{
        TEST(s->count==1 && s->logical==5000 && s->allocated==8192);
        TEST(cache_action(a,page,CP_START) && p->stage==ASK);
        TEST(!cache_action(a,page,CP_ACCEPT) && !page->thread && !p->moved && !p->batch);
        TEST(cache_action(a,page,CP_BACK) && p->stage==REVIEW);
        TEST(cache_action(a,page,CP_CLEAR_SELECTION) && !s->allocated && !s->logical);
    }
    cache_free(page);CloseHandle(page->cancel);free(page);free(a);return 0;
}
