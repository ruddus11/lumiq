// 루미Q 학생 버튼. ESP32-C3 SuperMini, esp32 core 3.x.
// 보드: esp32:esp32:esp32c3, USB CDC On Boot: Enabled
#include <WiFi.h>
#include <esp_idf_version.h>
#include <esp_now.h>
#include <esp_sleep.h>
#include <esp_wifi.h>

#include "config.h"
#include "lumiq_core.hpp"
#include "packet.h"

#if DEBUG
#define DBG(...) Serial.printf(__VA_ARGS__)
#else
#define DBG(...) ((void)0)
#endif

RTC_DATA_ATTR uint16_t bootId = 0;
RTC_DATA_ATTR uint16_t seq = 0;

static volatile bool sendDone = false, sendOk = false;

// 보내기 결과 콜백: 코어 3.x / ESP-IDF 5.5 이상은 첫 인자가 esp_now_send_info_t
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
static void onSent(const esp_now_send_info_t *info, esp_now_send_status_t st) {
#else
static void onSent(const uint8_t *mac, esp_now_send_status_t st) {
#endif
  sendOk = (st == ESP_NOW_SEND_SUCCESS);
  sendDone = true;
}

static void goToSleep(bool alreadyHeld = false) {
  digitalWrite(LED_BTN_PIN, LOW);
  digitalWrite(LED_OK_PIN, LOW);
  esp_now_deinit();
  WiFi.mode(WIFI_OFF);
  uint32_t t0 = millis();
  while (!alreadyHeld && digitalRead(BTN_PIN) == LOW && millis() - t0 < HOLD_LIMIT_MS) delay(10);
  if (alreadyHeld || digitalRead(BTN_PIN) == LOW) {
    esp_sleep_enable_timer_wakeup((uint64_t)STUCK_SLEEP_S * 1000000ULL);  // 눌린 채: 나중에 다시 확인
  } else {
    esp_deep_sleep_enable_gpio_wakeup(1ULL << BTN_PIN, ESP_GPIO_WAKEUP_GPIO_LOW);
  }
  esp_deep_sleep_start();
}

// 깨운 누름을 1번으로 세고 CLICK_GAP_MS 동안 조용하면 확정. 끼인 버튼이면 0.
static uint8_t countClicks() {
  lumiq::ClickClassifier c;
  c.begin(millis(), digitalRead(BTN_PIN) == LOW);
  while (!c.finished()) {
    c.update(millis(), digitalRead(BTN_PIN) == LOW);
    delay(1);
  }
  return c.stage();
}

static bool sendStage(uint8_t stage, uint16_t vcapMv) {
  if (lumiq::macIsZero(TEACHER_MAC)) {
    DBG("TEACHER_MAC not set\n");
    return false;
  }
  WiFi.mode(WIFI_STA);
  esp_wifi_set_channel(WIFI_CH, WIFI_SECOND_CHAN_NONE);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  if (esp_now_init() != ESP_OK) return false;
  esp_now_register_send_cb(onSent);
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, TEACHER_MAC, 6);
  peer.channel = WIFI_CH;
  peer.encrypt = false;
  if (esp_now_add_peer(&peer) != ESP_OK) return false;

  lumiq::PacketFields f;
  f.stage = stage;
  f.bootId = bootId;
  f.seq = ++seq;  // 재전송 동안 유지
  f.vcapMv = vcapMv;
  uint8_t buf[LUMIQ_PACKET_LEN];
  for (uint8_t a = 0; a <= MAX_RETRY; a++) {
    f.attempt = a;
    lumiq::encodePacket(f, buf);  // attempt가 CRC에 들어가므로 매번 다시 만든다
    sendDone = false;
    esp_now_send(TEACHER_MAC, buf, sizeof(buf));
    uint32_t t0 = millis();
    while (!sendDone && millis() - t0 < SEND_TIMEOUT_MS) delay(1);
    if (sendDone && sendOk) return true;
    if (a < MAX_RETRY) delay(lumiq::retryDelayMs(a));
  }
  return false;
}

// 무선을 끈 뒤에만 호출한다 (LED 전류와 송신 전류가 겹치지 않게)
static void showResult(bool ok) {
  if (ok) {
    digitalWrite(LED_OK_PIN, HIGH);
    delay(150);
    digitalWrite(LED_OK_PIN, LOW);
  } else {
    for (int i = 0; i < 5; i++) {
      digitalWrite(LED_BTN_PIN, HIGH);
      delay(100);
      digitalWrite(LED_BTN_PIN, LOW);
      delay(100);
    }
  }
}

void setup() {
  setCpuFrequencyMhz(CPU_MHZ);
  pinMode(BTN_PIN, INPUT);  // 외부 풀업 R3 사용
  pinMode(LED_BTN_PIN, OUTPUT);
  pinMode(LED_OK_PIN, OUTPUT);
  digitalWrite(LED_BTN_PIN, LOW);
  digitalWrite(LED_OK_PIN, LOW);
#if DEBUG
  Serial.begin(115200);
#endif

  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  if (cause == ESP_SLEEP_WAKEUP_UNDEFINED) {  // 전원이 처음 들어옴: 무선 없이 바로 잠듦
    bootId = (uint16_t)(esp_random() & 0xFFFF);
    seq = 0;
    DBG("first boot id=%u\n", bootId);
    goToSleep();
  }
  if (cause != ESP_SLEEP_WAKEUP_GPIO) goToSleep();  // 타이머: 버튼 상태만 확인

  uint8_t stage = countClicks();
  if (stage == 0) goToSleep(true);  // 끼인 버튼: 보내지 않음

  uint16_t vcapMv = 0;
#if VCAP_MONITOR
  vcapMv = (uint16_t)(analogReadMilliVolts(VCAP_ADC_PIN) * 2);
  if (vcapMv < VCAP_MIN_MV) {
    digitalWrite(LED_BTN_PIN, HIGH);
    delay(1000);
    goToSleep();
  }
#endif

  bool ok = sendStage(stage, vcapMv);
  DBG("stage=%u ok=%d seq=%u\n", stage, ok, seq);
  esp_now_deinit();
  WiFi.mode(WIFI_OFF);
  showResult(ok);
  goToSleep();
}

void loop() {}
