/* Included in every file by platformio.ini. From BriSignal, scripts/nimble_connections.h
 * (GPL-3.0): on the ESP32-S3, sdkconfig.h of the Arduino core sets the number of connections, and a
 * plain -D option has no effect there. */
#include "sdkconfig.h"

#undef CONFIG_BT_NIMBLE_MAX_CONNECTIONS
#define CONFIG_BT_NIMBLE_MAX_CONNECTIONS 4
