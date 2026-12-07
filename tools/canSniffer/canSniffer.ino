// canSniffer - listen-only CAN recorder for reverse engineering.
//
// Records every frame on one or two CAN buses and streams it over WiFi (TCP)
// and USB serial in candump log format:
//
//   (1733580000.123456) itcan 56E#6608000000
//
// The TWAI controller runs in listen-only mode: it never transmits, never
// acknowledges and never raises error frames, so it cannot disturb the car.
//
// Markers: any line a TCP client sends, or a press of the BOOT button, is
// recorded in the stream as "# MARK <text>", so captures can be lined up
// with what was done in the car. Every 10 s a "# STAT" line reports frame
// and loss counters.
//
// Usage:  nc can-sniffer.local 2323 | tee capture.log
//         then type a line (e.g. "timer on") and press Enter to mark it.

#include <WiFi.h>
#include <ESPmDNS.h>
#include <sys/time.h>
#include "driver/twai.h"

#if __has_include("config.h")
#include "config.h"
#else
#error "Copy config.example.h to config.h and set your WiFi details."
#endif

#define WAVESHARE_ESP32_S3_RS485_CAN 1
#define LILYGO_T2CAN                 2
#define GENERIC_ESP32                3
#define ESP32_C6_DUAL                4

#ifndef BOARD
#define BOARD WAVESHARE_ESP32_S3_RS485_CAN
#endif

struct Bus {
  const char* name;
  int txPin;
  int rxPin;
  twai_handle_t handle;
  bool running;
  uint32_t frames;
};

#if BOARD == WAVESHARE_ESP32_S3_RS485_CAN
static Bus buses[] = {{BUS_NAME, 15, 16}};
#define BUTTON_PIN 0
#elif BOARD == LILYGO_T2CAN
static Bus buses[] = {{BUS_NAME, 7, 6}};
#define BUTTON_PIN 0
#elif BOARD == GENERIC_ESP32
// Any ESP32 plus an SN65HVD230 transceiver; change to match your wiring.
static Bus buses[] = {{BUS_NAME, 5, 4}};
#define BUTTON_PIN 0
#elif BOARD == ESP32_C6_DUAL
// ESP32-C6 (e.g. Super Mini) with two SN65HVD230 transceivers:
// bus 1 TX GPIO4 RX GPIO5, bus 2 TX GPIO6 RX GPIO7.
#ifndef BUS2_NAME
#define BUS2_NAME "avcan"
#endif
static Bus buses[] = {{BUS_NAME, 4, 5}, {BUS2_NAME, 6, 7}};
#define BUTTON_PIN 9
#else
#error "Unknown BOARD"
#endif

static const int BUS_COUNT = sizeof(buses) / sizeof(buses[0]);
#define TCP_PORT 2323
#define MAX_CLIENTS 2
#define STAT_INTERVAL_MS 10000

static WiFiServer server(TCP_PORT);
static WiFiClient clients[MAX_CLIENTS];
static String clientLine[MAX_CLIENTS];

static uint32_t sendDrops = 0;
static uint32_t markCount = 0;
static bool timeSynced = false;

// Output buffer, flushed once per loop so TCP gets large writes.
static char outBuf[8192];
static size_t outLen = 0;

static void flushOut() {
  if (outLen == 0) return;
  Serial.write((const uint8_t*)outBuf, outLen);
  for (int i = 0; i < MAX_CLIENTS; i++) {
    if (clients[i] && clients[i].connected()) {
      size_t n = clients[i].write((const uint8_t*)outBuf, outLen);
      if (n != outLen) sendDrops++;
    }
  }
  outLen = 0;
}

static void emit(const char* line) {
  size_t len = strlen(line);
  if (outLen + len > sizeof(outBuf)) flushOut();
  if (len > sizeof(outBuf)) return;
  memcpy(outBuf + outLen, line, len);
  outLen += len;
}

static void timestamp(char* buf, size_t size) {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  snprintf(buf, size, "(%ld.%06ld)", (long)tv.tv_sec, (long)tv.tv_usec);
}

static void mark(const char* text) {
  char ts[32], line[160];
  timestamp(ts, sizeof(ts));
  markCount++;
  snprintf(line, sizeof(line), "# MARK %s %u %s\n", ts, (unsigned)markCount, text);
  emit(line);
  flushOut();
}

static void emitFrame(const Bus& bus, const twai_message_t& m) {
  char ts[32], line[96];
  timestamp(ts, sizeof(ts));
  int p = snprintf(line, sizeof(line), "%s %s ", ts, bus.name);
  p += snprintf(line + p, sizeof(line) - p, m.extd ? "%08lX#" : "%03lX#", (unsigned long)m.identifier);
  if (m.rtr) {
    p += snprintf(line + p, sizeof(line) - p, "R");
  } else {
    for (int i = 0; i < m.data_length_code && i < 8; i++) {
      p += snprintf(line + p, sizeof(line) - p, "%02X", m.data[i]);
    }
  }
  snprintf(line + p, sizeof(line) - p, "\n");
  emit(line);
}

