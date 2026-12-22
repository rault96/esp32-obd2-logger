// OBD-II logger for ESP32-S3 + SN65HVD230 (CAN 500 kbps, 11-bit IDs). READ-ONLY.
// Tested on a 2007 Toyota FJ Cruiser (1GR-FE). Other vehicles: run 01_sniffer and 02_probe first.
// Whitelist: 01 live data, 03 stored DTCs, 06 on-board monitor results, 07 pending DTCs, 09 vehicle info.
// Everything else is blocked (04 clear codes, 08 control, UDS, writes, reprogramming).
#include "driver/twai.h"
#define TX_PIN 4
#define RX_PIN 5
#define LED_PIN 21
void led(uint8_t r, uint8_t g, uint8_t b) { neopixelWrite(LED_PIN, r, g, b); }

static bool serviceAllowed(uint8_t s) { return s == 0x01 || s == 0x03 || s == 0x06 || s == 0x07 || s == 0x09; }

// The single transmit path for OBD requests (functional broadcast 0x7DF).
bool obdSendRaw(uint8_t service, const uint8_t *params, int np) {
  if (!serviceAllowed(service)) { Serial.printf("# BLOCKED service 0x%02X\n", service); return false; }
  if (np < 0 || np > 5) return false;
  twai_message_t m = {};
  m.identifier = 0x7DF; m.data_length_code = 8;
  m.data[0] = 1 + np; m.data[1] = service;
  for (int i = 0; i < np; i++) m.data[2 + i] = params[i];
  for (int i = 2 + np; i < 8; i++) m.data[i] = 0x55;
  return twai_transmit(&m, pdMS_TO_TICKS(50)) == ESP_OK;
}
bool obdSend(uint8_t service, uint8_t pid) { return obdSendRaw(service, &pid, 1); }

// Service 01, single-frame response (fast path for the CSV)
int obdQuery(uint8_t pid, uint8_t *out, uint32_t timeoutMs = 120) {
  if (!obdSend(0x01, pid)) return -1;
  uint32_t t0 = millis();
  while (millis() - t0 < timeoutMs) {
    twai_message_t r;
    if (twai_receive(&r, pdMS_TO_TICKS(10)) != ESP_OK) continue;
    if (r.identifier >= 0x7E8 && r.identifier <= 0x7EF && (r.data[0] >> 4) == 0 && r.data[1] == 0x41 && r.data[2] == pid) {
      int n = r.data[0] - 2;
      for (int i = 0; i < n && i < 5; i++) out[i] = r.data[3 + i];
      return n;
    }
  }
  return -1;
}

