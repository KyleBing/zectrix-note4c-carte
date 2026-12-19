#include "app_wifi.h"
#include "app_config.h"
#include "app_power.h"
#include "app_led.h"
#include "app_rtc.h"
#include "app_font.h"
#include "app_theme.h"
#include "app_gfx_icon.h"

#include <WiFi.h>
#include <cstring>
#include <cstdlib>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

// 扫描仅用于 wifiAnySavedVisible；连网不再依赖扫描结果
static constexpr uint32_t kScanBudgetMs = 3000;
// 上次连上的优先给足关联+DHCP；其余档案略短
static constexpr uint32_t kLastUsedMs = 8000;
static constexpr uint32_t kOtherMs = 6000;
// 明确失败后再 begin 一次，避免周期性 begin 打断握手
static constexpr uint32_t kFailRetryAfterMs = 3500;

static bool staHasIp() {
  return WiFi.status() == WL_CONNECTED && (uint32_t)WiFi.localIP() != 0;
}

static bool tryConnectOne(const char *ssid, const char *password, uint32_t timeout_ms) {
  if (!ssid || !ssid[0]) return false;
  if (staHasIp() && WiFi.SSID() == ssid) return true;

  // 切网前关掉自动重连，避免和手动 begin 抢
  WiFi.setAutoReconnect(false);
  if (WiFi.status() == WL_CONNECTED || WiFi.SSID().length() > 0) {
    WiFi.disconnect(true);
    uiPumpDelay(120);
  }

  const bool radio_was_off = WiFi.getMode() == WIFI_OFF;
  WiFi.persistent(false);  // 不写 NVS，避免和手动 begin 抢上次凭证
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  if (radio_was_off) uiPumpDelay(150);

  Serial.printf("[WiFi] begin %s timeout=%lums\n", ssid, (unsigned long)timeout_ms);
  WiFi.begin(ssid, password ? password : "");

  const uint32_t t0 = millis();
  const uint32_t deadline = t0 + timeout_ms;
  bool retried = false;
  while ((int32_t)(millis() - deadline) < 0) {
    if (staHasIp()) {
      WiFi.setAutoReconnect(true);
      return true;
    }
    const uint8_t st = WiFi.status();
    const uint32_t elapsed = millis() - t0;
    // 仅在明确失败时补一次 begin，IDLE/DISCONNECTED 是关联中的正常状态
    if (!retried && elapsed >= kFailRetryAfterMs &&
        (st == WL_CONNECT_FAILED || st == WL_NO_SSID_AVAIL)) {
      Serial.printf("[WiFi] retry begin %s status=%u\n", ssid, (unsigned)st);
      WiFi.disconnect(false);
      uiPumpDelay(80);
      WiFi.begin(ssid, password ? password : "");
      retried = true;
    }
    uiPump();
    if (uiOpAborted()) return false;
    delay(100);
  }
  if (staHasIp()) {
    WiFi.setAutoReconnect(true);
    return true;
  }
  Serial.printf("[WiFi] fail %s status=%d ip=%s\n", ssid, (int)WiFi.status(),
                WiFi.localIP().toString().c_str());
  WiFi.disconnect(true);
  uiPumpDelay(80);
  return false;
}

static void wifiEnsureStaRadio() {
  if (WiFi.getMode() == WIFI_AP || WiFi.getMode() == WIFI_AP_STA) {
    wifiStopAp();
    uiPumpDelay(80);
  }
  const bool radio_was_off = WiFi.getMode() == WIFI_OFF;
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  if (radio_was_off) uiPumpDelay(120);
}

