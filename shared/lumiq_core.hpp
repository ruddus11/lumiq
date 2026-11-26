// lumiq_core : 펌웨어와 호스트 시험이 같이 쓰는 순수 C++17 로직. Arduino 헤더에 의존하지 않는다.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "config.h"
#include "packet.h"

namespace lumiq {

// ---- CRC-8 (다항식 0x07, 초깃값 0) ----
uint8_t crc8(const uint8_t* data, size_t len);

// ---- 패킷 직렬화 (little-endian, 구조체 메모리 배치에 의존하지 않음) ----
struct PacketFields {
  uint8_t stage = 0;
  uint16_t bootId = 0;
  uint16_t seq = 0;
  uint16_t vcapMv = 0;
  uint8_t attempt = 0;
};

enum class DecodeStatus : uint8_t { Ok, BadLength, BadMagic, BadVersion, BadType, BadStage, BadCrc };

void encodePacket(const PacketFields& f, uint8_t out[LUMIQ_PACKET_LEN]);
DecodeStatus decodePacket(const uint8_t* data, size_t len, PacketFields& out);
const char* decodeText(DecodeStatus s);

// ---- MAC 허용 목록. 0.0.0.0.0.0 은 미등록으로 보고 항상 거부 ----
bool macIsZero(const uint8_t mac[6]);
int findAllowed(const uint8_t mac[6], const uint8_t (*list)[6], size_t n);  // 없으면 -1

// ---- 손떨림 거르기 ----
class Debouncer {
 public:
  explicit Debouncer(uint32_t ms = 0) : ms_(ms) {}
  void init(bool stable, uint32_t nowMs);
  bool update(uint32_t nowMs, bool raw);  // 안정 상태가 바뀌면 true
  bool stable() const { return stable_; }
  bool pending() const { return pending_; }           // 바뀐 원신호를 확인하는 중
  uint32_t changedAt() const { return changedAt_; }  // 바뀐 원신호가 처음 보인 시각

 private:
  uint32_t ms_;
  bool stable_ = false;
  bool pending_ = false;
  uint32_t since_ = 0;
  uint32_t changedAt_ = 0;
};

// ---- 클릭 분류 (학생 버튼) ----
// begin()은 GPIO로 깬 직후 호출한다. 깨운 누름을 1번으로 센다.
// 마지막으로 뗀 뒤 gapMs 동안 새 누름이 없으면 확정. 4번 이상은 3으로 캡.
// holdMs 넘게 눌려 있으면 끼인 버튼으로 보고 held() = true (전송하지 않음).
class ClickClassifier {
 public:
  ClickClassifier(uint32_t debounceMs = DEBOUNCE_MS, uint32_t gapMs = CLICK_GAP_MS,
                  uint32_t holdMs = HOLD_LIMIT_MS)
      : deb_(debounceMs), gapMs_(gapMs), holdMs_(holdMs) {}
  void begin(uint32_t nowMs, bool rawPressed);
  void update(uint32_t nowMs, bool rawPressed);
  bool finished() const { return state_ != State::Counting; }
  bool held() const { return state_ == State::Held; }
  uint8_t stage() const;  // 확정 전이거나 held면 0

 private:
  enum class State : uint8_t { Counting, Done, Held };
  Debouncer deb_;
  uint32_t gapMs_, holdMs_;
  State state_ = State::Counting;
  uint32_t count_ = 0;
  uint32_t pressedAt_ = 0;
  uint32_t releasedAt_ = 0;
};

inline uint32_t retryDelayMs(uint8_t attempt) { return 30u << attempt; }  // 30, 60, 120

// ---- 집계 (교탁) ----
enum class Verdict : uint8_t { Counted, BadFormat, BadCrc, NotAllowed, Duplicate };

struct VoteResult {
  Verdict verdict = Verdict::BadFormat;
  DecodeStatus decode = DecodeStatus::Ok;
  uint8_t stage = 0;
  uint8_t counts[4] = {0, 0, 0, 0};  // [1..3] 사용
  bool countsChanged = false;
};

class Aggregator {
 public:
  static const size_t kMax = 6;
  Aggregator(const uint8_t (*macs)[6], size_t n);
  // 검사 순서: 형식(+CRC) -> 등록 -> 직전 (bootId,seq) 중복 -> 집계
  VoteResult handle(const uint8_t mac[6], const uint8_t* data, size_t len);
  // 표와 집계를 지운다. 중복 판정용 (bootId,seq)는 남겨 두어 지연된 재전송이 새 라운드에 안 들어간다.
  void clear();
  void counts(uint8_t out[4]) const;

 private:
  uint8_t macs_[kMax][6];
  size_t n_;
  uint8_t vote_[kMax] = {};
  bool hasLast_[kMax] = {};
  uint16_t lastBoot_[kMax] = {};
  uint16_t lastSeq_[kMax] = {};
};

// ---- 시리얼 줄 / OLED 글자 ----
int formatRLine(char* buf, size_t cap, uint8_t stage, const uint8_t counts[4]);
int formatCLine(char* buf, size_t cap);
int formatTotalLine(char* buf, size_t cap, uint8_t c1, uint8_t c2, uint8_t c3);
int formatCountsLine(char* buf, size_t cap, uint8_t c1, uint8_t c2, uint8_t c3);

// ---- LED 스틱 ----
struct Rgb {
  uint8_t r, g, b;
  bool operator==(const Rgb& o) const { return r == o.r && g == o.g && b == o.b; }
  bool operator!=(const Rgb& o) const { return !(*this == o); }
};
// 앞에서부터 1단계 노랑, 2단계 주황, 3단계 빨강, 나머지 끔
void ledTargets(uint8_t c1, uint8_t c2, uint8_t c3, Rgb* out, size_t n);
uint8_t brightnessFromAdc(uint32_t adc, uint32_t adcMax = ADC_MAX);  // LED_BRIGHT_MIN..MAX

// tick()마다 최대 perTick개 LED만, 채널당 최대 step씩 목표 쪽으로 옮긴다.
class LedFader {
 public:
  static const size_t kMaxLeds = 32;
  LedFader(size_t n, uint8_t step = 32, uint8_t perTick = 2)
      : n_(n > kMaxLeds ? kMaxLeds : n), step_(step), perTick_(perTick) {}
  void setTarget(const Rgb* t);
  bool tick();  // 하나라도 바뀌면 true
  Rgb current(size_t i) const { return cur_[i]; }
  size_t size() const { return n_; }

 private:
  size_t n_;
  uint8_t step_, perTick_;
  Rgb cur_[kMaxLeds] = {};
  Rgb tgt_[kMaxLeds] = {};
};

}  // namespace lumiq
