#pragma once

#include <Arduino.h>
#include "epd_ssd2683.h"

// 先连上次成功的 wifi_active（约 8s），失败再依次试其他已存档案（各约 6s）
bool wifiConnectSaved(uint32_t timeout_ms = 15000);

// WPA2 SoftAP password must be >= 8 chars (ESP32).
bool wifiStartAp(const char *ssid = "Note4C-Carte", const char *pass = "12345678");
void wifiStopAp();

static constexpr const char *WIFI_AP_SSID = "Note4C-Carte";
static constexpr const char *WIFI_AP_PASS = "12345678";

bool wifiIsStaConnected();
String wifiStaIp();
String wifiApIp();
int wifiStaRssi();
String wifiCurrentSsid();

void wifiRadioOff();

// 扫周边：已存 SSID 是否可见（无配置 / 扫描失败 / 都不可见 → false）
bool wifiAnySavedVisible();

// 关 modem sleep；已连则直接返回，否则按上次网络 → 其他已存 试连
bool wifiPrepareSta(uint32_t timeout_ms = 15000);
// 断连再连，清 ESP32 DNS 假死（常见表现：HTTPS connect → start_ssl_client:-1）
bool wifiForceReconnect(uint32_t timeout_ms = 12000);
// 解析主机；失败时重试；仍失败可配合 wifiForceReconnect
bool wifiResolveHost(const char *host, IPAddress &out, int tries = 3);

// 无可用网络时的居中提示页：WiFi 图标 + 斜线 +「没有可用网络 / 更新数据失败」
void wifiDrawNoNetworkPage(EpdSsd2683 &epd);