// 异步扫描，最多等 budget_ms；超时仍在跑则再等到结束，避免空结果
static int wifiScanBudget(uint32_t budget_ms) {
  wifiEnsureStaRadio();
  WiFi.scanDelete();
  Serial.printf("[WiFi] scan start (budget %lums)\n", (unsigned long)budget_ms);
  const int16_t started = WiFi.scanNetworks(/*async=*/true, /*show_hidden=*/true);
  if (started == WIFI_SCAN_FAILED) {
    Serial.println("[WiFi] scan start failed");
    return -1;
  }

  const uint32_t t0 = millis();
  const uint32_t soft = t0 + budget_ms;
  int16_t n = WIFI_SCAN_RUNNING;
  while (true) {
    n = WiFi.scanComplete();
    if (n >= 0) break;
    if (n == WIFI_SCAN_FAILED) {
      Serial.println("[WiFi] scan failed");
      WiFi.scanDelete();
      return -1;
    }
    // 预算用尽后继续等到扫完（通常很快收尾）
    if ((int32_t)(millis() - soft) >= 0 && (int32_t)(millis() - t0) > (int32_t)(budget_ms + 5000)) {
      Serial.println("[WiFi] scan timeout abort");
      WiFi.scanDelete();
      return -1;
    }
    uiPump();
    if (uiOpAborted()) {
      WiFi.scanDelete();
      return -1;
    }
    delay(40);
  }
  Serial.printf("[WiFi] scan done n=%d elapsed=%lums\n", (int)n, (unsigned long)(millis() - t0));
  return (int)n;
}

struct WifiScanHit {
  int cfg_idx;
  int32_t rssi;
};

// 扫周边，收集「已保存且可见」的档案下标；active 优先，其余按 RSSI 强→弱
static int wifiCollectVisibleSaved(WifiScanHit *out, int max_n) {
  if (!out || max_n <= 0) return 0;
  const AppConfig &cfg = getAppConfig();
  if (cfg.wifi_count <= 0 || !hasSavedWifiConfig()) return 0;

  const int n = wifiScanBudget(kScanBudgetMs);
  if (n < 0) return 0;

  WifiScanHit hits[WIFI_PROFILE_MAX];
  int nh = 0;
  for (int i = 0; i < n && nh < WIFI_PROFILE_MAX; i++) {
    const String ssid = WiFi.SSID(i);
    if (ssid.isEmpty()) continue;
    const int32_t rssi = WiFi.RSSI(i);
    for (int j = 0; j < cfg.wifi_count; j++) {
      if (!cfg.wifis[j].ssid[0] || ssid != cfg.wifis[j].ssid) continue;
      bool dup = false;
      for (int k = 0; k < nh; k++) {
        if (hits[k].cfg_idx == j) {
          if (rssi > hits[k].rssi) hits[k].rssi = rssi;
          dup = true;
          break;
        }
      }
      if (!dup) {
        hits[nh].cfg_idx = j;
        hits[nh].rssi = rssi;
        nh++;
      }
      break;
    }
  }
  WiFi.scanDelete();

  if (nh == 0) {
    Serial.printf("[WiFi] none of %d saved SSID(s) in %d scan hit(s)\n", cfg.wifi_count, n);
    return 0;
  }

  // active 优先，其余按 RSSI 降序
  const char *active = cfg.wifi_active;
  for (int i = 0; i < nh; i++) {
    for (int j = i + 1; j < nh; j++) {
      const bool i_act = active[0] && strcmp(cfg.wifis[hits[i].cfg_idx].ssid, active) == 0;
      const bool j_act = active[0] && strcmp(cfg.wifis[hits[j].cfg_idx].ssid, active) == 0;
      bool swap = false;
      if (j_act && !i_act) swap = true;
      else if (j_act == i_act && hits[j].rssi > hits[i].rssi) swap = true;
      if (swap) {
        const WifiScanHit tmp = hits[i];
        hits[i] = hits[j];
        hits[j] = tmp;
      }
    }
  }

  const int take = nh < max_n ? nh : max_n;
  for (int i = 0; i < take; i++) {
    out[i] = hits[i];
    Serial.printf("[WiFi] visible[%d] %s rssi=%ld\n", i, cfg.wifis[hits[i].cfg_idx].ssid,
                  (long)hits[i].rssi);
  }
  return take;
}

