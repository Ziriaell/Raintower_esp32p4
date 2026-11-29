#include "config.h"

#include <Arduino.h>
#include <driver/i2s.h>
#include <math.h>
#include "esp_check.h"
#include "src/es8311_reg.h"
#include "src/es8311.h"

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "speaker.h"

static const i2s_port_t I2S_PORT = I2S_NUM_0;

static bool audio_ready = false;

static es8311_handle_t codec = nullptr;

static QueueHandle_t speakerQueue = nullptr;

static uint8_t speakerVolume = 100;


// ===== ИНИЦИАЛИЗАЦИЯ ES8311 =====

static esp_err_t initCodec() {

  codec = es8311_create(0, ES8311_ADDRESS);

  ESP_RETURN_ON_FALSE(
    codec, ESP_FAIL, "ES8311", "create failed");

  const es8311_clock_config_t clock = {
    .mclk_inverted = false,
    .sclk_inverted = false,
    .mclk_from_mclk_pin = true,
    .mclk_frequency = SAMPLE_RATE * 256,
    .sample_frequency = SAMPLE_RATE,
  };

  ESP_RETURN_ON_ERROR(
    es8311_init(
      codec,
      &clock,
      ES8311_RESOLUTION_16,
      ES8311_RESOLUTION_16),
    "ES8311",
    "init failed");

  ESP_RETURN_ON_ERROR(
    es8311_sample_frequency_config(
      codec,
      clock.mclk_frequency,
      clock.sample_frequency),
    "ES8311",
    "frequency failed");

  ESP_RETURN_ON_ERROR(
    es8311_microphone_config(codec, false),
    "ES8311",
    "microphone config failed");

  return es8311_voice_volume_set(
    codec,
    speakerVolume,
    nullptr);
}


// ===== ГЕНЕРАЦИЯ ЗВУКА =====

static void playTone(float frequency, uint32_t duration_ms) {

  const uint32_t total_samples =
    (uint64_t)SAMPLE_RATE * duration_ms / 1000;

  uint32_t played_samples = 0;

  float phase = 0;

  const float phase_step =
    frequency * 2.0f * PI / SAMPLE_RATE;

  int16_t frame[TONE_FRAME * 2];

  while (played_samples < total_samples) {

    const uint32_t chunk =
      min<uint32_t>(
        TONE_FRAME,
        total_samples - played_samples);

    for (uint32_t i = 0; i < chunk; i++) {

      const int16_t sample =
        static_cast<int16_t>(
          sinf(phase) * TONE_AMPLITUDE);

      frame[i * 2] = sample;
      frame[i * 2 + 1] = sample;

      phase += phase_step;

      if (phase >= 2.0f * PI) {
        phase -= 2.0f * PI;
      }
    }

    size_t written = 0;

    i2s_write(
      I2S_PORT,
      frame,
      chunk * sizeof(int16_t) * 2,
      &written,
      portMAX_DELAY);

    played_samples += chunk;
  }
}


// ===== ФОНОВАЯ ЗАДАЧА =====

static void speakerTask(void *parameter) {

  uint8_t event;

  while (true) {

    if (xQueueReceive(
          speakerQueue,
          &event,
          portMAX_DELAY)
        == pdTRUE) {

      if (event == 1) {

        // Включение: два коротких сигнала

        playTone(1200, 80);

        vTaskDelay(pdMS_TO_TICKS(60));

        playTone(1500, 80);

      } else {

        // Выключение: один длинный сигнал

        playTone(700, 150);
      }
    }
  }
}


// ===== ИНИЦИАЛИЗАЦИЯ ДИНАМИКА =====

void speaker_Init() {

  Serial.println("Инициализация аудиосистемы...");

  pinMode(AUDIO_PA, OUTPUT);

  digitalWrite(AUDIO_PA, LOW);

  const i2s_config_t i2s_config = {

    .mode = static_cast<i2s_mode_t>(
      I2S_MODE_MASTER | I2S_MODE_TX),

    .sample_rate = SAMPLE_RATE,

    .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,

    .channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT,

    .communication_format = I2S_COMM_FORMAT_STAND_I2S,

    .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,

    .dma_buf_count = 8,

    .dma_buf_len = 64,

    .use_apll = false,

    .tx_desc_auto_clear = true,

    .fixed_mclk = 0,

    .mclk_multiple = I2S_MCLK_MULTIPLE_256,

    .bits_per_chan = I2S_BITS_PER_CHAN_16BIT,
  };

  const i2s_pin_config_t pins = {

    .mck_io_num = I2S_MCLK,

    .bck_io_num = I2S_BCLK,

    .ws_io_num = I2S_LRCK,

    .data_out_num = I2S_DOUT,

    .data_in_num = -1,
  };

  if (i2s_driver_install(
        I2S_PORT,
        &i2s_config,
        0,
        nullptr)
      != ESP_OK) {

    Serial.println("Сбой инициализации I2S");
    return;
  }

  if (i2s_set_pin(I2S_PORT, &pins) != ESP_OK) {

    Serial.println("Сбой инициализации I2S контактов");

    i2s_driver_uninstall(I2S_PORT);
    return;
  }

  if (initCodec() != ESP_OK) {

    Serial.println("Сбой инициализации ES8311");

    i2s_driver_uninstall(I2S_PORT);
    return;
  }

  i2s_zero_dma_buffer(I2S_PORT);

  speakerQueue = xQueueCreate(8, sizeof(uint8_t));

  if (speakerQueue == nullptr) {

    Serial.println("Не удалось создать очередь воспроизведения");

    i2s_driver_uninstall(I2S_PORT);
    return;
  }

  digitalWrite(AUDIO_PA, HIGH);

  if (xTaskCreate(
        speakerTask,
        "speakerTask",
        4096,
        nullptr,
        1,
        nullptr)
      != pdPASS) {

    Serial.println("Не удалось создать задачу для динамика");

    digitalWrite(AUDIO_PA, LOW);

    vQueueDelete(speakerQueue);
    speakerQueue = nullptr;

    i2s_driver_uninstall(I2S_PORT);
    return;
  }

  audio_ready = true;

  Serial.println("Аудиосистема готова");
}


// ===== ВЫЗОВ ЗВУКОВОГО ОПОВЕЩЕНИЯ =====

void speaker_Play(bool state) {

  if (!audio_ready || speakerQueue == nullptr) {
    return;
  }

  uint8_t event = state ? 1 : 0;

  xQueueSend(speakerQueue, &event, 0);
}

// ===== УПРАВЛЕНИЕ ГРОМКОСТЬЮ =====

void speaker_SetVolume(uint8_t volume) {

  if (volume > 100) {
    volume = 100;
  }

  if (codec == nullptr) {
    return;
  }

  if (es8311_voice_volume_set(
        codec,
        volume,
        nullptr)
      == ESP_OK) {

    speakerVolume = volume;

    Serial.printf(
      "Громкость динамика: %u%%\n",
      speakerVolume);
  }
}

uint8_t speaker_GetVolume() {
  return speakerVolume;
}