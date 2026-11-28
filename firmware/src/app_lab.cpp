#include "app_lab.h"

#include "app_errorlog.h"
#include "app_font.h"
#include "app_lab_extra.h"
#include "app_lab_map.h"
#include "app_led.h"
#include "app_lunar.h"
#include "app_power.h"
#include "app_schedule.h"
#include "app_theme.h"
#include "app_wifi.h"
#include "pixel_fonts.h"

#include <ArduinoJson.h>
#include <FS.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <WiFiClient.h>

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// 实验应用槽位，与 AppId::Market 起的顺序一致。
static constexpr int kSlotN = 14;
static constexpr int kSymMax = 6;
static constexpr int kEvtMax = 8;
static constexpr int kHabMax = 4;
static constexpr int kPxMax = 80;

static constexpr const char *kDeskPath = "/lab/desk.json";
static constexpr const char *kCachePath = "/lab/mkt.json";

static const char *kTermName[24] = {
    "小寒", "大寒", "立春", "雨水", "惊蛰", "春分", "清明", "谷雨", "立夏", "小满", "芒种", "夏至",
    "小暑", "大暑", "立秋", "处暑", "白露", "秋分", "寒露", "霜降", "立冬", "小雪", "大雪", "冬至",
};

// 香港天文台 2026–2033 节气月日，高字节月、低字节日。
static const uint16_t kTermMd[8][24] = {
    {0x0105, 0x0114, 0x0204, 0x0212, 0x0305, 0x0314, 0x0405, 0x0414, 0x0505, 0x0515, 0x0605, 0x0615,
     0x0707, 0x0717, 0x0807, 0x0817, 0x0907, 0x0917, 0x0A08, 0x0A17, 0x0B07, 0x0B16, 0x0C07, 0x0C16},
    {0x0105, 0x0114, 0x0204, 0x0213, 0x0306, 0x0315, 0x0405, 0x0414, 0x0506, 0x0515, 0x0606, 0x0615,
     0x0707, 0x0717, 0x0808, 0x0817, 0x0908, 0x0917, 0x0A08, 0x0A17, 0x0B07, 0x0B16, 0x0C07, 0x0C16},
    {0x0106, 0x0114, 0x0204, 0x0213, 0x0305, 0x0314, 0x0404, 0x0413, 0x0505, 0x0514, 0x0605, 0x0615,
     0x0706, 0x0716, 0x0807, 0x0816, 0x0907, 0x0916, 0x0A08, 0x0A17, 0x0B07, 0x0B16, 0x0C06, 0x0C15},
    {0x0105, 0x0114, 0x0203, 0x0212, 0x0305, 0x0314, 0x0404, 0x0414, 0x0505, 0x0515, 0x0605, 0x0615,
     0x0707, 0x0716, 0x0807, 0x0817, 0x0907, 0x0917, 0x0A08, 0x0A17, 0x0B07, 0x0B16, 0x0C07, 0x0C15},
    {0x0105, 0x0114, 0x0204, 0x0212, 0x0305, 0x0314, 0x0405, 0x0414, 0x0505, 0x0515, 0x0605, 0x0615,
     0x0707, 0x0717, 0x0807, 0x0817, 0x0907, 0x0917, 0x0A08, 0x0A17, 0x0B07, 0x0B16, 0x0C07, 0x0C16},
    {0x0105, 0x0114, 0x0204, 0x0213, 0x0306, 0x0315, 0x0405, 0x0414, 0x0506, 0x0515, 0x0606, 0x0615,
     0x0707, 0x0717, 0x0808, 0x0817, 0x0908, 0x0917, 0x0A08, 0x0A17, 0x0B07, 0x0B16, 0x0C07, 0x0C16},
    {0x0106, 0x0114, 0x0204, 0x0213, 0x0305, 0x0314, 0x0404, 0x0413, 0x0505, 0x0514, 0x0605, 0x0615,
     0x0706, 0x0716, 0x0807, 0x0816, 0x0907, 0x0916, 0x0A08, 0x0A17, 0x0B07, 0x0B16, 0x0C06, 0x0C15},
    {0x0105, 0x0114, 0x0203, 0x0212, 0x0305, 0x0314, 0x0404, 0x0414, 0x0505, 0x0515, 0x0605, 0x0615,
     0x0707, 0x0716, 0x0807, 0x0817, 0x0907, 0x0917, 0x0A08, 0x0A17, 0x0B07, 0x0B16, 0x0C07, 0x0C15},
};

struct LabSym {
  char name[24];
  char secid[20];
};
struct LabEvt {
  char name[24];
  char date[12];
};
struct LabHab {
  char name[16];
  uint8_t bits;
};

struct LabDesk {
  LabSym sym[kSymMax];
  uint8_t sym_n;
  uint8_t sym_i;
  uint8_t chart;
  LabEvt ev[kEvtMax];
  uint8_t ev_n;
  char city[16];
  int16_t lat100;
  int16_t lon100;
  char book_title[32];
  char book_author[24];
  uint16_t book_cur;
  uint16_t book_total;
  LabHab hab[kHabMax];
  uint8_t hab_n;
  int hab_week;
  uint16_t word_i;
  char map_ad[8];
  char map_name[24];
  uint8_t map_lv;
  char memo[180];
  char clk_name[16];
  int16_t clk_off;
  LabLesson course[7][4];
  LabPlant plant[4];
  bool ren[kSlotN];
  uint32_t rsec[kSlotN];
  uint32_t stamp[kSlotN];
};

static bool g_map_force = false;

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
  const int i = static_cast<int>(id) - static_cast<int>(AppId::Market);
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

static bool secidOk(const char *s) {
  if (!s || !s[0]) return false;
  const size_t n = strlen(s);
  if (n < 3 || n > 18) return false;
  bool dot = false;
  for (size_t i = 0; i < n; i++) {
    const unsigned char c = (unsigned char)s[i];
    if (c == '.') {
      if (dot || i == 0 || i + 1 == n) return false;
      dot = true;
    } else if (!std::isalnum(c)) {
      return false;
    }
  }
  return dot;
}

static bool localNow(struct tm &out) {
  const time_t now = time(nullptr);
  if (now < 1700000000) return false;
  return localtime_r(&now, &out) != nullptr;
}

static int ymdToJdn(int y, int m, int d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int)doe - 719468;
}

static bool parseYmd(const char *s, int &y, int &m, int &d) {
  y = m = d = 0;
  if (!s || sscanf(s, "%d-%d-%d", &y, &m, &d) != 3) return false;
  if (y < 1970 || y > 2100 || m < 1 || m > 12 || d < 1 || d > 31) return false;
  return true;
}

bool labTermMd(int year, int index, int &month, int &day) {
  month = 0;
  day = 0;
  if (year < 2026 || year > 2033 || index < 0 || index > 23) return false;
  const uint16_t v = kTermMd[year - 2026][index];
  month = (v >> 8) & 0xFF;
  day = v & 0xFF;
  return month >= 1 && month <= 12 && day >= 1 && day <= 31;
}

static void defaultRefresh(LabDesk &d) {
  const uint32_t sec[kSlotN] = {1800, 3600, 3600, 3600, 3600, 86400, 86400,
                                86400, 3600, 3600, 3600, 1800, 86400, 86400};
  const bool en[kSlotN] = {true, true, true, true, true, false, false,
                           false, true, true, true, true, false, true};
  for (int i = 0; i < kSlotN; i++) {
    d.ren[i] = en[i];
    d.rsec[i] = sec[i];
  }
}

static void defaultDesk(LabDesk &d) {
  memset(&d, 0, sizeof(d));
  copyUtf8(d.sym[0].name, sizeof(d.sym[0].name), "黄金");
  copyUtf8(d.sym[0].secid, sizeof(d.sym[0].secid), "118.AU9999");
  copyUtf8(d.sym[1].name, sizeof(d.sym[1].name), "白银");
  copyUtf8(d.sym[1].secid, sizeof(d.sym[1].secid), "118.AG9999");
  copyUtf8(d.sym[2].name, sizeof(d.sym[2].name), "美元");
  copyUtf8(d.sym[2].secid, sizeof(d.sym[2].secid), "133.USDCNH");
  d.sym_n = 3;
  copyUtf8(d.city, sizeof(d.city), "北京");
  d.lat100 = 3990;
  d.lon100 = 11640;
  copyUtf8(d.hab[0].name, sizeof(d.hab[0].name), "阅读");
  copyUtf8(d.hab[1].name, sizeof(d.hab[1].name), "步行");
  copyUtf8(d.hab[2].name, sizeof(d.hab[2].name), "早睡");
  copyUtf8(d.hab[3].name, sizeof(d.hab[3].name), "喝水");
  d.hab_n = 4;
  memcpy(d.map_ad, "100000", 7);
  copyUtf8(d.map_name, sizeof(d.map_name), "中国");
  d.map_lv = 0;
  copyUtf8(d.plant[0].n, sizeof(d.plant[0].n), "绿萝");
  d.plant[0].days = 7;
  defaultRefresh(d);
}

