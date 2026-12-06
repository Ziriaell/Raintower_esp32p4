#include <iarduino_I2C_Relay.h>

#include "config.h"
#include "logger.h"
#include "mqtt.h"
#include "rtc.h"
#include "SD.h"
#include "speaker.h"

#include "actuators.h"

int supplementMinutes = 0;
int lastSyncedDay = -1;

int sunriseMinutesToday = 0;
int sunsetMinutesToday = 0;
int morningSupplementMinutes = 0;
int eveningSupplementMinutes = 0;

static bool powerKeyManual[5] = { false };
static bool relayManual[3] = { false };

SunSet sun;
iarduino_I2C_Relay POWER_KEYS(POWER_KEYS_ADDRESS);
iarduino_I2C_Relay RELAY(RELAY_ADDRESS);

static void calculateLightingNeeds(DateTime now) {
  sun.setCurrentDate(now.year(), now.month(), now.day());

  float sunrise = sun.calcSunrise();
  float sunset = sun.calcSunset();

  sunriseMinutesToday = (int)sunrise;
  sunsetMinutesToday = (int)sunset;

  int dayLength = sunsetMinutesToday - sunriseMinutesToday;

  supplementMinutes = REQUIRED_LIGHT_MINUTES - dayLength;
  if (supplementMinutes < 0) {
    supplementMinutes = 0;
  }

  // Делим дополнительное освещение между утром и вечером.
  morningSupplementMinutes = supplementMinutes / 2;
  eveningSupplementMinutes =
    supplementMinutes - morningSupplementMinutes;

  Serial.println("========== LIGHTING CALCULATION ==========");
  Serial.printf("Date: %04d-%02d-%02d\n",
                now.year(), now.month(), now.day());

  Serial.printf("Sunrise: %02d:%02d (%d min)\n",
                sunriseMinutesToday / 60,
                sunriseMinutesToday % 60,
                sunriseMinutesToday);

  Serial.printf("Sunset:  %02d:%02d (%d min)\n",
                sunsetMinutesToday / 60,
                sunsetMinutesToday % 60,
                sunsetMinutesToday);

  Serial.printf("Day length: %d min (%d h %d min)\n",
                dayLength, dayLength / 60, dayLength % 60);

  Serial.printf("Required light: %d min\n",
                REQUIRED_LIGHT_MINUTES);

  Serial.printf("Total supplement: %d min\n",
                supplementMinutes);

  Serial.printf("Morning supplement: %d min\n",
                morningSupplementMinutes);

  Serial.printf("Evening supplement: %d min\n",
                eveningSupplementMinutes);

  Serial.printf("Morning window: %02d:%02d - %02d:%02d\n",
                (sunriseMinutesToday - morningSupplementMinutes) / 60,
                (sunriseMinutesToday - morningSupplementMinutes) % 60,
                sunriseMinutesToday / 60,
                sunriseMinutesToday % 60);

  Serial.printf("Evening window: %02d:%02d - %02d:%02d\n",
                sunsetMinutesToday / 60,
                sunsetMinutesToday % 60,
                (sunsetMinutesToday + eveningSupplementMinutes) / 60,
                (sunsetMinutesToday + eveningSupplementMinutes) % 60);

  Serial.println("===========================================");
}

static void controlLighting(DateTime now) {
  int currentMinutes = now.hour() * 60 + now.minute();

  int morningStart =
    sunriseMinutesToday - morningSupplementMinutes;
  int morningEnd = sunriseMinutesToday;

  int eveningStart = sunsetMinutesToday;
  int eveningEnd =
    sunsetMinutesToday + eveningSupplementMinutes;

  bool morningWindow =
    morningSupplementMinutes > 0 && currentMinutes >= morningStart && currentMinutes < morningEnd;

  bool eveningWindow =
    eveningSupplementMinutes > 0 && currentMinutes >= eveningStart && currentMinutes < eveningEnd;

  bool shouldLight = morningWindow || eveningWindow;

  // Получаем фактическое состояние силового ключа
  bool actualLightState = GetPowerKey(LIGHT_PIN_CHANNEL);

  // Диагностика не чаще одного раза в минуту
  static unsigned long lastLightDiagnostic = 0;

  if (millis() - lastLightDiagnostic >= 60000UL) {
    lastLightDiagnostic = millis();

    Serial.println("------------- LIGHTING CHECK -------------");

    Serial.printf("Current time: %02d:%02d:%02d (%d min)\n",
                  now.hour(), now.minute(), now.second(),
                  currentMinutes);

    Serial.printf("Morning window: %d - %d min\n",
                  morningStart, morningEnd);

    Serial.printf("Evening window: %d - %d min\n",
                  eveningStart, eveningEnd);

    Serial.printf("Morning active: %s\n",
                  morningWindow ? "YES" : "NO");

    Serial.printf("Evening active: %s\n",
                  eveningWindow ? "YES" : "NO");

    Serial.printf("Should light: %s\n",
                  shouldLight ? "YES" : "NO");

    Serial.printf("Actual light state: %s\n",
                  actualLightState ? "ON" : "OFF");

    Serial.println("------------------------------------------");
  }

  // Сравниваем расписание с фактическим состоянием ключа
  if (actualLightState != shouldLight) {

    SetPowerKey(LIGHT_PIN_CHANNEL, shouldLight);

    if (shouldLight) {
      Serial.println("Досветка включена");
      logInfo("Досветка включена");

      mqtt_client.publish(
        "home/aeroponic/switch/led1/state", "ON", true);
    } else {
      Serial.println("Досветка выключена");
      logInfo("Досветка выключена");

      mqtt_client.publish(
        "home/aeroponic/switch/led1/state", "OFF", true);
    }
  }
}

