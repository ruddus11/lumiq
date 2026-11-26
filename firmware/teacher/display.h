// display.h : 교탁 표시부 인터페이스. 구현은 display_hw.cpp(보드) / display_null.cpp(호스트).
#pragma once
#include <stdint.h>

class IDisplay {
 public:
  virtual ~IDisplay() {}
  virtual void begin() = 0;
  virtual void showCounts(uint8_t c1, uint8_t c2, uint8_t c3) = 0;  // 바뀔 때만 호출됨
  virtual void showNewVote(uint8_t stage) = 0;                      // 알림 LED 등
  virtual void setBrightness(uint8_t level) = 0;                    // LED 스틱 8..64
  virtual void clear() = 0;                                         // 빈 집계 상태로
  virtual void update(uint32_t nowMs) = 0;                          // 단계적 LED 변화, 알림 끄기
};

IDisplay& hwDisplay();    // display_hw.cpp (Arduino 빌드에서만 정의)
IDisplay& nullDisplay();  // display_null.cpp (호스트 빌드에서만 정의)