// ---- ISO-TP: multi-frame responses from up to 8 ECUs (0x7E8-0x7EF) ----
struct Resp { uint32_t id; int len; int total; uint8_t nextSn; bool done; uint8_t d[160]; };
static Resp resp[8];
// Returns how many ECUs answered. resp[i].d starts at the response SID (svc+0x40).
// len < 0 => negative response (NRC = -len).
int isotpRequest(uint8_t svc, const uint8_t *p, int np, uint32_t quietMs = 150) {
  for (auto &r : resp) { r.id = 0; r.len = 0; r.total = -1; r.done = false; }
  twai_clear_receive_queue();
  if (!obdSendRaw(svc, p, np)) return -1;
  uint32_t last = millis();
  while (millis() - last < quietMs) {
    twai_message_t m;
    if (twai_receive(&m, pdMS_TO_TICKS(10)) != ESP_OK) continue;
    if (m.identifier < 0x7E8 || m.identifier > 0x7EF) continue;
    Resp &r = resp[m.identifier - 0x7E8];
    uint8_t pci = m.data[0] >> 4;
    if (pci == 0) {                                   // single frame
      int n = m.data[0] & 0xF; if (n < 1 || n > 7) continue;
      if (m.data[1] == 0x7F && m.data[2] == svc) {    // negative response
        if (m.data[3] == 0x78) { last = millis(); continue; }  // "response pending", keep waiting
        r.id = m.identifier; r.len = -m.data[3]; r.done = true; continue;
      }
      if (m.data[1] != svc + 0x40) continue;
      r.id = m.identifier; memcpy(r.d, &m.data[1], n); r.len = n; r.done = true; last = millis();
    } else if (pci == 1) {                            // first frame
      int total = ((m.data[0] & 0xF) << 8) | m.data[1];
      if (m.data[2] != svc + 0x40 || total > (int)sizeof(r.d)) continue;
      r.id = m.identifier; r.total = total; memcpy(r.d, &m.data[2], 6); r.len = 6; r.nextSn = 1; r.done = false;
      // ISO-TP flow control (transport layer, not a service): "continue to send", no block limit, no delay
      twai_message_t fc = {}; fc.identifier = m.identifier - 8; fc.data_length_code = 8;
      fc.data[0] = 0x30; for (int i = 3; i < 8; i++) fc.data[i] = 0x55;
      twai_transmit(&fc, pdMS_TO_TICKS(50)); last = millis();
    } else if (pci == 2 && r.id == m.identifier && r.total > 0 && !r.done) {  // consecutive frames
      if ((m.data[0] & 0xF) != (r.nextSn & 0xF)) { r.total = -1; continue; }
      r.nextSn++;
      int take = min(7, r.total - r.len);
      memcpy(&r.d[r.len], &m.data[1], take); r.len += take; last = millis();
      if (r.len >= r.total) r.done = true;
    }
  }
  int n = 0; for (auto &r : resp) if (r.done) n++;
  return n;
}

// ---- Trouble codes: 03 stored, 07 pending ----
static char dtcLetter(uint8_t b) { return "PCBU"[(b >> 6) & 3]; }
void readDtcs(uint8_t svc, const char *label) {
  int n = isotpRequest(svc, nullptr, 0, 250);
  if (n <= 0) { Serial.printf("# %s no response\n", label); return; }
  for (auto &r : resp) {
    if (!r.done) continue;
    Serial.printf("# %s %03lX:", label, (unsigned long)r.id);
    if (r.len < 0) { Serial.printf(" NRC 0x%02X\n", -r.len); continue; }
    int found = 0;
    for (int i = 2; i + 1 < r.len; i += 2) {           // d[0]=43/47, d[1]=count
      if (!r.d[i] && !r.d[i + 1]) continue;
      Serial.printf(" %c%X%X%02X", dtcLetter(r.d[i]), (r.d[i] >> 4) & 3, r.d[i] & 0xF, r.d[i + 1]);
      found++;
    }
    if (!found) Serial.print(" none");
    Serial.println();
  }
}
void readMil() {
  uint8_t d[5];
  if (obdQuery(0x01, d) >= 1) Serial.printf("# MIL=%s ecu_codes=%d\n", (d[0] & 0x80) ? "ON" : "off", d[0] & 0x7F);
}

// ---- 09: VIN, calibration ID, CVN ----
void printAscii(const uint8_t *s, int n) { for (int i = 0; i < n; i++) if (s[i] >= 0x20 && s[i] < 0x7F) Serial.write(s[i]); }
void readVehicleInfo() {
  uint8_t p = 0x02;
  if (isotpRequest(0x09, &p, 1) > 0)
    for (auto &r : resp) if (r.done && r.len > 3) { Serial.printf("# VIN %03lX: ", (unsigned long)r.id); printAscii(&r.d[3], r.len - 3); Serial.println(); }
  p = 0x04;
  if (isotpRequest(0x09, &p, 1) > 0)
    for (auto &r : resp) if (r.done && r.len > 3) {
      Serial.printf("# CALID %03lX:", (unsigned long)r.id);
      for (int i = 3; i + 16 <= r.len; i += 16) { Serial.print(" "); printAscii(&r.d[i], 16); }
      Serial.println();
    }
  p = 0x06;
  if (isotpRequest(0x09, &p, 1) > 0)
    for (auto &r : resp) if (r.done && r.len > 3) {
      Serial.printf("# CVN %03lX:", (unsigned long)r.id);
      for (int i = 3; i + 4 <= r.len; i += 4) Serial.printf(" %02X%02X%02X%02X", r.d[i], r.d[i+1], r.d[i+2], r.d[i+3]);
      Serial.println();
    }
}

