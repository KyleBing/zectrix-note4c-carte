#include "app_lab.h"

#include "app_font.h"
#include "app_power.h"
#include "app_schedule.h"
#include "app_theme.h"
#include "pixel_fonts.h"

#include <ArduinoJson.h>
#include <FS.h>
#include <LittleFS.h>
#include <WebServer.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// 槽位顺序与 AppId::Sun 起一致：日月、一词、便签
static constexpr int kSlotN = 3;
static constexpr const char *kDeskPath = "/lab/desk.json";

struct LabDesk {
  char city[16];
  int16_t lat100;
  int16_t lon100;
  uint16_t word_i;
  char memo[180];
  bool ren[kSlotN];
  uint32_t rsec[kSlotN];
  uint32_t stamp[kSlotN];
};

static LabDesk g_desk;
static bool g_ready = false;

struct WordItem {
  const char *word;
  const char *gloss;
};

static const WordItem kWords[] = {
    {"破釜沉舟", "下定决心，不留退路。"},
    {"厚积薄发", "准备充分，再一下子使出来。"},
    {"行胜于言", "做比说更有用。"},
    {"饮水思源", "有了结果，记得它从哪来。"},
    {"循序渐进", "按步骤来，不跳。"},
    {"见微知著", "从小变化里看到走势。"},
    {"量力而行", "按自己的能力做事。"},
    {"持之以恒", "同一件事，做很长一段时间。"},
    {"取长补短", "用长处补上短处。"},
    {"居安思危", "顺利的时候也想着风险。"},
    {"纲举目张", "抓住关键，其余跟着顺。"},
    {"实事求是", "按实际情况判断。"},
    {"温故知新", "重看旧的，会有新理解。"},
    {"集腋成裘", "很小的一份，攒起来也有用。"},
    {"欲速不达", "太急，反而到不了。"},
    {"守株待兔", "等着侥幸，自己不动手。"},
    {"画龙点睛", "关键的一笔，让整体活起来。"},
    {"未雨绸缪", "下雨之前把事备好。"},
    {"鞭长莫及", "想管，但是够不着。"},
    {"水滴石穿", "持续的小动作会生效。"},
    {"舍本逐末", "抓了次要的，丢了主要的。"},
    {"顺水推舟", "顺着已经形成的势把事办了。"},
    {"一叶知秋", "看到一点，知道季节在变。"},
    {"磨杵成针", "慢功夫也能做成。"},
};
static constexpr int kWordN = sizeof(kWords) / sizeof(kWords[0]);


static int labSlot(AppId id) {
  const int i = static_cast<int>(id) - static_cast<int>(AppId::Sun);
  if (i < 0 || i >= kSlotN) return -1;
  return i;
}

bool labOwns(AppId id) { return labSlot(id) >= 0; }

bool labTimerAdvances(AppId id) { return id == AppId::Word; }

static void copyUtf8(char *dst, size_t n, const char *src) {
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
    for (size_t k = 0; k < len; k++) {
      if (!src[i + k]) return;
    }
    memcpy(dst + i, src + i, len);
    i += len;
    dst[i] = '\0';
  }
}

static bool localNow(struct tm &out) {
  const time_t now = time(nullptr);
  if (now < 1700000000) return false;
  return localtime_r(&now, &out) != nullptr;
}

static void defaultRefresh(LabDesk &d) {
  // Sun Word Memo
  const uint32_t sec[kSlotN] = {3600, 3600, 86400};
  const bool en[kSlotN] = {true, true, false};
  for (int i = 0; i < kSlotN; i++) {
    d.ren[i] = en[i];
    d.rsec[i] = sec[i];
  }
}

static void defaultDesk(LabDesk &d) {
  memset(&d, 0, sizeof(d));
  copyUtf8(d.city, sizeof(d.city), "北京");
  d.lat100 = 3990;
  d.lon100 = 11640;
  defaultRefresh(d);
}

