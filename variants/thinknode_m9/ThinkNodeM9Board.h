#pragma once

#include <Arduino.h>
#include <helpers/ESP32Board.h>

class ThinkNodeM9Board : public ESP32Board {
  uint16_t _last_batt_mv = 0;

public:
  void begin();
  void powerOff() override;
  uint16_t getBattMilliVolts() override;
  const char* getManufacturerName() const override;
};
