#include <ArduinoJson.h>

#include "actuators.h"
#include "logger.h"
#include "mqtt.h"
#include "rtc.h"
#include "speaker.h"

#include "homeassistant.h"

static const char* NTP_SYNC_COMMAND_TOPIC =
  "home/raintower/cmd/ntp_sync";

static const char* NTP_SYNC_STATUS_TOPIC =
  "home/raintower/status/ntp_sync";

static const char* SPEAKER_VOLUME_COMMAND_TOPIC =
  "home/raintower/cmd/speaker_volume";

static const char* SPEAKER_VOLUME_STATE_TOPIC =
  "home/raintower/status/speaker_volume";

static volatile bool ntpSyncRequested = false;
// ---------- описание MQTT switch ----------

struct HASwitch {
  const char* name;
  const char* uniqueId;

  const char* commandTopic;
  const char* stateTopic;

  uint8_t channel;
  bool relay;
};

// ---------- список устройств ----------

static const HASwitch switches[] = {

  { "PowerKey Channel 1",
    "raintower_led1",
    "home/aeroponic/switch/led1/set",
    "home/aeroponic/switch/led1/state",
    1, false },

  { "PowerKey Channel 2",
    "raintower_led2",
    "home/aeroponic/switch/led2/set",
    "home/aeroponic/switch/led2/state",
    2, false },

  { "PowerKey Channel 3",
    "raintower_led3",
    "home/aeroponic/switch/led3/set",
    "home/aeroponic/switch/led3/state",
    3, false },

  { "PowerKey Channel 4",
    "raintower_led4",
    "home/aeroponic/switch/led4/set",
    "home/aeroponic/switch/led4/state",
    4, false },

  { "Relay Channel 1",
    "raintower_relay1",
    "home/aeroponic/switch/relay1/set",
    "home/aeroponic/switch/relay1/state",
    1, true },

  { "Relay Channel 2",
    "raintower_relay2",
    "home/aeroponic/switch/relay2/set",
    "home/aeroponic/switch/relay2/state",
    2, true }
};

constexpr uint8_t SWITCH_COUNT =
  sizeof(switches) / sizeof(switches[0]);

// ---------------------------------------------------

static void publishState(const HASwitch& sw, bool state) {
  mqtt_client.publish(
    sw.stateTopic,
    state ? "ON" : "OFF",
    true);
}

// ---------------------------------------------------

static void publishAllStates() {
  for (uint8_t i = 0; i < SWITCH_COUNT; i++) {
    bool state;

    if (switches[i].relay)
      state = GetRelay(
        switches[i].channel);
    else
      state = GetPowerKey(
        switches[i].channel);

    publishState(
      switches[i],
      state);
  }
}

static void publishDiscovery(const HASwitch& sw) {
  StaticJsonDocument<512> doc;

  doc["name"] = sw.name;
  doc["uniq_id"] = sw.uniqueId;

  doc["cmd_t"] = sw.commandTopic;
  doc["stat_t"] = sw.stateTopic;

  doc["pl_on"] = "ON";
  doc["pl_off"] = "OFF";

  JsonObject device =
    doc.createNestedObject("device");

  device["ids"] = "raintower_controller";
  device["name"] = "RainTower";
  device["manufacturer"] = "DIY";
  device["model"] = "ESP32-P4";

  char topic[80];

  sprintf(topic,
          "homeassistant/switch/%s/config",
          sw.uniqueId);

  char payload[512];

  serializeJson(doc, payload);

  mqtt_client.publish(
    topic,
    payload,
    true);
}

static void publishNtpSyncDiscovery() {
  StaticJsonDocument<512> doc;

  doc["name"] = "Синхронизация времени NTP";
  doc["uniq_id"] = "raintower_ntp_sync";
  doc["cmd_t"] = NTP_SYNC_COMMAND_TOPIC;
  doc["pl_prs"] = "PRESS";

  JsonObject device = doc.createNestedObject("device");

  device["ids"] = "raintower_controller";
  device["name"] = "RainTower";
  device["manufacturer"] = "DIY";
  device["model"] = "ESP32-P4";

  char topic[] =
    "homeassistant/button/raintower_ntp_sync/config";

  char payload[512];
  serializeJson(doc, payload);

  mqtt_client.publish(topic, payload, true);
}

