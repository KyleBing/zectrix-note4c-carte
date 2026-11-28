#pragma once

#include "epd_ssd2683.h"

struct LabLesson {
  char t[6];
  char n[16];
};

struct LabPlant {
  char n[16];
  uint8_t days;
  char last[12];
};

bool labDrawAlmanac(EpdSsd2683 &epd);
bool labDrawHoliday(EpdSsd2683 &epd);
bool labDrawClock(EpdSsd2683 &epd, const char *zone, int16_t off_min);
bool labDrawMemo(EpdSsd2683 &epd, const char *text);
bool labDrawCourse(EpdSsd2683 &epd, const LabLesson lessons[4]);
bool labDrawPlant(EpdSsd2683 &epd, const LabPlant plants[4]);
