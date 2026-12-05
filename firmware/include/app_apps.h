#pragma once

#include <Arduino.h>

#include "app_config.h"

// 设备端 App 列表；上下短按切换（跳过未启用）。
enum class AppId : uint8_t {
  Todo = 0,
  Calendar,
  Weather,
  Album,
  Status,
  Chess,
  Quote,
  // LAB_PACK 实验应用。删除见 app_lab.h 顶部说明。枚举放在末尾，从后往前删才不会挪动前面的开关位。
  Sun,
  Word,
  Memo,
  // /LAB_PACK
  Count,
};

inline uint32_t appsEnabledDefaultMask() {
  const int n = static_cast<int>(AppId::Count);
  if (n <= 0) return 0;
  if (n >= 31) return 0x7FFFFFFFu;
  return (1UL << n) - 1UL;
}

inline bool appIdEnabled(AppId id) {
  const int i = static_cast<int>(id);
  if (i < 0 || i >= static_cast<int>(AppId::Count) || i >= 31) return false;
  const uint32_t mask = getAppConfig().apps_enabled;
  return (mask & (1UL << i)) != 0;
}

inline const char *appIdName(AppId id) {
  switch (id) {
    case AppId::Todo:
      return "TODO";
    case AppId::Calendar:
      return "CALENDAR";
    case AppId::Weather:
      return "WEATHER";
    case AppId::Album:
      return "ALBUM";
    case AppId::Status:
      return "STATUS";
    case AppId::Chess:
      return "CHESS";
    case AppId::Quote:
      return "QUOTE";
    // LAB_PACK
    case AppId::Sun:
      return "SUN";
    case AppId::Word:
      return "WORD";
    case AppId::Memo:
      return "MEMO";
    // /LAB_PACK
    default:
      return "?";
  }
}

inline const char *appIdLabelZh(AppId id) {
  switch (id) {
    case AppId::Todo:
      return "待办";
    case AppId::Calendar:
      return "日历";
    case AppId::Weather:
      return "天气";
    case AppId::Album:
      return "相册";
    case AppId::Status:
      return "状态";
    case AppId::Chess:
      return "象棋";
    case AppId::Quote:
      return "名言";
    // LAB_PACK
    case AppId::Sun:
      return "日月";
    case AppId::Word:
      return "一词";
    case AppId::Memo:
      return "便签";
    // /LAB_PACK
    default:
      return "?";
  }
}

inline const char *appIdHintZh(AppId id) {
  switch (id) {
    case AppId::Todo:
      return "Portal 待办列表";
    case AppId::Calendar:
      return "月历 / 农历";
    case AppId::Weather:
      return "实况与预报";
    case AppId::Album:
      return "墨水屏相册";
    case AppId::Status:
      return "内存 / 定时刷新";
    case AppId::Chess:
      return "国际象棋练习";
    case AppId::Quote:
      return "名言警句";
    // LAB_PACK
    case AppId::Sun:
      return "日出日落与月相";
    case AppId::Word:
      return "成语，低频翻一条";
    case AppId::Memo:
      return "一句便签";
    // /LAB_PACK
    default:
      return "";
  }
}

inline AppId appIdFirstEnabled() {
  const int n = static_cast<int>(AppId::Count);
  for (int i = 0; i < n; i++) {
    const AppId id = static_cast<AppId>(i);
    if (appIdEnabled(id)) return id;
  }
  return AppId::Todo;
}

inline AppId appIdNext(AppId id) {
  const int n = static_cast<int>(AppId::Count);
  AppId cur = id;
  for (int step = 0; step < n; step++) {
    cur = static_cast<AppId>((static_cast<int>(cur) + 1) % n);
    if (appIdEnabled(cur)) return cur;
  }
  return id;
}

inline AppId appIdPrev(AppId id) {
  const int n = static_cast<int>(AppId::Count);
  AppId cur = id;
  for (int step = 0; step < n; step++) {
    cur = static_cast<AppId>((static_cast<int>(cur) + n - 1) % n);
    if (appIdEnabled(cur)) return cur;
  }
  return id;
}

inline int appIdEnabledCount() {
  int c = 0;
  const int n = static_cast<int>(AppId::Count);
  for (int i = 0; i < n; i++) {
    if (appIdEnabled(static_cast<AppId>(i))) c++;
  }
  return c;
}
