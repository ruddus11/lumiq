// 루미Q 교탁 장치. NodeMCU-32S (esp32:esp32:nodemcu-32s), esp32 core 3.x.
#include <WiFi.h>
#include <esp_idf_version.h>
#include <esp_now.h>
#include <esp_wifi.h>

#include "cloud_upload.h"
#include "config.h"
#include "display.h"
#include "lumiq_core.hpp"
#include "packet.h"
#include "teacher_logic.h"

struct Item {
  uint8_t mac[6];
  uint8_t len;
  uint8_t data[LUMIQ_PACKET_LEN];
};

static QueueHandle_t q;
static TeacherLogic *logic;
static lumiq::Debouncer resetDeb(RESET_DEBOUNCE_MS);
static uint32_t lastPotMs = 0;
static uint8_t curBright = 0;
static uint16_t cloudRound = 1;                // 부팅 후 초기화 횟수 + 1 (세션 구분용)
static uint8_t lastCounts[4] = {0, 0, 0, 0};

// 받기 콜백: 길이 확인 후 복사만. 큐가 꽉 차면 버린다.
static void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len != LUMIQ_PACKET_LEN) return;
  Item it;
  memcpy(it.mac, info->src_addr, 6);
  it.len = (uint8_t)len;
  memcpy(it.data, data, len);
  xQueueSend(q, &it, 0);
}

static void toSerial(const char *line, void *) { Serial.println(line); }

static void readBrightness(uint32_t now) {
  if (now - lastPotMs < POT_SAMPLE_MS) return;
  lastPotMs = now;
  uint32_t sum = 0;
  for (int i = 0; i < POT_SAMPLES; i++) sum += analogRead(POT_PIN);
  uint8_t b = lumiq::brightnessFromAdc(sum / POT_SAMPLES);
  if (curBright == 0 || b > curBright + 1 || b + 1 < curBright) {  // 가변저항 떨림 무시
    curBright = b;
    logic->setBrightness(b);
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(RESET_BTN_PIN, INPUT_PULLUP);
  analogReadResolution(12);

  static TeacherLogic l(hwDisplay(), toSerial, nullptr, STUDENT_MACS, NUM_STUDENTS);
  logic = &l;
  logic->begin();  // H,LUMIQ,1

  WiFi.mode(WIFI_STA);  // 공유기에 연결하지 않음
  WiFi.setSleep(false);  // 모뎀 절전 끔: ESP-NOW 수신이 끊기지 않게
  esp_wifi_set_channel(WIFI_CH, WIFI_SECOND_CHAN_NONE);
  cloudBegin();          // secrets.h 없으면 "disabled", Wi-Fi 접속 시도 안 함
  Serial.print("# MAC ");
  Serial.println(WiFi.macAddress());  // config.h TEACHER_MAC에 적을 값

  q = xQueueCreate(RX_QUEUE_LEN, sizeof(Item));
  if (esp_now_init() != ESP_OK) {
    Serial.println("# esp_now_init failed");
    return;
  }
  esp_now_register_recv_cb(onRecv);
  resetDeb.init(false, millis());
}

void loop() {
  uint32_t now = millis();

  Item it;
  for (int n = 0; n < 4 && xQueueReceive(q, &it, 0) == pdTRUE; n++) logic->onPacket(it.mac, it.data, it.len);

  if (resetDeb.update(now, digitalRead(RESET_BTN_PIN) == LOW) && resetDeb.stable()) {
    logic->onReset();
    cloudRound++;
    const uint8_t zero[4] = {0, 0, 0, 0};
    memcpy(lastCounts, zero, 4);
    cloudPublish(zero, cloudRound);
  }

  // 집계가 바뀌었을 때만 2차 로그에 알린다 (가벼운 복사뿐, 네트워크는 별도 태스크)
  uint8_t cur[4];
  logic->aggregator().counts(cur);
  if (memcmp(cur, lastCounts, 4) != 0) {
    memcpy(lastCounts, cur, 4);
    cloudPublish(cur, cloudRound);
  }
  char cloudLine[40];
  if (cloudTakeStatusChange(cloudLine, sizeof(cloudLine))) Serial.println(cloudLine);

  readBrightness(now);
  logic->tick(now);
  delay(1);
}