// 把旧 desk 定时槽映射到 Sun/Word/Memo
static void applyRefreshJson(LabDesk &d, JsonArray arr) {
  defaultRefresh(d);
  if (arr.isNull()) return;
  const size_t n = arr.size();
  // ver6 七槽：Market CD Sun Word Habit Hol Memo
  static const int8_t kFrom7[7] = {-1, -1, 0, 1, -1, -1, 2};
  // 最初十四槽
  static const int8_t kFrom14[14] = {-1, -1, -1, 0, 1, -1, -1, -1, -1, -1, -1, -1, 2, -1};
  auto applyMapped = [&](const int8_t *map, int map_n) {
    int i = 0;
    for (JsonObject o : arr) {
      if (i >= map_n) break;
      const int ni = map[i];
      if (ni >= 0) {
        const uint32_t sec = (uint32_t)(o["s"] | 0);
        d.ren[ni] = (o["e"] | false) && sec >= 60;
        d.rsec[ni] = sec >= 60 ? sec : 3600;
        if (d.rsec[ni] > 86400UL * 7) d.rsec[ni] = 86400UL * 7;
      }
      i++;
    }
  };
  if (n >= 14) {
    applyMapped(kFrom14, 14);
    return;
  }
  if (n >= 7) {
    applyMapped(kFrom7, 7);
    return;
  }
  int i = 0;
  for (JsonObject o : arr) {
    if (i >= kSlotN) break;
    const uint32_t sec = (uint32_t)(o["s"] | 0);
    d.ren[i] = (o["e"] | false) && sec >= 60;
    d.rsec[i] = sec >= 60 ? sec : 3600;
    if (d.rsec[i] > 86400UL * 7) d.rsec[i] = 86400UL * 7;
    i++;
  }
}

static bool saveDesk() {
  LittleFS.mkdir("/lab");
  JsonDocument doc;
  doc["city"] = g_desk.city;
  doc["lat"] = g_desk.lat100;
  doc["lon"] = g_desk.lon100;
  doc["wi"] = g_desk.word_i;
  doc["memo"] = g_desk.memo;
  doc["sv"] = 3;  // 3=仅 Sun/Word/Memo 三槽
  JsonArray rf = doc["rf"].to<JsonArray>();
  JsonArray st = doc["st"].to<JsonArray>();
  for (int i = 0; i < kSlotN; i++) {
    JsonObject o = rf.add<JsonObject>();
    o["e"] = g_desk.ren[i];
    o["s"] = g_desk.rsec[i];
    st.add(g_desk.stamp[i]);
  }
  File f = LittleFS.open(kDeskPath, "w");
  if (!f) return false;
  const size_t n = serializeJson(doc, f);
  f.close();
  return n > 0;
}

static void applyStampJson(JsonArray st) {
  if (st.isNull()) return;
  const size_t n = st.size();
  static const int8_t kFrom7[7] = {-1, -1, 0, 1, -1, -1, 2};
  static const int8_t kFrom14[14] = {-1, -1, -1, 0, 1, -1, -1, -1, -1, -1, -1, -1, 2, -1};
  if (n >= 14) {
    int i = 0;
    for (JsonVariant v : st) {
      if (i >= 14) break;
      const int ni = kFrom14[i];
      if (ni >= 0) g_desk.stamp[ni] = (uint32_t)(v.as<uint32_t>());
      i++;
    }
    return;
  }
  if (n >= 7) {
    int i = 0;
    for (JsonVariant v : st) {
      if (i >= 7) break;
      const int ni = kFrom7[i];
      if (ni >= 0) g_desk.stamp[ni] = (uint32_t)(v.as<uint32_t>());
      i++;
    }
    return;
  }
  int i = 0;
  for (JsonVariant v : st) {
    if (i >= kSlotN) break;
    g_desk.stamp[i++] = (uint32_t)(v.as<uint32_t>());
  }
}

static void ensureDesk() {
  if (g_ready) return;
  defaultDesk(g_desk);
  File f = LittleFS.open(kDeskPath, "r");
  if (f) {
    String raw = f.readString();
    f.close();
    JsonDocument doc;
    if (!deserializeJson(doc, raw)) {
      copyUtf8(g_desk.city, sizeof(g_desk.city), doc["city"] | "北京");
      g_desk.lat100 = (int16_t)(doc["lat"] | 3990);
      g_desk.lon100 = (int16_t)(doc["lon"] | 11640);
      if (g_desk.lat100 < -9000 || g_desk.lat100 > 9000) g_desk.lat100 = 3990;
      if (g_desk.lon100 < -18000 || g_desk.lon100 > 18000) g_desk.lon100 = 11640;
      g_desk.word_i = (uint16_t)(doc["wi"] | 0);
      copyUtf8(g_desk.memo, sizeof(g_desk.memo), doc["memo"] | "");
      applyRefreshJson(g_desk, doc["rf"].as<JsonArray>());
      applyStampJson(doc["st"].as<JsonArray>());
    }
  } else {
    saveDesk();
  }
  g_ready = true;
}

