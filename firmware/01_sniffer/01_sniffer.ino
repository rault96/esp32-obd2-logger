// Step 1 (sniffer): TWAI LISTEN_ONLY at 500 kbps. Transmits NOTHING.
#include "driver/twai.h"

#define TX_PIN 4
#define RX_PIN 5
#define LED_PIN 21   // onboard WS2812 on the ESP32-S3-Zero

static uint32_t nFrames = 0, lastRep = 0, lastFrameMs = 0;

void led(uint8_t r, uint8_t g, uint8_t b) { neopixelWrite(LED_PIN, r, g, b); }

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 3000) delay(10);
  led(0, 0, 20);  // blue = listening
  twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT((gpio_num_t)TX_PIN, (gpio_num_t)RX_PIN, TWAI_MODE_LISTEN_ONLY);
  g.rx_queue_len = 64;
  twai_timing_config_t t = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  if (twai_driver_install(&g, &t, &f) != ESP_OK || twai_start() != ESP_OK) {
    Serial.println("# ERROR: could not start TWAI");
    led(30, 0, 0);
    while (1) delay(1000);
  }
  Serial.println("# LISTEN_ONLY 500 kbps ready. Turn the ignition ON.");
}

void loop() {
  twai_message_t m;
  while (twai_receive(&m, 0) == ESP_OK) {
    nFrames++; lastFrameMs = millis();
    Serial.printf("%lu,%s0x%03lX,%d,", (unsigned long)millis(), m.extd ? "X" : "", (unsigned long)m.identifier, m.data_length_code);
    for (int i = 0; i < m.data_length_code; i++) Serial.printf("%02X%s", m.data[i], i < m.data_length_code - 1 ? " " : "");
    Serial.println();
    led(0, 20, 0);
  }
  if (millis() - lastFrameMs > 300) led(0, 0, 20);
  if (millis() - lastRep > 2000) {
    lastRep = millis();
    twai_status_info_t s; twai_get_status_info(&s);
    Serial.printf("# frames=%lu rx_err=%lu bus_err=%lu state=%d rx_missed=%lu\n", (unsigned long)nFrames,
                  (unsigned long)s.rx_error_counter, (unsigned long)s.bus_error_count, (int)s.state, (unsigned long)s.rx_missed_count);
  }
}
