#include "app_lab_map.h"

#include "app_errorlog.h"
#include "app_font.h"
#include "app_led.h"
#include "app_power.h"
#include "app_theme.h"
#include "app_wifi.h"
#include "map_china.h"

#include <HTTPClient.h>
#include <LittleFS.h>
#include <WiFiClient.h>
#include <esp_heap_caps.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

static constexpr int kMaxF = 40;
static constexpr int kMaxP = 48;
static constexpr const char *kMapCache = "/lab/map.bin";

struct MapFeat {
  char name[20];
  int16_t xy[kMaxP * 2];
  uint8_t n;
};

static MapFeat g_feat[kMaxF];
static int g_fn = 0;
static char g_ad[8] = "";
static uint8_t g_lv = 0;

static void drawLine(EpdSsd2683 &epd, int x0, int y0, int x1, int y1, EpdColor c) {
  int dx = abs(x1 - x0);
  int sx = x0 < x1 ? 1 : -1;
  int dy = -abs(y1 - y0);
  int sy = y0 < y1 ? 1 : -1;
  int err = dx + dy;
  for (;;) {
    epd.setPixel(x0, y0, c);
    if (x0 == x1 && y0 == y1) break;
    const int e2 = 2 * err;
    if (e2 >= dy) {
      err += dy;
      x0 += sx;
    }
    if (e2 <= dx) {
      err += dx;
      y0 += sy;
    }
  }
}

static void copyName(char *dst, size_t n, const char *src) {
  if (!dst || n == 0) return;
  dst[0] = '\0';
  if (!src) return;
  size_t i = 0;
  while (src[i] && i + 1 < n) {
    const unsigned char c = (unsigned char)src[i];
    size_t len = 1;
    if ((c & 0xE0) == 0xC0) len = 2;
    else if ((c & 0xF0) == 0xE0) len = 3;
    else if ((c & 0xF8) == 0xF0) len = 4;
    if (i + len >= n) break;
    memcpy(dst + i, src + i, len);
    i += len;
    dst[i] = '\0';
  }
}

struct Box {
  float x0, y0, x1, y1;
  bool ok;
};

static Box boxOf(bool south_only) {
  Box b{999, 999, -999, -999, false};
  for (int i = 0; i < kCnPolyN; i++) {
    const CnPoly &p = kCnPoly[i];
    if (south_only ? !p.south : p.south) continue;
    for (uint16_t k = 0; k < p.n; k++) {
      const float lon = kCnXY[(p.off + k) * 2] / 100.0f;
      const float lat = kCnXY[(p.off + k) * 2 + 1] / 100.0f;
      if (!south_only && lat < 17.5f) continue;
      if (lon < b.x0) b.x0 = lon;
      if (lat < b.y0) b.y0 = lat;
      if (lon > b.x1) b.x1 = lon;
      if (lat > b.y1) b.y1 = lat;
      b.ok = true;
    }
  }
  return b;
}

static void strokePoly(EpdSsd2683 &epd, const int16_t *xy, int n, int x, int y, int w, int h, const Box &b,
                       EpdColor c) {
  if (!b.ok || n < 2 || b.x1 <= b.x0 || b.y1 <= b.y0) return;
  const float pw = (b.x1 - b.x0) * 0.04f;
  const float ph = (b.y1 - b.y0) * 0.04f;
  const float x0 = b.x0 - pw, x1 = b.x1 + pw, y0 = b.y0 - ph, y1 = b.y1 + ph;
  auto px = [&](float lon) { return x + (int)((lon - x0) / (x1 - x0) * (w - 1)); };
  auto py = [&](float lat) { return y + h - 1 - (int)((lat - y0) / (y1 - y0) * (h - 1)); };
  for (int i = 1; i < n; i++) {
    const float lon0 = xy[(i - 1) * 2] / 100.0f;
    const float lat0 = xy[(i - 1) * 2 + 1] / 100.0f;
    const float lon1 = xy[i * 2] / 100.0f;
    const float lat1 = xy[i * 2 + 1] / 100.0f;
    drawLine(epd, px(lon0), py(lat0), px(lon1), py(lat1), c);
  }
  const float lon0 = xy[(n - 1) * 2] / 100.0f;
  const float lat0 = xy[(n - 1) * 2 + 1] / 100.0f;
  const float lon1 = xy[0] / 100.0f;
  const float lat1 = xy[1] / 100.0f;
  drawLine(epd, px(lon0), py(lat0), px(lon1), py(lat1), c);
}

