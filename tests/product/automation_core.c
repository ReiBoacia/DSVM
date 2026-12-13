#include "fixture.h"
#include "dsvm/automation.h"
#include <string.h>
static AuTime at(WORD year,WORD month,WORD day,WORD hour,WORD minute)
{
    SYSTEMTIME s={year,month,0,day,hour,minute,0,0};return au_time(&s);
}
#define CASE(key) (!wcscmp(name,L##key))
static int calendar(const wchar_t *name)
{
    TIME_ZONE_INFORMATION zone={0};
    AuSchedule s={AU_DAY,9,15,1,31,30,0,0,0};
    AuTime now=at(2024,1,31,22,20);
    if(CASE("daily")){CHECK(au_next(&s,now,&zone)==at(2024,2,1,9,15));}
    else if(CASE("weekly")){s.cycle=AU_WEEK;CHECK(au_next(&s,now,&zone)==at(2024,2,5,9,15));}
    else if(CASE("monthly")){s.cycle=AU_MONTH;s.day=1;CHECK(au_next(&s,now,&zone)==at(2024,2,1,9,15));}
    else if(CASE("leap")){
        s.cycle=AU_MONTH;s.day=29;CHECK(au_next(&s,now,&zone)==at(2024,2,29,9,15));
        CHECK(au_next(&s,at(2023,2,1,1,1),&zone)==at(2023,3,29,9,15));
    }else if(CASE("month-end")){s.cycle=AU_MONTH;CHECK(au_next(&s,now,&zone)==at(2024,3,31,9,15));}
    else if(CASE("interval")){
        s.cycle=AU_INTERVAL;CHECK(au_due(&s,now,&zone,false,false)==AU_WAIT && s.next==now+30);
        CHECK(au_due(&s,now+30,&zone,false,false)==AU_QUEUED && s.next==now+60);
    }else if(CASE("timezone")){
        s.next=au_next(&s,now,&zone);zone.Bias=-480;
        CHECK(au_due(&s,now,&zone,true,true)==AU_WAIT && s.next==at(2024,2,1,1,15));
    }else if(CASE("dst-gap") || CASE("dst-fold")){
        zone.Bias=300;zone.DaylightBias=-60;
        zone.DaylightDate=(SYSTEMTIME){0,3,0,2,2,0,0,0};zone.StandardDate=(SYSTEMTIME){0,11,0,1,2,0,0,0};
        s.minute=30;
        if(CASE("dst-gap")){
            s.hour=2;CHECK(au_next(&s,at(2024,3,10,0,0),&zone)==at(2024,3,11,6,30));
        }else{
            s.hour=1;s.next=au_next(&s,at(2024,11,3,0,0),&zone);
            CHECK(s.next==at(2024,11,3,5,30) || s.next==at(2024,11,3,6,30));
            CHECK(au_due(&s,s.next,&zone,false,false)==AU_QUEUED && s.next==at(2024,11,4,6,30));
        }
    }else{
        s.cycle=AU_INTERVAL;s.next=now;
        if(CASE("rollback")){
            CHECK(au_due(&s,now,&zone,false,false)==AU_QUEUED);
            CHECK(au_due(&s,now-400,&zone,true,true)==AU_WAIT && s.next==now+30);
        }else if(CASE("jump")){
            CHECK(au_due(&s,now+30007,&zone,false,false)==AU_MISSED && s.next==now+30030);
        }else if(CASE("restart")){
            CHECK(au_due(&s,now+12000,&zone,true,true)==AU_MISSED);
            CHECK(au_due(&s,now+12000,&zone,true,true)==AU_WAIT && s.next==now+12030);
        }else if(CASE("wake")){
            CHECK(au_due(&s,now,&zone,true,true)==AU_MISSED && s.next==now+30);
        }else if(CASE("duplicate")){
            CHECK(au_due(&s,now,&zone,false,false)==AU_QUEUED);
            CHECK(au_due(&s,now,&zone,false,false)==AU_WAIT);
        }else return 1;
    }
    return 0;
}
static int capacity(const wchar_t *name)
{
    AuMonitor m=au_defaults();
    CHECK(m.gib==20 && m.period==5 && m.percent==90 && m.cooldown==1440 && !(m.flags&AU_MONITOR));
    m.flags|=AU_MONITOR|AU_ALERT;
    DsvmVolume v={0};v.volume_space_known=true;v.total=100*AU_GIB;v.free=30*AU_GIB;v.used=70*AU_GIB;
    lstrcpynW(v.guid,L"test",64);lstrcpynW(m.guid,v.guid,64);
    if(CASE("quota")){v.caller_space_known=true;v.caller_available=1;CHECK(!au_sample(&m,&v,100) && m.state==AU_OK && m.free==v.free);}
    else if(CASE("capacity")){CHECK(!au_sample(&m,&v,100) && m.state==AU_OK);}
    else if(CASE("used")){
        m.flags&=~AU_FREE;v.free=10*AU_GIB;v.used=90*AU_GIB;CHECK(au_sample(&m,&v,100) && m.state==AU_WARN);
    }else if(CASE("critical")){
        v.free=2*AU_GIB;v.used=98*AU_GIB;CHECK(au_sample(&m,&v,100) && m.state==AU_CRITICAL);
    }else{
        v.free=20*AU_GIB;v.used=80*AU_GIB;CHECK(au_sample(&m,&v,100) && m.state==AU_WARN);
        if(CASE("free")){CHECK(m.free==20*AU_GIB && m.alerted==100);}
        else if(CASE("cooldown")){CHECK(!au_sample(&m,&v,1539) && au_sample(&m,&v,1540));}
        else if(CASE("disconnect")){CHECK(!au_sample(&m,NULL,110) && m.state==AU_UNKNOWN && !au_sample(&m,&v,120));}
        else if(CASE("failed-sample")){
            v.volume_space_known=false;v.free=0;CHECK(!au_sample(&m,&v,110) && m.state==AU_UNKNOWN && m.free==20*AU_GIB);
        }else if(CASE("recovery")){
            v.free=23*AU_GIB;v.used=77*AU_GIB;CHECK(!au_sample(&m,&v,110) && m.state==AU_OK);
        }else if(CASE("hysteresis")){
            v.free=21*AU_GIB;CHECK(!au_sample(&m,&v,110) && m.state==AU_WARN);
            v.free=19*AU_GIB;CHECK(!au_sample(&m,&v,120) && m.state==AU_WARN);
        }else return 1;
    }
    return 0;
}
int wmain(int argc,wchar_t **argv)
{
    if(argc!=3)return 1;
    return !wcscmp(argv[1],L"clock")?calendar(argv[2]):capacity(argv[2]);
}
