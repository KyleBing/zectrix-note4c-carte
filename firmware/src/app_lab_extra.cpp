#include "app_lab_extra.h"

#include "app_font.h"
#include "app_lab.h"
#include "app_lunar.h"
#include "app_theme.h"
#include "pixel_fonts.h"

#include <cstdio>
#include <cstring>
#include <ctime>

static const char *kStem[] = {"甲", "乙", "丙", "丁", "戊", "己", "庚", "辛", "壬", "癸"};
static const char *kBranch[] = {"子", "丑", "寅", "卯", "辰", "巳", "午", "未", "申", "酉", "戌", "亥"};
static const char *kZodiac[] = {"鼠", "牛", "虎", "兔", "龙", "蛇", "马", "羊", "猴", "鸡", "狗", "猪"};
static const char *kJianchu[] = {"建", "除", "满", "平", "定", "执", "破", "危", "成", "收", "开", "闭"};
static const char *kYi[] = {"出行 上任", "扫除 疗病", "祈福 嫁娶", "修缮 涂饰", "造屋 嫁娶", "捕捉",
                            "求医",     "安床",     "开市 入学", "纳财 收藏", "开业 出行", "筑堤"};
static const char *kJi[] = {"动土", "求官", "服药", "祈福", "诉讼", "开市", "嫁娶", "登高", "诉讼", "开仓", "安葬", "开市"};

static const int kJieApprox[12][2] = {
    {1, 6}, {2, 4}, {3, 6}, {4, 5}, {5, 6}, {6, 6}, {7, 7}, {8, 8}, {9, 8}, {10, 8}, {11, 7}, {12, 7},
};
static const int kJieIndex[12] = {0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22};

static int ymdToJdn(int y, int m, int d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int)doe - 719468;
}

static bool localNow(struct tm &out) {
  const time_t now = time(nullptr);
  if (now < 1700000000) return false;
  return localtime_r(&now, &out) != nullptr;
}

static void addDays(int &y, int &m, int &d, int n) {
  const time_t base = (time_t)(ymdToJdn(y, m, d) - ymdToJdn(1970, 1, 1)) * 86400 + 12 * 3600;
  const time_t t = base + (time_t)n * 86400;
  struct tm out;
  if (!gmtime_r(&t, &out)) return;
  y = out.tm_year + 1900;
  m = out.tm_mon + 1;
  d = out.tm_mday;
}

static bool jieOn(int year, int slot, int &month, int &day, bool &approx) {
  const int index = kJieIndex[slot];
  if (labTermMd(year, index, month, day)) {
    approx = false;
    return true;
  }
  month = kJieApprox[slot][0];
  day = kJieApprox[slot][1];
  approx = true;
  return true;
}

static void currentJie(int y, int m, int d, int &jie_index, int &pillar_year, bool &approx) {
  approx = false;
  const int today = ymdToJdn(y, m, d);
  int best_slot = -1;
  int best_j = -1;
  for (int slot = 0; slot < 12; slot++) {
    int jm, jd;
    bool ap = false;
    if (!jieOn(y, slot, jm, jd, ap)) continue;
    if (ap) approx = true;
    if (ymdToJdn(y, jm, jd) <= today) {
      best_slot = slot;
      best_j = ymdToJdn(y, jm, jd);
    }
  }
  if (best_slot < 0) {
    jie_index = 22;
    pillar_year = y - 1;
    return;
  }
  jie_index = kJieIndex[best_slot];
  int lm, ld;
  bool ap = false;
  jieOn(y, 1, lm, ld, ap);
  pillar_year = ymdToJdn(y, m, d) < ymdToJdn(y, lm, ld) ? y - 1 : y;
  (void)best_j;
}

static int posMod(int v, int m) {
  int r = v % m;
  if (r < 0) r += m;
  return r;
}

