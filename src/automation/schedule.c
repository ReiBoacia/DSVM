#include "dsvm/automation.h"
#include <wchar.h>

#define MINUTE_TICKS INT64_C(600000000)
static AuTime minutes(FILETIME ft)
{
    ULARGE_INTEGER t;
    t.LowPart=ft.dwLowDateTime;t.HighPart=ft.dwHighDateTime;
    return (AuTime)(t.QuadPart/MINUTE_TICKS);
}
AuTime au_now(void) {FILETIME ft;GetSystemTimeAsFileTime(&ft);return minutes(ft);}
AuTime au_time(const SYSTEMTIME *st)
{
    FILETIME ft;
    return SystemTimeToFileTime(st,&ft)?minutes(ft):0;
}
static bool split(AuTime n,SYSTEMTIME *st)
{
    if(n<0 || n>INT64_MAX/MINUTE_TICKS)return false;
    ULARGE_INTEGER v;v.QuadPart=(uint64_t)n*MINUTE_TICKS;
    FILETIME ft={v.LowPart,v.HighPart};
    return FileTimeToSystemTime(&ft,st)!=0;
}
bool au_local(AuTime t,const TIME_ZONE_INFORMATION *tz,SYSTEMTIME *out)
{
    SYSTEMTIME utc;
    return split(t,&utc) && SystemTimeToTzSpecificLocalTime(tz,&utc,out);
}
void au_stamp(AuTime t,wchar_t out[32])
{
    SYSTEMTIME s;
    if(t && au_local(t,NULL,&s))swprintf(out,32,L"%04u-%02u-%02u %02u:%02u",s.wYear,s.wMonth,s.wDay,s.wHour,s.wMinute);
    else {out[0]=0x2014;out[1]=0;}
}
AuTime au_next(const AuSchedule *p,AuTime now,const TIME_ZONE_INFORMATION *tz)
{
    AuTime start=now>p->watermark?now:p->watermark;
    if(p->cycle==AU_INTERVAL){
        if(!p->interval)return 0;
        if(!p->next)return start+p->interval;
        if(p->next>start)return p->next;
        return start+p->interval-(start-p->next)%p->interval;
    }
    SYSTEMTIME here;
    if(!au_local(start,tz,&here))return 0;
    AuTime date=au_time(&here)/1440*1440;
    if(p->civil>date)date=p->civil/1440*1440;
    /* A missing day (31st), or a local minute in a spring gap, is skipped. */
    for(int d=0;d<370;d++,date+=1440){
        AuTime key=date+p->hour*60+p->minute;
        SYSTEMTIME local,utc,back;
        if(key<=p->civil || !split(key,&local))continue;
        if(p->cycle==AU_WEEK && local.wDayOfWeek!=p->weekday)continue;
        if(p->cycle==AU_MONTH && local.wDay!=p->day)continue;
        if(!TzSpecificLocalTimeToSystemTime(tz,&local,&utc))continue;
        AuTime t=au_time(&utc);
        if(t>start && au_local(t,tz,&back) && au_time(&back)==key)return t;
    }
    return 0;
}
/* Claim before queueing. One decision per wake, regardless of elapsed intervals. */
int au_due(AuSchedule *p,AuTime now,const TIME_ZONE_INFORMATION *tz,bool skip,bool reset)
{
    int decision=AU_WAIT;
    if(p->next && now>=p->next){
        decision=now==p->next && now>p->watermark && !skip?AU_QUEUED:AU_MISSED;
        if(now>p->watermark)p->watermark=now;
        SYSTEMTIME at;
        if(p->cycle!=AU_INTERVAL && au_local(now,tz,&at)){
            AuTime key=au_time(&at);
            if(key>p->civil)p->civil=key;
        }
        reset=true;
    }
    if(reset || !p->next)p->next=au_next(p,now,tz);
    return decision;
}
AuMonitor au_defaults(void)
{
    AuMonitor m={0};m.flags=AU_FREE|AU_USED;m.gib=20;m.percent=90;
    m.period=5;m.cooldown=1440;m.state=AU_UNKNOWN;return m;
}
bool au_sample(AuMonitor *m,const DsvmVolume *v,AuTime now)
{
    m->sampled=now;
    if(!(m->flags&AU_MONITOR) || !v || !v->volume_space_known || !v->total ||
       v->used>v->total || v->free>v->total || !*v->guid || _wcsicmp(v->guid,m->guid)){
        m->state=AU_UNKNOWN;return false;
    }
    memcpy(m->root,v->root,sizeof(m->root));
    m->free=v->free;m->total=v->total;m->used=v->used;
    double used=100.0*(double)v->used/(double)v->total;
    uint64_t threshold=m->gib*AU_GIB;
    bool byFree=(m->flags&AU_FREE)!=0,byUse=(m->flags&AU_USED)!=0;
    bool warning=(byFree && v->free<=threshold)||(byUse && used>=m->percent);
    bool critical=(byFree && v->free<=threshold/2)||(byUse && used>=(100+m->percent)/2.0);
    bool recovered=(!byFree || v->free>=threshold+threshold/10) &&
                   (!byUse || used<=(m->percent>2?m->percent-2.0:m->percent*0.8));
    if(critical)m->latched=AU_CRITICAL;
    else if(warning || (m->latched && !recovered))m->latched=AU_WARN;
    else m->latched=AU_OK;
    m->state=m->latched;
    if(m->state && (m->flags&AU_ALERT) && (!m->alerted || now-m->alerted>=m->cooldown)){
        m->alerted=now;return true;
    }
    return false;
}
