// cloud_upload.cpp : ThingSpeak 업로드 태스크. 비밀은 secrets.h(gitignore)에서만 읽고 어디에도 출력하지 않는다.
#include "cloud_upload.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>

#include "config.h"
#include "lumiq_upload.hpp"

#if __has_include("secrets.h")
#include "secrets.h"
#endif

#if defined(LUMIQ_WIFI_SSID) && defined(LUMIQ_WIFI_PASSWORD) && defined(LUMIQ_THINGSPEAK_WRITE_KEY)
#define LUMIQ_HAVE_SECRETS 1
#else
#define LUMIQ_HAVE_SECRETS 0
#endif

// HTTP/TLS 와 Wi-Fi 접속 코드는 secrets.h 가 있을 때만 포함한다(없으면 mbedtls/HTTP가 링크되지 않는다).
#if LUMIQ_HAVE_SECRETS
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <WiFi.h>
#include <esp_wifi.h>
#endif

namespace {

enum State : uint8_t { ST_NONE, ST_DISABLED, ST_OK, ST_FAIL_WIFI, ST_FAIL_HTTP, ST_FAIL_REJECTED, ST_FAIL_CHANNEL };

portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
lumiq::UploadPacer g_pacer;
uint8_t g_counts[4];
uint16_t g_round;
State g_state = ST_NONE;      // 태스크가 갱신
State g_reported = ST_NONE;   // 메인 루프가 마지막으로 낸 상태
uint32_t g_backoffS = 0;
bool g_enabled = false;

void setState(State s, uint32_t backoffS) {
  taskENTER_CRITICAL(&g_mux);
  g_state = s;
  g_backoffS = backoffS;
  taskEXIT_CRITICAL(&g_mux);
}

#if LUMIQ_HAVE_SECRETS
bool startsWithYour(const char* s) { return strncmp(s, "YOUR_", 5) == 0; }

// 학생 패킷을 계속 받으려면 라디오가 WIFI_CH에 있어야 한다.
void restoreChannel() { esp_wifi_set_channel(WIFI_CH, WIFI_SECOND_CHAN_NONE); }

void dropLink() {
  WiFi.disconnect(false, false);
  restoreChannel();
}

// 채널 WIFI_CH 로 고정해 접속한다. 실패 사유를 돌려준다.
State connectWifi() {
  WiFi.setAutoReconnect(false);
  WiFi.begin(LUMIQ_WIFI_SSID, LUMIQ_WIFI_PASSWORD, WIFI_CH);  // 채널 고정: 다른 채널 AP로 스캔 이동 안 함
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if ((uint32_t)(millis() - t0) >= CLOUD_CONNECT_TIMEOUT_MS) {
      dropLink();
      return ST_FAIL_WIFI;
    }
    vTaskDelay(pdMS_TO_TICKS(100));
  }
  if (WiFi.channel() != WIFI_CH) {
    dropLink();
    return ST_FAIL_CHANNEL;
  }
  return ST_OK;
}

State postOnce(const uint8_t counts[4], uint16_t round) {
  char body[96];
  int n = lumiq::formatUploadBody(body, sizeof(body), LUMIQ_THINGSPEAK_WRITE_KEY, counts[1], counts[2], counts[3], round);
  if (n <= 0) return ST_FAIL_REJECTED;

  // 서버 인증서 검증 안 함(setInsecure): NTP 시간 동기 없이 동작시키기 위한 선택.
  // 보내는 값은 집계 숫자뿐이고, 키는 TLS 암호화 본문으로만 전송한다(평문 HTTP/URL 쿼리 금지).
  NetworkClientSecure client;
  client.setInsecure();
  client.setHandshakeTimeout((CLOUD_HTTP_TIMEOUT_MS + 999) / 1000);
  HTTPClient http;
  http.setConnectTimeout(CLOUD_HTTP_TIMEOUT_MS);
  http.setTimeout(CLOUD_HTTP_TIMEOUT_MS);
  http.setReuse(false);
  State st = ST_FAIL_HTTP;
  if (http.begin(client, "https://api.thingspeak.com/update")) {
    http.addHeader("Content-Type", "application/x-www-form-urlencoded");
    int code = http.POST((uint8_t*)body, (size_t)n);
    String resp = code > 0 ? http.getString() : String();
    http.end();
    if (code > 0) st = lumiq::parseUploadResponse(code, resp.c_str()) ? ST_OK : ST_FAIL_REJECTED;
  }
  memset(body, 0, sizeof(body));
  return st;
}