static void stampSlot(int slot, uint32_t unix_sec) {
  if (slot < 0 || slot >= kSlotN) return;
  ensureDesk();
  if (g_desk.stamp[slot] == unix_sec) return;
  g_desk.stamp[slot] = unix_sec;
  saveDesk();
}

void labStampNow(AppId id) {
  const int slot = labSlot(id);
  const time_t now = time(nullptr);
  if (slot < 0 || now < 1700000000) return;
  stampSlot(slot, (uint32_t)now);
}

bool labAutoRefreshDue(AppId id) {
  const int slot = labSlot(id);
  if (slot < 0 || !appIdEnabled(id)) return false;
  ensureDesk();
  if (!g_desk.ren[slot] || g_desk.rsec[slot] < 60) return false;
  const time_t now = time(nullptr);
  if (now < 1700000000) return false;
  const uint32_t last = g_desk.stamp[slot];
  if (last == 0) return false;
  return (uint32_t)now >= last + g_desk.rsec[slot];
}

time_t labNextWakeUnix(AppId id, time_t now) {
  const int slot = labSlot(id);
  if (slot < 0 || now < 1700000000) return 0;
  ensureDesk();
  if (!g_desk.ren[slot] || g_desk.rsec[slot] < 60) return 0;
  uint32_t last = g_desk.stamp[slot];
  if (last == 0 || (time_t)last + (time_t)g_desk.rsec[slot] <= now) {
    stampSlot(slot, (uint32_t)now);
    last = (uint32_t)now;
  }
  return scheduleClampWakeOutOfQuiet((time_t)last + (time_t)g_desk.rsec[slot]);
}

void labApplyBoot(AppId id, uint8_t n) {
  if (!n) return;
  ensureDesk();
  if (id == AppId::Word && kWordN > 0) {
    g_desk.word_i = (uint16_t)((g_desk.word_i + n) % kWordN);
    saveDesk();
  }
}

void labStatusText(char *buf, size_t n) {
  if (!buf || n == 0) return;
  ensureDesk();
  int on = 0;
  for (int i = 0; i < kSlotN; i++) {
    if (g_desk.ren[i]) on++;
  }
  snprintf(buf, n, "定时 %d/%d · 配置 /lab", on, kSlotN);
}

const char *labCardSvg(AppId id) {
  switch (id) {
    case AppId::Sun:
      return "<svg viewBox='0 0 24 24' fill='none' stroke='#1a1a1a' stroke-width='2'>"
             "<circle cx='12' cy='12' r='4'/><path d='M12 3v2M12 19v2M3 12h2M19 12h2'/></svg>";
    case AppId::Word:
      return "<svg viewBox='0 0 24 24' fill='none' stroke='#1a1a1a' stroke-width='2'>"
             "<path d='M5 6h10M5 10h14M5 14h8M5 18h12'/></svg>";
    case AppId::Memo:
      return "<svg viewBox='0 0 24 24' fill='none' stroke='#1a1a1a' stroke-width='2'>"
             "<path d='M6 4h9l3 3v13H6z'/><path d='M15 4v3h3'/></svg>";
    default:
      return "";
  }
}

static double wrap360(double x) {
  x = fmod(x, 360.0);
  if (x < 0) x += 360.0;
  return x;
}
static double wrap24(double x) {
  x = fmod(x, 24.0);
  if (x < 0) x += 24.0;
  return x;
}

