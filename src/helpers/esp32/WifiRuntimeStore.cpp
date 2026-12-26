#include "WifiRuntimeStore.h"
#include "RadioStart.h"

#if defined(ESP32)

#include "SdNvsPrefs.h"   // NVS, or SD /meshcomod fallback when NVS is unusable (Launcher)
#include "../WifiCredentialText.h"
#include "../WifiDisconnectReason.h"
#include <WiFi.h>
#include <cstring>

static const char *WIFI_CONFIG_NAMESPACE = "meshcomod";
static const char *WIFI_CONFIG_SSID_KEY = "wifi_ssid";
static const char *WIFI_CONFIG_PWD_KEY = "wifi_pwd";
static const char *WIFI_CONFIG_RADIO_EN_KEY = "wifi_radio_en";
static const char *WIFI_CONFIG_WIFI_CHOSEN_KEY = "wifi_chosen";
static const char *WIFI_CONFIG_BLE_EN_KEY = "ble_en";   // BLE radio on/off (default on)
static const char *WIFI_CONFIG_SNMP_EN_KEY = "snmp_en";       // SNMP agent on/off (default off)
static const char *WIFI_CONFIG_SNMP_COMM_KEY = "snmp_comm";   // SNMP community (default "public")
static const char *WIFI_CONFIG_MQTT_BOOTED_KEY = "mqtt_booted"; // an _mqtt image has booted here (Wi-Fi adopt done)

static SdNvsPrefs s_prefs;
static bool s_begun = false;
static volatile bool s_wifi_apply_requested = false;
static WifiDisconnectReason::Tracker s_reason;

static_assert(WIFI_CONFIG_SSID_MAX == WifiCredentialText::kMaxSsidLen + 1, "SSID buffer and limit differ");
static_assert(WIFI_CONFIG_PWD_MAX == WifiCredentialText::kMaxPwdLen + 1, "password buffer and limit differ");

static void watchStationEvents() {
  static bool watching = false;
  if (watching) return;
  watching = true;
  WiFi.onEvent([](arduino_event_id_t event, arduino_event_info_t info) {
    if (event == ARDUINO_EVENT_WIFI_STA_CONNECTED) s_reason.onAssociated();
    else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) s_reason.onGotIp();
    else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
      s_reason.onDisconnected(info.wifi_sta_disconnected.reason);
  });
}

bool wifiConfigGetStatusReason(char *buf, size_t len) {
  const bool connected = (WiFi.status() == WL_CONNECTED);
  return s_reason.format(connected, connected && (uint32_t)WiFi.localIP() != 0, buf, len);
}

bool wifiConfigTakeReasonChange(char *buf, size_t len) {
  return s_reason.takeChange(buf, len);
}

void wifiConfigBegin() {
  watchStationEvents();
  if (s_begun) return;
  s_begun = s_prefs.begin(WIFI_CONFIG_NAMESPACE, true);
  if (!s_begun) {
    if (s_prefs.begin(WIFI_CONFIG_NAMESPACE, false)) {
      s_prefs.end();
      s_begun = s_prefs.begin(WIFI_CONFIG_NAMESPACE, true);
    }
  }
}

bool wifiConfigHasRuntime() {
  if (!s_begun) wifiConfigBegin();
  if (!s_prefs.isKey(WIFI_CONFIG_SSID_KEY)) return false;
  char ssid[WIFI_CONFIG_SSID_MAX];
  s_prefs.getString(WIFI_CONFIG_SSID_KEY, ssid, sizeof(ssid));
  return ssid[0] != '\0';
}

void wifiConfigGetSsid(char *buf, size_t len) {
  if (!buf || len == 0) return;
  buf[0] = '\0';
  if (!s_begun) wifiConfigBegin();
  if (s_prefs.isKey(WIFI_CONFIG_SSID_KEY))
    s_prefs.getString(WIFI_CONFIG_SSID_KEY, buf, len);
  buf[len - 1] = '\0';
}

void wifiConfigGetPwd(char *buf, size_t len) {
  if (!buf || len == 0) return;
  buf[0] = '\0';
  if (!s_begun) wifiConfigBegin();
  if (s_prefs.isKey(WIFI_CONFIG_PWD_KEY))
    s_prefs.getString(WIFI_CONFIG_PWD_KEY, buf, len);
  buf[len - 1] = '\0';
}

bool wifiConfigSetSsid(const char *ssid) {
  if (!WifiCredentialText::ssidFits(ssid)) return false;
  if (!s_begun) {
    wifiConfigBegin();
  }
  s_prefs.end();
  if (!s_prefs.begin(WIFI_CONFIG_NAMESPACE, false)) return false;
  bool ok = s_prefs.putString(WIFI_CONFIG_SSID_KEY, ssid);
  s_reason.reset();
  s_prefs.end();
  s_begun = s_prefs.begin(WIFI_CONFIG_NAMESPACE, true);
  return ok;
}

