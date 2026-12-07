// Copy to config.h (not committed) and fill in.

#define WIFI_SSID     "your-ssid"
#define WIFI_PASSWORD "your-password"

// Network name: the stream is at <HOSTNAME>.local port 2323.
#define HOSTNAME "can-sniffer"

// Bus label written on every frame line: "itcan" (TCU pins 6/7) or
// "avcan" (TCU pins 26/27). ESP32_C6_DUAL also records BUS2_NAME.
#define BUS_NAME "itcan"
// #define BUS2_NAME "avcan"

// Board: WAVESHARE_ESP32_S3_RS485_CAN (default), LILYGO_T2CAN,
// GENERIC_ESP32 or ESP32_C6_DUAL (two buses).
// #define BOARD ESP32_C6_DUAL
