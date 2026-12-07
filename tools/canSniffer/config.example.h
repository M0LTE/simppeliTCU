// Copy to config.h (not committed) and fill in.

#define WIFI_SSID     "your-ssid"
#define WIFI_PASSWORD "your-password"

// Network name: the stream is at <HOSTNAME>.local port 2323.
#define HOSTNAME "can-sniffer"

// Bus label written on every frame line, so captures from two boards
// can be merged: e.g. "itcan" (TCU pins 6/7) or "avcan" (TCU pins 26/27).
#define BUS_NAME "itcan"

// Board: WAVESHARE_ESP32_S3_RS485_CAN (default), LILYGO_T2CAN or GENERIC_ESP32.
// #define BOARD GENERIC_ESP32
