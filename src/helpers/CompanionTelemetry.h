#pragma once

#include <math.h>
#include <stdint.h>

#include "sensors/LPPDataHelpers.h"

// The chip temperature is off on ESP32 unless a build sets -D COMPANION_ESP32_CHIP_TEMP=1.
// A read here boot looped a Heltec V4 and was reverted (9f018031). Likely cause, not proven:
// on the ESP32-S3 temperatureRead() waits for the sensor with interrupts off and no timeout,
// and the Wi-Fi PHY uses the same sensor. Reading on a timer does not remove that risk, so
// do not turn it on by default before it has soaked on a V4 with Wi-Fi up.
#if defined(ESP32) && !(defined(COMPANION_ESP32_CHIP_TEMP) && COMPANION_ESP32_CHIP_TEMP)
  #define COMPANION_CHIP_TEMP 0
#else
  #define COMPANION_CHIP_TEMP 1
#endif

// Where enabled, the sensor is read on a timer from the main loop and served from here.
class McuTemperatureCache {
  float _value = NAN;
  uint32_t _last_ms = 0;
  bool _sampled = false;

public:
  static constexpr uint32_t FIRST_READ_MS = 30000;
  static constexpr uint32_t INTERVAL_MS = 30000;

  bool due(uint32_t now_ms) const {
    return _sampled ? (uint32_t)(now_ms - _last_ms) >= INTERVAL_MS : now_ms >= FIRST_READ_MS;
  }
  void store(float celsius, uint32_t now_ms) {
    _value = celsius;
    _last_ms = now_ms;
    _sampled = true;
  }
  float get() const { return _value; }   // NAN until sampled, or when the chip has no sensor
};

namespace companion_telemetry {

// Telemetry bytes a reply to another node can carry; flood_path_bytes is -1 for a direct
// reply. A longer reply is lost whole: the requester cannot fit a direct one of more than
// 156 bytes into its 176 byte app frame, and a flood reply also carries the path (153 is a
// few bytes under the exact limit for longer paths).
inline int maxRemoteData(int flood_path_bytes) {
  return flood_path_bytes < 0 ? 156 : 153 - flood_path_bytes;
}

// Appends the chip temperature, unless there is none, a sensor already reported a
// temperature on this channel, or the entry would take the data past max_size.
template <class Lpp>
void addMcuTemperature(Lpp& lpp, uint8_t channel, float celsius, int max_size) {
  const int ENTRY_SIZE = 4;   // channel, type, 2 data bytes
  if (isnan(celsius) || lpp.getSize() + ENTRY_SIZE > max_size) return;

  LPPReader reader(lpp.getBuffer(), lpp.getSize());
  uint8_t ch, type;
  while (reader.readHeader(ch, type)) {
    if (ch == channel && type == LPP_TEMPERATURE) return;
    reader.skipData(type);
  }
  lpp.addTemperature(channel, celsius);
}

}  // namespace companion_telemetry
