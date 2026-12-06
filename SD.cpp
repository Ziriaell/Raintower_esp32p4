#include "FS.h"
#include "logger.h"
#include "config.h"

#include "SD_MMC.h"
#include "SD.h"

static bool sdAvailable = false;

bool SD_Init() {

  // Сбрасываем состояние перед повторной инициализацией
  sdAvailable = false;

  Serial.println("Инициализация SD-карты");

  // Включаем питание карты
  pinMode(SD_POWER_PIN, OUTPUT);
  digitalWrite(SD_POWER_PIN, HIGH);
  delay(100);

  if (!SD_MMC.setPins(
        SDMMC_CLK,
        SDMMC_CMD,
        SDMMC_D0,
        SDMMC_D1,
        SDMMC_D2,
        SDMMC_D3)) {

    Serial.println("Конфигурация контактов SD-карты не верная!");
    logError("Конфигурация контактов SD-карты не верная!");

    return false;
  }

  if (!SD_MMC.begin("/sdcard", true)) {

    Serial.println("Инициализация SD-карты не удалась!");
    logError("Инициализация SD-карты не удалась!");

    return false;
  }

  Serial.println("SD-карта инициализирована");
  logInfo("SD-карта инициализирована");

  sdAvailable = true;

  return true;
}

bool isSDReady() {
  return sdAvailable;
}