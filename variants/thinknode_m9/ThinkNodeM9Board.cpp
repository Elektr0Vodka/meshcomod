#include "ThinkNodeM9Board.h"

// how long getBattMilliVolts() may repeat the last good value without a new valid sample
#define BATT_VALUE_MAX_AGE_MS (5 * 60 * 1000UL)

void ThinkNodeM9Board::begin() {
  // counterpart of gpio_deep_sleep_hold_en() in powerOff()
  gpio_deep_sleep_hold_dis();

  // The display, the LR1110 and the SD card share one SPI bus, and the display starts
  // first. Deselect all three so the others ignore its traffic.
  const uint8_t cs_pins[] = { P_LORA_NSS, ST7789_CS, SDCARD_CS };
  for (uint8_t pin : cs_pins) {
    digitalWrite(pin, HIGH);
    pinMode(pin, OUTPUT);
  }

  // power on screen
  pinMode(VEXT_ENABLE, OUTPUT);
  digitalWrite(VEXT_ENABLE, VEXT_ON_VALUE);
  delay(20);  // let the rail settle before the first SPI and I2C traffic

  ESP32Board::begin();

}

void ThinkNodeM9Board::powerOff()  {
  // enterDeepSleep() latches NSS with rtc_gpio_hold_en(), which only works on RTC pads
  // (GPIO 0-21). NSS (39) and the LR1110 reset (45) are digital pads: without this they
  // float in deep sleep and can wake the radio.
  gpio_deep_sleep_hold_en();
  enterDeepSleep(0);
}

uint16_t ThinkNodeM9Board::getBattMilliVolts() {
  // The battery divider is on ADC2, which Wi-Fi also uses: a read that loses the
  // arbitration returns 0. Average only the plausible samples (2.5 to 5.0 V at the
  // battery) and repeat the last good value for a while when there are none. 0 = not known.
  analogReadResolution(12);

  uint32_t sum = 0;
  uint8_t valid = 0;
  for (int i = 0; i < 8; i++) {
    uint32_t mv = analogReadMilliVolts(PIN_VBAT_READ);
    if (mv >= 1250 && mv <= 2500) {
      sum += mv;
      valid++;
    }
  }
  const uint32_t now = millis();
  if (valid > 0) {
    _last_batt_mv = (uint16_t)((2 * sum) / valid);
    _last_batt_ms = now;
  } else if ((uint32_t)(now - _last_batt_ms) > BATT_VALUE_MAX_AGE_MS) {
    _last_batt_mv = 0;
  }
  return _last_batt_mv;
}

const char* ThinkNodeM9Board::getManufacturerName() const {
  return "Elecrow ThinkNode M9";
}
