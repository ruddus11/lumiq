// OLED(SSD1306) + WS2812B 스틱 + 알림 LED 구현. Arduino 빌드에서만 컴파일된다.
#ifdef ARDUINO
#include <Adafruit_GFX.h>
#include <Adafruit_NeoPixel.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>

#include "config.h"
#include "display.h"
#include "lumiq_core.hpp"

namespace {

const uint32_t kFadeTickMs = 30;

class HwDisplay : public IDisplay {
 public:
  HwDisplay()
      : oled_(128, 64, &Wire, -1), strip_(LED_COUNT, LED_DIN_PIN, NEO_GRB + NEO_KHZ800), fader_(LED_COUNT) {}

  void begin() override {
    pinMode(ALERT_LED_PIN, OUTPUT);
    digitalWrite(ALERT_LED_PIN, LOW);
    strip_.begin();
    strip_.setBrightness(LED_BRIGHT_MIN);
    strip_.clear();
    strip_.show();
    Wire.begin(OLED_SDA_PIN, OLED_SCL_PIN);
    oledOk_ = oled_.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDR);  // 없어도 LED와 시리얼은 동작
    oled_.setTextColor(SSD1306_WHITE);
  }

  void showCounts(uint8_t c1, uint8_t c2, uint8_t c3) override {
    if (shown_ && c1 == c1_ && c2 == c2_ && c3 == c3_) return;  // 바뀔 때만 다시 그림
    c1_ = c1; c2_ = c2; c3_ = c3; shown_ = true;
    drawOled();
    lumiq::Rgb t[LED_COUNT];
    lumiq::ledTargets(c1, c2, c3, t, LED_COUNT);
    fader_.setTarget(t);
  }

  void showNewVote(uint8_t) override {
    digitalWrite(ALERT_LED_PIN, HIGH);
    alertOff_ = millis() + ALERT_LED_MS;
    alertOn_ = true;
  }

  void setBrightness(uint8_t level) override {
    if (level == bright_) return;
    bright_ = level;
    strip_.setBrightness(level);
    dirty_ = true;  // NeoPixel은 setPixelColor 시점에 밝기를 곱하므로 다시 써야 한다
  }

  void clear() override {
    c1_ = c2_ = c3_ = 0;
    shown_ = true;
    drawOled();
    lumiq::Rgb t[LED_COUNT];
    lumiq::ledTargets(0, 0, 0, t, LED_COUNT);
    fader_.setTarget(t);
  }

  void update(uint32_t now) override {
    if (alertOn_ && (int32_t)(now - alertOff_) >= 0) {
      digitalWrite(ALERT_LED_PIN, LOW);
      alertOn_ = false;
    }
    if (now - lastFade_ >= kFadeTickMs) {
      lastFade_ = now;
      if (fader_.tick()) dirty_ = true;
    }
    if (dirty_) {
      for (size_t i = 0; i < LED_COUNT; i++) {
        lumiq::Rgb c = fader_.current(i);
        strip_.setPixelColor(i, strip_.Color(c.r, c.g, c.b));
      }
      strip_.show();
      dirty_ = false;
    }
  }

 private:
  void drawOled() {
    if (!oledOk_) return;
    char l1[16], l2[24];
    lumiq::formatTotalLine(l1, sizeof(l1), c1_, c2_, c3_);
    lumiq::formatCountsLine(l2, sizeof(l2), c1_, c2_, c3_);
    oled_.clearDisplay();
    oled_.setTextSize(2);
    oled_.setCursor(0, 8);
    oled_.print(l1);
    oled_.setCursor(0, 36);
    oled_.print(l2);
    oled_.display();
  }

  Adafruit_SSD1306 oled_;
  Adafruit_NeoPixel strip_;
  lumiq::LedFader fader_;
  bool oledOk_ = false, shown_ = false, dirty_ = false, alertOn_ = false;
  uint8_t c1_ = 0, c2_ = 0, c3_ = 0, bright_ = 0;
  uint32_t alertOff_ = 0, lastFade_ = 0;
};

}  // namespace

IDisplay& hwDisplay() {
  static HwDisplay d;
  return d;
}
#endif  // ARDUINO