bool wifiConfigSetPwd(const char *pwd) {
  if (!pwd) pwd = "";
  if (!WifiCredentialText::pwdFits(pwd)) return false;
  if (!s_begun) {
    wifiConfigBegin();
  }
  s_prefs.end();
  if (!s_prefs.begin(WIFI_CONFIG_NAMESPACE, false)) return false;
  bool ok = s_prefs.putString(WIFI_CONFIG_PWD_KEY, pwd);
  s_reason.reset();
  s_prefs.end();
  s_begun = s_prefs.begin(WIFI_CONFIG_NAMESPACE, true);
  return ok;
}

void wifiConfigClear() {
  if (!s_begun) wifiConfigBegin();
  s_prefs.end();
  s_prefs.begin(WIFI_CONFIG_NAMESPACE, false);
  s_prefs.remove(WIFI_CONFIG_SSID_KEY);
  s_prefs.remove(WIFI_CONFIG_PWD_KEY);
  s_reason.reset();
  s_prefs.end();
  s_begun = s_prefs.begin(WIFI_CONFIG_NAMESPACE, true);
}

bool wifiConfigGetRadioEnabled() {
  if (!s_begun) wifiConfigBegin();
  return s_prefs.getUChar(WIFI_CONFIG_RADIO_EN_KEY, 1) != 0;
}

void wifiConfigSetRadioEnabled(bool enabled) {
  if (!s_begun) wifiConfigBegin();
  s_prefs.end();
  if (!s_prefs.begin(WIFI_CONFIG_NAMESPACE, false)) return;
  s_prefs.putUChar(WIFI_CONFIG_RADIO_EN_KEY, enabled ? 1 : 0);
  // Enabling the radio records the (now-vestigial) "Wi-Fi chosen" flag; on touch
  // wifiConfigWantsWifi() already treats radio-on as Wi-Fi, so this only matters
  // for back-compat. Non-touch builds ignore the flag.
  if (enabled) s_prefs.putUChar(WIFI_CONFIG_WIFI_CHOSEN_KEY, 1);
  s_prefs.end();
  s_begun = s_prefs.begin(WIFI_CONFIG_NAMESPACE, true);

  /* Defer the actual WiFi.mode / disconnect / begin to the main loop so we
   * never touch the WiFi state machine from within an LVGL event handler.
   * Calling WiFi.disconnect()+begin() from the LV event ctx was racing with
   * the main wifi loop and could leave the radio in WIFI_OFF mode. */
  s_wifi_apply_requested = true;
}

/* BLE radio on/off, persisted independently of the Wi-Fi radio so the two can be
 * toggled independently (and coexist). Default ON. Uses getUChar (quiet log_v),
 * not getString, so no NOT_FOUND console spam for a fresh device. */
bool wifiConfigGetBleEnabled() {
  if (!s_begun) wifiConfigBegin();
  return s_prefs.getUChar(WIFI_CONFIG_BLE_EN_KEY, 1) != 0;
}

void wifiConfigSetBleEnabled(bool enabled) {
  if (!s_begun) wifiConfigBegin();
  s_prefs.end();
  if (!s_prefs.begin(WIFI_CONFIG_NAMESPACE, false)) return;
  s_prefs.putUChar(WIFI_CONFIG_BLE_EN_KEY, enabled ? 1 : 0);
  s_prefs.end();
  s_begun = s_prefs.begin(WIFI_CONFIG_NAMESPACE, true);
}

bool wifiConfigGetWifiChosen() {
  if (!s_begun) wifiConfigBegin();
  return s_prefs.getUChar(WIFI_CONFIG_WIFI_CHOSEN_KEY, 0) != 0;
}

void wifiConfigSetWifiChosen(bool chosen) {
  if (!s_begun) wifiConfigBegin();
  s_prefs.end();
  if (!s_prefs.begin(WIFI_CONFIG_NAMESPACE, false)) return;
  s_prefs.putUChar(WIFI_CONFIG_WIFI_CHOSEN_KEY, chosen ? 1 : 0);
  s_prefs.end();
  s_begun = s_prefs.begin(WIFI_CONFIG_NAMESPACE, true);
}

bool wifiConfigWantsWifi() {
  // Radio off -> BLE (or no transport). Radio on + creds -> Wi-Fi (classic).
  if (!wifiConfigGetRadioEnabled()) return false;
  if (wifiConfigHasRuntime()) return true;
#ifdef HAS_TOUCH_UI
  // Touch default: Wi-Fi is the primary transport. The radio-enabled pref is
  // on out of the box, so a freshly-flashed device comes up on Wi-Fi (STA,
  // scannable) with BLE off — letting the setup wizard scan + pick a network
  // on-device with no creds typed yet. Switching to BLE is an explicit choice
  // (the Bluetooth toggle clears radio_en). The old "wifi_chosen" gate that
  // kept fresh devices on BLE is retired.
  return true;
#else
  return false;
#endif
}

void wifiConfigRequestApply() {
  s_wifi_apply_requested = true;
}

bool wifiConfigConsumeApplyRequest() {
  if (!s_wifi_apply_requested) return false;
  s_wifi_apply_requested = false;
  return true;
}

bool wifiConfigGetSnmpEnabled() {
  if (!s_begun) wifiConfigBegin();
  return s_prefs.getUChar(WIFI_CONFIG_SNMP_EN_KEY, 0) != 0;
}