static bool drawChina(EpdSsd2683 &epd, const char *title) {
  epd.clear(Theme::Bg);
  fontDrawTextWrapped(epd, 12, 6, 280, 28, title && title[0] ? title : "中国", Theme::Fg);
  fontDrawTextWrapped(epd, 250, 8, 140, 28, "国 · 省级", Theme::Fg);
  const Box main = boxOf(false);
  for (int i = 0; i < kCnPolyN; i++) {
    const CnPoly &p = kCnPoly[i];
    if (p.south || p.n < 2) continue;
    strokePoly(epd, kCnXY + p.off * 2, p.n, 8, 32, 384, 220, main, Theme::Fg);
  }
  const Box south = boxOf(true);
  if (south.ok) {
    epd.fillRect(262, 196, 126, 92, Theme::Accent);
    epd.drawRect(262, 196, 126, 92, Theme::Fg);
    for (int i = 0; i < kCnPolyN; i++) {
      const CnPoly &p = kCnPoly[i];
      if (!p.south || p.n < 2) continue;
      strokePoly(epd, kCnXY + p.off * 2, p.n, 266, 200, 118, 84, south, Theme::Alert);
    }
  }
  return epd.display();
}

static bool adOk(const char *s) {
  if (!s) return false;
  for (int i = 0; i < 6; i++) {
    if (s[i] < '0' || s[i] > '9') return false;
  }
  return s[6] == '\0';
}

static bool loadCache(const char *ad, uint8_t lv) {
  File f = LittleFS.open(kMapCache, "r");
  if (!f) return false;
  char magic[4];
  if (f.read((uint8_t *)magic, 4) != 4 || memcmp(magic, "MAP1", 4) != 0) {
    f.close();
    return false;
  }
  char adb[8];
  uint8_t flv = 0, fn = 0;
  if (f.read((uint8_t *)adb, 8) != 8 || f.read(&flv, 1) != 1 || f.read(&fn, 1) != 1) {
    f.close();
    return false;
  }
  if (strncmp(adb, ad, 6) != 0 || flv != lv || fn > kMaxF) {
    f.close();
    return false;
  }
  g_fn = 0;
  for (uint8_t i = 0; i < fn; i++) {
    MapFeat &ft = g_feat[g_fn];
    if (f.read((uint8_t *)ft.name, 20) != 20) break;
    if (f.read(&ft.n, 1) != 1 || ft.n > kMaxP) break;
    if (f.read((uint8_t *)ft.xy, ft.n * 4) != (size_t)ft.n * 4) break;
    g_fn++;
  }
  f.close();
  return g_fn > 0;
}

static void saveCache(const char *ad, uint8_t lv) {
  LittleFS.mkdir("/lab");
  File f = LittleFS.open(kMapCache, "w");
  if (!f) return;
  f.write((const uint8_t *)"MAP1", 4);
  char adb[8] = {};
  strncpy(adb, ad, 6);
  f.write((const uint8_t *)adb, 8);
  uint8_t b = lv;
  f.write(&b, 1);
  b = (uint8_t)g_fn;
  f.write(&b, 1);
  for (int i = 0; i < g_fn; i++) {
    f.write((const uint8_t *)g_feat[i].name, 20);
    f.write(&g_feat[i].n, 1);
    f.write((const uint8_t *)g_feat[i].xy, g_feat[i].n * 4);
  }
  f.close();
}

static int16_t g_ring[1536 * 2];

static void ringPush(int &stored, int &take, int &seen, float lon, float lat) {
  if (lon < 70.f || lon > 140.f || lat < 0.f || lat > 56.f) return;
  seen++;
  if (take > 1 && (seen % take) != 0) return;
  if (stored >= 1536) {
    int w = 0;
    for (int i = 0; i < stored; i += 2) {
      g_ring[w * 2] = g_ring[i * 2];
      g_ring[w * 2 + 1] = g_ring[i * 2 + 1];
      w++;
    }
    stored = w;
    if (take < 64) take *= 2;
    if ((seen % take) != 0) return;
  }
  g_ring[stored * 2] = (int16_t)(lon * 100.f);
  g_ring[stored * 2 + 1] = (int16_t)(lat * 100.f);
  stored++;
}

static void commitRing(MapFeat &cur, int stored, int &rings) {
  if (stored < 4 || g_fn >= kMaxF) {
    rings++;
    return;
  }
  int step = (stored + kMaxP - 2) / (kMaxP - 1);
  if (step < 1) step = 1;
  cur.n = 0;
  for (int i = 0; i < stored && cur.n + 1 < kMaxP; i += step) {
    cur.xy[cur.n * 2] = g_ring[i * 2];
    cur.xy[cur.n * 2 + 1] = g_ring[i * 2 + 1];
    cur.n++;
  }
  cur.xy[cur.n * 2] = g_ring[(stored - 1) * 2];
  cur.xy[cur.n * 2 + 1] = g_ring[(stored - 1) * 2 + 1];
  cur.n++;
  if (rings == 0 || cur.n >= 24) g_feat[g_fn++] = cur;
  rings++;
  cur.n = 0;
}