static bool sunHour(int doy, double lat, double lon, bool rising, double tz_h, double &out_h) {
  const double lngHour = lon / 15.0;
  const double t = doy + ((rising ? 6.0 : 18.0) - lngHour) / 24.0;
  const double M = wrap360(0.9856 * t - 3.289);
  double L = wrap360(M + 1.916 * sin(M * M_PI / 180.0) + 0.020 * sin(2 * M * M_PI / 180.0) + 282.634);
  if (fmod(L, 90.0) < 0.01) L += 0.01;
  double RA = atan(0.91764 * tan(L * M_PI / 180.0)) * 180.0 / M_PI;
  const double Lq = floor(L / 90.0) * 90.0;
  const double RAq = floor(RA / 90.0) * 90.0;
  RA = (RA + (Lq - RAq)) / 15.0;
  const double sinDec = 0.39782 * sin(L * M_PI / 180.0);
  const double cosDec = cos(asin(sinDec));
  const double cosLat = cos(lat * M_PI / 180.0);
  if (fabs(cosDec * cosLat) < 1e-6) return false;
  const double cosH =
      (cos(90.833 * M_PI / 180.0) - sinDec * sin(lat * M_PI / 180.0)) / (cosDec * cosLat);
  if (cosH > 1 || cosH < -1) return false;
  double H = rising ? (360.0 - acos(cosH) * 180.0 / M_PI) : (acos(cosH) * 180.0 / M_PI);
  H /= 15.0;
  const double T = H + RA - 0.06571 * t - 6.622;
  out_h = wrap24(wrap24(T - lngHour) + tz_h);
  return true;
}

static void drawMoon(EpdSsd2683 &epd, int cx, int cy, int r, float phase) {
  if (phase < 0) phase = 0;
  if (phase > 1) phase = 1;
  const float k = cosf(phase * 2.f * (float)M_PI);
  for (int y = -r; y <= r; y++) {
    const int w2 = r * r - y * y;
    if (w2 < 0) continue;
    const float h = sqrtf((float)w2);
    for (int x = -r; x <= r; x++) {
      if (x * x + y * y > r * r) continue;
      bool lit;
      if (phase <= 0.5f) lit = x >= k * h;
      else lit = x <= -k * h;
      epd.setPixel(cx + x, cy + y, lit ? Theme::Accent : Theme::Fg);
    }
  }
  epd.drawCircle(cx, cy, r, Theme::Fg);
}

static const char *moonName(float p) {
  if (p < 0.03f || p > 0.97f) return "新月";
  if (p < 0.22f) return "峨眉月";
  if (p < 0.28f) return "上弦月";
  if (p < 0.47f) return "盈凸月";
  if (p < 0.53f) return "满月";
  if (p < 0.72f) return "亏凸月";
  if (p < 0.78f) return "下弦月";
  return "残月";
}

