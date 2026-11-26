// 호스트 시험용 빈 구현. Arduino 빌드에서는 컴파일하지 않는다.
#ifndef ARDUINO
#include "display.h"

namespace {
class NullDisplay : public IDisplay {
 public:
  void begin() override {}
  void showCounts(uint8_t, uint8_t, uint8_t) override {}
  void showNewVote(uint8_t) override {}
  void setBrightness(uint8_t) override {}
  void clear() override {}
  void update(uint32_t) override {}
};
}  // namespace

IDisplay& nullDisplay() {
  static NullDisplay d;
  return d;
}
#endif