static void parseCoordinates(const char *text, size_t len) {
  g_fn = 0;
  const char *p = text;
  const char *end = text + len;
  char pending[20] = "";
  while (p < end && g_fn < kMaxF) {
    const char *name = strstr(p, "\"name\"");
    const char *coord = strstr(p, "\"coordinates\"");
    if (!coord) break;
    if (name && name < coord) {
      const char *q = strchr(name + 6, '"');
      const char *q2 = q ? strchr(q + 1, '"') : nullptr;
      if (q && q2 && (size_t)(q2 - q) < 40) copyName(pending, sizeof(pending), q + 1);
      p = q2 ? q2 + 1 : name + 6;
      continue;
    }
    const char *br = strchr(coord, '[');
    if (!br || br >= end) break;
    int lead = 0;
    while (br + lead < end && br[lead] == '[') lead++;
    const int ring_depth = lead >= 4 ? 3 : 2;
    int depth = 0;
    MapFeat cur{};
    copyName(cur.name, sizeof(cur.name), pending);
    int stored = 0, take = 1, seen = 0, rings = 0;
    const char *q = br;
    while (q < end) {
      const char c = *q;
      if (c == '[') {
        depth++;
        if (depth == ring_depth + 1) {
          const char *e = strchr(q, ']');
          if (!e) {
            q = end;
            break;
          }
          float lon = 0, lat = 0;
          if (sscanf(q + 1, "%f , %f", &lon, &lat) == 2 || sscanf(q + 1, "%f,%f", &lon, &lat) == 2) {
            ringPush(stored, take, seen, lon, lat);
          }
          depth--;
          q = e + 1;
          continue;
        }
      } else if (c == ']') {
        depth--;
        if (depth == ring_depth - 1) {
          commitRing(cur, stored, rings);
          stored = 0;
          take = 1;
          seen = 0;
        }
        if (depth <= 0) {
          q++;
          break;
        }
      }
      q++;
    }
    pending[0] = '\0';
    p = q;
  }
}