static bool drawAlmanac(EpdSsd2683 &epd) {
  epd.clear(Theme::Bg);
  struct tm t;
  if (!localNow(t)) {
    fontDrawTextWrapped(epd, 16, 80, 368, 240, "时间还没设置，黄历先空着。", Theme::Fg);
    return epd.display();
  }
  const int y = t.tm_year + 1900;
  const int m = t.tm_mon + 1;
  const int d = t.tm_mday;
  int jie = 0, syear = y;
  bool approx = false;
  currentJie(y, m, d, jie, syear, approx);

  const int ystem = posMod(syear - 4, 10);
  const int ybranch = posMod(syear - 4, 12);
  const int mbranch = posMod(jie / 2 + 1, 12);
  const int mstem = posMod(ystem * 2 + mbranch, 10);
  const int jdn = ymdToJdn(y, m, d) + 2440588;
  const int day60 = posMod(jdn - 2451545 + 54, 60);
  const int dstem = day60 % 10;
  const int dbranch = day60 % 12;
  const int jian = posMod(dbranch - mbranch, 12);

  static const char *kWk[] = {"日", "一", "二", "三", "四", "五", "六"};
  char title[48];
  snprintf(title, sizeof(title), "%d-%02d-%02d  星期%s", y, m, d, kWk[t.tm_wday]);
  fontDrawTextWrapped(epd, 16, 12, 280, 40, title, Theme::Fg);
  fontDrawTextWrapped(epd, 300, 12, 84, 40, "建除", Theme::Fg);

  char big[32];
  snprintf(big, sizeof(big), "%s%s日", kStem[dstem], kBranch[dbranch]);
  fontDrawTextWrappedDouble(epd, 16, 48, 368, 100, big, Theme::Fg);

  char line[64];
  snprintf(line, sizeof(line), "%s%s年  %s  %s%s月", kStem[ystem], kBranch[ybranch], kZodiac[ybranch],
           kStem[mstem], kBranch[mbranch]);
  fontDrawTextWrapped(epd, 16, 112, 368, 148, line, Theme::Fg);

  char jc[16];
  snprintf(jc, sizeof(jc), "%s日", kJianchu[jian]);
  fontDrawTextWrappedDouble(epd, 16, 156, 120, 210, jc, Theme::Alert);
  snprintf(line, sizeof(line), "宜  %s", kYi[jian]);
  fontDrawTextWrapped(epd, 140, 160, 244, 200, line, Theme::Fg);
  snprintf(line, sizeof(line), "忌  %s", kJi[jian]);
  fontDrawTextWrapped(epd, 140, 192, 244, 230, line, Theme::Fg);

  fontDrawTextWrappedSmall(epd, 16, 250, 368, 290,
                           approx ? "节气表外的年份，月柱按近似节气。宜忌只按建除，不是完整黄历。"
                                   : "宜忌只按建除十二神，不是完整黄历。岁从立春起算。",
                           Theme::Fg);
  return epd.display();
}

bool labDrawAlmanac(EpdSsd2683 &epd) { return drawAlmanac(epd); }

struct Span {
  int sm, sd, em, ed;
  const char *name;
};

static const Span kVac2026[] = {
    {1, 1, 1, 3, "元旦"}, {2, 15, 2, 23, "春节"}, {4, 4, 4, 6, "清明"}, {5, 1, 5, 5, "劳动节"},
    {6, 19, 6, 21, "端午"}, {9, 25, 9, 27, "中秋"}, {10, 1, 10, 7, "国庆"},
};

static bool inSpan(int y, int m, int d, const Span &s) {
  if (y != 2026) return false;
  const int a = m * 100 + d;
  return a >= s.sm * 100 + s.sd && a <= s.em * 100 + s.ed;
}

static bool coveredByVac(int y, int m, int d) {
  for (const Span &s : kVac2026) {
    if (inSpan(y, m, d, s)) return true;
  }
  return false;
}