// ---- 06: misfire counters (MID A1 = total, A2-A7 = cylinders 1-6) ----
static uint32_t misfireMids = 0;   // bit i => MID 0xA1+i supported (bit31 = A1)
void scanMode06() {
  uint8_t p = 0xA0;
  if (isotpRequest(0x06, &p, 1) <= 0) { Serial.println("# MODE06 no response"); return; }
  for (auto &r : resp) if (r.done && r.len >= 6 && r.d[1] == 0xA0) {
    misfireMids = ((uint32_t)r.d[2] << 24) | ((uint32_t)r.d[3] << 16) | ((uint32_t)r.d[4] << 8) | r.d[5];
    Serial.printf("# MODE06 %03lX MIDs A1-C0: %08lX ->", (unsigned long)r.id, (unsigned long)misfireMids);
    for (int i = 0; i < 32; i++) if (misfireMids & (1UL << (31 - i))) Serial.printf(" %02X", 0xA1 + i);
    Serial.println();
    return;
  }
  Serial.println("# MODE06 no data for MIDs A1-C0");
}
void readMisfire() {
  for (uint8_t mid = 0xA1; mid <= 0xA7; mid++) {
    if (!(misfireMids & (1UL << (31 - (mid - 0xA1))))) continue;
    if (isotpRequest(0x06, &mid, 1) <= 0) continue;
    for (auto &r : resp) {
      if (!r.done || r.len < 10) continue;
      long ewma = -1, cur = -1;
      for (int i = 1; i + 9 <= r.len; i += 9) {        // [MID TID UASID valH valL minH minL maxH maxL]
        if (r.d[i] != mid) continue;
        uint16_t v = (r.d[i + 3] << 8) | r.d[i + 4];
        if (r.d[i + 1] == 0x0B) ewma = v;              // average of the last 10 drive cycles
        if (r.d[i + 1] == 0x0C) cur = v;               // current / last drive cycle
      }
      if (mid == 0xA1) Serial.print("# MISFIRE total");
      else Serial.printf("# MISFIRE cyl%d", mid - 0xA1);
      Serial.printf(" ewma=%ld current=%ld\n", ewma, cur);
      break;
    }
  }
}

// ---- Supported PIDs (01 00/20/40/60): unsupported ones are left empty and never requested ----
static uint8_t supMask[16]; static bool supLoaded = false;
void loadSupported() {
  uint8_t d[5];
  for (uint8_t base = 0x00; base <= 0x60; base += 0x20) {
    if (obdQuery(base, d) < 4) break;
    for (int i = 0; i < 4; i++) supMask[base / 8 + i] = d[i];
    supLoaded = true;
    if (!(d[3] & 1)) break;
  }
  Serial.print("# PIDS supported:");
  for (int p = 1; p < 0x80; p++) if (supMask[(p - 1) / 8] & (0x80 >> ((p - 1) % 8))) Serial.printf(" %02X", p);
  Serial.println();
}
static bool supported(uint8_t pid) { return !supLoaded || (supMask[(pid - 1) / 8] & (0x80 >> ((pid - 1) % 8))); }
static int q(uint8_t pid, uint8_t *d) { return supported(pid) ? obdQuery(pid, d) : -1; }

void fld(bool ok, float v, int dec) { if (ok) Serial.print(v, dec); Serial.print(','); }

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis(); while (!Serial && millis() - t0 < 3000) delay(10);
  twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT((gpio_num_t)TX_PIN, (gpio_num_t)RX_PIN, TWAI_MODE_NORMAL);
  g.rx_queue_len = 32;
  twai_timing_config_t t = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t f = {.acceptance_code = (uint32_t)0x7E8 << 21, .acceptance_mask = 0x00FFFFFF, .single_filter = true};
  if (twai_driver_install(&g, &t, &f) != ESP_OK || twai_start() != ESP_OK) { Serial.println("# ERROR TWAI"); led(30,0,0); while(1) delay(1000); }
  Serial.println("# CSV obd_logger v6 (read-only: 01 03 06 07 09)");
  Serial.println("ms,rpm,coolant_c,speed_kmh,load_pct,stft1,ltft1,stft2,ltft2,maf_gs,iat_c,tps_pct,volt_v,o2_b1s1_lambda,o2_b2s1_lambda,o2_b1s2_v,timing_deg,o2_b2s2_v,cmd_lambda");
}

