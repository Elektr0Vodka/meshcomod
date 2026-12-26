#include "RadioStart.h"

#if defined(ESP32)

#include <Arduino.h>
#include <WiFi.h>
#include <esp_attr.h>
#include <esp_system.h>
#include <esp_task_wdt.h>

#include "WifiRuntimeStore.h"

using RadioStartPolicy::Heap;
using RadioStartPolicy::Reason;

// Survives a watchdog restart. Power-on leaves garbage, see lastBleStartHung().
static RTC_NOINIT_ATTR volatile uint32_t s_ble_start_marker;

static Reason s_ble_reason = Reason::Off;
static Reason s_wifi_last = Reason::Running;   // outcome of the last start attempt
static uint32_t s_wifi_last_ms = 0;
static uint8_t s_wifi_driver_failures = 0;

static const int kBootLines = 4;
static const uint32_t kBootRepeatMs = 10000;
static char s_boot_lines[kBootLines][96];
static int s_boot_line_count = 0;

namespace RadioStart {

Heap heapNow() {
  return {ESP.getFreeHeap(), ESP.getMaxAllocHeap()};
}

bool checksMemory() {
  return !psramFound();
}

static bool staUp() {
  return (WiFi.getMode() & WIFI_MODE_STA) != 0;
}

Reason checkWifi(bool just_released) {
  RadioStartPolicy::WifiInputs in;
  in.radio_enabled = true;   // the caller decided that Wi-Fi is wanted
  in.has_network = true;
  in.driver_ready = RadioStartPolicy::wifiDriverReady(WiFi.getMode() != WIFI_MODE_NULL, just_released);
  in.check_memory = checksMemory();
  in.heap = heapNow();
  return RadioStartPolicy::decideWifi(in, RadioStartPolicy::kWifiLimits);
}

bool startWifiSta(bool just_released) {
  if (staUp()) {
    s_wifi_last = Reason::Running;
    return true;
  }
  const Heap heap = heapNow();
  Reason r = checkWifi(just_released);
  if (r == Reason::Running) {
    if (WiFi.mode(WIFI_STA)) {
      s_wifi_driver_failures = 0;
    } else {
      r = Reason::StartFailed;
      if (s_wifi_driver_failures < 255) s_wifi_driver_failures++;
    }
  }
  if (r != s_wifi_last && RadioStartPolicy::isRefusal(r)) {
    Serial.printf("[wifi] %s (free=%u block=%u)\n", RadioStartPolicy::statusText(r),
                  (unsigned)heap.free_bytes, (unsigned)heap.largest_block);
  }
  s_wifi_last = r;
  s_wifi_last_ms = millis();
  return r == Reason::Running;
}

bool retryWifiSta() {
  if (RadioStartPolicy::isRefusal(s_wifi_last) && !staUp() &&
      !RadioStartPolicy::wifiRetryDue(s_wifi_last, s_wifi_driver_failures,
                                      (uint32_t)(millis() - s_wifi_last_ms))) {
    return false;
  }
  return startWifiSta();
}

void resetWifiRetry() {
  s_wifi_last = Reason::Running;
  s_wifi_driver_failures = 0;
}

Reason wifiReason() {
  if (staUp()) return Reason::Running;
  if (!wifiConfigGetRadioEnabled()) return Reason::Off;
  if (RadioStartPolicy::isRefusal(s_wifi_last)) return s_wifi_last;
  return wifiConfigHasRuntime() ? Reason::Off : Reason::NoNetwork;
}

static bool crashReset() {
  switch (esp_reset_reason()) {
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
      return true;
    default:
      return false;
  }
}

bool lastBleStartHung() {
  static bool s_read = false;
  static bool s_hung = false;
  if (!s_read) {
    s_read = true;
    s_hung = RadioStartPolicy::lastBleStartHung(s_ble_start_marker, crashReset());
    s_ble_start_marker = 0;
  }
  return s_hung;
}

RadioStartPolicy::Limits bleLimitsNow() {
  return RadioStartPolicy::bleLimits(WiFi.status() == WL_CONNECTED);
}

Reason bleReason() { return s_ble_reason; }
void setBleReason(Reason reason) { s_ble_reason = reason; }

BleStartWatch::BleStartWatch() {
  lastBleStartHung();   // read the old marker before it is overwritten
  s_ble_start_marker = RadioStartPolicy::kBleStartMarker;
  // Touch builds keep the loop task on the watchdog: leave it there afterwards.
  _watching = esp_task_wdt_status(NULL) != ESP_OK && esp_task_wdt_add(NULL) == ESP_OK;
  esp_task_wdt_reset();
}

BleStartWatch::~BleStartWatch() {
  if (_watching) esp_task_wdt_delete(NULL);
  s_ble_start_marker = 0;
}

void logBootHeap(const char* when, const char* note) {
  if (s_boot_line_count >= kBootLines) return;
  const Heap heap = heapNow();
  char* line = s_boot_lines[s_boot_line_count++];
  // Formatted here, not with Serial.printf: that allocates for lines over 63 characters
  // and prints nothing when the heap is gone, which is when these lines matter.
  snprintf(line, sizeof(s_boot_lines[0]), "[boot] heap %s: free=%u block=%u %s", when,
           (unsigned)heap.free_bytes, (unsigned)heap.largest_block, note);
  Serial.println(line);
  delay(20);   // let USB send it before the next radio start
}

void repeatBootHeapLog() {
  static bool s_done = false;
  if (s_done || millis() < kBootRepeatMs) return;
  s_done = true;
  for (int i = 0; i < s_boot_line_count; i++) Serial.println(s_boot_lines[i]);
  logBootHeap("now");   // with Wi-Fi associated and the servers up
}

}  // namespace RadioStart

#endif