static void applyRefreshJson(LabDesk &d, JsonArray arr) {
  defaultRefresh(d);
  if (arr.isNull()) return;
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
  JsonArray sym = doc["sym"].to<JsonArray>();
  for (uint8_t i = 0; i < g_desk.sym_n && i < kSymMax; i++) {
    JsonObject o = sym.add<JsonObject>();
    o["n"] = g_desk.sym[i].name;
    o["s"] = g_desk.sym[i].secid;
  }
  doc["si"] = g_desk.sym_i;
  doc["ch"] = g_desk.chart;
  JsonArray ev = doc["ev"].to<JsonArray>();
  for (uint8_t i = 0; i < g_desk.ev_n && i < kEvtMax; i++) {
    JsonObject o = ev.add<JsonObject>();
    o["n"] = g_desk.ev[i].name;
    o["d"] = g_desk.ev[i].date;
  }
  doc["city"] = g_desk.city;
  doc["lat"] = g_desk.lat100;
  doc["lon"] = g_desk.lon100;
  JsonObject book = doc["book"].to<JsonObject>();
  book["t"] = g_desk.book_title;
  book["a"] = g_desk.book_author;
  book["c"] = g_desk.book_cur;
  book["n"] = g_desk.book_total;
  JsonArray hab = doc["hab"].to<JsonArray>();
  for (uint8_t i = 0; i < g_desk.hab_n && i < kHabMax; i++) {
    JsonObject o = hab.add<JsonObject>();
    o["n"] = g_desk.hab[i].name;
    o["b"] = g_desk.hab[i].bits;
  }
  doc["hw"] = g_desk.hab_week;
  doc["wi"] = g_desk.word_i;
  JsonObject map = doc["map"].to<JsonObject>();
  map["ad"] = g_desk.map_ad;
  map["lv"] = g_desk.map_lv;
  map["n"] = g_desk.map_name;
  doc["memo"] = g_desk.memo;
  JsonObject clk = doc["clk"].to<JsonObject>();
  clk["n"] = g_desk.clk_name;
  clk["o"] = g_desk.clk_off;
  JsonArray course = doc["course"].to<JsonArray>();
  for (int day = 0; day < 7; day++) {
    JsonArray one = course.add<JsonArray>();
    for (int i = 0; i < 4; i++) {
      if (!g_desk.course[day][i].n[0] && !g_desk.course[day][i].t[0]) continue;
      JsonObject o = one.add<JsonObject>();
      o["t"] = g_desk.course[day][i].t;
      o["n"] = g_desk.course[day][i].n;
    }
  }
  JsonArray plant = doc["plant"].to<JsonArray>();
  for (int i = 0; i < 4; i++) {
    if (!g_desk.plant[i].n[0]) continue;
    JsonObject o = plant.add<JsonObject>();
    o["n"] = g_desk.plant[i].n;
    o["d"] = g_desk.plant[i].days;
    o["l"] = g_desk.plant[i].last;
  }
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

static void rollHabitWeek() {
  struct tm t;
  if (!localNow(t)) return;
  const int back = t.tm_wday == 0 ? 6 : t.tm_wday - 1;
  time_t noon = time(nullptr) - (time_t)back * 86400;
  struct tm mon;
  if (!localtime_r(&noon, &mon)) return;
  const int key = (mon.tm_year + 1900) * 10000 + (mon.tm_mon + 1) * 100 + mon.tm_mday;
  if (g_desk.hab_week == key) return;
  const bool had_week = g_desk.hab_week != 0;
  g_desk.hab_week = key;
  if (had_week) {
    for (uint8_t i = 0; i < kHabMax; i++) g_desk.hab[i].bits = 0;
  }
  saveDesk();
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
      g_desk.sym_n = 0;
      if (doc["sym"].is<JsonArray>()) {
        for (JsonObject o : doc["sym"].as<JsonArray>()) {
          if (g_desk.sym_n >= kSymMax) break;
          LabSym &s = g_desk.sym[g_desk.sym_n];
          copyUtf8(s.name, sizeof(s.name), o["n"] | "");
          copyUtf8(s.secid, sizeof(s.secid), o["s"] | "");
          if (!secidOk(s.secid)) continue;
          if (!s.name[0]) copyUtf8(s.name, sizeof(s.name), s.secid);
          g_desk.sym_n++;
        }
      }
      g_desk.sym_i = (uint8_t)(doc["si"] | 0);
      g_desk.chart = (uint8_t)(doc["ch"] | 0);
      if (g_desk.chart > 2) g_desk.chart = 0;
      g_desk.ev_n = 0;
      if (doc["ev"].is<JsonArray>()) {
        for (JsonObject o : doc["ev"].as<JsonArray>()) {
          if (g_desk.ev_n >= kEvtMax) break;
          LabEvt &e = g_desk.ev[g_desk.ev_n];
          copyUtf8(e.name, sizeof(e.name), o["n"] | "");
          copyUtf8(e.date, sizeof(e.date), o["d"] | "");
          int y, m, d;
          if (!e.name[0] || !parseYmd(e.date, y, m, d)) continue;
          g_desk.ev_n++;
        }
      }
      copyUtf8(g_desk.city, sizeof(g_desk.city), doc["city"] | "北京");
      g_desk.lat100 = (int16_t)(doc["lat"] | 3990);
      g_desk.lon100 = (int16_t)(doc["lon"] | 11640);
      if (g_desk.lat100 < -9000 || g_desk.lat100 > 9000) g_desk.lat100 = 3990;
      if (g_desk.lon100 < -18000 || g_desk.lon100 > 18000) g_desk.lon100 = 11640;
      copyUtf8(g_desk.book_title, sizeof(g_desk.book_title), doc["book"]["t"] | "");
      copyUtf8(g_desk.book_author, sizeof(g_desk.book_author), doc["book"]["a"] | "");
      g_desk.book_cur = (uint16_t)(doc["book"]["c"] | 0);
      g_desk.book_total = (uint16_t)(doc["book"]["n"] | 0);
      g_desk.hab_n = 0;
      if (doc["hab"].is<JsonArray>()) {
        for (JsonObject o : doc["hab"].as<JsonArray>()) {
          if (g_desk.hab_n >= kHabMax) break;
          LabHab &h = g_desk.hab[g_desk.hab_n];
          copyUtf8(h.name, sizeof(h.name), o["n"] | "");
          h.bits = (uint8_t)(o["b"] | 0) & 0x7F;
          if (!h.name[0]) continue;
          g_desk.hab_n++;
        }
      }
      g_desk.hab_week = doc["hw"] | 0;
      g_desk.word_i = (uint16_t)(doc["wi"] | 0);
      if (doc["map"].is<JsonObject>()) {
        copyUtf8(g_desk.map_ad, sizeof(g_desk.map_ad), doc["map"]["ad"] | "100000");
        copyUtf8(g_desk.map_name, sizeof(g_desk.map_name), doc["map"]["n"] | "中国");
        int lv = doc["map"]["lv"] | 0;
        if (lv < 0 || lv > 3) lv = 0;
        g_desk.map_lv = (uint8_t)lv;
      }
      copyUtf8(g_desk.memo, sizeof(g_desk.memo), doc["memo"] | "");
      if (doc["clk"].is<JsonObject>()) {
        copyUtf8(g_desk.clk_name, sizeof(g_desk.clk_name), doc["clk"]["n"] | "");
        int off = doc["clk"]["o"] | 0;
        if (off < -14 * 60 || off > 14 * 60) off = 0;
        g_desk.clk_off = (int16_t)off;
      }
      if (doc["course"].is<JsonArray>()) {
        memset(g_desk.course, 0, sizeof(g_desk.course));
        int day = 0;
        for (JsonArray one : doc["course"].as<JsonArray>()) {
          if (day >= 7) break;
          int i = 0;
          for (JsonObject o : one) {
            if (i >= 4) break;
            copyUtf8(g_desk.course[day][i].t, sizeof(g_desk.course[0][0].t), o["t"] | "");
            copyUtf8(g_desk.course[day][i].n, sizeof(g_desk.course[0][0].n), o["n"] | "");
            if (!g_desk.course[day][i].n[0]) {
              g_desk.course[day][i].t[0] = '\0';
              continue;
            }
            i++;
          }
          day++;
        }
      }
      if (doc["plant"].is<JsonArray>()) {
        memset(g_desk.plant, 0, sizeof(g_desk.plant));
        int i = 0;
        for (JsonObject o : doc["plant"].as<JsonArray>()) {
          if (i >= 4) break;
          copyUtf8(g_desk.plant[i].n, sizeof(g_desk.plant[0].n), o["n"] | "");
          int days = o["d"] | 7;
          if (days < 1) days = 1;
          if (days > 90) days = 90;
          g_desk.plant[i].days = (uint8_t)days;
          copyUtf8(g_desk.plant[i].last, sizeof(g_desk.plant[0].last), o["l"] | "");
          if (!g_desk.plant[i].n[0]) continue;
          i++;
        }
      }
      applyRefreshJson(g_desk, doc["rf"].as<JsonArray>());
      if (doc["st"].is<JsonArray>()) {
        int i = 0;
        for (JsonVariant v : doc["st"].as<JsonArray>()) {
          if (i >= kSlotN) break;
          g_desk.stamp[i++] = (uint32_t)(v.as<uint32_t>());
        }
      }
    }
  } else {
    saveDesk();
  }
  if (g_desk.sym_n == 0) {
    // 文件在但标的被清空：留空，屏上提示去网页填。
  }
  if (g_desk.sym_i >= g_desk.sym_n && g_desk.sym_n > 0) g_desk.sym_i = 0;
  g_ready = true;
  rollHabitWeek();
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
  if (id == AppId::Market) {
    if (g_desk.sym_n <= 1) {
      g_desk.chart = (uint8_t)((g_desk.chart + n) % 3);
    } else {
      g_desk.sym_i = (uint8_t)((g_desk.sym_i + n) % g_desk.sym_n);
    }
    saveDesk();
  } else if (id == AppId::Word && kWordN > 0) {
    g_desk.word_i = (uint16_t)((g_desk.word_i + n) % kWordN);
    saveDesk();
  } else if (id == AppId::Map) {
    g_map_force = true;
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
    case AppId::Market:
      return "<svg viewBox='0 0 24 24' fill='none' stroke='#1a1a1a' stroke-width='2'>"
             "<path d='M4 16l4-5 3 3 5-7 4 4'/><path d='M4 19h16'/></svg>";
    case AppId::Today:
      return "<svg viewBox='0 0 24 24' fill='none' stroke='#1a1a1a' stroke-width='2'>"
             "<rect x='4' y='4' width='16' height='16' rx='2'/><path d='M8 10h8M8 14h5'/></svg>";
    case AppId::Countdown:
      return "<svg viewBox='0 0 24 24' fill='none' stroke='#1a1a1a' stroke-width='2'>"
             "<circle cx='12' cy='13' r='7'/><path d='M12 10v4l2 2M9 4h6'/></svg>";
    case AppId::Sun:
      return "<svg viewBox='0 0 24 24' fill='none' stroke='#1a1a1a' stroke-width='2'>"
             "<circle cx='12' cy='12' r='4'/><path d='M12 3v2M12 19v2M3 12h2M19 12h2'/></svg>";
    case AppId::Word:
      return "<svg viewBox='0 0 24 24' fill='none' stroke='#1a1a1a' stroke-width='2'>"
             "<path d='M5 6h10M5 10h14M5 14h8M5 18h12'/></svg>";
    case AppId::Read:
      return "<svg viewBox='0 0 24 24' fill='none' stroke='#1a1a1a' stroke-width='2'>"
             "<path d='M4 5h7a3 3 0 0 1 3 3v11H7a3 3 0 0 0-3 3zM20 5h-7a3 3 0 0 0-3 3v11h7a3 3 0 0 1 3 3z'/></svg>";
    case AppId::Habit:
      return "<svg viewBox='0 0 24 24' fill='none' stroke='#1a1a1a' stroke-width='2'>"
             "<rect x='4' y='4' width='6' height='6'/><rect x='14' y='4' width='6' height='6'/>"
             "<rect x='4' y='14' width='6' height='6'/><path d='M16 17l2 2 4-4'/></svg>";
    case AppId::Map:
      return "<svg viewBox='0 0 24 24' fill='none' stroke='#1a1a1a' stroke-width='2'>"
             "<path d='M4 6l5-2 6 2 5-2v14l-5 2-6-2-5 2z'/><path d='M9 4v14M15 6v14'/></svg>";
    case AppId::Almanac:
      return "<svg viewBox='0 0 24 24' fill='none' stroke='#1a1a1a' stroke-width='2'>"
             "<rect x='4' y='4' width='16' height='16'/><path d='M8 9h8M8 13h5M8 17h6'/></svg>";
    case AppId::Holiday:
      return "<svg viewBox='0 0 24 24' fill='none' stroke='#1a1a1a' stroke-width='2'>"
             "<path d='M5 20h14M12 4v12M8 8h8'/></svg>";
    case AppId::Course:
      return "<svg viewBox='0 0 24 24' fill='none' stroke='#1a1a1a' stroke-width='2'>"
             "<path d='M4 7h16M4 12h16M4 17h10'/></svg>";
    case AppId::Clock:
      return "<svg viewBox='0 0 24 24' fill='none' stroke='#1a1a1a' stroke-width='2'>"
             "<circle cx='12' cy='12' r='8'/><path d='M12 8v5l3 2'/></svg>";
    case AppId::Memo:
      return "<svg viewBox='0 0 24 24' fill='none' stroke='#1a1a1a' stroke-width='2'>"
             "<path d='M6 4h9l3 3v13H6z'/><path d='M15 4v3h3'/></svg>";
    case AppId::Plant:
      return "<svg viewBox='0 0 24 24' fill='none' stroke='#1a1a1a' stroke-width='2'>"
             "<path d='M12 21V10M12 12c-4-1-6-4-6-7 4 0 6 3 6 7zM12 14c4-1 6-4 6-7-4 0-6 3-6 7z'/></svg>";
    default:
      return "";
  }
}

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