static uint32_t lastRpmOkMs = 0;
void checkBus() {
  twai_status_info_t st; twai_get_status_info(&st);
  if (st.state == TWAI_STATE_BUS_OFF) twai_initiate_recovery();
  else if (st.state == TWAI_STATE_STOPPED) twai_start();
}
void diagnostics() { readMil(); readDtcs(0x03, "DTC"); readDtcs(0x07, "PENDING"); readMisfire(); }

void loop() {
  static uint32_t lastDiag = 0; static bool infoDone = false;
  checkBus();
  bool alive = lastRpmOkMs && millis() - lastRpmOkMs < 5000;
  if (alive && !infoDone) { infoDone = true; loadSupported(); readVehicleInfo(); scanMode06(); diagnostics(); lastDiag = millis(); }
  else if (alive && millis() - lastDiag > 60000) { lastDiag = millis(); diagnostics(); }

  uint8_t d[5]; int n; bool ok;
  Serial.printf("%lu,", (unsigned long)millis());
  n = obdQuery(0x0C, d); bool rpmOk = n >= 2;       fld(rpmOk, ((d[0]<<8)|d[1]) / 4.0, 0);
  n = q(0x05, d); ok = n >= 1;               fld(ok, d[0] - 40, 0);
  n = q(0x0D, d); ok = n >= 1;               fld(ok, d[0], 0);
  n = q(0x04, d); ok = n >= 1;               fld(ok, d[0] * 100.0 / 255, 1);
  const uint8_t trims[4] = {0x06, 0x07, 0x08, 0x09};
  for (int i = 0; i < 4; i++) { n = q(trims[i], d); ok = n >= 1; fld(ok, (d[0] - 128) * 100.0 / 128, 1); }
  n = q(0x10, d); ok = n >= 2;               fld(ok, ((d[0]<<8)|d[1]) / 100.0, 2);
  n = q(0x0F, d); ok = n >= 1;               fld(ok, d[0] - 40, 0);
  n = q(0x11, d); ok = n >= 1;               fld(ok, d[0] * 100.0 / 255, 1);
  n = q(0x42, d); ok = n >= 2;               fld(ok, ((d[0]<<8)|d[1]) / 1000.0, 2);
  n = q(0x24, d); ok = n >= 4;               fld(ok, ((d[0]<<8)|d[1]) * 2.0 / 65536, 3);
  n = q(0x28, d); ok = n >= 4;  /* B2S1 wideband (careful: 0x34 is B1S1 again) */               fld(ok, ((d[0]<<8)|d[1]) * 2.0 / 65536, 3);
  n = q(0x15, d); ok = n >= 1;               fld(ok, d[0] / 200.0, 3);
  n = q(0x0E, d); ok = n >= 1;               fld(ok, d[0] / 2.0 - 64, 1);
  n = q(0x19, d); ok = n >= 1;               fld(ok, d[0] / 200.0, 3);  // B2S2 (after the catalytic converter, bank 2)
  n = q(0x44, d); ok = n >= 2;               { if (ok) Serial.print(((d[0]<<8)|d[1]) * 2.0 / 65536, 3); }  // lambda commanded by the ECU
  Serial.println();
  static int miss = 0;
  if (rpmOk) { miss = 0; lastRpmOkMs = millis(); led(0, 25, 0); }
  else if (++miss >= 3) { led(30, 0, 0); if (miss == 3) Serial.println("# ECU not responding (ignition OFF or bus asleep)"); delay(500); }
}
