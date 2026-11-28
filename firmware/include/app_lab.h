#pragma once

// 实验应用：行情、今日、倒数、日月、一词、在读、习惯、
// 地图、黄历、假日、课表、时钟、便签、浇水。
//
// 屏上不画顶栏、底栏。配置在 Web /lab，正文在 LittleFS /lab/。
// 停在该 App 且定时开着时，关机走定时深睡。
//
// 整包删除：
//   1. 删这些文件：
//        firmware/include/app_lab.h
//        firmware/include/app_lab_extra.h
//        firmware/include/app_lab_map.h
//        firmware/include/map_china.h
//        firmware/include/pixel_fonts.h
//        firmware/src/app_lab.cpp
//        firmware/src/app_lab_extra.cpp
//        firmware/src/app_lab_map.cpp
//        firmware/src/pixel_fonts.cpp
//   2. 搜 LAB_PACK，删掉标记之间的代码（以及这些头文件的 include）
//   3. LittleFS 上的 /lab/ 可以留着，不影响其它 App
// 单个删除：从 AppId 末尾往前拿掉对应枚举和绘制 case，
// 并在设置里重新看一遍开关。不要从中间抽掉枚举，否则后面的开关位会错位。

#include "app_apps.h"
#include "epd_ssd2683.h"

class WebServer;

bool labTermMd(int year, int index, int &month, int &day);

bool labOwns(AppId id);
bool labShow(EpdSsd2683 &epd, AppId id, bool timer_advance);
void labApplyBoot(AppId id, uint8_t n);
bool labTimerAdvances(AppId id);
bool labAutoRefreshDue(AppId id);
void labStampNow(AppId id);
time_t labNextWakeUnix(AppId id, time_t now);
void labStatusText(char *buf, size_t n);
const char *labCardSvg(AppId id);

void labWebAppend(String &body);
// 处理 POST。返回 false 时 ok_code 仍是可展示的 flash 代码。
bool labWebPost(WebServer &server, const char *&ok_code);
