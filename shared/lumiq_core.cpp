#include "lumiq_core.hpp"

#include <stdio.h>
#include <string.h>

namespace lumiq {

uint8_t crc8(const uint8_t* data, size_t len) {
  uint8_t crc = 0;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (int b = 0; b < 8; b++) crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x07) : (uint8_t)(crc << 1);
  }
  return crc;
}

static void put16(uint8_t* p, uint16_t v) {
  p[0] = (uint8_t)(v & 0xFF);
  p[1] = (uint8_t)(v >> 8);
}
static uint16_t get16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }

void encodePacket(const PacketFields& f, uint8_t out[LUMIQ_PACKET_LEN]) {
  out[0] = LUMIQ_MAGIC;
  out[1] = LUMIQ_VER;
  out[2] = TYPE_RESPONSE;
  out[3] = f.stage;
  put16(out + 4, f.bootId);
  put16(out + 6, f.seq);
  put16(out + 8, f.vcapMv);
  out[10] = f.attempt;
  out[11] = crc8(out, LUMIQ_PACKET_LEN - 1);
}

DecodeStatus decodePacket(const uint8_t* d, size_t len, PacketFields& out) {
  if (!d || len != LUMIQ_PACKET_LEN) return DecodeStatus::BadLength;
  if (d[0] != LUMIQ_MAGIC) return DecodeStatus::BadMagic;
  if (d[1] != LUMIQ_VER) return DecodeStatus::BadVersion;
  if (d[2] != TYPE_RESPONSE) return DecodeStatus::BadType;
  if (d[3] < 1 || d[3] > 3) return DecodeStatus::BadStage;
  if (d[11] != crc8(d, LUMIQ_PACKET_LEN - 1)) return DecodeStatus::BadCrc;
  out.stage = d[3];
  out.bootId = get16(d + 4);
  out.seq = get16(d + 6);
  out.vcapMv = get16(d + 8);
  out.attempt = d[10];
  return DecodeStatus::Ok;
}

const char* decodeText(DecodeStatus s) {
  switch (s) {
    case DecodeStatus::Ok: return "ok";
    case DecodeStatus::BadLength: return "length";
    case DecodeStatus::BadMagic: return "magic";
    case DecodeStatus::BadVersion: return "version";
    case DecodeStatus::BadType: return "type";
    case DecodeStatus::BadStage: return "stage";
    case DecodeStatus::BadCrc: return "crc";
  }
  return "?";
}

bool macIsZero(const uint8_t mac[6]) {
  for (int i = 0; i < 6; i++)
    if (mac[i]) return false;
  return true;
}

int findAllowed(const uint8_t mac[6], const uint8_t (*list)[6], size_t n) {
  if (macIsZero(mac)) return -1;
  for (size_t i = 0; i < n; i++)
    if (!macIsZero(list[i]) && memcmp(mac, list[i], 6) == 0) return (int)i;
  return -1;
}

// ---- Debouncer ----
void Debouncer::init(bool stable, uint32_t) {
  stable_ = stable;
  pending_ = false;
}

bool Debouncer::update(uint32_t now, bool raw) {
  if (raw == stable_) {
    pending_ = false;
    return false;
  }
  if (!pending_) {
    pending_ = true;
    since_ = now;
  }
  if ((uint32_t)(now - since_) >= ms_) {
    stable_ = raw;
    pending_ = false;
    changedAt_ = since_;
    return true;
  }
  return false;
}

// ---- ClickClassifier ----
void ClickClassifier::begin(uint32_t now, bool rawPressed) {
  state_ = State::Counting;
  deb_.init(true, now);  // 깨운 누름
  count_ = 1;
  pressedAt_ = now;
  releasedAt_ = now;
  update(now, rawPressed);
}

void ClickClassifier::update(uint32_t now, bool rawPressed) {
  if (state_ != State::Counting) return;
  if (deb_.update(now, rawPressed)) {
    if (deb_.stable()) {
      if (count_ < 255) count_++;
      pressedAt_ = deb_.changedAt();
    } else {
      releasedAt_ = deb_.changedAt();
    }
  }
  if (deb_.stable()) {
    if ((uint32_t)(now - pressedAt_) >= holdMs_) state_ = State::Held;
  } else if (!deb_.pending() && (uint32_t)(now - releasedAt_) >= gapMs_) {  // 새 누름 확인 중이면 기다림
    state_ = State::Done;
  }
}

uint8_t ClickClassifier::stage() const {
  if (state_ != State::Done) return 0;
  return count_ > 3 ? 3 : (uint8_t)count_;
}