static void publishSpeakerVolumeDiscovery() {

  StaticJsonDocument<512> doc;

  doc["name"] = "Громкость динамика";
  doc["uniq_id"] = "raintower_speaker_volume";

  doc["cmd_t"] = SPEAKER_VOLUME_COMMAND_TOPIC;
  doc["stat_t"] = SPEAKER_VOLUME_STATE_TOPIC;

  doc["min"] = 0;
  doc["max"] = 100;
  doc["step"] = 5;

  doc["mode"] = "slider";
  doc["unit_of_meas"] = "%";
  doc["icon"] = "mdi:volume-high";

  JsonObject device = doc.createNestedObject("device");

  device["ids"] = "raintower_controller";
  device["name"] = "RainTower";
  device["manufacturer"] = "DIY";
  device["model"] = "ESP32-P4";

  char topic[] =
    "homeassistant/number/raintower_speaker_volume/config";

  char payload[512];

  serializeJson(doc, payload);

  mqtt_client.publish(topic, payload, true);
}
// ---------------------------------------------------

static void publishAllDiscovery() {
  for (uint8_t i = 0; i < SWITCH_COUNT; i++)
    publishDiscovery(switches[i]);
}

// ---------------------------------------------------

void homeassistant_OnConnect() {
  for (uint8_t i = 0; i < SWITCH_COUNT; i++)
    mqtt_client.subscribe(switches[i].commandTopic);

  mqtt_client.subscribe(NTP_SYNC_COMMAND_TOPIC);
  mqtt_client.subscribe(SPEAKER_VOLUME_COMMAND_TOPIC);

  publishSpeakerVolumeDiscovery();

  mqtt_client.publish(
    SPEAKER_VOLUME_STATE_TOPIC,
    String(speaker_GetVolume()).c_str(),
    true);

  publishAllDiscovery();
  publishNtpSyncDiscovery();

  logInfo("Home Assistant connected");
}

// ---------------------------------------------------

void homeassistantCallback(
  char* topic,
  uint8_t* payload,
  unsigned int length) {

  // Запрос принудительной синхронизации времени
  if (strcmp(topic, NTP_SYNC_COMMAND_TOPIC) == 0) {

    if (length == 5 && memcmp(payload, "PRESS", 5) == 0) {
      ntpSyncRequested = true;
    }

    return;
  }

  // Управление громкостью динамика
  if (strcmp(topic, SPEAKER_VOLUME_COMMAND_TOPIC) == 0) {

    // Допускаются только 1–3 цифры
    if (length == 0 || length > 3) {
      logError("Некорректная MQTT-команда громкости");
      return;
    }

    int volume = 0;

    for (unsigned int i = 0; i < length; i++) {

      // Проверяем, что каждый символ является цифрой
      if (payload[i] < '0' || payload[i] > '9') {
        logError("Некорректная MQTT-команда громкости");
        return;
      }

      volume = volume * 10 + (payload[i] - '0');
    }

    // Допустимый диапазон 0–100
    if (volume > 100) {
      logError("Громкость вне допустимого диапазона");
      return;
    }

    speaker_SetVolume(volume);

    mqtt_client.publish(
      SPEAKER_VOLUME_STATE_TOPIC,
      String(speaker_GetVolume()).c_str(),
      true);

    return;
  }

  // Обработка переключателей
  String command;

  for (unsigned int i = 0; i < length; i++) {
    command += (char)payload[i];
  }

  bool command_state = (command == "ON");

  // Ищем описание переключателя
  const HASwitch* sw = nullptr;

  for (uint8_t i = 0; i < SWITCH_COUNT; i++) {

    if (strcmp(topic, switches[i].commandTopic) == 0) {

      sw = &switches[i];
      break;
    }
  }

  // Такой топик нас не интересует
  if (sw == nullptr) {
    return;
  }
  // Проверяем допустимость MQTT-команды

  if (length == 2 && memcmp(payload, "ON", 2) == 0) {

    command_state = true;

  } else if (length == 3 && memcmp(payload, "OFF", 3) == 0) {

    command_state = false;

  } else {

    logError("Некорректная MQTT-команда переключателя");
    return;
  }

  // Выполняем команду
  if (sw->relay) {

    SetRelayManual(
      sw->channel,
      command_state);

  } else {

    SetPowerKeyManual(
      sw->channel,
      command_state);
  }

  // Отправляем подтверждение состояния
  publishState(*sw, command_state);
}

void homeassistant_Loop() {
  if (!ntpSyncRequested) {
    return;
  }

  ntpSyncRequested = false;

  Serial.println("Запрошена синхронизация времени NTP");
  logInfo("Запрошена синхронизация времени NTP");

  bool success = syncRTCwithNTP();

  const char* result = success ? "success" : "error";

  if (mqtt_client.connected()) {
    mqtt_client.publish(
      NTP_SYNC_STATUS_TOPIC,
      result,
      true);
  }

  if (success) {
    Serial.println("Результат NTP: SUCCESS");
  } else {
    Serial.println("Результат NTP: ERROR");
  }
}