void uploadTask(void*) {
  for (;;) {
    uint8_t counts[4];
    uint16_t round;
    bool due;
    taskENTER_CRITICAL(&g_mux);
    due = g_pacer.due(millis());
    if (due) {
      g_pacer.beginAttempt();
      memcpy(counts, g_counts, sizeof(counts));
      round = g_round;
    }
    taskEXIT_CRITICAL(&g_mux);
    if (!due) {
      vTaskDelay(pdMS_TO_TICKS(250));
      continue;
    }

    State st = connectWifi();
    if (st == ST_OK) {
      st = postOnce(counts, round);
      if (WiFi.channel() != WIFI_CH && st == ST_OK) st = ST_FAIL_CHANNEL;  // 업로드 때마다 채널 확인
    }
    dropLink();  // 성공/실패 모두 끊고 WIFI_CH 복구: 평소에는 ESP-NOW 전용으로 둔다

    uint32_t backoffS;
    taskENTER_CRITICAL(&g_mux);
    g_pacer.onResult(st == ST_OK, millis());
    backoffS = g_pacer.intervalMs() / 1000;
    taskEXIT_CRITICAL(&g_mux);
    setState(st, st == ST_OK ? 0 : backoffS);
  }
}

#endif  // LUMIQ_HAVE_SECRETS

}  // namespace

void cloudBegin() {
#if LUMIQ_HAVE_SECRETS
  g_enabled = !startsWithYour(LUMIQ_WIFI_SSID) && !startsWithYour(LUMIQ_WIFI_PASSWORD) &&
              !startsWithYour(LUMIQ_THINGSPEAK_WRITE_KEY) && LUMIQ_WIFI_SSID[0] && LUMIQ_THINGSPEAK_WRITE_KEY[0];
#endif
  if (!g_enabled) {
    g_state = ST_DISABLED;
    return;
  }
#if LUMIQ_HAVE_SECRETS
  if (xTaskCreatePinnedToCore(uploadTask, "lumiq_cloud", 8192, nullptr, 1, nullptr, 0) != pdPASS) {
    g_enabled = false;
    g_state = ST_DISABLED;
  }
#endif
}

void cloudPublish(const uint8_t counts[4], uint16_t round) {
  if (!g_enabled) return;
  taskENTER_CRITICAL(&g_mux);
  memcpy(g_counts, counts, 4);
  g_round = round;
  g_pacer.markDirty();
  taskEXIT_CRITICAL(&g_mux);
}

bool cloudTakeStatusChange(char* buf, size_t cap) {
  State s;
  uint32_t b;
  taskENTER_CRITICAL(&g_mux);
  s = g_state;
  b = g_backoffS;
  taskEXIT_CRITICAL(&g_mux);
  if (s == g_reported || s == ST_NONE) return false;
  g_reported = s;
  const char* why = nullptr;
  switch (s) {
    case ST_DISABLED: snprintf(buf, cap, "# cloud disabled"); return true;
    case ST_OK: snprintf(buf, cap, "# cloud ok"); return true;
    case ST_FAIL_WIFI: why = "wifi"; break;
    case ST_FAIL_HTTP: why = "http"; break;
    case ST_FAIL_REJECTED: why = "rejected"; break;
    case ST_FAIL_CHANNEL: why = "channel"; break;
    default: return false;
  }
  snprintf(buf, cap, "# cloud fail %s backoff %us", why, (unsigned)b);
  return true;
}