// ---- Aggregator ----
Aggregator::Aggregator(const uint8_t (*macs)[6], size_t n) : n_(n > kMax ? kMax : n) {
  memset(macs_, 0, sizeof(macs_));
  for (size_t i = 0; i < n_; i++) memcpy(macs_[i], macs[i], 6);
}

VoteResult Aggregator::handle(const uint8_t mac[6], const uint8_t* data, size_t len) {
  VoteResult r;
  PacketFields f;
  r.decode = decodePacket(data, len, f);
  if (r.decode != DecodeStatus::Ok) {
    r.verdict = r.decode == DecodeStatus::BadCrc ? Verdict::BadCrc : Verdict::BadFormat;
    counts(r.counts);
    return r;
  }
  int idx = findAllowed(mac, macs_, n_);
  if (idx < 0) {
    r.verdict = Verdict::NotAllowed;
    counts(r.counts);
    return r;
  }
  if (hasLast_[idx] && lastBoot_[idx] == f.bootId && lastSeq_[idx] == f.seq) {
    r.verdict = Verdict::Duplicate;
    counts(r.counts);
    return r;
  }
  hasLast_[idx] = true;
  lastBoot_[idx] = f.bootId;
  lastSeq_[idx] = f.seq;
  r.countsChanged = vote_[idx] != f.stage;
  vote_[idx] = f.stage;  // 이전 표는 덮어써서 사라진다
  r.verdict = Verdict::Counted;
  r.stage = f.stage;
  counts(r.counts);
  return r;
}

void Aggregator::clear() { memset(vote_, 0, sizeof(vote_)); }

void Aggregator::counts(uint8_t out[4]) const {
  out[0] = out[1] = out[2] = out[3] = 0;
  for (size_t i = 0; i < n_; i++)
    if (vote_[i] >= 1 && vote_[i] <= 3) out[vote_[i]]++;
}

// ---- 문자열 ----
int formatRLine(char* buf, size_t cap, uint8_t stage, const uint8_t c[4]) {
  return snprintf(buf, cap, "R,%u,%u,%u,%u", stage, c[1], c[2], c[3]);
}
int formatCLine(char* buf, size_t cap) { return snprintf(buf, cap, "C,0,0,0"); }
int formatTotalLine(char* buf, size_t cap, uint8_t c1, uint8_t c2, uint8_t c3) {
  return snprintf(buf, cap, "TOTAL %u", c1 + c2 + c3);
}
int formatCountsLine(char* buf, size_t cap, uint8_t c1, uint8_t c2, uint8_t c3) {
  return snprintf(buf, cap, "1:%u 2:%u 3:%u", c1, c2, c3);
}

// ---- LED ----
void ledTargets(uint8_t c1, uint8_t c2, uint8_t c3, Rgb* out, size_t n) {
  static const Rgb kYellow = {255, 180, 0}, kOrange = {255, 80, 0}, kRed = {255, 0, 0}, kOff = {0, 0, 0};
  size_t i = 0;
  for (uint8_t k = 0; k < c1 && i < n; k++) out[i++] = kYellow;
  for (uint8_t k = 0; k < c2 && i < n; k++) out[i++] = kOrange;
  for (uint8_t k = 0; k < c3 && i < n; k++) out[i++] = kRed;
  while (i < n) out[i++] = kOff;
}

uint8_t brightnessFromAdc(uint32_t adc, uint32_t adcMax) {
  if (adcMax == 0) return LED_BRIGHT_MIN;
  if (adc > adcMax) adc = adcMax;
  return (uint8_t)(LED_BRIGHT_MIN + (uint32_t)(LED_BRIGHT_MAX - LED_BRIGHT_MIN) * adc / adcMax);
}

static uint8_t stepToward(uint8_t cur, uint8_t tgt, uint8_t step) {
  if (cur < tgt) return (uint8_t)((tgt - cur) > step ? cur + step : tgt);
  return (uint8_t)((cur - tgt) > step ? cur - step : tgt);
}

void LedFader::setTarget(const Rgb* t) {
  for (size_t i = 0; i < n_; i++) tgt_[i] = t[i];
}

bool LedFader::tick() {
  uint8_t moved = 0;
  bool any = false;
  for (size_t i = 0; i < n_ && moved < perTick_; i++) {
    if (cur_[i] == tgt_[i]) continue;
    cur_[i].r = stepToward(cur_[i].r, tgt_[i].r, step_);
    cur_[i].g = stepToward(cur_[i].g, tgt_[i].g, step_);
    cur_[i].b = stepToward(cur_[i].b, tgt_[i].b, step_);
    moved++;
    any = true;
  }
  return any;
}

}  // namespace lumiq