static bool download(const char *url, char *&buf, size_t &len) {
  buf = nullptr;
  len = 0;
  WiFiClient client;
  HTTPClient http;
  http.setTimeout(20000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  if (!http.begin(client, url)) return false;
  http.addHeader("User-Agent", "Mozilla/5.0");
  const int code = http.GET();
  if (code != 200) {
    Serial.printf("[Lab] map HTTP %d %s\n", code, url);
    http.end();
    return false;
  }
  const int sz = http.getSize();
  const size_t cap = 280000;
  if (sz > (int)cap) {
    http.end();
    return false;
  }
  const size_t alloc = sz > 0 ? (size_t)sz + 1 : cap;
  buf = (char *)heap_caps_malloc(alloc, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!buf) buf = (char *)malloc(sz > 0 ? (size_t)sz + 1 : 120000);
  if (!buf) {
    http.end();
    return false;
  }
  WiFiClient *stream = http.getStreamPtr();
  size_t got = 0;
  const size_t limit = sz > 0 ? (size_t)sz : alloc - 1;
  while (got < limit) {
    if (!stream->available()) {
      wdtPet();
      if (!http.connected()) break;
      delay(2);
      continue;
    }
    const int n = stream->read((uint8_t *)buf + got, limit - got);
    if (n <= 0) break;
    got += (size_t)n;
    if ((got & 0x3FFF) == 0) wdtPet();
  }
  http.end();
  buf[got] = '\0';
  len = got;
  return got > 32;
}

static bool fetchRegion(const char *ad, int level) {
  if (!wifiPrepareSta(15000)) {
    errorLog("lab", "地图：WiFi 未连接");
    return false;
  }
  char url[96];
  const bool outline = level >= 3;
  snprintf(url, sizeof(url), "http://geo.datav.aliyun.com/areas_v3/bound/%s%s.json", ad,
           outline ? "" : "_full");
  char *buf = nullptr;
  size_t len = 0;
  bool ok = download(url, buf, len);
  if (!ok && !outline) {
    snprintf(url, sizeof(url), "http://geo.datav.aliyun.com/areas_v3/bound/%s.json", ad);
    ok = download(url, buf, len);
  }
  if (!ok || !buf) {
    if (buf) free(buf);
    errorLog("lab", String("地图边界获取失败 ") + ad);
    return false;
  }
  parseCoordinates(buf, len);
  free(buf);
  if (g_fn <= 0) {
    errorLog("lab", "地图边界解析失败");
    return false;
  }
  strncpy(g_ad, ad, sizeof(g_ad) - 1);
  g_lv = (uint8_t)level;
  saveCache(ad, (uint8_t)level);
  return true;
}

static Box boxFeats() {
  Box b{999, 999, -999, -999, false};
  for (int i = 0; i < g_fn; i++) {
    for (uint8_t k = 0; k < g_feat[i].n; k++) {
      const float lon = g_feat[i].xy[k * 2] / 100.0f;
      const float lat = g_feat[i].xy[k * 2 + 1] / 100.0f;
      if (lon < b.x0) b.x0 = lon;
      if (lat < b.y0) b.y0 = lat;
      if (lon > b.x1) b.x1 = lon;
      if (lat > b.y1) b.y1 = lat;
      b.ok = true;
    }
  }
  return b;
}

static const char *levelName(int level) {
  if (level <= 0) return "国";
  if (level == 1) return "省";
  if (level == 2) return "市";
  return "县";
}

static bool drawFetched(EpdSsd2683 &epd, const char *title, int level) {
  epd.clear(Theme::Bg);
  fontDrawTextWrapped(epd, 12, 6, 250, 28, title && title[0] ? title : "地图", Theme::Fg);
  char sub[24];
  snprintf(sub, sizeof(sub), "%s · %d", levelName(level), g_fn);
  fontDrawTextWrapped(epd, 270, 8, 120, 28, sub, Theme::Fg);
  const Box b = boxFeats();
  for (int i = 0; i < g_fn; i++) {
    strokePoly(epd, g_feat[i].xy, g_feat[i].n, 6, 34, 388, 230, b, Theme::Fg);
  }
  if (g_fn > 0 && g_fn <= 12) {
    const float pw = (b.x1 - b.x0) * 0.04f;
    const float ph = (b.y1 - b.y0) * 0.04f;
    const float x0 = b.x0 - pw, x1 = b.x1 + pw, y0 = b.y0 - ph, y1 = b.y1 + ph;
    for (int i = 0; i < g_fn; i++) {
      if (!g_feat[i].name[0] || g_feat[i].n == 0) continue;
      double slon = 0, slat = 0;
      for (uint8_t k = 0; k < g_feat[i].n; k++) {
        slon += g_feat[i].xy[k * 2] / 100.0;
        slat += g_feat[i].xy[k * 2 + 1] / 100.0;
      }
      slon /= g_feat[i].n;
      slat /= g_feat[i].n;
      const int px = 6 + (int)((slon - x0) / (x1 - x0) * 387);
      const int py = 34 + 229 - (int)((slat - y0) / (y1 - y0) * 229);
      fontDrawTextWrappedSmall(epd, px - 16, py - 4, 48, py + 14, g_feat[i].name, Theme::Alert);
    }
  }
  return epd.display();
}

bool labRenderMap(EpdSsd2683 &epd, int level, const char *adcode, const char *title, bool refetch) {
  if (level < 0) level = 0;
  if (level > 3) level = 3;
  char ad[8] = "100000";
  if (adcode && adOk(adcode)) strncpy(ad, adcode, 6);
  if (level == 0 || strcmp(ad, "100000") == 0) return drawChina(epd, title && title[0] ? title : "中国");

  bool have = !refetch && strcmp(g_ad, ad) == 0 && g_lv == (uint8_t)level && g_fn > 0;
  if (!have) have = !refetch && loadCache(ad, (uint8_t)level);
  if (have) {
    strncpy(g_ad, ad, sizeof(g_ad) - 1);
    g_lv = (uint8_t)level;
  }
  if (!have) {
    WdtLongOpGuard guard;
    ledSet(LedPattern::BlinkFast);
    const bool ok = fetchRegion(ad, level);
    ledOff();
    if (!ok) {
      if (loadCache(ad, (uint8_t)level)) {
        strncpy(g_ad, ad, sizeof(g_ad) - 1);
        g_lv = (uint8_t)level;
      } else {
        if (!wifiIsStaConnected()) {
          wifiDrawNoNetworkPage(epd);
          return true;
        }
        epd.clear(Theme::Bg);
        fontDrawTextWrapped(epd, 16, 70, 368, 200, "边界没取到。确认 WiFi，以及 /lab 里的行政区代码。", Theme::Fg);
        char line[40];
        snprintf(line, sizeof(line), "%s  %s", title ? title : "", ad);
        fontDrawTextWrapped(epd, 16, 120, 368, 220, line, Theme::Fg);
        return epd.display();
      }
    }
  }
  return drawFetched(epd, title, level);
}
