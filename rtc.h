#ifndef RTC_H
#define RTC_H

#include <RTClib.h>

extern bool rtcAvailable;
extern unsigned long lastNtpMillis;
extern DateTime lastNtpTime;

void rtc_Init();
void rtc_Loop();
void set_Rtc();

bool syncRTCwithNTP();
bool isTimeValid();
DateTime getNow();

#endif