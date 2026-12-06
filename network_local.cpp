#include "mqtt.h"
#include "logger.h"
#include "config.h"

#include "network_local.h"
// bool eth_connected = false;

static bool eth_connected = false;
static int lastIf = 0;
static unsigned long lastReconnect = 0;

static bool wifiStateInitialized = false;
static bool wifiWasConnected = false;

static bool wifiLossTimerStarted = false;
static unsigned long wifiLostSince = 0;
static unsigned long lastWifiReconnectAttempt = 0;
static uint8_t wifiReconnectAttempts = 0;


extern void mqtt_Reconnect();

bool isWifiConnected() {
  return WiFi.status() == WL_CONNECTED;
}

bool isEthConnected() {
  return eth_connected;
}

bool isNetworkReady() {
  return isWifiConnected() || isEthConnected();
}

void updateDefaultInterface() {
  if (isEthConnected()) {
    Network.setDefaultInterface(ETH);
    Serial.println("Маршрут по умолчанию: Ethernet");
  } else if (isWifiConnected()) {
    Network.setDefaultInterface(WiFi.STA);
    Serial.println("Маршрут по умолчанию: Wi-Fi");
  }
}

static int getActiveInterface() {
  if (isEthConnected()) return 2;
  if (isWifiConnected()) return 1;
  return 0;
}

static void onEvent(arduino_event_id_t event) {
  switch (event) {
    case ARDUINO_EVENT_ETH_START:
      Serial.println("ETH запущена");
      logInfo("ETH запущена");
      ETH.setHostname("raintower");
      break;

    case ARDUINO_EVENT_ETH_CONNECTED:
      Serial.println("ETH подключен");
      logInfo("ETH подключен");
      break;

    case ARDUINO_EVENT_ETH_GOT_IP:
      Serial.print("ETH IP: ");
      Serial.println(ETH.localIP());
      logInfo("ETH IP: " + ETH.localIP().toString());
      eth_connected = true;
      break;

    case ARDUINO_EVENT_ETH_LOST_IP:
      Serial.println("ETH потеря IP");
      logError("ETH потеря IP");
      eth_connected = false;
      break;

    case ARDUINO_EVENT_ETH_DISCONNECTED:
      Serial.println("ETH соединение разорвано");
      logError("ETH соединение разорвано");
      eth_connected = false;
      break;

    case ARDUINO_EVENT_ETH_STOP:
      Serial.println("ETH Stopped");
      // logError("ETH остановлен");
      eth_connected = false;
      break;

    default:
      break;
  }
}

bool ethernet_Init() {
  Network.onEvent(onEvent);
  pinMode(ETH_PHY_POWER, OUTPUT);
  digitalWrite(ETH_PHY_POWER, HIGH);
  delay(100);
  ETH.begin();
  return true;
}

// bool waitForWifi() {

//   Serial.print("Проверка подключения к Wi-Fi ");
//   logInfo("Проверка подключения к Wi-Fi ");
//   uint8_t attempts = 0;

//   while (WiFi.status() != WL_CONNECTED && attempts < 50) {

//     delay(250);

//     Serial.print(".");

//     attempts++;
//   }

//   if (WiFi.status() == WL_CONNECTED) {

//     Serial.println("Подключено!");
//     logInfo("Подключено!");

//     return true;
//   } else {
//     Serial.println(" Не удалось подключиться.");
//     logError(" Не удалось подключиться.");
//     return false;
//   }
// }

bool waitForWifi() {

  static bool started = false;
  static unsigned long lastPrint = 0;
  static uint8_t attempts = 0;

  if (WiFi.status() == WL_CONNECTED) {

    if (started) {

      Serial.println("Подключено!");
      logInfo("Подключено!");


      started = false;
    }

    return true;
  }

  if (!started) {

    Serial.print("Проверка подключения к Wi-Fi ");
    logInfo("Проверка подключения к Wi-Fi ");

    started = true;
    attempts = 0;
    lastPrint = millis();
  }

  if (millis() - lastPrint >= 250) {

    Serial.print(".");

    lastPrint = millis();

    attempts++;
  }

  if (attempts >= 100) {

    Serial.println(" Не удалось подключиться.");
    logError(" Не удалось подключиться.");

    started = false;

    return false;
  }

  return false;
}

// ===== МОНИТОРИНГ =====

extern void mqtt_Reconnect();

void network_Loop() {

  // ===== КОНТРОЛЬ WI-FI =====

  bool wifiNow = isWifiConnected();

  // Первичная инициализация состояния
  if (!wifiStateInitialized) {

    wifiStateInitialized = true;
    wifiWasConnected = wifiNow;

    if (!wifiNow) {
      wifiLostSince = millis();
      wifiLossTimerStarted = true;
    }
  }

  // Wi-Fi подключен
  if (wifiNow) {

    if (!wifiWasConnected) {

      Serial.println("Wi-Fi подключение восстановлено");
      logInfo("Wi-Fi подключение восстановлено");
    }

    wifiWasConnected = true;

    wifiLossTimerStarted = false;
    wifiLostSince = 0;
    lastWifiReconnectAttempt = 0;
    wifiReconnectAttempts = 0;
  }

  // Wi-Fi отключен
  else {

    if (wifiWasConnected) {

      Serial.println("Wi-Fi соединение потеряно");
      logError("Wi-Fi соединение потеряно");

      wifiWasConnected = false;

      wifiLostSince = millis();
      wifiLossTimerStarted = true;
      lastWifiReconnectAttempt = 0;
    }

    // Через 10 секунд начинаем повторные попытки подключения
    if (wifiLossTimerStarted && millis() - wifiLostSince >= 10000) {

      // Повторяем попытку каждые 15 секунд
      if (lastWifiReconnectAttempt == 0 || millis() - lastWifiReconnectAttempt >= 15000) {

        lastWifiReconnectAttempt = millis();

        if (wifiReconnectAttempts < 3) {

          Serial.println("Попытка восстановления Wi-Fi...");
          logInfo("Попытка восстановления Wi-Fi");

          WiFi.reconnect();
          wifiReconnectAttempts++;

        } else {

          Serial.println("Повторный запуск подключения Wi-Fi...");
          logInfo("Повторный запуск подключения Wi-Fi");

          WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

          wifiReconnectAttempts = 0;
        }
      }
    }
  }

  // ===== МОНИТОРИНГ СЕТЕВЫХ ИНТЕРФЕЙСОВ =====

  int nowIf = getActiveInterface();
  static int lastDefaultIf = 0;

  if (nowIf != 0 && nowIf != lastDefaultIf) {
    updateDefaultInterface();
    lastDefaultIf = nowIf;
  }

  if (nowIf == 0) {
    lastDefaultIf = 0;
  }

  if (nowIf != lastIf && lastIf != 0) {

    Serial.println("Сетевой интерфейс изменен");
    logDebug("Сетевой интерфейс изменен");

    if (nowIf != 0) {

      if (millis() - lastReconnect > 5000) {
        mqtt_Reconnect();
        lastReconnect = millis();
      }
    }
  }

  lastIf = nowIf;
}