static bool isFestival(int y, int m, int d, const char *&name) {
  name = nullptr;
  if (m == 1 && d == 1) {
    name = "元旦";
    return true;
  }
  if (m == 5 && d == 1) {
    name = "劳动节";
    return true;
  }
  if (m == 10 && d == 1) {
    name = "国庆";
    return true;
  }
  int tm, td;
  if (labTermMd(y, 6, tm, td) && tm == m && td == d) {
    name = "清明";
    return true;
  }
  if (!labTermMd(y, 6, tm, td) && m == 4 && d == 5) {
    name = "清明";
    return true;
  }
  LunarDate lun;
  if (lunarFromSolar(y, m, d, lun) && lun.ok && !lun.leap) {
    if (lun.month == 1 && lun.day == 1) {
      name = "春节";
      return true;
    }
    if (lun.month == 5 && lun.day == 5) {
      name = "端午";
      return true;
    }
    if (lun.month == 8 && lun.day == 15) {
      name = "中秋";
      return true;
    }
  }
  return false;
}

static bool drawHoliday(EpdSsd2683 &epd) {
  epd.clear(Theme::Bg);
  struct tm t;
  if (!localNow(t)) {
    fontDrawTextWrapped(epd, 16, 80, 368, 240, "时间还没设置，假日先空着。", Theme::Fg);
    return epd.display();
  }
  int y = t.tm_year + 1900;
  int m = t.tm_mon + 1;
  int d = t.tm_mday;
  const int today = ymdToJdn(y, m, d);

  for (const Span &s : kVac2026) {
    if (!inSpan(y, m, d, s)) continue;
    const int left = ymdToJdn(2026, s.em, s.ed) - today;
    fontDrawTextWrapped(epd, 16, 16, 368, 52, "假期中", Theme::Fg);
    char who[32];
    snprintf(who, sizeof(who), "%s", s.name);
    fontDrawTextWrappedDouble(epd, 16, 56, 368, 110, who, Theme::Alert);
    char num[16];
    snprintf(num, sizeof(num), "%d", left);
    pxFontDraw(epd, 16, 130, num, PxFace::Seg, Theme::Fg, left >= 10 ? 3 : 4);
    fontDrawTextWrappedDouble(epd, 160, 150, 200, 210, left == 0 ? "今天最后一天" : "天后收假", Theme::Fg);
    char when[40];
    snprintf(when, sizeof(when), "2026-%02d-%02d 至 %02d-%02d", s.sm, s.sd, s.em, s.ed);
    fontDrawTextWrapped(epd, 16, 240, 368, 280, when, Theme::Fg);
    return epd.display();
  }

  int best = 10000;
  char best_name[24] = "";
  int by = 0, bm = 0, bd = 0;
  bool best_vac = false;
  for (const Span &s : kVac2026) {
    const int start = ymdToJdn(2026, s.sm, s.sd);
    const int days = start - today;
    if (days <= 0 || days >= best) continue;
    best = days;
    snprintf(best_name, sizeof(best_name), "%s放假", s.name);
    by = 2026;
    bm = s.sm;
    bd = s.sd;
    best_vac = true;
  }
  for (int i = 1; i < 380 && i < best; i++) {
    int yy = y, mm = m, dd = d;
    addDays(yy, mm, dd, i);
    const char *name = nullptr;
    if (!isFestival(yy, mm, dd, name)) continue;
    if (coveredByVac(yy, mm, dd)) continue;
    best = i;
    snprintf(best_name, sizeof(best_name), "%s", name);
    by = yy;
    bm = mm;
    bd = dd;
    best_vac = false;
    break;
  }
  (void)best_vac;
  if (best >= 10000) {
    fontDrawTextWrapped(epd, 16, 80, 368, 240, "近一年里没有算出下一个节日。", Theme::Fg);
    return epd.display();
  }
  fontDrawTextWrappedDouble(epd, 16, 20, 368, 80, best_name, Theme::Fg);
  char num[16];
  snprintf(num, sizeof(num), "%d", best);
  const int scale = best >= 100 ? 3 : 4;
  pxFontDraw(epd, 16, 96, num, PxFace::Seg, Theme::Alert, scale);
  fontDrawTextWrappedDouble(epd, 16 + (int)strlen(num) * 12 * scale, 130, 180, 190, "天后", Theme::Fg);
  char when[40];
  snprintf(when, sizeof(when), "%d-%02d-%02d", by, bm, bd);
  fontDrawTextWrapped(epd, 16, 230, 368, 280, when, Theme::Fg);
  fontDrawTextWrappedSmall(epd, 160, 250, 220, 290, "2026 放假按国务院安排，其后只计节日当天。", Theme::Fg);
  return epd.display();
}

