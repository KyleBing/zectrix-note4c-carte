#pragma once

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFiClient.h>

// 可中断 HTTP：交互操作期间另开任务跑 GET/POST，主路径扫键；按键则 stop 套接字。
int httpGetAbortable(HTTPClient &http, WiFiClient &client);
int httpPostAbortable(HTTPClient &http, WiFiClient &client, const String &body);
bool httpReadAllAbortable(HTTPClient &http, String &out, size_t cap);
