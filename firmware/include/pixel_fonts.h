#pragma once

// 三种像素字，专门给数字和英文。中文仍走 HZK。
//   Tiny  5×7 点阵，数字和大写字母
//   Slab  8×14 粗衬线数字
//   Seg   七段码，高度随 scale 放大（scale=1 时高 16）

#include "epd_ssd2683.h"

enum class PxFace : uint8_t { Tiny = 0, Slab = 1, Seg = 2 };

int pxFontDraw(EpdSsd2683 &epd, int x, int y, const char *text, PxFace face, EpdColor fg,
               int scale = 1);
