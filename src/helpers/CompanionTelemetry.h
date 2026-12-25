#pragma once

#include <math.h>
#include <stdint.h>

#include "sensors/LPPDataHelpers.h"

// The chip temperature sensor is read on a timer from the main loop and served from here,
// never from inside a telemetry request: a read in the request path was reverted once
// (9f018031) because a Heltec V4 boot looped, with requests arriving right after boot.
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