bool wifiAnySavedVisible() {
  // 已连上且 IP 有效：视为目标网可用，免扫
  if (wifiIsStaConnected() && (uint32_t)WiFi.localIP() != 0) return true;
  WifiScanHit hits[WIFI_PROFILE_MAX];
  return wifiCollectVisibleSaved(hits, WIFI_PROFILE_MAX) > 0;
}

bool wifiConnectSaved(uint32_t timeout_ms) {
  (void)timeout_ms;
  const AppConfig &cfg = getAppConfig();
  if (cfg.wifi_count <= 0) return false;

  if (wifiIsStaConnected() && (uint32_t)WiFi.localIP() != 0) return true;

  // 连网过程慢闪（成功后由拉数快闪 / 结束闪接棒）
  ledSet(LedPattern::BlinkSlow);

  // 顺序：上次成功的 wifi_active 最先，其余按保存顺序。不先扫描，避免漏扫就放弃。
  int order[WIFI_PROFILE_MAX];
  int n = 0;
  int active_idx = -1;
  if (cfg.wifi_active[0]) {
    for (int i = 0; i < cfg.wifi_count; i++) {
      if (strcmp(cfg.wifis[i].ssid, cfg.wifi_active) == 0) {
        active_idx = i;
        break;
      }
    }
  }
  if (active_idx >= 0) order[n++] = active_idx;
  for (int i = 0; i < cfg.wifi_count; i++) {
    if (i == active_idx) continue;
    if (!cfg.wifis[i].ssid[0]) continue;
    order[n++] = i;
  }
  if (n <= 0) return false;

  for (int k = 0; k < n; k++) {
    const WifiProfile &p = cfg.wifis[order[k]];
    const uint32_t each = (k == 0 && active_idx >= 0) ? kLastUsedMs : kOtherMs;
    Serial.printf("[WiFi] try %s (%lums)%s\n", p.ssid, (unsigned long)each,
                  (order[k] == active_idx) ? " last" : "");
    if (uiOpAborted()) return false;
    if (tryConnectOne(p.ssid, p.password, each)) {
      Serial.printf("[WiFi] connected %s ip=%s rssi=%ld\n", p.ssid, WiFi.localIP().toString().c_str(),
                    (long)WiFi.RSSI());
      if (strcmp(cfg.wifi_active, p.ssid) != 0) {
        setAppConfigWifiActive(p.ssid);
      }
      rtcSyncOnWifiConnected(8000);  // 复位后 / RTC 无效 / 超过周期才 NTP
      return true;
    }
  }
  Serial.println("[WiFi] all saved profiles failed");
  return false;
}

bool wifiStartAp(const char *ssid, const char *pass) {
  if (!ssid || !ssid[0]) ssid = WIFI_AP_SSID;
  if (!pass) pass = WIFI_AP_PASS;
  // ESP32 SoftAP WPA2 requires password length 8..63; shorter → softAP fails.
  if (pass[0] != '\0' && strlen(pass) < 8) {
    Serial.printf("[WiFi] AP pass too short (%u); using default\n", (unsigned)strlen(pass));
    pass = WIFI_AP_PASS;
  }

  wifiRadioOff();
  delay(150);
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  delay(50);
  WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
  const bool ok = WiFi.softAP(ssid, pass, 1 /*channel*/, 0 /*ssid_hidden*/, 4 /*max_conn*/);
  Serial.printf("[WiFi] AP ssid=%s pass=%s ip=%s %s\n", ssid, pass,
                WiFi.softAPIP().toString().c_str(), ok ? "ok" : "FAIL");
  if (!ok) {
    // last resort: open AP (no password)
    const bool open_ok = WiFi.softAP(ssid, nullptr, 1, 0, 4);
    Serial.printf("[WiFi] AP open fallback %s\n", open_ok ? "ok" : "FAIL");
    return open_ok;
  }
  return true;
}

void wifiStopAp() {
  WiFi.softAPdisconnect(true);
}

