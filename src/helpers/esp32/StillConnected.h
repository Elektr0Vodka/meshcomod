#pragma once

#include <WiFi.h>
#include <errno.h>

// WiFiClient::connected() decides by errno after a recv() of 0 bytes, but lwIP leaves errno as it is while data waits.
// An error left there by another socket would then end a healthy connection.
#ifdef WITH_COMPANION_WEB
inline bool stillConnected(WiFiClient& client) {
  errno = 0;
  return client.connected();
}
#else   // a macro, so that these builds keep exactly the code they had
#define stillConnected(client) (client).connected()
#endif
