#pragma once

/* NVS Wi-Fi credentials: namespace meshcomod; used by companion_radio and repeater_tcp. */
#if defined(ESP32)

#include <stddef.h>

/* Buffer sizes, terminator included: a 32 character SSID, a 63 character password. */
#define WIFI_CONFIG_SSID_MAX 33
#define WIFI_CONFIG_PWD_MAX 64

void wifiConfigBegin();
bool wifiConfigHasRuntime();
void wifiConfigGetSsid(char *buf, size_t len);
void wifiConfigGetPwd(char *buf, size_t len);
bool wifiConfigSetSsid(const char *ssid);
bool wifiConfigSetPwd(const char *pwd);
void wifiConfigClear();
/* False when Wi-Fi was wanted but could not start (RadioStart::wifiReason() says why). */
bool wifiConfigApply();

/* Why the station is not usable, in words ("network not found (201)"). False when
 * there is nothing to report. */
bool wifiConfigGetStatusReason(char *buf, size_t len);
/* True once per new reason, for a single log line. */
bool wifiConfigTakeReasonChange(char *buf, size_t len);

bool wifiConfigGetRadioEnabled();
void wifiConfigSetRadioEnabled(bool enabled);

/* BLE radio on/off, persisted independently of the Wi-Fi radio (default ON) so
 * the two can be toggled separately and coexist. The companion BLE toggle writes
 * this; boot honors it. Fixes "BT turned off reverts to on after reboot". */
bool wifiConfigGetBleEnabled();
void wifiConfigSetBleEnabled(bool enabled);

/* "Wi-Fi chosen" sticky flag: set whenever the radio is explicitly enabled
 * (setRadioEnabled(true)). Historically gated whether the touch build brought
 * Wi-Fi up with no creds; now vestigial — touch defaults to Wi-Fi whenever the
 * radio is on (see wifiConfigWantsWifi). Kept for compatibility. */
bool wifiConfigGetWifiChosen();
void wifiConfigSetWifiChosen(bool chosen);

/* The actual BLE-vs-Wi-Fi transport decision used at boot and in the main loop.
 * True = bring Wi-Fi up (STA). Non-touch rule = radio enabled AND creds present.
 * On the touch build Wi-Fi is the primary transport: radio-enabled (the fresh
 * default) is enough — Wi-Fi comes up scannable even with no creds, so a brand
 * new device lands on Wi-Fi with BLE off. BLE is opt-in (clears radio_en). */
bool wifiConfigWantsWifi();

/* Request an immediate (re)apply of current Wi-Fi settings from the main loop.
 * Use after changing SSID/PWD or after Set* writes from another task/context —
 * avoids calling WiFi.disconnect/begin from an LVGL event handler. */
void wifiConfigRequestApply();
bool wifiConfigConsumeApplyRequest();

/* Optional SNMP agent (WITH_SNMP builds): on/off (default off) and the read-only
 * community string (default "public"). Kept in NVS beside the Wi-Fi settings so the
 * binary NodePrefs layout is untouched. */
#define WIFI_CONFIG_SNMP_COMMUNITY_MAX 24
bool wifiConfigGetSnmpEnabled();
void wifiConfigSetSnmpEnabled(bool enabled);
void wifiConfigGetSnmpCommunity(char *buf, size_t len);
bool wifiConfigSetSnmpCommunity(const char *community);

#ifdef WITH_COMPANION_WEB
/* `ws.auth`: true if the WebSocket only takes browsers with a ticket (default false). */
bool wifiConfigGetWsTicket();
bool wifiConfigSetWsTicket(bool on);   // false if it could not be saved
/* `web.enabled`: the web client on port 80 (default true). */
bool wifiConfigGetWebEnabled();
bool wifiConfigSetWebEnabled(bool on);
#endif

/* MQTT observer builds (_mqtt envs): set after the first boot of such an image, so
 * the one-way Wi-Fi adopt from /mqtt.json happens on that boot only. */
bool wifiConfigGetMqttBooted();
void wifiConfigSetMqttBooted();

#endif
