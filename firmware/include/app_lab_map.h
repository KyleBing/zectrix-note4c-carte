#pragma once

#include "epd_ssd2683.h"

// level: 0 国（嵌入轮廓） 1 省 2 市 3 县。省/市/县从高德 DataV 公开边界拉取并缓存。
// refetch 为真时忽略缓存重下。
bool labRenderMap(EpdSsd2683 &epd, int level, const char *adcode, const char *title, bool refetch);