bool labDrawHoliday(EpdSsd2683 &epd) { return drawHoliday(epd); }

static int segWidth(const char *s, int scale) {
  int w = 0;
  for (const char *p = s; *p; ++p) {
    if (*p == ':') w += 4 * scale;
    else if (*p == ' ') w += 5 * scale;
    else w += 11 * scale;
  }
  return w;
}

bool labDrawClock(EpdSsd2683 &epd, const char *zone, int16_t off_min) {
  epd.clear(Theme::Bg);
  struct tm t;
  if (!localNow(t)) {
    fontDrawTextWrapped(epd, 16, 80, 368, 240, "时间还没设置。联网校时，或在网页里写 RTC。", Theme::Fg);
    return epd.display();
  }
  char hm[8];
  snprintf(hm, sizeof(hm), "%02d:%02d", t.tm_hour, t.tm_min);
  const int scale = 4;
  const int x = (400 - segWidth(hm, scale)) / 2;
  pxFontDraw(epd, x < 8 ? 8 : x, 70, hm, PxFace::Seg, Theme::Fg, scale);
  const char *wk[] = {"日", "一", "二", "三", "四", "五", "六"};
  char date[48];
  snprintf(date, sizeof(date), "%d-%02d-%02d  星期%s", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, wk[t.tm_wday]);
  fontDrawTextWrapped(epd, 16, 160, 368, 196, date, Theme::Fg);

  if (zone && zone[0]) {
    const time_t now = time(nullptr);
    const time_t z = now + (time_t)off_min * 60;
    struct tm zt;
    if (gmtime_r(&z, &zt)) {
      fontDrawTextWrapped(epd, 16, 210, 160, 246, zone, Theme::Fg);
      char hm2[8];
      snprintf(hm2, sizeof(hm2), "%02d:%02d", zt.tm_hour, zt.tm_min);
      pxFontDraw(epd, 180, 206, hm2, PxFace::Seg, Theme::Fg, 2);
    }
  } else {
    fontDrawTextWrappedSmall(epd, 16, 250, 368, 290, "第二时区在 /lab 里选。这里只显示到分钟。", Theme::Fg);
  }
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

bool labDrawMemo(EpdSsd2683 &epd, const char *text) {
  epd.clear(Theme::Bg);
  if (!text || !text[0]) {
    fontDrawTextWrapped(epd, 16, 80, 368, 240, "便签是空的。在网页 /lab 写一句想留在桌上的话。", Theme::Fg);
    return epd.display();
  }
  const int n = utf8Chars(text);
  if (n <= 16 && !strchr(text, '\n')) {
    fontDrawTextWrappedDouble(epd, 20, 80, 360, 220, text, Theme::Fg);
  } else {
    fontDrawTextWrapped(epd, 20, 24, 360, 280, text, Theme::Fg, EPD_WHITE, -1, false, EPD_BLACK, 6);
  }
  return epd.display();
}

static int hhmm(const char *s) {
  int h = 0, m = 0;
  if (!s || sscanf(s, "%d:%d", &h, &m) != 2) return -1;
  if (h < 0 || h > 23 || m < 0 || m > 59) return -1;
  return h * 60 + m;
}

bool labDrawCourse(EpdSsd2683 &epd, const LabLesson lessons[4]) {
  epd.clear(Theme::Bg);
  struct tm t;
  if (!localNow(t)) {
    fontDrawTextWrapped(epd, 16, 80, 368, 240, "时间还没设置，课表不知道今天是哪一天。", Theme::Fg);
    return epd.display();
  }
  const char *wk[] = {"日", "一", "二", "三", "四", "五", "六"};
  char title[24];
  snprintf(title, sizeof(title), "星期%s", wk[t.tm_wday]);
  fontDrawTextWrappedDouble(epd, 16, 12, 240, 56, title, Theme::Fg);

  int n = 0;
  int order[4] = {0, 1, 2, 3};
  for (int i = 0; i < 4; i++) {
    if (lessons && lessons[i].n[0]) order[n++] = i;
  }
  for (int a = 0; a < n; a++) {
    for (int b = a + 1; b < n; b++) {
      const int ta = hhmm(lessons[order[a]].t);
      const int tb = hhmm(lessons[order[b]].t);
      if (tb >= 0 && (ta < 0 || tb < ta)) {
        const int tmp = order[a];
        order[a] = order[b];
        order[b] = tmp;
      }
    }
  }
  if (n == 0) {
    fontDrawTextWrapped(epd, 16, 100, 368, 240, "今天没有课。在网页 /lab 按星期写，一行一节，例如 08:00 语文。",
                        Theme::Fg);
    return epd.display();
  }
  const int now = t.tm_hour * 60 + t.tm_min;
  int next = -1;
  for (int i = 0; i < n; i++) {
    const int tm = hhmm(lessons[order[i]].t);
    if (tm >= now) {
      next = i;
      break;
    }
  }
  int y = 72;
  for (int i = 0; i < n; i++) {
    const LabLesson &ls = lessons[order[i]];
    if (i == next) epd.fillRect(12, y - 4, 376, 44, Theme::Accent);
    pxFontDraw(epd, 20, y, ls.t[0] ? ls.t : "--:--", PxFace::Tiny, Theme::Fg, 2);
    fontDrawTextWrapped(epd, 130, y, 250, y + 28, ls.n, Theme::Fg);
    y += 52;
  }
  return epd.display();
}

static bool parseLast(const char *s, int &y, int &m, int &d) {
  y = m = d = 0;
  if (!s || sscanf(s, "%d-%d-%d", &y, &m, &d) != 3) return false;
  return y >= 1970 && m >= 1 && m <= 12 && d >= 1 && d <= 31;
}

bool labDrawPlant(EpdSsd2683 &epd, const LabPlant plants[4]) {
  epd.clear(Theme::Bg);
  fontDrawTextWrappedDouble(epd, 16, 12, 240, 56, "浇水", Theme::Fg);
  struct tm t;
  const bool has_time = localNow(t);
  int shown = 0;
  int ypix = 68;
  for (int i = 0; i < 4; i++) {
    if (!plants || !plants[i].n[0]) continue;
    shown++;
    const int days = plants[i].days == 0 ? 7 : plants[i].days;
    char right[32] = "日期未知";
    EpdColor col = Theme::Fg;
    int ly, lm, ld;
    if (!has_time) {
      snprintf(right, sizeof(right), "先校时");
    } else if (!parseLast(plants[i].last, ly, lm, ld)) {
      snprintf(right, sizeof(right), "该浇了");
      col = Theme::Alert;
    } else {
      const int due = ymdToJdn(ly, lm, ld) + days;
      const int today = ymdToJdn(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
      const int left = due - today;
      if (left <= 0) {
        snprintf(right, sizeof(right), left == 0 ? "今天" : "过了 %d 天", -left);
        col = Theme::Alert;
      } else {
        snprintf(right, sizeof(right), "还有 %d 天", left);
      }
    }
    fontDrawTextWrapped(epd, 16, ypix, 180, ypix + 28, plants[i].n, Theme::Fg);
    fontDrawTextWrapped(epd, 200, ypix, 184, ypix + 28, right, col);
    char sub[40];
    snprintf(sub, sizeof(sub), "每 %d 天  %s", days, plants[i].last[0] ? plants[i].last : "还没浇过");
    fontDrawTextWrappedSmall(epd, 16, ypix + 26, 360, ypix + 48, sub, Theme::Fg);
    ypix += 54;
  }
  if (shown == 0) {
    fontDrawTextWrapped(epd, 16, 100, 368, 240, "还没有植物。在网页 /lab 写名字和间隔天数，浇过就勾今天。",
                        Theme::Fg);
  }
  return epd.display();
}
