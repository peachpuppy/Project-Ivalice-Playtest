/* Host wall clock is sampled once; the RTC subsequently follows device time. */
extern "C" {
#include "dev_rtc.h"
}
#include <cstdio>
#include <cstdlib>
#include <ctime>
/* Opt-in for comparable test runs: IVALICE_DEV_RTC_SEED=YYYYMMDDhhmmss (years
 * 2000-2099) starts the RTC at that fixed local time instead of the host clock,
 * so two launches give identical RTC state. Unset or empty keeps the host clock.
 * Returns 1 when the seed is valid and applied, 0 when it is invalid, -1 when unset. */
static int fixed_seed(DevRtc* r){
    char text[32]={0};
#ifdef _WIN32
    size_t size=0;if(getenv_s(&size,nullptr,0,"IVALICE_DEV_RTC_SEED") || !size)return -1;
    if(size>sizeof(text) || getenv_s(&size,text,sizeof(text),"IVALICE_DEV_RTC_SEED"))return 0;
#else
    const char* value=std::getenv("IVALICE_DEV_RTC_SEED");if(!value)return -1;
    for(unsigned i=0;value[i];++i){if(i+1>=sizeof(text))return 0;text[i]=value[i];}
#endif
    if(!text[0])return -1;
    unsigned digits[14];
    for(unsigned i=0;i<14;++i){if(text[i]<'0' || text[i]>'9')return 0;digits[i]=static_cast<unsigned>(text[i]-'0');}
    if(text[14])return 0;
    auto field=[&](unsigned at,unsigned n){unsigned v=0;for(unsigned i=0;i<n;++i)v=v*10+digits[at+i];return v;};
    const unsigned year=field(0,4),month=field(4,2),day=field(6,2),hour=field(8,2),minute=field(10,2),second=field(12,2);
    if(year<2000 || year>2099 || month<1 || month>12)return 0;
    static const unsigned offsets[]={0,3,2,5,0,3,5,1,4,6,2,4}; /* Sakamoto's weekday method, 0 = Sunday */
    const unsigned y=month<3?year-1:year;
    const unsigned weekday=(y+y/4-y/100+y/400+offsets[month-1]+day)%7;
    if(!dev_rtc_seed(r,year-2000,month,day,weekday,hour,minute,second))return 0;
    std::fprintf(stderr,"DEV_RTC_SEED fixed=%s weekday=%u\n",text,weekday);
    return 1;
}
extern "C" int dev_rtc_seed_host(DevRtc* r){
    const int fixed=fixed_seed(r);
    if(fixed>=0){if(!fixed)std::fprintf(stderr,"DEV_RTC_SEED invalid (want YYYYMMDDhhmmss, 2000-2099)\n");return fixed;}
    std::time_t now=std::time(nullptr);std::tm local{};
#ifdef _WIN32
    if(localtime_s(&local,&now))return 0;
#else
    const std::tm* value=std::localtime(&now);if(!value)return 0;local=*value;
#endif
    if(local.tm_year<100 || local.tm_year>199)return 0;
    return dev_rtc_seed(r,static_cast<unsigned>(local.tm_year-100),static_cast<unsigned>(local.tm_mon+1),
        static_cast<unsigned>(local.tm_mday),static_cast<unsigned>(local.tm_wday),static_cast<unsigned>(local.tm_hour),
        static_cast<unsigned>(local.tm_min),static_cast<unsigned>(local.tm_sec));
}
