#include "gui.h"
#include <math.h>
/* Keyed by rule name, never by the order in a particular result. */
typedef struct {const wchar_t *name;COLORREF light,dark;} Tone;
static const Tone tones[]={
    {L"unknown",RGB(29,124,148),RGB(72,191,205)},
    {L"system",RGB(40,115,246),RGB(86,157,255)},
    {L"application",RGB(155,72,242),RGB(190,124,255)},
    {L"user",RGB(13,177,106),RGB(46,220,144)},
    {L"temporary",RGB(235,168,6),RGB(255,207,53)},
    {L"recycle-bin",RGB(232,59,70),RGB(255,104,116)},
    {L"document",RGB(45,111,239),RGB(95,155,255)},
    {L"image",RGB(226,56,148),RGB(255,113,187)},
    {L"audio",RGB(143,68,227),RGB(194,129,252)},
    {L"video",RGB(242,87,52),RGB(255,133,94)},
    {L"archive",RGB(245,145,8),RGB(255,184,55)},
    {L"executable",RGB(89,85,224),RGB(145,143,255)},
    {L"development",RGB(0,169,128),RGB(49,224,178)},
    {L"ai-model",RGB(4,158,202),RGB(59,203,240)},
    {L"3d-asset",RGB(158,169,15),RGB(197,224,61)},
    {L"disk-image",RGB(103,76,190),RGB(171,146,245)},
    {L"font",RGB(178,78,103),RGB(247,136,148)},
    {L"game-resource",RGB(250,108,11),RGB(255,147,58)},
    {L"project-dataset",RGB(24,170,164),RGB(39,216,210)},
    {L"@directory",RGB(13,147,185),RGB(60,202,225)},
    {L"@duplicate",RGB(153,64,200),RGB(215,141,255)},
    {L"@growth",RGB(219,62,60),RGB(255,128,115)},
    {L"@shrink",RGB(3,127,97),RGB(63,221,170)}
};
COLORREF semantic(const Theme *t,const wchar_t *name)
{
    if(t->contrast)return t->ink;
    if(name)for(size_t i=0;i<ARRAYSIZE(tones);i++)
        if(!_wcsicmp(name,tones[i].name))return t->dark?tones[i].dark:tones[i].light;
    return t->dark?RGB(154,169,191):RGB(105,121,144);
}
static double channel(BYTE x){double y=x/255.;return y<=.04045?y/12.92:pow((y+.055)/1.055,2.4);}
COLORREF chart_ink(const Theme *t,COLORREF color)
{
    if(t->contrast)return t->surface;
    double l=.2126*channel(GetRValue(color))+.7152*channel(GetGValue(color))+.0722*channel(GetBValue(color));
    return l>.179?RGB(0,0,0):RGB(255,255,255);
}
double ratio_of(uint64_t n,uint64_t total)
{
    return total?(n>=total?1.0:(double)n/(double)total):0;
}
int scan_percent(const Snapshot *s,bool running)
{
    if(!running)return s->counts.phase==DSVM_DONE?100:-1;
    if(!s->reference || s->counts.reused || (s->counts.phase!=DSVM_SCANNING &&
        s->counts.phase!=DSVM_CLASSIFYING && s->counts.phase!=DSVM_FILTERING))return -1;
    /* Compare to ceil(percent * reference / 100) without multiplying
       a 64-bit byte count by 100 or rounding down at whole percentages. */
    uint64_t q=s->reference/100,r=s->reference%100;
    int lo=0,hi=100;
    while(lo+1<hi){
        int mid=(lo+hi)/2;
        if(s->counts.logical>=q*mid+(r*mid+99)/100)lo=mid;
        else hi=mid;
    }
    return lo;
}
