#pragma once

#include <stdint.h>

// The battery voltage the SNMP agent serves: the last valid reading, held through a few
// failed reads and then dropped, so a removed battery does not stay on the graphs.
class BatteryReadingHold {
  uint16_t _mv = 0;
  uint8_t _misses = 0;

public:
  static constexpr uint8_t MAX_MISSES = 3;   // SNMP reads every 30 s

  void update(uint16_t mv, bool valid) {
    if (valid) {
      _mv = mv;
      _misses = 0;
    } else if (_mv != 0 && ++_misses >= MAX_MISSES) {
      _mv = 0;
    }
  }
  uint16_t value() const { return _mv; }   // 0: nothing to serve
};

namespace companion_battery {

// Adds the battery voltage to telemetry, or nothing when the board has no reading.
template <class Lpp, class Board>
void addVoltage(Lpp& lpp, uint8_t channel, Board& board) {
  const uint16_t mv = board.getBattMilliVolts();
  if (board.isBattReadingValid(mv)) lpp.addVoltage(channel, (float)mv / 1000.0f);
}

}  // namespace companion_battery