bool wifiIsStaConnected() {
  return WiFi.getMode() == WIFI_STA && WiFi.status() == WL_CONNECTED;
}

String wifiStaIp() { return WiFi.localIP().toString(); }
String wifiApIp() { return WiFi.softAPIP().toString(); }
int wifiStaRssi() { return wifiIsStaConnected() ? WiFi.RSSI() : 0; }
String wifiCurrentSsid() { return WiFi.SSID(); }

void wifiRadioOff() {
  if (WiFi.getMode() != WIFI_OFF || WiFi.status() == WL_CONNECTED) {
    const bool was = WiFi.status() == WL_CONNECTED;
    WiFi.disconnect(false);
    if (was) delay(80);
    WiFi.mode(WIFI_OFF);
  }
}

bool wifiPrepareSta(uint32_t timeout_ms) {
  WiFi.setSleep(false);
  if (wifiIsStaConnected() && (uint32_t)WiFi.localIP() != 0) return true;
  if (!hasSavedWifiConfig()) return false;
  // 内部：上次网络 8s → 其他已存各 6s → 都失败则 false
  return wifiConnectSaved(timeout_ms);
}

static int wifiUtf8TextWidth(const char *s) {
  int w = 0;
  const uint8_t *p = reinterpret_cast<const uint8_t *>(s);
  while (*p) {
    if (*p < 0x80) {
      w += 8;
      p++;
    } else if ((*p & 0xE0) == 0xC0 && p[1]) {
      w += 16;
      p += 2;
    } else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) {
      w += 16;
      p += 3;
    } else if ((*p & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) {
      w += 16;
      p += 4;
    } else {
      w += 8;
      p++;
    }
  }
  return w;
}

// 粗斜线：覆盖 WiFi 图标表示「不可用」
static void wifiDrawThickLine(EpdSsd2683 &epd, int x0, int y0, int x1, int y1, EpdColor c,
                              int thick) {
  const int dx = abs(x1 - x0);
  const int dy = abs(y1 - y0);
  const int sx = x0 < x1 ? 1 : -1;
  const int sy = y0 < y1 ? 1 : -1;
  int err = dx - dy;
  const int r = thick > 1 ? thick / 2 : 0;
  for (;;) {
    for (int oy = -r; oy <= r; oy++) {
      for (int ox = -r; ox <= r; ox++) {
        if (ox * ox + oy * oy <= r * r + r) epd.setPixel(x0 + ox, y0 + oy, c);
      }
    }
    if (x0 == x1 && y0 == y1) break;
    const int e2 = 2 * err;
    if (e2 > -dy) {
      err -= dy;
      x0 += sx;
    }
    if (e2 < dx) {
      err += dx;
      y0 += sy;
    }
  }
}

// 填充圆角矩形
static void wifiFillRoundRect(EpdSsd2683 &epd, int x, int y, int w, int h, int radius, EpdColor c) {
  if (w < 2 || h < 2) return;
  int r = radius;
  if (r < 1) r = 1;
  if (r * 2 > w) r = w / 2;
  if (r * 2 > h) r = h / 2;
  epd.fillRect(x + r, y, w - 2 * r, h, c);
  epd.fillRect(x, y + r, r, h - 2 * r, c);
  epd.fillRect(x + w - r, y + r, r, h - 2 * r, c);
  epd.fillCircle(x + r, y + r, r, c);
  epd.fillCircle(x + w - 1 - r, y + r, r, c);
  epd.fillCircle(x + w - 1 - r, y + h - 1 - r, r, c);
  epd.fillCircle(x + r, y + h - 1 - r, r, c);
}

