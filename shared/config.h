// config.h : 핀, MAC, 상수. "보드에서 확인" 표시가 있는 값은 실물 도착 후 검증한다.
#pragma once
#include <stdint.h>

#ifndef DEBUG
#define DEBUG 0                 // 1일 때만 학생 버튼 시리얼 출력 (수업용은 0)
#endif

// ---- 무선 / 전력 ----
#define WIFI_CH          1
#define CPU_MHZ          80

// ---- ThingSpeak 2차 로그 (교탁 펌웨어 전용, 집계 숫자만 올림) ----
#define CLOUD_UPLOAD_INTERVAL_MS 20000UL   // 성공 시 업로드 간격
#define CLOUD_BACKOFF_MAX_MS     300000UL  // 실패 시 지수 백오프 상한
#define CLOUD_CONNECT_TIMEOUT_MS 10000UL   // Wi-Fi 접속 대기 한도
#define CLOUD_HTTP_TIMEOUT_MS    5000UL    // HTTPS 연결/응답 한도
static_assert(CLOUD_UPLOAD_INTERVAL_MS >= 15000, "ThingSpeak 무료 계정은 업데이트 간격 15초 이상");

// ---- 학생 버튼 타이밍 ----
#define DEBOUNCE_MS      30
#define CLICK_GAP_MS     700
#define SEND_TIMEOUT_MS  200
#define MAX_RETRY        3
#define HOLD_LIMIT_MS    5000
#define STUCK_SLEEP_S    10     // 눌린 채일 때 타이머 잠들기 길이

// ---- 학생 버튼 핀 (ESP32-C3 SuperMini). 깨우기는 GPIO3 LOW만. 버튼을 옮기지 말 것 ----
#define BTN_PIN          3
#define LED_BTN_PIN      6
#define LED_OK_PIN       10

// 전압 감시 (기본 끔). 켜면 MID -> GPIO1 배선 필요, vcapMv = MID * 2
#define VCAP_MONITOR     0
#define VCAP_ADC_PIN     1
#define VCAP_MIN_MV      3700

// ---- 교탁 핀 (NodeMCU-32S) ----
#define POT_PIN          34     // 밝기 가변저항 (가이드 확정)
#define ALERT_LED_PIN    26     // 새 응답 알림 LED (가이드 확정)
#define OLED_SDA_PIN     21     // TODO(보드에서 확인): ESP32 기본 I2C
#define OLED_SCL_PIN     22     // TODO(보드에서 확인)
#define OLED_I2C_ADDR    0x3C   // TODO(보드에서 확인)
#define LED_DIN_PIN      13     // TODO(보드에서 확인): 가이드 핀맵 탭이 텍스트로 안 넘어와 가정한 값
#define RESET_BTN_PIN    27     // TODO(보드에서 확인): 위와 같은 이유

#define LED_COUNT        16     // WS2812B 스틱 2개
#define LED_BRIGHT_MIN   8
#define LED_BRIGHT_MAX   64     // 255의 25 %
#define POT_SAMPLE_MS    200
#define POT_SAMPLES      8
#define ADC_MAX          4095
#define RESET_DEBOUNCE_MS 50
#define ALERT_LED_MS     150

// ---- 집계 정책 ----
#define NUM_STUDENTS     6
#define RX_QUEUE_LEN     16
// 같은 학생이 다시 누르면 앞 표를 지우고 새 단계로 교체 (가이드 기본값)

// ---- MAC (TODO: 보드 도착 후 채움. 0.0.0.0.0.0 은 "미등록"이라 거부된다) ----
static const uint8_t TEACHER_MAC[6] = {0, 0, 0, 0, 0, 0};
static const uint8_t STUDENT_MACS[NUM_STUDENTS][6] = {
  {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0},
  {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0},
};
