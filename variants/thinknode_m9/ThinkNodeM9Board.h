#pragma once

#include <Arduino.h>
#include <helpers/ESP32Board.h>

class ThinkNodeM9Board : public ESP32Board {
  uint16_t _last_batt_mv = 0;
  uint32_t _last_batt_ms = 0;   // millis() of the last valid sample

public:
  void begin();
  void powerOff() override;
  uint16_t getBattMilliVolts() override;
  const char* getManufacturerName() const override;
};
