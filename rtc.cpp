
#include <NTPClient.h>

#include "logger.h"
#include "config.h"
#include "network_local.h"

#include "rtc.h"

bool rtcAvailable = true;
static bool timeValid = false;

unsigned long lastNtpMillis = 0;

DateTime lastNtpTime;

static NetworkUDP ntpUDP;
static RTC_DS3231 rtc;
static NTPClient timeClient(ntpUDP, "pool.ntp.org", TIMEZONE * 3600);

// Интервал повторных попыток синхронизации NTP
static const unsigned long NTP_RETRY_INTERVAL = 60000UL;
static unsigned long lastNtpAttemptMillis = 0;

static bool isDateTimeValid(const DateTime& dt) {
  int year = dt.year();
  int month = dt.month();
  int day = dt.day();
  int hour = dt.hour();
  int minute = dt.minute();
  int second = dt.second();

  // Отсекаем неустановленное или явно устаревшее время
  if (year < 2025 || year > 2099) return false;

  if (month < 1 || month > 12) return false;
  if (hour < 0 || hour > 23) return false;
  if (minute < 0 || minute > 59) return false;
  if (second < 0 || second > 59) return false;

  const int daysInMonth[] = {
    31, 28, 31, 30, 31, 30,
    31, 31, 30, 31, 30, 31
  };

  int maxDay = daysInMonth[month - 1];

  // Проверка високосного года
  bool leapYear =
      (year % 4 == 0 && year % 100 != 0) ||
      (year % 400 == 0);

  if (month == 2 && leapYear) {
    maxDay = 29;
  }

  return day >= 1 && day <= maxDay;
}


void rtc_Init() {
  timeValid = false;
  loggerSetRTCReady(false);

  if (!rtc.begin()) {
    Serial.println("RTC не доступно, используем NTP.");
    logInfo("RTC не доступно, используем NTP.");

    rtcAvailable = false;
    return;
  }

  rtcAvailable = true;

  // Проверяем, не потеряло ли RTC питание
  if (rtc.lostPower()) {
    Serial.println("RTC было некорректно выключено. Синхронизация времени.");
    logError("RTC было некорректно выключено. Синхронизация времени.");

    timeValid = false;
    syncRTCwithNTP();
    return;
  }

  // Проверяем достоверность времени в DS3231
  DateTime now = rtc.now();

  if (isDateTimeValid(now)) {
    timeValid = true;
    loggerSetRTCReady(true);

    Serial.println("RTC: время достоверно.");
    logInfo("RTC: время достоверно.");
  } else {
    timeValid = false;

    Serial.println("RTC: дата или время недостоверны. Требуется синхронизация NTP.");
    logError("RTC: дата или время недостоверны. Требуется синхронизация NTP.");

    syncRTCwithNTP();
  }
}


bool isTimeValid() {
  return timeValid;
}


bool syncRTCwithNTP() {
  lastNtpAttemptMillis = millis();

  if (!isNetworkReady()) {
    Serial.println("NTP: нет подключения к сети");
    logError("NTP: нет подключения к сети");
    return false;
  }

  updateDefaultInterface();
  timeClient.begin();

  if (timeClient.forceUpdate()) {
    unsigned long epochTime = timeClient.getEpochTime();
    DateTime ntpTime(epochTime);

    // Проверяем полученное от NTP время
    if (!isDateTimeValid(ntpTime)) {
      Serial.println("NTP: получено недостоверное время");
      logError("NTP: получено недостоверное время");
      return false;
    }

    lastNtpTime = ntpTime;
    lastNtpMillis = millis();

    if (rtcAvailable) {
      rtc.adjust(ntpTime);
    }

    timeValid = true;
    loggerSetRTCReady(true);

    Serial.println("Часы синхронизированы с NTP");
    logInfo("Часы синхронизированы с NTP");

    return true;
  }

  Serial.println("Не удалось синхронизироваться с NTP");
  logError("Не удалось синхронизироваться с NTP");

  return false;
}


// Повторная синхронизация, если время пока недостоверно
void rtc_Loop() {
  if (timeValid) {
    return;
  }

  if (millis() - lastNtpAttemptMillis < NTP_RETRY_INTERVAL) {
    return;
  }

  if (!isNetworkReady()) {
    return;
  }

  Serial.println("RTC: повторная попытка синхронизации NTP");
  syncRTCwithNTP();
}


void set_Rtc() {
  // Если DS3231 отсутствует, используем NTP как резервные часы
  if (!rtcAvailable && !timeValid) {
    if (syncRTCwithNTP()) {
      Serial.println("Использование NTP в качестве резервных часов.");
      logInfo("Использование NTP в качестве резервных часов.");
    }
  }

  if (!timeValid) {
    Serial.println("Текущее время пока не установлено.");
    return;
  }

  DateTime now = getNow();

  if (rtcAvailable) {
    Serial.printf("Текущее время RTC: %04d-%02d-%02d %02d:%02d:%02d\n",
                  now.year(), now.month(), now.day(),
                  now.hour(), now.minute(), now.second());
  } else {
    Serial.printf("Текущее время NTP: %04d-%02d-%02d %02d:%02d:%02d\n",
                  now.year(), now.month(), now.day(),
                  now.hour(), now.minute(), now.second());
  }
}


DateTime getNow() {
  if (rtcAvailable) {
    return rtc.now();
  }

  unsigned long elapsed = (millis() - lastNtpMillis) / 1000;

  return lastNtpTime + TimeSpan(elapsed);
}
