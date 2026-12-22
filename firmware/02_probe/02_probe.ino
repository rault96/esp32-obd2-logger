// Step 2 (probe): NORMAL mode 500 kbps, RPM + supported PIDs.
// Read-only: every TX goes through obdSend(), which whitelists services 0x01, 0x03, 0x09.
#include "driver/twai.h"
#define TX_PIN 4
#define RX_PIN 5
#define LED_PIN 21
void led(uint8_t r, uint8_t g, uint8_t b) { neopixelWrite(LED_PIN, r, g, b); }

static bool serviceAllowed(uint8_t s) { return s == 0x01 || s == 0x03 || s == 0x09; }

// The single transmit path. Blocks any service outside the whitelist.
bool obdSend(uint8_t service, uint8_t pid) {
  if (!serviceAllowed(service)) { Serial.printf("# BLOCKED service 0x%02X\n", service); return false; }
  twai_message_t m = {};
  m.identifier = 0x7DF; m.data_length_code = 8;
  m.data[0] = (service == 0x03) ? 1 : 2;
  m.data[1] = service; m.data[2] = pid;
  for (int i = 3; i < 8; i++) m.data[i] = 0x55;
  return twai_transmit(&m, pdMS_TO_TICKS(50)) == ESP_OK;
}

// Sends service 01 + pid; waits for 41 pid on 0x7E8-0x7EF. Returns the data bytes in out.
int obdQuery(uint8_t pid, uint8_t *out, uint32_t timeoutMs = 300) {
  twai_clear_receive_queue();
  if (!obdSend(0x01, pid)) return -1;
  uint32_t t0 = millis();
  while (millis() - t0 < timeoutMs) {
    twai_message_t r;
    if (twai_receive(&r, pdMS_TO_TICKS(20)) != ESP_OK) continue;
    if (r.identifier >= 0x7E8 && r.identifier <= 0x7EF && r.data[1] == 0x41 && r.data[2] == pid) {
      int n = r.data[0] - 2;
      for (int i = 0; i < n && i < 5; i++) out[i] = r.data[3 + i];
      return n;
    }
  }
  return -1;
}

void guide() {
  Serial.println("# NO RESPONSE from the ECU. Check:");
  Serial.println("#  1) CANH (pin 6) / CANL (pin 14) not swapped; 2) solid GND on pins 4/5");
  Serial.println("#  3) Termination: pin 6 to pin 14 should read ~60 ohm (ignition off)");
  Serial.println("#  4) Ignition ON / engine running; 5) other bitrates: 250k / 125k (ISO 15765)");
  Serial.println("#  6) Transceiver TX/RX: CTX->GPIO4, CRX->GPIO5");
}

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis(); while (!Serial && millis() - t0 < 3000) delay(10);
  led(0, 0, 20);
  twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT((gpio_num_t)TX_PIN, (gpio_num_t)RX_PIN, TWAI_MODE_NORMAL);
  g.rx_queue_len = 32;
  twai_timing_config_t t = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t f = {.acceptance_code = (uint32_t)0x7E8 << 21, .acceptance_mask = 0x00FFFFFF, .single_filter = true};
  if (twai_driver_install(&g, &t, &f) != ESP_OK || twai_start() != ESP_OK) { Serial.println("# ERROR TWAI"); led(30,0,0); while(1) delay(1000); }
  Serial.println("# NORMAL mode 500k, filter 0x7E8-0x7EF. Services 01/03/09 only.");
}

void loop() {
  uint8_t d[5];
  int n = obdQuery(0x0C, d);
  if (n >= 2) {
    led(0, 30, 0);
    Serial.printf("RPM=%.1f  (raw %02X %02X)\n", ((d[0] << 8) | d[1]) / 4.0, d[0], d[1]);
    for (uint8_t base = 0x00; base <= 0x60; base += 0x20) {
      if (obdQuery(base, d) == 4) {
        uint32_t mask = ((uint32_t)d[0] << 24) | (d[1] << 16) | (d[2] << 8) | d[3];
        Serial.printf("SUPPORTED %02X-%02X: %08lX ->", base + 1, base + 0x20, (unsigned long)mask);
        for (int i = 0; i < 32; i++) if (mask & (1UL << (31 - i))) Serial.printf(" %02X", base + 1 + i);
        Serial.println();
        if (!(mask & 1)) break;  // next block not supported
      } else Serial.printf("# no response for block %02X\n", base);
    }
    Serial.println("# DONE. Reset the ESP to run again.");
    while (1) delay(1000);
  }
  led(30, 0, 0);
  static int fails = 0;
  if (++fails % 5 == 1) guide();
  twai_status_info_t s; twai_get_status_info(&s);
  Serial.printf("# attempt %d state=%d tx_err=%lu bus_err=%lu\n", fails, (int)s.state, (unsigned long)s.tx_error_counter, (unsigned long)s.bus_error_count);
  delay(1000);
}
