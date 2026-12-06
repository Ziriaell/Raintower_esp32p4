#include <algorithm>
#include <Wire.h>
#include <iarduino_I2C_TDS.h>
#include <iarduino_I2C_pH.h>
#include <Adafruit_AHT10.h>

#include "ds18b20.h"
#include "logger.h"
#include "config.h"

#include "sensors.h"

float PH, EC, TDS;
float Water_temperature, Air_temperature, Air_humidity;

bool PH_Valid = false;
bool EC_Valid = false;
bool TDS_Valid = false;

bool WaterTemp_Valid = false;
bool AirTemp_Valid = false;
bool AirHumidity_Valid = false;

bool sensorsReady = false;

Adafruit_AHT10 aht;

iarduino_I2C_pH pH(PH_SENSOR_ADDRESS);
iarduino_I2C_TDS tds(TDS_SENSOR_ADDRESS);

// ===== MEDIAN FILTER =====


class MedianFilter {

private:

  float buffer[NUM_READ];
  uint8_t index;
  uint8_t count;

public:

  MedianFilter() {
    index = 0;
    count = 0;

    for (uint8_t i = 0; i < NUM_READ; i++) {
      buffer[i] = 0.0;
    }
  }

  float update(float newVal) {

    buffer[index] = newVal;

    index = (index + 1) % NUM_READ;

    if (count < NUM_READ) {
      count++;
    }

    float sorted[NUM_READ];

    memcpy(
      sorted,
      buffer,
      count * sizeof(float));

    std::sort(sorted, sorted + count);

    if (count % 2 == 0) {

      return (
               sorted[count / 2 - 1] + sorted[count / 2])
             / 2.0;

    } else {

      return sorted[count / 2];
    }
  }

  void reset() {
    index = 0;
    count = 0;
  }
};

MedianFilter medianPH;
MedianFilter medianEC;
MedianFilter medianTDS;

// ===== INITIALIZATION STATE =====

static uint16_t initCounter = 0;

static unsigned long lastInitRead = 0;

const uint16_t INIT_READS = NUM_READ * 2;

const uint32_t INIT_INTERVAL = 200;

static unsigned long lastSensorUpdate = 0;

// const uint32_t SENSOR_UPDATE_INTERVAL = 10000;

// ===== INIT =====

void sensors_Init() {

  pH.begin(&Wire);

  Serial.println("pH инициализирован");
  logInfo("pH инициализирован");

  tds.begin(&Wire);

  Serial.println("TDS инициализирован");
  logInfo("TDS инициализирован");

  if (!aht.begin()) {
    Serial.println("Не найден AHT10");
    logError("Не найден AHT10");
  } else {
    Serial.println("AHT10 инициализирован");
    logInfo("AHT10 инициализирован");
  }

  initCounter = 0;
  sensorsReady = false;

  Serial.println("Инициализация датчиков окончена");
  logInfo("Инициализация датчиков окончена");

  // Serial.println("Начальное накопление запущено");
  // logInfo("Начальное накопление запущено");
}

// ===== SENSOR UPDATE =====

static void updateSensorData() {

  float t = getWaterTemp();

  if (!isnan(t)) {
    Water_temperature = t;
  }

  tds.set_t(Water_temperature);
  float phRaw = pH.getPH();

  if (!isnan(phRaw) && phRaw >= 0.0 && phRaw <= 14.0) {
    PH = medianPH.update(phRaw);
  } else {
    logError("Ошибка чтения pH");
    Serial.println("Ошибка чтения pH");
  }

  float ecRaw = tds.getEC();

  if (!isnan(ecRaw) && ecRaw >= 0.0 && ecRaw <= 20.0) {
    EC = medianEC.update(ecRaw);
  } else {
    logError("Ошибка чтения EC");
    Serial.println("Ошибка чтения EC");
  }

  float tdsRaw = tds.getTDS();

  if (!isnan(tdsRaw) && tdsRaw >= 0.0 && tdsRaw <= 10000.0) {
    TDS = medianTDS.update(tdsRaw);
  } else {
    logError("Ошибка чтения TDS");
    Serial.println("Ошибка чтения TDS");
  }

  sensors_event_t humidity, temp;
  aht.getEvent(&humidity, &temp);

  if (!isnan(temp.temperature)) {
    Air_temperature = temp.temperature;
  }

  if (!isnan(humidity.relative_humidity)) {
    Air_humidity = humidity.relative_humidity;
  }
}
// ===== MAIN SENSOR LOOP =====

void sensors_Loop() {

  // ===== Запуск накопления данных для фильтра =====

  if (!sensorsReady) {
    if (millis() - lastInitRead >= INIT_INTERVAL) {
      lastInitRead = millis();
      updateSensorData();
      initCounter++;

      // Serial.printf("Накопление данных: %d/%d\n",
      //               initCounter,
      //               INIT_READS);

      if (initCounter >= INIT_READS) {
        sensorsReady = true;
        Serial.println("Начальное накопление завершено");
        logInfo("Начальное накопление завершено");
      }
    }

    return;
  }

  // ===== СТАНДАРТНОЕ ОБНОВЛЕНИЕ ДАТЧИКОВ =====

  if (millis() - lastSensorUpdate >= SENSOR_UPDATE_INTERVAL) {
    lastSensorUpdate = millis();
    updateSensorData();
  }
}