static bool drawSun(EpdSsd2683 &epd) {
  ensureDesk();
  epd.clear(Theme::Bg);
  struct tm t;
  if (!localNow(t)) {
    fontDrawTextWrapped(epd, 16, 80, 368, 240, "时间还没设置，日月先没法算。", Theme::Fg);
    return epd.display();
  }
  const int y = t.tm_year + 1900;
  const int m = t.tm_mon + 1;
  const int d = t.tm_mday;
  char head[48];
  snprintf(head, sizeof(head), "%s  %d-%02d-%02d", g_desk.city[0] ? g_desk.city : "当地", y, m, d);
  fontDrawTextWrapped(epd, 16, 12, 280, 44, head, Theme::Fg);

  int doy = d;
  static const int mdays[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leap = (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
  for (int i = 1; i < m; i++) doy += mdays[i];
  if (m > 2 && leap) doy++;
  const double lat = g_desk.lat100 / 100.0;
  const double lon = g_desk.lon100 / 100.0;
  const double tz = getAppConfig().tz_offset_min / 60.0;
  double rise = 0, set = 0;
  const bool ok_r = sunHour(doy, lat, lon, true, tz, rise);
  const bool ok_s = sunHour(doy, lat, lon, false, tz, set);
  auto hm = [](double h, char *b, size_t n) {
    int mins = (int)lround(h * 60.0);
    mins = (mins % 1440 + 1440) % 1440;
    snprintf(b, n, "%02d:%02d", mins / 60, mins % 60);
  };
  if (ok_r && ok_s) {
    char a[8], b[8];
    hm(rise, a, sizeof(a));
    hm(set, b, sizeof(b));
    fontDrawTextWrapped(epd, 16, 46, 80, 74, "日出", Theme::Fg);
    pxFontDraw(epd, 16, 70, a, PxFace::Slab, Theme::Fg, 2);
    fontDrawTextWrapped(epd, 16, 112, 80, 140, "日落", Theme::Fg);
    pxFontDraw(epd, 16, 136, b, PxFace::Slab, Theme::Fg, 2);
    int rmin = (int)lround(rise * 60.0);
    int smin = (int)lround(set * 60.0);
    int len = smin - rmin;
    if (len < 0) len += 1440;
    char dur[32];
    snprintf(dur, sizeof(dur), "昼长 %d 小时 %d 分", len / 60, len % 60);
    fontDrawTextWrapped(epd, 16, 196, 250, 230, dur, Theme::Fg);
  } else {
    fontDrawTextWrapped(epd, 16, 80, 250, 160, "这个纬度今天没有普通的日出日落。", Theme::Fg);
  }

  const time_t now = time(nullptr);
  const double days = (double)(now - (time_t)947182440) / 86400.0;
  double phase = fmod(days, 29.53058867) / 29.53058867;
  if (phase < 0) phase += 1;
  drawMoon(epd, 320, 150, 36, (float)phase);
  fontDrawTextWrapped(epd, 250, 200, 140, 240, moonName((float)phase), Theme::Fg);
  char more[40];
  float until = phase <= 0.5 ? (float)(0.5 - phase) : (float)(1.5 - phase);
  const int nd = (int)lround(until * 29.53058867);
  snprintf(more, sizeof(more), "距满月约 %d 天", nd);
  fontDrawTextWrapped(epd, 16, 240, 368, 280, more, Theme::Fg);
  return epd.display();
}

static bool drawWord(EpdSsd2683 &epd, bool advance) {
  ensureDesk();
  if (kWordN <= 0) return false;
  if (advance) {
    g_desk.word_i = (uint16_t)((g_desk.word_i + 1) % kWordN);
    saveDesk();
  }
  const WordItem &w = kWords[g_desk.word_i % kWordN];
  epd.clear(Theme::Bg);
  const int chars = 4;
  const int tw = chars * 32;
  const int x = (400 - tw) / 2;
  fontDrawTextWrappedDouble(epd, x < 8 ? 8 : x, 70, 384, 140, w.word, Theme::Fg);
  fontDrawTextWrapped(epd, 28, 150, 344, 230, w.gloss, Theme::Fg);
  char idx[16];
  snprintf(idx, sizeof(idx), "%u / %d", (unsigned)((g_desk.word_i % kWordN) + 1), kWordN);
  const int iw = (int)strlen(idx) * 6;
  epd.drawText((400 - iw) / 2, 250, idx, Theme::Fg, Theme::Bg);
  return epd.display();
}

static int utf8Chars(const char *s) {
  int n = 0;
  if (!s) return 0;
  for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
    if ((*p & 0xC0) != 0x80) n++;
  }
  return n;
}

static bool drawMemo(EpdSsd2683 &epd) {
  ensureDesk();
  epd.clear(Theme::Bg);
  if (!g_desk.memo[0]) {
    fontDrawTextWrapped(epd, 16, 80, 368, 240, "便签是空的。在网页 /lab 写一句想留在桌上的话。", Theme::Fg);
    return epd.display();
  }
  const int n = utf8Chars(g_desk.memo);
  if (n <= 16 && !strchr(g_desk.memo, '\n')) {
    fontDrawTextWrappedDouble(epd, 20, 80, 360, 220, g_desk.memo, Theme::Fg);
  } else {
    fontDrawTextWrapped(epd, 20, 24, 360, 280, g_desk.memo, Theme::Fg, EPD_WHITE, -1, false, EPD_BLACK, 6);
  }
  return epd.display();
}

bool labShow(EpdSsd2683 &epd, AppId id, bool timer_advance) {
  bool ok = false;
  switch (id) {
    case AppId::Sun:
      ok = drawSun(epd);
      break;
    case AppId::Word:
      ok = drawWord(epd, timer_advance);
      break;
    case AppId::Memo:
      ok = drawMemo(epd);
      break;
    default:
      return false;
  }
  labStampNow(id);
  return ok;
}

static void htmlEsc(String &out, const char *s) {
  if (!s) return;
  for (const char *p = s; *p; ++p) {
    if (*p == '&') out += F("&amp;");
    else if (*p == '"') out += F("&quot;");
    else if (*p == '<') out += F("&lt;");
    else out += *p;
  }
}

static void appendRefreshSelect(String &b, const char *name, int slot) {
  static const uint32_t kSec[] = {0, 1800, 3600, 7200, 21600, 43200, 86400};
  static const char *kLab[] = {"关闭", "30 分钟", "1 小时", "2 小时", "6 小时", "12 小时", "24 小时"};
  const uint32_t cur = g_desk.ren[slot] ? g_desk.rsec[slot] : 0;
  b += F("<label>定时刷新</label><select name=");
  b += name;
  b += F(">");
  bool hit = false;
  for (int i = 0; i < 7; i++) {
    b += F("<option value=");
    b += String(kSec[i]);
    if (cur == kSec[i]) {
      b += F(" selected");
      hit = true;
    }
    b += F(">");
    b += kLab[i];
    b += F("</option>");
  }
  if (!hit) {
    b += F("<option value=");
    b += String(cur);
    b += F(" selected>当前 ");
    b += String(cur);
    b += F(" 秒</option>");
  }
  b += F("</select>");
}

static void setRefreshFromSec(int slot, uint32_t sec) {
  if (slot < 0 || slot >= kSlotN) return;
  if (sec == 0) {
    g_desk.ren[slot] = false;
    return;
  }
  if (sec < 60) sec = 1800;
  if (sec > 86400UL * 7) sec = 86400UL * 7;
  g_desk.ren[slot] = true;
  g_desk.rsec[slot] = sec;
}

void labWebAppend(String &body) {
  ensureDesk();
  body += F("<section><h2>实验应用</h2>"
            "<p class=hint>低频全屏页，屏上<strong>没有顶栏和底栏</strong>。"
            "上下键切换，设置里可单独关掉。"
            "停在该页且定时开着时，关机后会到点醒一次再睡。</p></section>");

  body += F("<section><h2><span class=set-step>1</span>日月</h2>"
            "<p class=hint>按经纬度算日出日落，并画月相。默认北京。</p>"
            "<form method=POST action=/lab><input type=hidden name=action value=sun>"
            "<label>地点</label><input name=city value=\"");
  htmlEsc(body, g_desk.city);
  body += F("\"><div class=btn-row><label>纬度<br><input name=lat type=number step=0.01 value=");
  body += String(g_desk.lat100 / 100.0, 2);
  body += F("></label><label>经度<br><input name=lon type=number step=0.01 value=");
  body += String(g_desk.lon100 / 100.0, 2);
  body += F("></label></div>");
  appendRefreshSelect(body, "rf", 0);
  body += F("<div class=btn-row><button type=submit>保存日月</button></div></form></section>");

  body += F("<section><h2><span class=set-step>2</span>一词</h2>"
            "<p class=hint>内置成语。BOOT 或定时翻下一条。不联网。</p>"
            "<form method=POST action=/lab><input type=hidden name=action value=word>");
  appendRefreshSelect(body, "rf", 1);
  body += F("<div class=btn-row><button type=submit>保存一词</button></div></form></section>");

  body += F("<section><h2><span class=set-step>3</span>便签</h2>"
            "<p class=hint>一句短的会放大。适合放一句当天要记住的话。</p>"
            "<form method=POST action=/lab><input type=hidden name=action value=memo>"
            "<textarea name=memo rows=4>");
  htmlEsc(body, g_desk.memo);
  body += F("</textarea>");
  appendRefreshSelect(body, "rf", 2);
  body += F("<div class=btn-row><button type=submit>保存便签</button></div></form></section>");
}

bool labWebPost(WebServer &server, const char *&ok_code) {
  ok_code = "lab";
  ensureDesk();
  const String action = server.arg("action");
  auto rf = [&](int slot) {
    if (!server.hasArg("rf")) return;
    setRefreshFromSec(slot, (uint32_t)server.arg("rf").toInt());
  };
  if (action == "sun") {
    String city = server.arg("city");
    city.trim();
    copyUtf8(g_desk.city, sizeof(g_desk.city), city.c_str());
    float lat = server.arg("lat").toFloat();
    float lon = server.arg("lon").toFloat();
    if (lat < -90 || lat > 90) lat = 39.9f;
    if (lon < -180 || lon > 180) lon = 116.4f;
    g_desk.lat100 = (int16_t)lroundf(lat * 100.f);
    g_desk.lon100 = (int16_t)lroundf(lon * 100.f);
    rf(0);
  } else if (action == "word") {
    rf(1);
  } else if (action == "memo") {
    String memo = server.arg("memo");
    memo.trim();
    copyUtf8(g_desk.memo, sizeof(g_desk.memo), memo.c_str());
    rf(2);
  } else {
    ok_code = "lab_bad";
    return false;
  }
  if (!saveDesk()) {
    ok_code = "lab_bad";
    return false;
  }
  return true;
}
