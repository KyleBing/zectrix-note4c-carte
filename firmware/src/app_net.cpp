#include "app_net.h"
#include "app_power.h"

#include <WiFiClient.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

static constexpr uint32_t kHttpTaskStack = 24576;

struct HttpTaskJob {
  HTTPClient *http = nullptr;
  String *post_body = nullptr;
  volatile int code = -1;
  volatile bool done = false;
};

static void httpTaskFn(void *arg) {
  auto *job = static_cast<HttpTaskJob *>(arg);
  if (job->post_body) {
    job->code = job->http->POST(*job->post_body);
  } else {
    job->code = job->http->GET();
  }
  job->done = true;
  vTaskDelete(nullptr);
}

static int httpRunAbortable(HTTPClient &http, WiFiClient &client, String *post_body) {
  if (!uiOpAbortable()) {
    return post_body ? http.POST(*post_body) : http.GET();
  }

  HttpTaskJob job;
  job.http = &http;
  job.post_body = post_body;
  TaskHandle_t th = nullptr;
  const BaseType_t created =
      xTaskCreatePinnedToCore(httpTaskFn, "http_req", kHttpTaskStack, &job, 1, &th, 0);
  if (created != pdPASS) {
    Serial.println("[HTTP] worker failed, fallback blocking");
    return post_body ? http.POST(*post_body) : http.GET();
  }

  bool stopping = false;
  while (!job.done) {
    uiPump();
    if (uiOpAborted() && !stopping) {
      stopping = true;
      client.stop();
    }
    delay(10);
  }
  if (uiOpAborted()) return -100;
  return job.code;
}

int httpGetAbortable(HTTPClient &http, WiFiClient &client) {
  return httpRunAbortable(http, client, nullptr);
}

int httpPostAbortable(HTTPClient &http, WiFiClient &client, const String &body) {
  String copy = body;
  return httpRunAbortable(http, client, &copy);
}

bool httpReadAllAbortable(HTTPClient &http, String &out, size_t cap) {
  out = "";
  WiFiClient *stream = http.getStreamPtr();
  if (!stream) return false;
  const int declared = http.getSize();
  const uint32_t t0 = millis();
  while (http.connected() && (declared < 0 || (int)out.length() < declared)) {
    uiPump();
    if (uiOpAborted()) {
      stream->stop();
      return false;
    }
    while (stream->available()) {
      const int c = stream->read();
      if (c < 0) break;
      if (out.length() >= cap) return false;
      out += (char)c;
    }
    if (declared >= 0 && (int)out.length() >= declared) break;
    if (!stream->available()) {
      if (millis() - t0 > 15000) break;
      delay(1);
    }
  }
  return !uiOpAborted();
}