void wifiDrawNoNetworkPage(EpdSsd2683 &epd) {
  if (!epd.ok()) return;
  epd.clear(Theme::Bg);

  constexpr int kIcon = 72;
  constexpr int kPad = 10;  // 图标周边内边距
  constexpr int kRadius = 16;
  constexpr int kGap = 18;
  constexpr int kLineGap = 10;
  const int box = kIcon + kPad * 2;
  const int lh = fontLineHeight();
  const char *line1 = "没有可用网络";
  const char *line2 = "更新数据失败";
  const int block_h = box + kGap + lh + kLineGap + lh;
  int y = (EpdSsd2683::kHeight - block_h) / 2;
  if (y < 24) y = 24;

  const int bx = (EpdSsd2683::kWidth - box) / 2;
  const int by = y;
  // 黑底圆角徽章 + 黄 WiFi 图标 + 红斜线
  wifiFillRoundRect(epd, bx, by, box, box, kRadius, Theme::Fg);
  const int ix = bx + kPad;
  const int iy = by + kPad;
  webModeIconDraw(epd, ix, iy, /*ap_mode=*/false, kIcon, /*skip_white=*/true);
  wifiDrawThickLine(epd, ix + kIcon - 10, iy + 8, ix + 10, iy + kIcon - 8, Theme::Alert, 5);
  y = by + box + kGap;

  const int w1 = wifiUtf8TextWidth(line1);
  fontDrawTextWrapped(epd, (EpdSsd2683::kWidth - w1) / 2, y, w1 + 4, y + lh, line1, Theme::Fg);
  y += lh + kLineGap;
  const int w2 = wifiUtf8TextWidth(line2);
  fontDrawTextWrapped(epd, (EpdSsd2683::kWidth - w2) / 2, y, w2 + 4, y + lh, line2, Theme::Alert);

  epd.display();
}

bool wifiForceReconnect(uint32_t timeout_ms) {
  Serial.printf("[WiFi] force reconnect (status=%d ip=%s)\n", (int)WiFi.status(),
                WiFi.localIP().toString().c_str());
  WiFi.setSleep(false);
  if (WiFi.getMode() != WIFI_OFF) {
    WiFi.disconnect(false);
    uiPumpDelay(120);
  }
  if (uiOpAborted()) return false;
  return wifiConnectSaved(timeout_ms);
}

struct DnsJob {
  char host[96];
  IPAddress ip;
  volatile bool ok = false;
  volatile bool done = false;
};

static void dnsTaskFn(void *arg) {
  auto *job = static_cast<DnsJob *>(arg);
  IPAddress ip;
  job->ok = WiFi.hostByName(job->host, ip) && (uint32_t)ip != 0;
  if (job->ok) job->ip = ip;
  job->done = true;
  vTaskDelete(nullptr);
}

bool wifiResolveHost(const char *host, IPAddress &out, int tries) {
  out = IPAddress((uint32_t)0);
  if (!host || !host[0] || tries < 1) return false;
  WiFi.setSleep(false);
  for (int i = 0; i < tries; i++) {
    if (uiOpAborted()) return false;
    IPAddress ip;
    bool resolved = false;
    if (uiOpAbortable()) {
      DnsJob job;
      strncpy(job.host, host, sizeof(job.host) - 1);
      job.host[sizeof(job.host) - 1] = '\0';
      TaskHandle_t th = nullptr;
      if (xTaskCreatePinnedToCore(dnsTaskFn, "dns", 8192, &job, 1, &th, 0) == pdPASS) {
        bool stopping = false;
        while (!job.done) {
          uiPump();
          if (uiOpAborted()) stopping = true;
          delay(10);
        }
        (void)stopping;
        resolved = job.ok;
        ip = job.ip;
      } else {
        resolved = WiFi.hostByName(host, ip) && (uint32_t)ip != 0;
      }
    } else {
      resolved = WiFi.hostByName(host, ip) && (uint32_t)ip != 0;
    }
    if (resolved) {
      out = ip;
      if (i > 0) Serial.printf("[WiFi] DNS ok %s -> %s (try %d)\n", host, ip.toString().c_str(), i + 1);
      return !uiOpAborted();
    }
    Serial.printf("[WiFi] DNS fail %s try=%d/%d status=%d\n", host, i + 1, tries, (int)WiFi.status());
    uiPumpDelay(250);
  }
  return false;
}