static void drawBar(EpdSsd2683 &epd, int x, int y, int w, int h, float p) {
  if (w < 4 || h < 4) return;
  if (p < 0) p = 0;
  if (p > 1) p = 1;
  epd.drawRect(x, y, w, h, Theme::Fg);
  const int fw = (int)((w - 2) * p);
  if (fw > 0) epd.fillRect(x + 1, y + 1, fw, h - 2, Theme::Accent);
}

static const char *chartName(uint8_t mode) {
  if (mode == 1) return "日K";
  if (mode == 2) return "周K";
  return "分时";
}

static bool httpGet(const char *url, String &out) {
  WiFiClient client;
  HTTPClient http;
  http.setTimeout(12000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  if (!http.begin(client, url)) return false;
  http.addHeader("User-Agent", "Mozilla/5.0");
  http.addHeader("Referer", "http://quote.eastmoney.com/");
  const int code = http.GET();
  if (code != 200) {
    Serial.printf("[Lab] HTTP %d %s\n", code, url);
    http.end();
    return false;
  }
  out = http.getString();
  http.end();
  return out.length() > 16;
}

struct MktSnap {
  bool ok;
  bool closed;
  bool cached;
  char name[32];
  char code[16];
  double last;
  double prev;
  double pct;
  int dec;
  int mode;
  int n;
  float px[kPxMax];
  char t0[16];
  char t1[16];
  char at[32];
};

static void fmtPrice(char *b, size_t n, double v, int dec) {
  if (dec < 0) dec = 2;
  if (dec > 4) dec = 4;
  snprintf(b, n, "%.*f", dec, v);
}

static bool loadCache(MktSnap &s, const char *secid, int mode) {
  File f = LittleFS.open(kCachePath, "r");
  if (!f) return false;
  String raw = f.readString();
  f.close();
  JsonDocument doc;
  if (deserializeJson(doc, raw)) return false;
  const char *id = doc["secid"] | "";
  if (strcmp(id, secid) != 0) return false;
  if ((int)(doc["mode"] | -1) != mode) return false;
  s.ok = true;
  s.cached = true;
  s.closed = doc["closed"] | false;
  copyUtf8(s.name, sizeof(s.name), doc["name"] | "");
  copyUtf8(s.code, sizeof(s.code), doc["code"] | "");
  s.last = doc["last"] | 0.0;
  s.prev = doc["prev"] | 0.0;
  s.pct = doc["pct"] | 0.0;
  s.dec = doc["dec"] | 2;
  s.mode = mode;
  copyUtf8(s.t0, sizeof(s.t0), doc["t0"] | "");
  copyUtf8(s.t1, sizeof(s.t1), doc["t1"] | "");
  copyUtf8(s.at, sizeof(s.at), doc["at"] | "");
  s.n = 0;
  if (doc["px"].is<JsonArray>()) {
    for (JsonVariant v : doc["px"].as<JsonArray>()) {
      if (s.n >= kPxMax) break;
      s.px[s.n++] = v.as<float>();
    }
  }
  return s.n >= 2 && s.last > 0;
}

static void saveCache(const MktSnap &s, const char *secid) {
  LittleFS.mkdir("/lab");
  JsonDocument doc;
  doc["secid"] = secid;
  doc["mode"] = s.mode;
  doc["name"] = s.name;
  doc["code"] = s.code;
  doc["last"] = s.last;
  doc["prev"] = s.prev;
  doc["pct"] = s.pct;
  doc["dec"] = s.dec;
  doc["closed"] = s.closed;
  doc["t0"] = s.t0;
  doc["t1"] = s.t1;
  doc["at"] = s.at;
  JsonArray px = doc["px"].to<JsonArray>();
  for (int i = 0; i < s.n; i++) px.add(s.px[i]);
  File f = LittleFS.open(kCachePath, "w");
  if (!f) return;
  serializeJson(doc, f);
  f.close();
}

static void takeTimeLabel(const char *item, char *out, size_t n, bool intraday) {
  out[0] = '\0';
  if (!item) return;
  char buf[28];
  copyUtf8(buf, sizeof(buf), item);
  char *comma = strchr(buf, ',');
  if (comma) *comma = '\0';
  const char *p = buf;
  if (intraday) {
    char *sp = strchr(buf, ' ');
    if (sp && sp[1]) p = sp + 1;
  } else if (strlen(buf) >= 10) {
    p = buf + 5;
  }
  copyUtf8(out, n, p);
}

static bool parseSeries(JsonDocument &doc, MktSnap &s, bool intraday) {
  JsonArray arr = doc["data"]["trends"].as<JsonArray>();
  if (arr.isNull()) arr = doc["data"]["klines"].as<JsonArray>();
  const int n = (int)arr.size();
  if (n < 2) return false;
  const int keep = n > kPxMax ? kPxMax : n;
  s.n = 0;
  for (int i = 0; i < keep; i++) {
    const int src = (keep == 1) ? 0 : (i * (n - 1)) / (keep - 1);
    const char *item = arr[src].as<const char *>();
    if (!item) continue;
    const char *comma = strchr(item, ',');
    if (!comma || !comma[1]) continue;
    const float px = (float)atof(comma + 1);
    if (px <= 0) continue;
    if (s.n == 0) takeTimeLabel(item, s.t0, sizeof(s.t0), intraday);
    takeTimeLabel(item, s.t1, sizeof(s.t1), intraday);
    s.px[s.n++] = px;
  }
  return s.n >= 2;
}

static bool fetchMarket(const LabSym &sym, int mode, MktSnap &s) {
  memset(&s, 0, sizeof(s));
  s.mode = mode;
  s.dec = 2;
  copyUtf8(s.name, sizeof(s.name), sym.name);
  WdtLongOpGuard guard;
  ledSet(LedPattern::BlinkFast);
  bool ok = false;
  if (!wifiPrepareSta(15000)) {
    ledOff();
    errorLog("lab", "行情：WiFi 未连接");
    return false;
  }
  char url[192];
  snprintf(url, sizeof(url),
           "http://push2.eastmoney.com/api/qt/stock/get?secid=%s&fields=f43,f57,f58,f59,f60,f170",
           sym.secid);
  String body;
  JsonDocument doc;
  if (httpGet(url, body) && !deserializeJson(doc, body) && !doc["data"].isNull()) {
    JsonObject data = doc["data"];
    const int dec = data["f59"] | 2;
    s.dec = dec < 0 ? 0 : (dec > 4 ? 4 : dec);
    double scale = 1;
    for (int i = 0; i < s.dec; i++) scale *= 10.0;
    const double last = (double)(data["f43"] | 0) / scale;
    const double prev = (double)(data["f60"] | 0) / scale;
    s.prev = prev;
    s.pct = ((double)(data["f170"] | 0)) / 100.0;
    copyUtf8(s.code, sizeof(s.code), data["f57"] | "");
    if (!s.name[0]) copyUtf8(s.name, sizeof(s.name), data["f58"] | sym.secid);
    if (last > 0) {
      s.last = last;
    } else if (prev > 0) {
      s.last = prev;
      s.closed = true;
      s.pct = 0;
    }
    ok = s.last > 0;
  }
  body = "";
  const bool intra = mode == 0;
  if (intra) {
    snprintf(url, sizeof(url),
             "http://push2.eastmoney.com/api/qt/stock/trends2/get?secid=%s"
             "&fields1=f1,f2,f3,f4,f5,f6,f7,f8&fields2=f51,f53&iscr=0&ndays=1",
             sym.secid);
  } else {
    snprintf(url, sizeof(url),
             "http://push2his.eastmoney.com/api/qt/stock/kline/get?secid=%s"
             "&klt=%d&fqt=1&lmt=60&end=20500101&fields1=f1,f2,f3,f4,f5,f6&fields2=f51,f53",
             sym.secid, mode == 2 ? 102 : 101);
  }
  bool series = false;
  if (httpGet(url, body) && !deserializeJson(doc, body)) {
    series = parseSeries(doc, s, intra);
  }
  if (!series && intra) {
    snprintf(url, sizeof(url),
             "http://push2his.eastmoney.com/api/qt/stock/kline/get?secid=%s"
             "&klt=101&fqt=1&lmt=60&end=20500101&fields1=f1&fields2=f51,f53",
             sym.secid);
    if (httpGet(url, body) && !deserializeJson(doc, body) && parseSeries(doc, s, false)) {
      s.mode = 1;
      s.closed = true;
      series = true;
    }
  }
  ledOff();
  if (!ok && s.n >= 2) {
    s.last = s.px[s.n - 1];
    s.prev = s.px[0];
    if (s.prev > 0) s.pct = (s.last - s.prev) / s.prev * 100.0;
    ok = true;
  }
  s.ok = ok && s.n >= 2;
  if (s.ok) {
    struct tm t;
    if (localNow(t)) {
      snprintf(s.at, sizeof(s.at), "%02d-%02d %02d:%02d", t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min);
    }
    saveCache(s, sym.secid);
  } else {
    errorLog("lab", String("行情获取失败 ") + sym.secid);
  }
  return s.ok;
}

static bool drawMarket(EpdSsd2683 &epd) {
  ensureDesk();
  epd.clear(Theme::Bg);
  if (g_desk.sym_n == 0) {
    fontDrawTextWrapped(epd, 16, 80, 368, 260, "还没有标的。在网页 /lab 填写名称和代码，例如黄金 118.AU9999。",
                        Theme::Fg);
    return epd.display();
  }
  const LabSym &sym = g_desk.sym[g_desk.sym_i % g_desk.sym_n];
  MktSnap snap;
  if (!fetchMarket(sym, g_desk.chart, snap)) {
    if (!loadCache(snap, sym.secid, g_desk.chart)) {
      // 无网时居中提示；有网但接口失败仍显示旧文案
      if (!wifiIsStaConnected()) {
        wifiDrawNoNetworkPage(epd);
        return true;
      }
      fontDrawTextWrapped(epd, 16, 70, 368, 250, "行情暂时拿不到。确认 WiFi，以及 /lab 里的代码。", Theme::Fg);
      char line[48];
      snprintf(line, sizeof(line), "%s  %s", sym.name, sym.secid);
      fontDrawTextWrapped(epd, 16, 130, 368, 250, line, Theme::Fg);
      return epd.display();
    }
  }
  const EpdColor chg = snap.pct > 0.001 ? Theme::Alert : Theme::Fg;
  char price[24];
  char pct[24];
  fmtPrice(price, sizeof(price), snap.last, snap.dec);
  snprintf(pct, sizeof(pct), "%+.2f%%", snap.pct);
  const int scale = strlen(price) >= 8 ? 2 : 3;

  fontDrawTextWrapped(epd, 12, 8, 250, 36, snap.name[0] ? snap.name : sym.name, Theme::Fg);
  char corner[24];
  snprintf(corner, sizeof(corner), "%s %u/%u", chartName((uint8_t)snap.mode),
           (unsigned)(g_desk.sym_i + 1), (unsigned)g_desk.sym_n);
  const int cw = (int)strlen(corner) * 6;
  epd.drawText(400 - 12 - cw, 14, corner, Theme::Fg, Theme::Bg);

  const int px = pxFontDraw(epd, 12, 36, price, PxFace::Slab, chg, scale);
  pxFontDraw(epd, px + 8, 36 + scale * 4, pct, PxFace::Tiny, chg, 2);

  char meta[128];
  char prevs[16];
  fmtPrice(prevs, sizeof(prevs), snap.prev, snap.dec);
  float lo = snap.px[0], hi = snap.px[0];
  for (int i = 1; i < snap.n; i++) {
    if (snap.px[i] < lo) lo = snap.px[i];
    if (snap.px[i] > hi) hi = snap.px[i];
  }
  char los[16], his[16];
  fmtPrice(los, sizeof(los), lo, snap.dec);
  fmtPrice(his, sizeof(his), hi, snap.dec);
  snprintf(meta, sizeof(meta), "%s%s  昨%s  高%s  低%s", snap.closed ? "休市  " : "",
           snap.cached ? "缓存" : snap.at, prevs, his, los);
  fontDrawTextWrapped(epd, 12, 36 + scale * 14 + 6, 376, 140, meta, Theme::Fg);

  const int x0 = 16, x1 = 384, y0 = 132, y1 = 262;
  epd.drawRect(x0, y0, x1 - x0, y1 - y0, Theme::Fg);
  float pad = (hi - lo) * 0.08f;
  if (pad < 0.0001f) pad = hi * 0.002f + 0.01f;
  const float ymin = lo - pad;
  const float ymax = hi + pad;
  const float span = (ymax - ymin) > 0 ? (ymax - ymin) : 1;
  auto py = [&](float v) {
    const float t = (v - ymin) / span;
    return y1 - 4 - (int)(t * (y1 - y0 - 8));
  };
  if (snap.prev > ymin && snap.prev < ymax) {
    const int y = py((float)snap.prev);
    for (int x = x0 + 2; x < x1 - 2; x += 4) epd.setPixel(x, y, Theme::Accent);
  }
  const EpdColor line = chg;
  for (int i = 1; i < snap.n; i++) {
    const int xa = x0 + 3 + (i - 1) * (x1 - x0 - 6) / (snap.n - 1);
    const int xb = x0 + 3 + i * (x1 - x0 - 6) / (snap.n - 1);
    const int ya = py(snap.px[i - 1]);
    const int yb = py(snap.px[i]);
    drawLine(epd, xa, ya, xb, yb, line);
    drawLine(epd, xa, ya + 1, xb, yb + 1, line);
  }
  if (snap.t0[0]) epd.drawText(x0, y1 + 4, snap.t0, Theme::Fg, Theme::Bg);
  if (snap.t1[0]) {
    const int tw = (int)strlen(snap.t1) * 6;
    epd.drawText(x1 - tw, y1 + 4, snap.t1, Theme::Fg, Theme::Bg);
  }
  return epd.display();
}

static const char *kWeekZh[] = {"日", "一", "二", "三", "四", "五", "六"};
static const char *kMonZh[] = {"一", "二", "三", "四", "五", "六", "七", "八", "九", "十", "十一", "十二"};
static const char *kLunarMon[] = {"正", "二", "三", "四", "五", "六", "七", "八", "九", "十", "冬", "腊"};

static bool drawToday(EpdSsd2683 &epd) {
  ensureDesk();
  epd.clear(Theme::Bg);
  struct tm t;
  if (!localNow(t)) {
    fontDrawTextWrapped(epd, 16, 80, 368, 240, "时间还没设置。联网后会校时，也可以在网页里写 RTC。", Theme::Fg);
    return epd.display();
  }
  const int y = t.tm_year + 1900;
  const int m = t.tm_mon + 1;
  const int d = t.tm_mday;
  char head[40];
  snprintf(head, sizeof(head), "%d年%s月", y, kMonZh[m - 1]);
  fontDrawTextWrapped(epd, 16, 14, 240, 50, head, Theme::Fg);
  char big[8];
  snprintf(big, sizeof(big), "%d", d);
  pxFontDraw(epd, 16, 44, big, PxFace::Slab, Theme::Fg, 4);
  char side[48];
  snprintf(side, sizeof(side), "星期%s", kWeekZh[t.tm_wday]);
  fontDrawTextWrappedDouble(epd, 200, 52, 184, 100, side, Theme::Fg);
  LunarDate lun;
  if (lunarFromSolar(y, m, d, lun) && lun.ok) {
    char daylab[16];
    lunarDayLabel(lun, daylab, sizeof(daylab), false);
    char lunar[48];
    snprintf(lunar, sizeof(lunar), "农历%s%s月%s", lun.leap ? "闰" : "",
             (lun.month >= 1 && lun.month <= 12) ? kLunarMon[lun.month - 1] : "?", daylab);
    fontDrawTextWrapped(epd, 200, 92, 184, 130, lunar, Theme::Fg);
  }

  char term[64] = "节气表仅含 2026–2033";
  if (y >= 2026 && y <= 2033) {
    const uint16_t *row = kTermMd[y - 2026];
    const int today = m * 100 + d;
    int prev = -1, next = -1;
    for (int i = 0; i < 24; i++) {
      const int md = ((row[i] >> 8) & 0xFF) * 100 + (row[i] & 0xFF);
      if (md <= today) prev = i;
      if (md > today && next < 0) next = i;
    }
    if (prev >= 0 && next >= 0) {
      const int nm = (row[next] >> 8) & 0xFF;
      const int nd = row[next] & 0xFF;
      const int left = ymdToJdn(y, nm, nd) - ymdToJdn(y, m, d);
      const int pm = (row[prev] >> 8) & 0xFF;
      const int pd = row[prev] & 0xFF;
      if (pm == m && pd == d) {
        snprintf(term, sizeof(term), "今日%s", kTermName[prev]);
      } else {
        snprintf(term, sizeof(term), "%s · 距%s %d 天", kTermName[prev], kTermName[next], left);
      }
    } else if (prev >= 0) {
      snprintf(term, sizeof(term), "%s", kTermName[prev]);
    }
  }
  fontDrawTextWrapped(epd, 16, 128, 368, 160, term, Theme::Alert);

  const bool leap = (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
  const int ydays = leap ? 366 : 365;
  const float yp = (t.tm_yday + 1) / (float)ydays;
  static const int mdays[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  int dim = mdays[m];
  if (m == 2 && leap) dim = 29;
  const float mp = d / (float)dim;
  const int widx = t.tm_wday == 0 ? 6 : t.tm_wday - 1;
  const float wp = (widx + 1) / 7.0f;

  auto row = [&](int yy, const char *lab, float p, const char *right) {
    fontDrawTextWrapped(epd, 16, yy, 80, yy + 20, lab, Theme::Fg);
    drawBar(epd, 88, yy + 2, 210, 16, p);
    fontDrawTextWrapped(epd, 306, yy, 80, yy + 20, right, Theme::Fg);
  };
  char r1[16], r2[16], r3[16];
  snprintf(r1, sizeof(r1), "%d%%", (int)(yp * 100 + 0.5f));
  snprintf(r2, sizeof(r2), "%d/%d", d, dim);
  snprintf(r3, sizeof(r3), "%d/7", widx + 1);
  row(168, "今年", yp, r1);
  row(200, "本月", mp, r2);
  row(232, "本周", wp, r3);
  char foot[40];
  snprintf(foot, sizeof(foot), "今年第 %d 天", t.tm_yday + 1);
  fontDrawTextWrapped(epd, 16, 264, 368, 292, foot, Theme::Fg);
  return epd.display();
}

static bool drawCountdown(EpdSsd2683 &epd) {
  ensureDesk();
  epd.clear(Theme::Bg);
  struct tm t;
  if (!localNow(t)) {
    fontDrawTextWrapped(epd, 16, 80, 368, 240, "时间还没设置，倒数日先没法算。", Theme::Fg);
    return epd.display();
  }
  if (g_desk.ev_n == 0) {
    fontDrawTextWrapped(epd, 16, 80, 368, 240, "还没有倒数日。在网页 /lab 写上名字和日期。", Theme::Fg);
    return epd.display();
  }
  const int today = ymdToJdn(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
  int best = -1;
  int best_days = 0;
  int order[kEvtMax];
  int days_of[kEvtMax];
  int on = 0;
  for (uint8_t i = 0; i < g_desk.ev_n; i++) {
    int y, m, d;
    if (!parseYmd(g_desk.ev[i].date, y, m, d)) continue;
    const int days = ymdToJdn(y, m, d) - today;
    order[on] = i;
    days_of[on] = days;
    on++;
    if (days >= 0 && (best < 0 || days < best_days)) {
      best = i;
      best_days = days;
    }
  }
  for (int a = 0; a < on; a++) {
    for (int b = a + 1; b < on; b++) {
      const int ra = days_of[a] >= 0 ? days_of[a] : 100000 - days_of[a];
      const int rb = days_of[b] >= 0 ? days_of[b] : 100000 - days_of[b];
      if (rb < ra) {
        const int td = days_of[a];
        days_of[a] = days_of[b];
        days_of[b] = td;
        const int ti = order[a];
        order[a] = order[b];
        order[b] = ti;
      }
    }
  }
  if (on == 0) {
    fontDrawTextWrapped(epd, 16, 80, 368, 240, "倒数日的日期没写对。用 2027-02-06 这种格式。", Theme::Fg);
    return epd.display();
  }
  if (best < 0) {
    best = order[0];
    int y, m, d;
    parseYmd(g_desk.ev[best].date, y, m, d);
    best_days = ymdToJdn(y, m, d) - today;
    for (int k = 1; k < on; k++) {
      int yy, mm, dd;
      parseYmd(g_desk.ev[order[k]].date, yy, mm, dd);
      const int days = ymdToJdn(yy, mm, dd) - today;
      if (days > best_days) {
        best = order[k];
        best_days = days;
      }
    }
  }
  fontDrawTextWrapped(epd, 16, 16, 368, 52, g_desk.ev[best].name, Theme::Fg);
  char num[16];
  if (best_days > 0) {
    snprintf(num, sizeof(num), "%d", best_days);
  } else if (best_days == 0) {
    snprintf(num, sizeof(num), "0");
  } else {
    snprintf(num, sizeof(num), "%d", -best_days);
  }
  const int scale = strlen(num) >= 4 ? 2 : (strlen(num) >= 3 ? 3 : 4);
  pxFontDraw(epd, 16, 52, num, PxFace::Seg, best_days == 0 ? Theme::Alert : Theme::Fg, scale);
  const char *unit = best_days > 0 ? "天后" : (best_days == 0 ? "就是今天" : "天前");
  fontDrawTextWrappedDouble(epd, 16 + (int)strlen(num) * 12 * scale + 8, 70, 180, 140, unit, Theme::Fg);

  int ypix = 150;
  int shown = 0;
  for (int k = 0; k < on && shown < 4; k++) {
    const int i = order[k];
    if (i == best) continue;
    int yy, mm, dd;
    if (!parseYmd(g_desk.ev[i].date, yy, mm, dd)) continue;
    const int days = ymdToJdn(yy, mm, dd) - today;
    char line[64];
    if (days > 0) snprintf(line, sizeof(line), "%s  还有 %d 天", g_desk.ev[i].name, days);
    else if (days == 0) snprintf(line, sizeof(line), "%s  就是今天", g_desk.ev[i].name);
    else snprintf(line, sizeof(line), "%s  已过 %d 天", g_desk.ev[i].name, -days);
    ypix = fontDrawTextWrapped(epd, 16, ypix, 368, 290, line, Theme::Fg) + 4;
    shown++;
  }
  return epd.display();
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

static bool drawRead(EpdSsd2683 &epd) {
  ensureDesk();
  epd.clear(Theme::Bg);
  if (!g_desk.book_title[0] || g_desk.book_total == 0) {
    fontDrawTextWrapped(epd, 16, 80, 368, 240, "还没有在读。在网页 /lab 写下书名、读到哪一页、一共多少页。",
                        Theme::Fg);
    return epd.display();
  }
  fontDrawTextWrappedDouble(epd, 16, 28, 368, 120, g_desk.book_title, Theme::Fg);
  if (g_desk.book_author[0]) {
    fontDrawTextWrapped(epd, 16, 108, 368, 140, g_desk.book_author, Theme::Fg);
  }
  uint16_t cur = g_desk.book_cur;
  if (cur > g_desk.book_total) cur = g_desk.book_total;
  const float p = g_desk.book_total ? (float)cur / (float)g_desk.book_total : 0;
  char num[16];
  snprintf(num, sizeof(num), "%d%%", (int)(p * 100 + 0.5f));
  pxFontDraw(epd, 16, 140, num, PxFace::Slab, Theme::Fg, 3);
  drawBar(epd, 16, 210, 368, 22, p);
  char line[40];
  snprintf(line, sizeof(line), "%u / %u", (unsigned)cur, (unsigned)g_desk.book_total);
  fontDrawTextWrapped(epd, 16, 246, 368, 286, line, Theme::Fg);
  return epd.display();
}

static bool drawHabit(EpdSsd2683 &epd) {
  ensureDesk();
  epd.clear(Theme::Bg);
  fontDrawTextWrapped(epd, 16, 12, 280, 40, "本周", Theme::Fg);
  if (g_desk.hab_n == 0) {
    fontDrawTextWrapped(epd, 16, 80, 368, 240, "还没有习惯。在网页 /lab 写名称，并勾选本周打卡。", Theme::Fg);
    return epd.display();
  }
  const char *days[] = {"一", "二", "三", "四", "五", "六", "日"};
  const int x0 = 108;
  const int cell = 36;
  for (int d = 0; d < 7; d++) {
    fontDrawTextWrapped(epd, x0 + d * cell + 8, 44, 28, 68, days[d], Theme::Fg);
  }
  struct tm t;
  int today_col = -1;
  if (localNow(t)) today_col = t.tm_wday == 0 ? 6 : t.tm_wday - 1;
  int y = 72;
  for (uint8_t i = 0; i < g_desk.hab_n; i++) {
    fontDrawTextWrapped(epd, 12, y + 8, 92, y + 36, g_desk.hab[i].name, Theme::Fg);
    for (int d = 0; d < 7; d++) {
      const int x = x0 + d * cell;
      const bool on = (g_desk.hab[i].bits & (1u << d)) != 0;
      if (d == today_col) epd.drawRect(x, y, 30, 30, Theme::Accent);
      else epd.drawRect(x, y, 30, 30, Theme::Fg);
      if (on) epd.fillRect(x + 5, y + 5, 20, 20, d == today_col ? Theme::Alert : Theme::Fg);
    }
    y += 46;
  }
  fontDrawTextWrappedSmall(epd, 16, 268, 368, 292, "在网页 /lab 打卡", Theme::Fg);
  return epd.display();
}

bool labShow(EpdSsd2683 &epd, AppId id, bool timer_advance) {
  bool ok = false;
  switch (id) {
    case AppId::Market:
      ok = drawMarket(epd);
      break;
    case AppId::Today:
      ok = drawToday(epd);
      break;
    case AppId::Countdown:
      ok = drawCountdown(epd);
      break;
    case AppId::Sun:
      ok = drawSun(epd);
      break;
    case AppId::Word:
      ok = drawWord(epd, timer_advance);
      break;
    case AppId::Read:
      ok = drawRead(epd);
      break;
    case AppId::Habit:
      ok = drawHabit(epd);
      break;
    case AppId::Map: {
      ensureDesk();
      const bool force = g_map_force;
      g_map_force = false;
      ok = labRenderMap(epd, g_desk.map_lv, g_desk.map_ad, g_desk.map_name, force);
      break;
    }
    case AppId::Almanac:
      ok = labDrawAlmanac(epd);
      break;
    case AppId::Holiday:
      ok = labDrawHoliday(epd);
      break;
    case AppId::Course: {
      ensureDesk();
      struct tm t;
      LabLesson empty[4] = {};
      const LabLesson *day = empty;
      if (localNow(t)) {
        const int idx = t.tm_wday == 0 ? 6 : t.tm_wday - 1;
        day = g_desk.course[idx];
      }
      ok = labDrawCourse(epd, day);
      break;
    }
    case AppId::Clock:
      ensureDesk();
      ok = labDrawClock(epd, g_desk.clk_name, g_desk.clk_off);
      break;
    case AppId::Memo:
      ensureDesk();
      ok = labDrawMemo(epd, g_desk.memo);
      break;
    case AppId::Plant:
      ensureDesk();
      ok = labDrawPlant(epd, g_desk.plant);
      break;
    default:
      return false;
  }
  if (!timer_advance || id != AppId::Word) {
    // 一词在 drawWord(advance) 里已经改了序号；这里统一记下刷新时间。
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
            "<p class=hint>给墨水屏准备的低频页面。屏上<strong>没有顶栏和底栏</strong>。"
            "上下键切换 App，设置里可以单独关掉。确认不要的，按 <code>app_lab.h</code> 顶部步骤删除。"
            "停在该页且定时开着时，关机后会到点醒一次再睡。说明见文档「实验页」。</p></section>");

  body += F("<section><h2><span class=set-step>1</span>行情</h2>"
            "<p class=hint>东方财富公开行情，设备不存 Key。红涨黑跌。"
            "多个标的时 BOOT 换下一个；只留一个时 BOOT 在分时、日K、周K 之间换。"
            "代码示例：黄金 <code>118.AU9999</code>，白银 <code>118.AG9999</code>，"
            "离岸人民币 <code>133.USDCNH</code>，贵州茅台 <code>1.600519</code>，"
            "平安银行 <code>0.000001</code>。</p>"
            "<form method=POST action=/lab><input type=hidden name=action value=mkt>");
  for (int i = 0; i < kSymMax; i++) {
    body += F("<div class=btn-row><label style=flex:1>名称<br><input name=nm_");
    body += String(i);
    body += F(" value=\"");
    htmlEsc(body, i < g_desk.sym_n ? g_desk.sym[i].name : "");
    body += F("\"></label><label style=flex:1>代码<br><input name=sc_");
    body += String(i);
    body += F(" value=\"");
    htmlEsc(body, i < g_desk.sym_n ? g_desk.sym[i].secid : "");
    body += F("\" placeholder=118.AU9999></label></div>");
  }
  body += F("<label>曲线</label><select name=ch>");
  const char *chs[] = {"分时", "日K", "周K"};
  for (int i = 0; i < 3; i++) {
    body += F("<option value=");
    body += String(i);
    if (g_desk.chart == i) body += F(" selected");
    body += F(">");
    body += chs[i];
    body += F("</option>");
  }
  body += F("</select>");
  appendRefreshSelect(body, "rf", 0);
  body += F("<div class=btn-row><button type=submit>保存行情</button></div></form></section>");

  body += F("<section><h2><span class=set-step>2</span>今日</h2>"
            "<p class=hint>大日期、农历、节气、今年 / 本月 / 本周进度。不联网。节气表覆盖 2026–2033。</p>"
            "<form method=POST action=/lab><input type=hidden name=action value=today>");
  appendRefreshSelect(body, "rf", 1);
  body += F("<div class=btn-row><button type=submit>保存今日</button></div></form></section>");

  body += F("<section><h2><span class=set-step>3</span>倒数</h2>"
            "<p class=hint>最近的一个未来日期会放大。日期用 2027-02-06 这种格式。</p>"
            "<form method=POST action=/lab><input type=hidden name=action value=evt>");
  for (int i = 0; i < kEvtMax; i++) {
    body += F("<div class=btn-row><label style=flex:1>名字<br><input name=en_");
    body += String(i);
    body += F(" value=\"");
    htmlEsc(body, i < g_desk.ev_n ? g_desk.ev[i].name : "");
    body += F("\"></label><label style=flex:1>日期<br><input name=ed_");
    body += String(i);
    body += F(" value=\"");
    htmlEsc(body, i < g_desk.ev_n ? g_desk.ev[i].date : "");
    body += F("\" placeholder=2027-02-06></label></div>");
  }
  appendRefreshSelect(body, "rf", 2);
  body += F("<div class=btn-row><button type=submit>保存倒数</button></div></form></section>");

  body += F("<section><h2><span class=set-step>4</span>日月</h2>"
            "<p class=hint>按经纬度算日出日落，并画月相。默认北京。</p>"
            "<form method=POST action=/lab><input type=hidden name=action value=sun>"
            "<label>地点</label><input name=city value=\"");
  htmlEsc(body, g_desk.city);
  body += F("\"><div class=btn-row><label>纬度<br><input name=lat type=number step=0.01 value=");
  body += String(g_desk.lat100 / 100.0, 2);
  body += F("></label><label>经度<br><input name=lon type=number step=0.01 value=");
  body += String(g_desk.lon100 / 100.0, 2);
  body += F("></label></div>");
  appendRefreshSelect(body, "rf", 3);
  body += F("<div class=btn-row><button type=submit>保存日月</button></div></form></section>");

  body += F("<section><h2><span class=set-step>5</span>一词</h2>"
            "<p class=hint>内置成语。BOOT 或定时翻下一条。不联网。</p>"
            "<form method=POST action=/lab><input type=hidden name=action value=word>");
  appendRefreshSelect(body, "rf", 4);
  body += F("<div class=btn-row><button type=submit>保存一词</button></div></form></section>");

  body += F("<section><h2><span class=set-step>6</span>在读</h2>"
            "<p class=hint>一本书的进度条。页数在网页里改，屏幕只展示。</p>"
            "<form method=POST action=/lab><input type=hidden name=action value=read>"
            "<label>书名</label><input name=title value=\"");
  htmlEsc(body, g_desk.book_title);
  body += F("\"><label>作者</label><input name=author value=\"");
  htmlEsc(body, g_desk.book_author);
  body += F("\"><div class=btn-row><label>读到<br><input name=cur type=number min=0 max=65535 value=");
  body += String(g_desk.book_cur);
  body += F("></label><label>总页数<br><input name=total type=number min=0 max=65535 value=");
  body += String(g_desk.book_total);
  body += F("></label></div>");
  appendRefreshSelect(body, "rf", 5);
  body += F("<div class=btn-row><button type=submit>保存在读</button></div></form></section>");

  body += F("<section><h2><span class=set-step>7</span>习惯</h2>"
            "<p class=hint>最多四项。勾选的是本周（周一起）。新的一周格子会清空。屏幕不改勾选。</p>"
            "<form method=POST action=/lab><input type=hidden name=action value=hab>");
  const char *dlab[] = {"一", "二", "三", "四", "五", "六", "日"};
  for (int i = 0; i < kHabMax; i++) {
    body += F("<label>习惯 ");
    body += String(i + 1);
    body += F("</label><input name=hn_");
    body += String(i);
    body += F(" value=\"");
    htmlEsc(body, i < g_desk.hab_n ? g_desk.hab[i].name : "");
    body += F("\"><div class=btn-row>");
    for (int d = 0; d < 7; d++) {
      body += F("<label class=check-row><input type=checkbox name=hb_");
      body += String(i);
      body += F("_");
      body += String(d);
      body += F(" value=1");
      if (i < g_desk.hab_n && (g_desk.hab[i].bits & (1u << d))) body += F(" checked");
      body += F("><span>");
      body += dlab[d];
      body += F("</span></label>");
    }
    body += F("</div>");
  }
  appendRefreshSelect(body, "rf", 6);
  body += F("<div class=btn-row><button type=submit>保存习惯</button></div></form></section>");

  static const struct {
    const char *ad;
    const char *name;
  } kProv[] = {
      {"100000", "中国（全国）"}, {"110000", "北京"}, {"120000", "天津"}, {"130000", "河北"},
      {"140000", "山西"},         {"150000", "内蒙古"}, {"210000", "辽宁"}, {"220000", "吉林"},
      {"230000", "黑龙江"},       {"310000", "上海"}, {"320000", "江苏"}, {"330000", "浙江"},
      {"340000", "安徽"},         {"350000", "福建"}, {"360000", "江西"}, {"370000", "山东"},
      {"410000", "河南"},         {"420000", "湖北"}, {"430000", "湖南"}, {"440000", "广东"},
      {"450000", "广西"},         {"460000", "海南"}, {"500000", "重庆"}, {"510000", "四川"},
      {"520000", "贵州"},         {"530000", "云南"}, {"540000", "西藏"}, {"610000", "陕西"},
      {"620000", "甘肃"},         {"630000", "青海"}, {"640000", "宁夏"}, {"650000", "新疆"},
      {"710000", "台湾"},         {"810000", "香港"}, {"820000", "澳门"},
  };
  body += F("<section><h2><span class=set-step>8</span>地图</h2>"
            "<p class=hint>国界用设备里已抽稀的省级轮廓，含南海附图。"
            "省、市、县从高德行政区公开边界（DataV）下载，缓存到本机，不会每次刷新都重下。"
            "直辖市没有单独的市代码，选省代码再选「市」就能看到各区。"
            "自定义六位代码会盖过上面的名单。BOOT 强制重新下载。</p>"
            "<form method=POST action=/lab><input type=hidden name=action value=map>"
            "<label>范围</label><select name=preset>");
  bool preset_hit = false;
  for (const auto &p : kProv) {
    body += F("<option value=");
    body += p.ad;
    if (strcmp(g_desk.map_ad, p.ad) == 0) {
      body += F(" selected");
      preset_hit = true;
    }
    body += F(">");
    body += p.name;
    body += F("</option>");
  }
  if (!preset_hit) {
    body += F("<option value=");
    body += g_desk.map_ad;
    body += F(" selected>当前 ");
    htmlEsc(body, g_desk.map_ad);
    body += F("</option>");
  }
  body += F("</select><label>或填写行政区代码</label><input name=ad value=\"");
  if (!preset_hit) htmlEsc(body, g_desk.map_ad);
  body += F("\" placeholder=310101 maxlength=6><label>标题</label><input name=title value=\"");
  htmlEsc(body, g_desk.map_name);
  body += F("\"><label>层级</label><select name=lv>");
  const char *lvs[] = {"国", "省", "市", "县"};
  for (int i = 0; i < 4; i++) {
    body += F("<option value=");
    body += String(i);
    if (g_desk.map_lv == i) body += F(" selected");
    body += F(">");
    body += lvs[i];
    body += F("</option>");
  }
  body += F("</select>");
  appendRefreshSelect(body, "rf", 7);
  body += F("<div class=btn-row><button type=submit>保存地图</button></div></form></section>");

  body += F("<section><h2><span class=set-step>9</span>黄历</h2>"
            "<p class=hint>干支年月日、生肖、建除。宜忌只按建除十二神，不是完整黄历。"
            "岁和月从立春起算，节气表覆盖 2026–2033，之外用近似节气。不联网。</p>"
            "<form method=POST action=/lab><input type=hidden name=action value=alm>");
  appendRefreshSelect(body, "rf", 8);
  body += F("<div class=btn-row><button type=submit>保存黄历</button></div></form></section>");

  body += F("<section><h2><span class=set-step>10</span>假日</h2>"
            "<p class=hint>2026 年放假按国务院安排倒数到假期开始；人在假里就显示还剩几天。"
            "表外的年份只倒数节日当天：元旦、春节、清明、劳动节、端午、中秋、国庆。不联网。</p>"
            "<form method=POST action=/lab><input type=hidden name=action value=hol>");
  appendRefreshSelect(body, "rf", 9);
  body += F("<div class=btn-row><button type=submit>保存假日</button></div></form></section>");

  body += F("<section><h2><span class=set-step>11</span>课表</h2>"
            "<p class=hint>一周七天，每天最多四节。一行一节，时间在前，例如 <code>08:00 语文</code>。"
            "屏幕只显示今天，下一节铺黄底。</p>"
            "<form method=POST action=/lab><input type=hidden name=action value=course>");
  const char *wdays[] = {"周一", "周二", "周三", "周四", "周五", "周六", "周日"};
  for (int day = 0; day < 7; day++) {
    body += F("<label>");
    body += wdays[day];
    body += F("</label><textarea name=c");
    body += String(day);
    body += F(" rows=4>");
    for (int i = 0; i < 4; i++) {
      if (!g_desk.course[day][i].n[0]) continue;
      if (g_desk.course[day][i].t[0]) {
        htmlEsc(body, g_desk.course[day][i].t);
        body += ' ';
      }
      htmlEsc(body, g_desk.course[day][i].n);
      body += '\n';
    }
    body += F("</textarea>");
  }
  appendRefreshSelect(body, "rf", 10);
  body += F("<div class=btn-row><button type=submit>保存课表</button></div></form></section>");

  body += F("<section><h2><span class=set-step>12</span>时钟</h2>"
            "<p class=hint>大字只到分钟。第二时区按相对 UTC 的分钟，不随夏令时改。"
            "本机时间仍用设置里的时区。</p>"
            "<form method=POST action=/lab><input type=hidden name=action value=clk>"
            "<label>第二时区</label><select name=zone>");
  static const struct {
    const char *name;
    int off;
  } kZone[] = {
      {"", 0},     {"伦敦", 0},   {"巴黎", 60},  {"东京", 540},
      {"纽约", -300}, {"洛杉矶", -480}, {"悉尼", 600},
  };
  for (const auto &z : kZone) {
    body += F("<option value=\"");
    body += z.name;
    body += F("\"");
    if ((z.name[0] == '\0' && !g_desk.clk_name[0]) ||
        (z.name[0] && strcmp(g_desk.clk_name, z.name) == 0 && g_desk.clk_off == z.off)) {
      body += F(" selected");
    }
    body += F(">");
    body += z.name[0] ? z.name : "关闭";
    body += F("</option>");
  }
  bool clk_custom = g_desk.clk_name[0] != '\0';
  for (const auto &z : kZone) {
    if (z.name[0] && strcmp(g_desk.clk_name, z.name) == 0 && g_desk.clk_off == z.off) clk_custom = false;
  }
  body += F("</select><label class=check-row><input type=checkbox name=zcustom value=1");
  if (clk_custom) body += F(" checked");
  body += F("><span>改用下面手写的</span></label><div class=btn-row>"
            "<label style=flex:1>名字<br><input name=zname value=\"");
  htmlEsc(body, g_desk.clk_name);
  body += F("\"></label><label style=flex:1>相对 UTC 的分钟<br><input name=zoff type=number value=");
  body += String(g_desk.clk_off);
  body += F("></label></div>");
  appendRefreshSelect(body, "rf", 11);
  body += F("<div class=btn-row><button type=submit>保存时钟</button></div></form></section>");

  body += F("<section><h2><span class=set-step>13</span>便签</h2>"
            "<p class=hint>一句短的会放大。适合放一句当天要记住的话。</p>"
            "<form method=POST action=/lab><input type=hidden name=action value=memo>"
            "<textarea name=memo rows=4>");
  htmlEsc(body, g_desk.memo);
  body += F("</textarea>");
  appendRefreshSelect(body, "rf", 12);
  body += F("<div class=btn-row><button type=submit>保存便签</button></div></form></section>");

  body += F("<section><h2><span class=set-step>14</span>浇水</h2>"
            "<p class=hint>最多四盆。到期或过期用红色。勾「今天浇了」才会把上次日期改成今天，BOOT 不会代浇。</p>"
            "<form method=POST action=/lab><input type=hidden name=action value=plant>");
  for (int i = 0; i < 4; i++) {
    body += F("<div class=btn-row><label style=flex:1>名字<br><input name=pn_");
    body += String(i);
    body += F(" value=\"");
    htmlEsc(body, g_desk.plant[i].n);
    body += F("\"></label><label>间隔天数<br><input name=pd_");
    body += String(i);
    body += F(" type=number min=1 max=90 value=");
    body += String(g_desk.plant[i].days ? g_desk.plant[i].days : 7);
    body += F("></label></div><input type=hidden name=pl_");
    body += String(i);
    body += F(" value=\"");
    htmlEsc(body, g_desk.plant[i].last);
    body += F("\"><label class=check-row><input type=checkbox name=pw_");
    body += String(i);
    body += F(" value=1><span>今天浇了</span></label>");
  }
  appendRefreshSelect(body, "rf", 13);
  body += F("<div class=btn-row><button type=submit>保存浇水</button></div></form></section>");
}

bool labWebPost(WebServer &server, const char *&ok_code) {
  ok_code = "lab";
  ensureDesk();
  const String action = server.arg("action");
  auto rf = [&](int slot) {
    if (!server.hasArg("rf")) return;
    setRefreshFromSec(slot, (uint32_t)server.arg("rf").toInt());
  };
  if (action == "mkt") {
    g_desk.sym_n = 0;
    for (int i = 0; i < kSymMax; i++) {
      String name = server.arg(String("nm_") + i);
      String sec = server.arg(String("sc_") + i);
      name.trim();
      sec.trim();
      if (!secidOk(sec.c_str())) continue;
      LabSym &s = g_desk.sym[g_desk.sym_n];
      copyUtf8(s.name, sizeof(s.name), name.length() ? name.c_str() : sec.c_str());
      copyUtf8(s.secid, sizeof(s.secid), sec.c_str());
      g_desk.sym_n++;
    }
    int ch = server.arg("ch").toInt();
    if (ch < 0 || ch > 2) ch = 0;
    g_desk.chart = (uint8_t)ch;
    if (g_desk.sym_i >= g_desk.sym_n) g_desk.sym_i = 0;
    rf(0);
  } else if (action == "today") {
    rf(1);
  } else if (action == "evt") {
    g_desk.ev_n = 0;
    for (int i = 0; i < kEvtMax; i++) {
      String name = server.arg(String("en_") + i);
      String date = server.arg(String("ed_") + i);
      name.trim();
      date.trim();
      int y, m, d;
      if (!name.length() || !parseYmd(date.c_str(), y, m, d)) continue;
      copyUtf8(g_desk.ev[g_desk.ev_n].name, sizeof(g_desk.ev[0].name), name.c_str());
      snprintf(g_desk.ev[g_desk.ev_n].date, sizeof(g_desk.ev[0].date), "%04d-%02d-%02d", y, m, d);
      g_desk.ev_n++;
    }
    rf(2);
  } else if (action == "sun") {
    String city = server.arg("city");
    city.trim();
    copyUtf8(g_desk.city, sizeof(g_desk.city), city.c_str());
    float lat = server.arg("lat").toFloat();
    float lon = server.arg("lon").toFloat();
    if (lat < -90 || lat > 90) lat = 39.9f;
    if (lon < -180 || lon > 180) lon = 116.4f;
    g_desk.lat100 = (int16_t)lroundf(lat * 100.f);
    g_desk.lon100 = (int16_t)lroundf(lon * 100.f);
    rf(3);
  } else if (action == "word") {
    rf(4);
  } else if (action == "read") {
    String title = server.arg("title");
    String author = server.arg("author");
    title.trim();
    author.trim();
    copyUtf8(g_desk.book_title, sizeof(g_desk.book_title), title.c_str());
    copyUtf8(g_desk.book_author, sizeof(g_desk.book_author), author.c_str());
    int cur = server.arg("cur").toInt();
    int total = server.arg("total").toInt();
    if (cur < 0) cur = 0;
    if (total < 0) total = 0;
    if (cur > 65535) cur = 65535;
    if (total > 65535) total = 65535;
    g_desk.book_cur = (uint16_t)cur;
    g_desk.book_total = (uint16_t)total;
    rf(5);
  } else if (action == "hab") {
    g_desk.hab_n = 0;
    for (int i = 0; i < kHabMax; i++) {
      String name = server.arg(String("hn_") + i);
      name.trim();
      if (!name.length()) continue;
      LabHab &h = g_desk.hab[g_desk.hab_n];
      copyUtf8(h.name, sizeof(h.name), name.c_str());
      h.bits = 0;
      for (int d = 0; d < 7; d++) {
        const String key = String("hb_") + i + "_" + d;
        if (server.hasArg(key)) h.bits |= (uint8_t)(1u << d);
      }
      g_desk.hab_n++;
    }
    rf(6);
    rollHabitWeek();
  } else if (action == "map") {
    String custom = server.arg("ad");
    custom.trim();
    String preset = server.arg("preset");
    preset.trim();
    const char *ad = custom.length() == 6 ? custom.c_str() : preset.c_str();
    bool digits = true;
    for (int i = 0; i < 6; i++) {
      if (ad[i] < '0' || ad[i] > '9') digits = false;
    }
    if (!digits || ad[6] != '\0') {
      memcpy(g_desk.map_ad, "100000", 7);
      g_desk.map_lv = 0;
    } else {
      memcpy(g_desk.map_ad, ad, 7);
      int lv = server.arg("lv").toInt();
      if (lv < 0 || lv > 3) lv = 0;
      if (strcmp(g_desk.map_ad, "100000") == 0) lv = 0;
      g_desk.map_lv = (uint8_t)lv;
    }
    String title = server.arg("title");
    title.trim();
    copyUtf8(g_desk.map_name, sizeof(g_desk.map_name), title.length() ? title.c_str() : "地图");
    g_map_force = true;
    rf(7);
  } else if (action == "alm") {
    rf(8);
  } else if (action == "hol") {
    rf(9);
  } else if (action == "course") {
    memset(g_desk.course, 0, sizeof(g_desk.course));
    for (int day = 0; day < 7; day++) {
      String raw = server.arg(String("c") + day);
      raw.replace('\r', '\n');
      int slot = 0;
      int start = 0;
      while (slot < 4 && start <= raw.length()) {
        int nl = raw.indexOf('\n', start);
        String line = nl < 0 ? raw.substring(start) : raw.substring(start, nl);
        line.trim();
        if (line.length()) {
          int sp = line.indexOf(' ');
          if (sp < 0) sp = line.indexOf('\t');
          String ts = sp < 0 ? String("") : line.substring(0, sp);
          String name = sp < 0 ? line : line.substring(sp + 1);
          ts.trim();
          name.trim();
          int hh = 0, mm = 0;
          if (name.length() && sscanf(ts.c_str(), "%d:%d", &hh, &mm) == 2 && hh >= 0 && hh <= 23 &&
              mm >= 0 && mm <= 59) {
            snprintf(g_desk.course[day][slot].t, sizeof(g_desk.course[0][0].t), "%02d:%02d", hh, mm);
            copyUtf8(g_desk.course[day][slot].n, sizeof(g_desk.course[0][0].n), name.c_str());
            slot++;
          }
        }
        if (nl < 0) break;
        start = nl + 1;
      }
    }
    rf(10);
  } else if (action == "clk") {
    if (server.hasArg("zcustom")) {
      String name = server.arg("zname");
      name.trim();
      int off = server.arg("zoff").toInt();
      if (off < -14 * 60) off = -14 * 60;
      if (off > 14 * 60) off = 14 * 60;
      copyUtf8(g_desk.clk_name, sizeof(g_desk.clk_name), name.c_str());
      g_desk.clk_off = name.length() ? (int16_t)off : 0;
    } else {
      String zone = server.arg("zone");
      zone.trim();
      static const struct {
        const char *name;
        int off;
      } kZone[] = {
          {"伦敦", 0}, {"巴黎", 60}, {"东京", 540}, {"纽约", -300}, {"洛杉矶", -480}, {"悉尼", 600},
      };
      g_desk.clk_name[0] = '\0';
      g_desk.clk_off = 0;
      for (const auto &z : kZone) {
        if (zone == z.name) {
          copyUtf8(g_desk.clk_name, sizeof(g_desk.clk_name), z.name);
          g_desk.clk_off = (int16_t)z.off;
          break;
        }
      }
    }
    rf(11);
  } else if (action == "memo") {
    String memo = server.arg("memo");
    memo.trim();
    copyUtf8(g_desk.memo, sizeof(g_desk.memo), memo.c_str());
    rf(12);
  } else if (action == "plant") {
    struct tm nowt;
    const bool has_now = localNow(nowt);
    char today[32] = "";
    if (has_now) {
      snprintf(today, sizeof(today), "%04d-%02d-%02d", nowt.tm_year + 1900, nowt.tm_mon + 1, nowt.tm_mday);
    }
    int n = 0;
    LabPlant next[4] = {};
    for (int i = 0; i < 4; i++) {
      String name = server.arg(String("pn_") + i);
      name.trim();
      if (!name.length()) continue;
      copyUtf8(next[n].n, sizeof(next[n].n), name.c_str());
      int days = server.arg(String("pd_") + i).toInt();
      if (days < 1) days = 7;
      if (days > 90) days = 90;
      next[n].days = (uint8_t)days;
      if (server.hasArg(String("pw_") + i) && today[0]) {
        memcpy(next[n].last, today, 11);
      } else {
        copyUtf8(next[n].last, sizeof(next[n].last), server.arg(String("pl_") + i).c_str());
      }
      n++;
    }
    memcpy(g_desk.plant, next, sizeof(next));
    rf(13);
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