void actuators_Init() {
  RELAY.begin();
  POWER_KEYS.begin();
  RELAY.digitalWrite(ALL_CHANNEL, LOW);
  POWER_KEYS.digitalWrite(ALL_CHANNEL, LOW);
  sun.setPosition(LATITUDE, LONGITUDE, TIMEZONE);
  Serial.println("Инициализация системы управления исполнительными устройствами окончена");
  logInfo("Инициализация системы управления исполнительными устройствами окончена");
}

void actuators_Loop(DateTime now) {
  if (!isTimeValid()) {
    return;
  }
  // Расчёт расписания при старте и при смене даты
  static int lastYear = -1;
  static int lastMonth = -1;
  static int lastDay = -1;

  if (now.year() != lastYear || now.month() != lastMonth || now.day() != lastDay) {

    lastYear = now.year();
    lastMonth = now.month();
    lastDay = now.day();

    calculateLightingNeeds(now);
  }

  // Периодическая проверка досветки
  static unsigned long lastLightCheck = 0;
  unsigned long currentMillis = millis();

  if (currentMillis - lastLightCheck >= LIGHT_CHECK_INTERVAL) {
    lastLightCheck = currentMillis;
    controlLighting(now);
  }
}

void SetPowerKey(uint8_t channel, bool state) {

  if (channel < 1 || channel > 4)
    return;

  bool previousState = GetPowerKey(channel);

  // Ручной режим имеет приоритет,
  // пока автоматике не потребуется изменить состояние
  if (powerKeyManual[channel]) {
    if (previousState == state)
      return;

    powerKeyManual[channel] = false;

    Serial.printf(
      "PowerKey %d: ручной режим завершен\n",
      channel);
  }

  POWER_KEYS.digitalWrite(channel, state);

  if (previousState != state) {
    speaker_Play(state);
  }
}

void SetRelay(uint8_t channel, bool state) {

  if (channel < 1 || channel > 2)
    return;

  bool previousState = GetRelay(channel);

  // Ручной режим имеет приоритет,
  // пока автоматике не потребуется изменить состояние
  if (relayManual[channel]) {
    if (previousState == state)
      return;

    relayManual[channel] = false;

    Serial.printf(
      "Relay %d: ручной режим завершен\n",
      channel);
  }

  RELAY.digitalWrite(channel, state);

  if (previousState != state) {
    speaker_Play(state);
  }
}

void SetPowerKeyManual(uint8_t channel, bool state) {

  if (channel < 1 || channel > 4)
    return;

  bool previousState = GetPowerKey(channel);

  // Активируем ручной режим для этого канала
  powerKeyManual[channel] = true;

  // Напрямую управляем силовым ключом
  POWER_KEYS.digitalWrite(channel, state);

  if (previousState != state) {
    speaker_Play(state);
  }
}

void SetRelayManual(uint8_t channel, bool state) {

  if (channel < 1 || channel > 2)
    return;

  bool previousState = GetRelay(channel);

  // Активируем ручной режим для этого канала
  relayManual[channel] = true;

  // Напрямую управляем реле
  RELAY.digitalWrite(channel, state);

  if (previousState != state) {
    speaker_Play(state);
  }
}

bool GetRelay(uint8_t channel) {
  return RELAY.digitalRead(channel);
}

bool GetPowerKey(uint8_t channel) {
  return POWER_KEYS.digitalRead(channel);
}