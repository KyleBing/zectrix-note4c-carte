---
layout: home

hero:
  name: Carte
  text: 四色墨水屏开放固件
  tagline: ZECTRIX NOTE4C · ESP32-S3
  image:
    src: /assets/photos/weather.webp
    alt: NOTE4C 实机 · 天气预报
  actions:
    - theme: brand
      text: 固件功能
      link: /features/
    - theme: alt
      text: 实机照片
      link: /photos/
    - theme: alt
      text: App 功能
      link: /features/apps
    - theme: alt
      text: 行为机制
      link: /features/behavior
    - theme: alt
      text: 硬件参数
      link: /hardware/note4c
    - theme: alt
      text: GitHub
      link: https://github.com/KyleBing/zectrix-note4c-carte

features:
  - title: 多 App + Web 配网
    details: 待办、日历、天气、相册、状态、象棋、名言，以及日月 / 一词 / 便签；日程页管定时 / 静默 / 每日切 App；长按上键开配置站
  - title: 按键与可打断全刷
    details: UP/DOWN 切 App，BOOT 只做页内动作；四色全刷约 16 秒，刷屏中按键可立刻中断并切到目标页
  - title: 错误可追溯
    details: 墨水屏显示错误详情；事件写入 LittleFS，Web /errors 可查看与清空
  - title: 熟悉工具链
    details: PlatformIO + Arduino；硬件参数与刷机约定均可在本站查阅
---

## 实机一览

<div class="home-device-teaser">
  <div class="teaser-copy">

实机跑在桌上的样子：天气页、刷机完成页，都是 NOTE4C 真机拍摄。更多桌面场景与相册屏内容见 [实机照片](/photos/)。

  </div>
  <div class="teaser-photos">
    <a href="/photos/">
      <img src="/assets/photos/weather.webp" alt="NOTE4C 天气预报" />
    </a>
    <a href="/photos/">
      <img src="/assets/photos/album-01.webp" alt="NOTE4C 刷机完成页" />
    </a>
  </div>
</div>

## 当前版本

文档对应固件 **{{DOC_VERSION}}**。

| 项目 | 说明 |
| --- | --- |
| 目标板 | ZECTRIX NOTE4C Devkit（PCB 1.0） |
| 主控 | ESP32-S3 N16R8（16 MB Flash / 8 MB PSRAM） |
| 显示 | 4.2″ 400×300 黑 / 白 / 红 / 黄，SSD2683，2 bpp |
| 固件 | **Carte** · `firmware/` · env `carte` |

```bash
cd firmware
pio run                 # 编译
pio run -t upload       # 刷写
pio device monitor      # 串口 115200
```

更多：[固件功能说明](/features/) · [App 功能说明](/features/apps) · [实验页](/features/lab) · [行为机制](/features/behavior) · [硬件参数](/hardware/note4c) · [实机照片](/photos/)