void wifiConfigSetSnmpEnabled(bool enabled) {
  if (!s_begun) wifiConfigBegin();
  s_prefs.end();
  if (!s_prefs.begin(WIFI_CONFIG_NAMESPACE, false)) return;
  s_prefs.putUChar(WIFI_CONFIG_SNMP_EN_KEY, enabled ? 1 : 0);
  s_prefs.end();
  s_begun = s_prefs.begin(WIFI_CONFIG_NAMESPACE, true);
}

#ifdef WITH_COMPANION_WEB
static const char *WIFI_CONFIG_WS_TICKET_KEY = "ws_ticket";   // WebSocket for browsers with a ticket only (default off)
static const char *WIFI_CONFIG_WEB_EN_KEY = "web_en";         // web client on port 80 (default on)

bool wifiConfigGetWsTicket() {
  if (!s_begun) wifiConfigBegin();
  return s_prefs.getUChar(WIFI_CONFIG_WS_TICKET_KEY, 0) != 0;
}

bool wifiConfigGetWebEnabled() {
  if (!s_begun) wifiConfigBegin();
  return s_prefs.getUChar(WIFI_CONFIG_WEB_EN_KEY, 1) != 0;
}

static bool saveWebSetting(const char *key, bool on, bool before) {
  s_prefs.end();
  bool ok = false;
  if (s_prefs.begin(WIFI_CONFIG_NAMESPACE, false)) {
    s_prefs.putUChar(key, on ? 1 : 0);
    // Without NVS and without an SD card the value is only kept in RAM, and still counts as written. A new object
    // reads what is really stored.
    SdNvsPrefs stored;
    ok = stored.begin(WIFI_CONFIG_NAMESPACE, true) && stored.getUChar(key, 2) == (on ? 1 : 0);
    stored.end();
    if (!ok) s_prefs.putUChar(key, before ? 1 : 0);
  }
  s_prefs.end();
  s_begun = s_prefs.begin(WIFI_CONFIG_NAMESPACE, true);
  return ok;
}

bool wifiConfigSetWsTicket(bool on) {
  return saveWebSetting(WIFI_CONFIG_WS_TICKET_KEY, on, wifiConfigGetWsTicket());
}

bool wifiConfigSetWebEnabled(bool on) {
  return saveWebSetting(WIFI_CONFIG_WEB_EN_KEY, on, wifiConfigGetWebEnabled());
}
#endif

bool wifiConfigGetMqttBooted() {
  if (!s_begun) wifiConfigBegin();
  return s_prefs.getUChar(WIFI_CONFIG_MQTT_BOOTED_KEY, 0) != 0;
}

void wifiConfigSetMqttBooted() {
  if (!s_begun) wifiConfigBegin();
  s_prefs.end();
  if (!s_prefs.begin(WIFI_CONFIG_NAMESPACE, false)) return;
  s_prefs.putUChar(WIFI_CONFIG_MQTT_BOOTED_KEY, 1);
  s_prefs.end();
  s_begun = s_prefs.begin(WIFI_CONFIG_NAMESPACE, true);
}

void wifiConfigGetSnmpCommunity(char *buf, size_t len) {
  if (!buf || len == 0) return;
  buf[0] = '\0';
  if (!s_begun) wifiConfigBegin();
  if (s_prefs.isKey(WIFI_CONFIG_SNMP_COMM_KEY))
    s_prefs.getString(WIFI_CONFIG_SNMP_COMM_KEY, buf, len);
  buf[len - 1] = '\0';
  if (buf[0] == '\0') {
    strncpy(buf, "public", len - 1);
    buf[len - 1] = '\0';
  }
}

bool wifiConfigSetSnmpCommunity(const char *community) {
  if (!community) return false;
  size_t n = strlen(community);
  if (n == 0 || n >= WIFI_CONFIG_SNMP_COMMUNITY_MAX) return false;
  if (!s_begun) wifiConfigBegin();
  s_prefs.end();
  if (!s_prefs.begin(WIFI_CONFIG_NAMESPACE, false)) return false;
  bool ok = s_prefs.putString(WIFI_CONFIG_SNMP_COMM_KEY, community);
  s_prefs.end();
  s_begun = s_prefs.begin(WIFI_CONFIG_NAMESPACE, true);
  return ok;
}

bool wifiConfigApply() {
  if (!wifiConfigGetRadioEnabled()) {
    WiFi.disconnect(true);
    delay(50);
    WiFi.mode(WIFI_OFF);
    return true;
  }
  if (!wifiConfigHasRuntime()) return true;
  char ssid[WIFI_CONFIG_SSID_MAX];
  char pwd[WIFI_CONFIG_PWD_MAX];
  wifiConfigGetSsid(ssid, sizeof(ssid));
  wifiConfigGetPwd(pwd, sizeof(pwd));
  WiFi.disconnect();
  delay(100);
  if (!RadioStart::startWifiSta()) return false;
  WiFi.begin(ssid, pwd[0] ? pwd : nullptr);
  return true;
}

#endif
