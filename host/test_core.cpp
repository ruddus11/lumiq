// 호스트 단위시험. 외부 프레임워크 없이 자체 assert만 쓴다. 시간은 전부 가상 ms.
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "../firmware/teacher/teacher_logic.h"
#include "lumiq_core.hpp"
#include "lumiq_upload.hpp"

using namespace lumiq;

static int g_checks = 0, g_failedChecks = 0;
#define CHECK(c)                                                          \
  do {                                                                    \
    g_checks++;                                                           \
    if (!(c)) {                                                           \
      g_failedChecks++;                                                   \
      printf("  CHECK failed %s:%d: %s\n", __FILE__, __LINE__, #c);       \
    }                                                                     \
  } while (0)

typedef void (*TestFn)();
struct TestCase { const char* name; TestFn fn; };
static std::vector<TestCase>& registry() {
  static std::vector<TestCase> r;
  return r;
}
struct Reg { Reg(const char* n, TestFn f) { registry().push_back({n, f}); } };
#define TEST(name) static void name(); static Reg reg_##name(#name, name); static void name()

static const uint8_t MACS[6][6] = {
    {2, 0, 0, 0, 0, 1}, {2, 0, 0, 0, 0, 2}, {2, 0, 0, 0, 0, 3},
    {2, 0, 0, 0, 0, 4}, {2, 0, 0, 0, 0, 5}, {2, 0, 0, 0, 0, 6}};
static const uint8_t STRANGER[6] = {2, 0, 0, 0, 0, 99};

struct Pkt { uint8_t b[LUMIQ_PACKET_LEN]; };
static Pkt mk(uint8_t stage, uint16_t boot, uint16_t seq, uint8_t attempt = 0, uint16_t vcap = 0) {
  PacketFields f;
  f.stage = stage; f.bootId = boot; f.seq = seq; f.attempt = attempt; f.vcapMv = vcap;
  Pkt p;
  encodePacket(f, p.b);
  return p;
}
static VoteResult feed(Aggregator& a, int who, const Pkt& p) { return a.handle(MACS[who], p.b, sizeof(p.b)); }

// ---- 클릭 분류: 엣지 목록으로 가상 타임라인을 만든다 ----
struct Edge { uint32_t t; bool pressed; };
struct ClickRun { bool finished; bool held; uint8_t stage; uint32_t doneAt; };
static ClickRun runClicks(const std::vector<Edge>& edges, bool wakePressedAtZero = true, uint32_t endMs = 9000) {
  auto level = [&](uint32_t t) {
    bool lv = wakePressedAtZero;
    for (const Edge& e : edges) if (e.t <= t) lv = e.pressed;
    return lv;
  };
  ClickClassifier c;
  c.begin(0, level(0));
  for (uint32_t t = 1; t <= endMs; t++) {
    c.update(t, level(t));
    if (c.finished()) return {true, c.held(), c.stage(), t};
  }
  return {false, false, 0, endMs};
}
// n번 누름: 매 클릭 80ms 누르고 120ms 뗌. 첫 누름은 0에서 시작(깨운 누름).
static std::vector<Edge> clicks(int n, uint32_t period = 200, uint32_t down = 80) {
  std::vector<Edge> e;
  for (int i = 0; i < n; i++) {
    e.push_back({(uint32_t)i * period, true});
    e.push_back({(uint32_t)i * period + down, false});
  }
  return e;
}

TEST(click_single) {
  ClickRun r = runClicks(clicks(1));
  CHECK(r.finished && !r.held && r.stage == 1);
  CHECK(r.doneAt == 80 + CLICK_GAP_MS);  // 뗀 뒤 700ms
}
TEST(click_double) { CHECK(runClicks(clicks(2)).stage == 2); }
TEST(click_triple) { CHECK(runClicks(clicks(3)).stage == 3); }
TEST(click_cap_at_three) {
  CHECK(runClicks(clicks(4)).stage == 3);
  CHECK(runClicks(clicks(7)).stage == 3);
}
TEST(click_slow_presses_continue) {
  // 뗀 뒤 699ms 안에 다시 누르면 같은 입력으로 이어진다 (뗌 80, 재누름 770)
  std::vector<Edge> e = {{0, true}, {80, false}, {770, true}, {850, false}};
  CHECK(runClicks(e).stage == 2);
}
TEST(click_gap_boundary) {
  std::vector<Edge> e = {{0, true}, {80, false}};
  ClickClassifier c;
  c.begin(0, true);
  for (uint32_t t = 1; t < 80 + CLICK_GAP_MS; t++) c.update(t, t < 80);
  CHECK(!c.finished());
  c.update(80 + CLICK_GAP_MS, false);
  CHECK(c.finished() && c.stage() == 1);
}
TEST(click_short_glitch_ignored) {
  // 뗀 뒤 10ms짜리 튐: 새 누름이 아님
  std::vector<Edge> e = {{0, true}, {80, false}, {300, true}, {310, false}};
  CHECK(runClicks(e).stage == 1);
}
TEST(click_bounce_during_press_ignored) {
  // 누르는 중 7ms 끊김은 뗌이 아님
  std::vector<Edge> e = {{0, true}, {5, false}, {12, true}, {100, false}};
  ClickRun r = runClicks(e);
  CHECK(r.stage == 1);
  CHECK(r.doneAt == 100 + CLICK_GAP_MS);
}
TEST(click_wake_press_already_released) {
  // 깨어나는 사이 이미 뗀 짧은 누름도 1번으로 센다
  ClickRun r = runClicks({{0, false}}, true);
  CHECK(r.finished && r.stage == 1);
  CHECK(r.doneAt == CLICK_GAP_MS);
}
TEST(click_held_is_aborted) {
  ClickRun r = runClicks({{0, true}});
  CHECK(r.finished && r.held && r.stage == 0);
  CHECK(r.doneAt == HOLD_LIMIT_MS);
}
TEST(click_time_wraparound) {
  ClickClassifier c;
  uint32_t t0 = 0xFFFFFFF0u;
  c.begin(t0, true);
  for (uint32_t i = 1; i <= 100 && !c.finished(); i++) c.update(t0 + i, false);
  for (uint32_t i = 101; i <= 2000 && !c.finished(); i++) c.update(t0 + i, false);
  CHECK(c.finished() && c.stage() == 1);
}
TEST(retry_delays) {
  CHECK(retryDelayMs(0) == 30 && retryDelayMs(1) == 60 && retryDelayMs(2) == 120);
}

// ---- 디바운서 (초기화 버튼 50ms) ----
TEST(debouncer_reset_button) {
  Debouncer d(RESET_DEBOUNCE_MS);
  d.init(false, 0);
  bool changed = false;
  for (uint32_t t = 0; t < 40; t++) changed |= d.update(t, true);  // 40ms 눌림: 무시
  CHECK(!changed);
  d.update(40, false);
  for (uint32_t t = 100; t < 149; t++) changed |= d.update(t, true);
  CHECK(!changed);
  CHECK(d.update(150, true) && d.stable());
  CHECK(!d.update(151, true));  // 에지는 한 번만
}

// ---- 패킷 ----
TEST(packet_size_and_crc_vector) {
  CHECK(sizeof(LumiqPacket) == 12);
  const uint8_t v[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
  CHECK(crc8(v, sizeof(v)) == 0xF4);  // CRC-8 표준 검사값 (poly 0x07)
  CHECK(crc8(nullptr, 0) == 0);
}
TEST(packet_roundtrip) {
  PacketFields f;
  f.stage = 3; f.bootId = 0xBEEF; f.seq = 0x0102; f.vcapMv = 4321; f.attempt = 2;
  uint8_t b[12];
  encodePacket(f, b);
  CHECK(b[0] == 0x4C && b[1] == 1 && b[2] == 1 && b[3] == 3);
  CHECK(b[4] == 0xEF && b[5] == 0xBE);  // little-endian
  CHECK(b[6] == 0x02 && b[7] == 0x01);
  CHECK(b[11] == crc8(b, 11));
  PacketFields g;
  CHECK(decodePacket(b, 12, g) == DecodeStatus::Ok);
  CHECK(g.stage == 3 && g.bootId == 0xBEEF && g.seq == 0x0102 && g.vcapMv == 4321 && g.attempt == 2);
  LumiqPacket raw;  // 구조체 배치도 같은 바이트여야 한다(little-endian 호스트/보드)
  memcpy(&raw, b, 12);
  CHECK(raw.bootId == 0xBEEF && raw.seq == 0x0102 && raw.crc == b[11]);
}
TEST(packet_rejects_bad_crc) {
  Pkt p = mk(2, 1, 1);
  PacketFields g;
  for (int i = 0; i < 11; i++) {  // 어느 바이트가 깨져도 거부
    Pkt q = p;
    q.b[i] ^= 0x10;
    CHECK(decodePacket(q.b, 12, g) != DecodeStatus::Ok);
  }
  Pkt q = p;
  q.b[11] ^= 1;
  CHECK(decodePacket(q.b, 12, g) == DecodeStatus::BadCrc);
}
TEST(packet_rejects_magic_ver_type_stage_len) {
  PacketFields g;
  auto refresh = [](Pkt& p) { p.b[11] = crc8(p.b, 11); };
  Pkt p = mk(1, 1, 1);
  p.b[0] = 0x4D; refresh(p);
  CHECK(decodePacket(p.b, 12, g) == DecodeStatus::BadMagic);
  p = mk(1, 1, 1); p.b[1] = 2; refresh(p);
  CHECK(decodePacket(p.b, 12, g) == DecodeStatus::BadVersion);
  p = mk(1, 1, 1); p.b[2] = 9; refresh(p);
  CHECK(decodePacket(p.b, 12, g) == DecodeStatus::BadType);
  for (uint8_t s : {0, 4, 255}) {
    p = mk(1, 1, 1); p.b[3] = s; refresh(p);
    CHECK(decodePacket(p.b, 12, g) == DecodeStatus::BadStage);
  }
  p = mk(1, 1, 1);
  CHECK(decodePacket(p.b, 11, g) == DecodeStatus::BadLength);
  CHECK(decodePacket(p.b, 13, g) == DecodeStatus::BadLength);
  CHECK(decodePacket(nullptr, 12, g) == DecodeStatus::BadLength);
}
TEST(packet_attempt_changes_crc) {
  CHECK(mk(1, 5, 5, 0).b[11] != mk(1, 5, 5, 1).b[11]);
}

// ---- 허용 목록 ----
TEST(allowlist) {
  CHECK(findAllowed(MACS[0], MACS, 6) == 0);
  CHECK(findAllowed(MACS[5], MACS, 6) == 5);
  CHECK(findAllowed(STRANGER, MACS, 6) == -1);
  const uint8_t zero[6] = {0};
  const uint8_t placeholder[6][6] = {};
  CHECK(findAllowed(zero, MACS, 6) == -1);
  CHECK(findAllowed(zero, placeholder, 6) == -1);  // 0.0.0.0.0.0 은 미등록
  CHECK(findAllowed(MACS[0], placeholder, 6) == -1);
  CHECK(macIsZero(zero) && !macIsZero(MACS[0]));
  CHECK(findAllowed(TEACHER_MAC, STUDENT_MACS, NUM_STUDENTS) == -1);  // 펌웨어 기본값은 전부 거부
}

// ---- 집계 ----
static void countsEq(const VoteResult& r, int a, int b, int c) {
  CHECK(r.counts[1] == a && r.counts[2] == b && r.counts[3] == c);
}
TEST(agg_three_students) {
  Aggregator a(MACS, 6);
  feed(a, 0, mk(1, 10, 1));
  feed(a, 1, mk(2, 11, 1));
  VoteResult r = feed(a, 2, mk(3, 12, 1));
  CHECK(r.verdict == Verdict::Counted && r.stage == 3);
  countsEq(r, 1, 1, 1);
}
TEST(agg_dup_same_seq_counts_once) {
  Aggregator a(MACS, 6);
  VoteResult r1 = feed(a, 0, mk(2, 10, 1, 0));
  VoteResult r2 = feed(a, 0, mk(2, 10, 1, 0));  // 완전히 같은 패킷
  VoteResult r3 = feed(a, 0, mk(2, 10, 1, 1));  // attempt만 다른 재전송
  VoteResult r4 = feed(a, 0, mk(2, 10, 1, 3));
  CHECK(r1.verdict == Verdict::Counted);
  CHECK(r2.verdict == Verdict::Duplicate && r3.verdict == Verdict::Duplicate && r4.verdict == Verdict::Duplicate);
  countsEq(r4, 0, 1, 0);
}
TEST(agg_same_seq_other_student_is_not_dup) {
  Aggregator a(MACS, 6);
  feed(a, 0, mk(1, 10, 1));
  VoteResult r = feed(a, 1, mk(1, 10, 1));
  CHECK(r.verdict == Verdict::Counted);
  countsEq(r, 2, 0, 0);
}
TEST(agg_new_boot_same_seq_is_new_vote) {
  Aggregator a(MACS, 6);
  feed(a, 0, mk(1, 10, 1));
  VoteResult r = feed(a, 0, mk(2, 11, 1));  // 재부팅: bootId만 다름
  CHECK(r.verdict == Verdict::Counted);
  countsEq(r, 0, 1, 0);
}
TEST(agg_revote_replaces) {
  Aggregator a(MACS, 6);
  feed(a, 0, mk(1, 10, 1));
  VoteResult r = feed(a, 0, mk(2, 10, 2));
  CHECK(r.verdict == Verdict::Counted && r.countsChanged);
  countsEq(r, 0, 1, 0);  // 1은 0, 2는 1
  r = feed(a, 0, mk(2, 10, 3));  // 같은 단계를 다시: 표 수 그대로
  CHECK(r.verdict == Verdict::Counted && !r.countsChanged);
  countsEq(r, 0, 1, 0);
}
TEST(agg_clear) {
  Aggregator a(MACS, 6);
  feed(a, 0, mk(1, 10, 1));
  feed(a, 1, mk(3, 11, 1));
  a.clear();
  uint8_t c[4];
  a.counts(c);
  CHECK(c[1] == 0 && c[2] == 0 && c[3] == 0);
  VoteResult r = feed(a, 0, mk(2, 10, 2));  // 새 라운드 첫 표
  CHECK(r.verdict == Verdict::Counted);
  countsEq(r, 0, 1, 0);
}
TEST(agg_late_retransmit_after_clear_is_ignored) {
  Aggregator a(MACS, 6);
  feed(a, 0, mk(1, 10, 1, 0));
  a.clear();
  VoteResult r = feed(a, 0, mk(1, 10, 1, 2));
  CHECK(r.verdict == Verdict::Duplicate);
  countsEq(r, 0, 0, 0);
}
TEST(agg_rejects_unregistered_and_bad) {
  Aggregator a(MACS, 6);
  VoteResult r = a.handle(STRANGER, mk(1, 1, 1).b, 12);
  CHECK(r.verdict == Verdict::NotAllowed);
  countsEq(r, 0, 0, 0);
  Pkt p = mk(1, 1, 1);
  p.b[11] ^= 0xFF;
  CHECK(feed(a, 0, p).verdict == Verdict::BadCrc);
  p = mk(1, 1, 1); p.b[0] = 0;
  CHECK(feed(a, 0, p).verdict == Verdict::BadFormat);
  CHECK(a.handle(MACS[0], p.b, 5).verdict == Verdict::BadFormat);
  uint8_t c[4];
  a.counts(c);
  CHECK(c[1] + c[2] + c[3] == 0);
}
TEST(agg_all_six_students) {
  Aggregator a(MACS, 6);
  VoteResult r;
  for (int i = 0; i < 6; i++) r = feed(a, i, mk(1 + i % 3, 20 + i, 1));
  countsEq(r, 2, 2, 2);
}
TEST(agg_rejected_packet_does_not_poison_dedup) {
  Aggregator a(MACS, 6);
  Pkt bad = mk(1, 10, 1);
  bad.b[11] ^= 1;
  feed(a, 0, bad);
  CHECK(feed(a, 0, mk(1, 10, 1)).verdict == Verdict::Counted);
  CHECK(a.handle(STRANGER, mk(1, 10, 1).b, 12).verdict == Verdict::NotAllowed);
}

// ---- 문자열 ----
TEST(format_lines) {
  char b[48];
  uint8_t c[4] = {0, 3, 1, 0};
  formatRLine(b, sizeof(b), 2, c);
  CHECK(std::string(b) == "R,2,3,1,0");
  formatCLine(b, sizeof(b));
  CHECK(std::string(b) == "C,0,0,0");
  formatTotalLine(b, sizeof(b), 2, 1, 1);
  CHECK(std::string(b) == "TOTAL 4");
  formatCountsLine(b, sizeof(b), 2, 1, 1);
  CHECK(std::string(b) == "1:2 2:1 3:1");
}

// ---- LED ----
TEST(led_targets_order_and_off) {
  Rgb t[16];
  ledTargets(2, 1, 1, t, 16);
  CHECK(t[0] == t[1] && t[0].g == 180);   // 노랑
  CHECK(t[2].g == 80 && t[2].r == 255);   // 주황
  CHECK(t[3].g == 0 && t[3].r == 255);    // 빨강
  for (int i = 4; i < 16; i++) CHECK(t[i] == (Rgb{0, 0, 0}));
  ledTargets(6, 6, 6, t, 4);  // 스틱보다 많아도 넘치지 않음
  CHECK(t[3].g == 180);
}
TEST(led_fader_is_gradual) {
  LedFader f(16, 32, 2);
  Rgb t[16];
  ledTargets(3, 2, 1, t, 16);
  f.setTarget(t);
  int ticks = 0;
  Rgb prev[16];
  while (true) {
    for (size_t i = 0; i < 16; i++) prev[i] = f.current(i);
    if (!f.tick()) break;
    ticks++;
    int changedLeds = 0;
    for (size_t i = 0; i < 16; i++) {
      Rgb c = f.current(i);
      if (c != prev[i]) {
        changedLeds++;
        CHECK(c.r - prev[i].r <= 32 && prev[i].r - c.r <= 32);
        CHECK(c.g - prev[i].g <= 32 && prev[i].g - c.g <= 32);
      }
    }
    CHECK(changedLeds <= 2);
    if (ticks > 200) break;
  }
  CHECK(ticks > 6 && ticks < 200);  // 한 번에 끝나지 않고, 끝은 난다
  for (size_t i = 0; i < 16; i++) CHECK(f.current(i) == t[i]);
}
TEST(brightness_mapping) {
  CHECK(brightnessFromAdc(0) == LED_BRIGHT_MIN);
  CHECK(brightnessFromAdc(ADC_MAX) == LED_BRIGHT_MAX);
  CHECK(brightnessFromAdc(99999) == LED_BRIGHT_MAX);
  uint8_t prev = 0;
  for (uint32_t a = 0; a <= ADC_MAX; a += 64) {
    uint8_t b = brightnessFromAdc(a);
    CHECK(b >= prev && b >= LED_BRIGHT_MIN && b <= LED_BRIGHT_MAX);
    prev = b;
  }
  CHECK(LED_BRIGHT_MAX * 4 <= 255 + 4);  // 25 % 상한
}

// ---- 교탁 로직 (표시부는 기록용 가짜) ----
struct RecDisplay : IDisplay {
  int begins = 0, counts = 0, votes = 0, clears = 0, brights = 0;
  uint8_t c1 = 0, c2 = 0, c3 = 0, lastStage = 0, lastBright = 0;
  void begin() override { begins++; }
  void showCounts(uint8_t a, uint8_t b, uint8_t c) override { counts++; c1 = a; c2 = b; c3 = c; }
  void showNewVote(uint8_t s) override { votes++; lastStage = s; }
  void setBrightness(uint8_t l) override { brights++; lastBright = l; }
  void clear() override { clears++; c1 = c2 = c3 = 0; }
  void update(uint32_t) override {}
};
static void collect(const char* line, void* ctx) { ((std::vector<std::string>*)ctx)->push_back(line); }

TEST(teacher_logic_serial_and_display) {
  RecDisplay d;
  std::vector<std::string> out;
  TeacherLogic t(d, collect, &out, MACS, 6);
  t.begin();
  CHECK(out.size() == 1 && out[0] == "H,LUMIQ,1");
  Pkt p1 = mk(1, 1, 1), p2 = mk(2, 2, 1), p1b = mk(1, 1, 1, 2);
  t.onPacket(MACS[0], p1.b, 12);
  t.onPacket(MACS[1], p2.b, 12);
  t.onPacket(MACS[0], p1b.b, 12);  // 재전송
  CHECK(out[1] == "R,1,1,0,0" && out[2] == "R,2,1,1,0");
  CHECK(out[3].rfind("# ", 0) == 0);
  CHECK(out.size() == 4);
  CHECK(d.counts == 2 && d.c1 == 1 && d.c2 == 1 && d.votes == 2);
  Pkt p3 = mk(2, 1, 2);  // 같은 학생이 2로 교체
  t.onPacket(MACS[0], p3.b, 12);
  CHECK(out[4] == "R,2,0,2,0" && d.counts == 3 && d.c1 == 0 && d.c2 == 2);
  Pkt p4 = mk(2, 1, 3);  // 같은 단계 재누름: R은 나가지만 다시 그리지 않음
  t.onPacket(MACS[0], p4.b, 12);
  CHECK(out[5] == "R,2,0,2,0" && d.counts == 3 && d.votes == 4);
  t.onReset();
  CHECK(out[6] == "C,0,0,0" && d.clears == 2);  // begin 때 1번 + 초기화 1번
  t.onPacket(STRANGER, mk(1, 9, 1).b, 12);
  CHECK(out.back() == "# drop not-registered");
  for (const std::string& s : out) CHECK(s.find("02:00") == std::string::npos);
  t.setBrightness(40);
  CHECK(d.lastBright == 40);
}

// ---- ThingSpeak 업로드 순수 로직 ----
TEST(upload_pacer_backoff_and_recovery) {
  UploadPacer p;
  CHECK(!p.due(0));  // dirty 아님
  p.markDirty();
  CHECK(p.due(0));
  p.beginAttempt();
  p.onResult(false, 1000);
  CHECK(p.intervalMs() == 20000);  // 첫 실패 뒤 대기 20s
  CHECK(!p.due(1000 + 19999) && p.due(1000 + 20000));
  uint32_t t = 1000;
  const uint32_t expect[] = {40000, 80000, 160000, 300000, 300000};
  for (uint32_t e : expect) {
    t += p.intervalMs();
    p.onResult(false, t);
    CHECK(p.intervalMs() == e);
  }
  p.onResult(true, t + 1);
  CHECK(p.intervalMs() == CLOUD_UPLOAD_INTERVAL_MS);
  CHECK(!p.dirty());  // beginAttempt 없이도 성공하면 보낸 것으로 본다
  CHECK(!p.due(t + 1 + 1000000));
}

TEST(upload_pacer_min_gap_and_dirty) {
  UploadPacer p;
  p.markDirty();
  p.onResult(true, 5000);
  p.markDirty();
  CHECK(!p.due(5000 + 14999));
  CHECK(!p.due(5000 + 19999));
  CHECK(p.due(5000 + 20000));
  // 어떤 결과 순서에서도 시도 간 간격은 15초 이상
  for (int i = 0; i < 12; i++) {
    CHECK(p.intervalMs() >= 15000);
    p.onResult(i % 5 == 4, 100000 + i);
  }
  // 시도 중에 새 변경이 오면 성공해도 dirty가 남는다
  UploadPacer q;
  q.markDirty();
  q.beginAttempt();
  q.markDirty();
  q.onResult(true, 0);
  CHECK(q.dirty());
}

TEST(upload_pacer_uint32_wrap) {
  UploadPacer p;
  p.markDirty();
  uint32_t t0 = 0xFFFFFFFFu - 5000;  // 곧 wrap
  p.onResult(false, t0);             // 첫 실패 뒤 대기 20s
  p.markDirty();
  CHECK(!p.due(t0 + 19999));         // wrap 지나서도 20s 전엔 아님
  CHECK(!p.due(5000));
  CHECK(p.due(t0 + 20000));
}

TEST(upload_body_format) {
  char b[128];
  int n = formatUploadBody(b, sizeof(b), "TESTKEY", 3, 2, 1, 4);
  CHECK(n > 0);
  CHECK(std::string(b) == "api_key=TESTKEY&field1=3&field2=2&field3=1&field4=6&field5=4");
  CHECK((size_t)n == strlen(b));
  n = formatUploadBody(b, sizeof(b), "TESTKEY", 0, 0, 0, 1);
  CHECK(std::string(b) == "api_key=TESTKEY&field1=0&field2=0&field3=0&field4=0&field5=1");
  n = formatUploadBody(b, sizeof(b), "TESTKEY", 255, 255, 255, 65535);
  CHECK(std::string(b).find("field4=765&field5=65535") != std::string::npos);
  // 식별 정보 없음: api_key와 field1..5 외의 키가 없다
  formatUploadBody(b, sizeof(b), "TESTKEY", 1, 2, 3, 2);
  std::string s(b);
  size_t pos = 0;
  int parts = 0;
  while (pos <= s.size()) {
    size_t amp = s.find('&', pos);
    std::string kv = s.substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
    std::string key = kv.substr(0, kv.find('='));
    CHECK(key == "api_key" || (key.size() == 6 && key.compare(0, 5, "field") == 0 && key[5] >= '1' && key[5] <= '5'));
    parts++;
    if (amp == std::string::npos) break;
    pos = amp + 1;
  }
  CHECK(parts == 6);
  // 버퍼 부족: 잘린 본문 대신 실패
  char small[20];
  CHECK(formatUploadBody(small, sizeof(small), "TESTKEY", 1, 2, 3, 2) < 0);
  CHECK(formatUploadBody(b, 60, "TESTKEY", 1, 2, 3, 2) < 0);  // 본문 60자 + NUL = 61 필요
  CHECK(formatUploadBody(b, 61, "TESTKEY", 1, 2, 3, 2) == 60);
  CHECK(formatUploadBody(b, sizeof(b), "", 1, 2, 3, 2) < 0);
  CHECK(formatUploadBody(b, sizeof(b), "BAD&KEY", 1, 2, 3, 2) < 0);
  CHECK(formatUploadBody(b, 0, "TESTKEY", 1, 2, 3, 2) < 0);
}

TEST(upload_response_parse) {
  CHECK(parseUploadResponse(200, "1"));
  CHECK(parseUploadResponse(200, "123456"));
  CHECK(parseUploadResponse(200, "42\r\n"));
  CHECK(!parseUploadResponse(200, "0"));
  CHECK(!parseUploadResponse(200, "000"));
  CHECK(!parseUploadResponse(200, ""));
  CHECK(!parseUploadResponse(200, nullptr));
  CHECK(!parseUploadResponse(200, "abc"));
  CHECK(!parseUploadResponse(200, "-5"));
  CHECK(!parseUploadResponse(200, "1.5"));
  CHECK(!parseUploadResponse(200, "12x"));
  CHECK(!parseUploadResponse(429, "5"));
  CHECK(!parseUploadResponse(500, "5"));
  CHECK(!parseUploadResponse(-1, ""));
  CHECK(!parseUploadResponse(-11, "5"));
}

int main() {
  int failed = 0, n = (int)registry().size();
  for (const TestCase& tc : registry()) {
    int before = g_failedChecks;
    tc.fn();
    if (g_failedChecks != before) {
      failed++;
      printf("FAIL %s\n", tc.name);
    }
  }
  if (failed) {
    printf("FAILED %d/%d (checks: %d)\n", failed, n, g_checks);
    return 1;
  }
  printf("PASSED %d/%d (checks: %d)\n", n, n, g_checks);
  return 0;
}