static void emitStat() {
  char ts[32], line[220];
  timestamp(ts, sizeof(ts));
  for (int b = 0; b < BUS_COUNT; b++) {
    Bus& bus = buses[b];
    if (!bus.running) {
      snprintf(line, sizeof(line), "# STAT %s bus=%s state=failed\n", ts, bus.name);
      emit(line);
      continue;
    }
    twai_status_info_t s;
    if (twai_get_status_info_v2(bus.handle, &s) != ESP_OK) continue;
    const char* state = s.state == TWAI_STATE_RUNNING ? "running"
                      : s.state == TWAI_STATE_BUS_OFF ? "bus-off"
                      : s.state == TWAI_STATE_RECOVERING ? "recovering" : "stopped";
    snprintf(line, sizeof(line),
             "# STAT %s bus=%s frames=%lu rx_missed=%lu rx_overrun=%lu bus_errors=%lu queued=%lu send_drops=%lu state=%s time=%s\n",
             ts, bus.name, (unsigned long)bus.frames, (unsigned long)s.rx_missed_count,
             (unsigned long)s.rx_overrun_count, (unsigned long)s.bus_error_count,
             (unsigned long)s.msgs_to_rx, (unsigned long)sendDrops, state,
             timeSynced ? "ntp" : "uptime");
    emit(line);
  }
}

static void startCan() {
  for (int b = 0; b < BUS_COUNT; b++) {
    Bus& bus = buses[b];
    twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT_V2(
        b, (gpio_num_t)bus.txPin, (gpio_num_t)bus.rxPin, TWAI_MODE_LISTEN_ONLY);
    g.rx_queue_len = 1024;
    twai_timing_config_t t = TWAI_TIMING_CONFIG_500KBITS();
    twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
    bus.running = twai_driver_install_v2(&g, &t, &f, &bus.handle) == ESP_OK &&
                  twai_start_v2(bus.handle) == ESP_OK;
    if (!bus.running) Serial.printf("# ERROR CAN start failed on %s\n", bus.name);
  }
}

static void acceptClients() {
  WiFiClient c = server.accept();
  if (!c) return;
  for (int i = 0; i < MAX_CLIENTS; i++) {
    if (!clients[i] || !clients[i].connected()) {
      clients[i] = c;
      clients[i].setNoDelay(true);
      clientLine[i] = "";
      clients[i].print("# canSniffer listen-only 500k buses=");
      for (int b = 0; b < BUS_COUNT; b++) {
        clients[i].print(buses[b].name);
        clients[i].print(b + 1 < BUS_COUNT ? "," : "\n");
      }
      return;
    }
  }
  c.println("# busy");
  c.stop();
}

static void readClients() {
  for (int i = 0; i < MAX_CLIENTS; i++) {
    if (!clients[i] || !clients[i].connected()) continue;
    while (clients[i].available()) {
      char ch = clients[i].read();
      if (ch == '\n' || ch == '\r') {
        clientLine[i].trim();
        if (clientLine[i].length()) mark(clientLine[i].c_str());
        clientLine[i] = "";
      } else if (clientLine[i].length() < 100) {
        clientLine[i] += ch;
      }
    }
  }
}

static void checkButton() {
  static bool last = true;
  static uint32_t changedAt = 0;
  bool now = digitalRead(BUTTON_PIN);
  if (now != last && millis() - changedAt > 50) {
    changedAt = millis();
    last = now;
    if (!now) mark("button");
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  startCan();

  WiFi.setHostname(HOSTNAME);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  configTime(0, 0, "pool.ntp.org");
  MDNS.begin(HOSTNAME);
  server.begin();
}

void loop() {
  if (!timeSynced) {
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    if (tv.tv_sec > 1700000000) {
      timeSynced = true;
      mark("ntp-synced");
    }
  }

  acceptClients();
  readClients();
  checkButton();

  twai_message_t m;
  for (int b = 0; b < BUS_COUNT; b++) {
    Bus& bus = buses[b];
    if (!bus.running) continue;
    for (int i = 0; i < 256 && twai_receive_v2(bus.handle, &m, 0) == ESP_OK; i++) {
      bus.frames++;
      emitFrame(bus, m);
    }
  }

  static uint32_t lastStat = 0;
  if (millis() - lastStat >= STAT_INTERVAL_MS) {
    lastStat = millis();
    emitStat();
  }

  flushOut();
  delay(1);
}
