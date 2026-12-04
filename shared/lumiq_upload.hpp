// lumiq_upload.hpp : ThingSpeak 업로드의 순수 로직(간격 조절, 본문 만들기, 응답 해석).
// Arduino 헤더에 의존하지 않아 호스트에서 시험한다. 올리는 값은 집계 숫자뿐이다.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "config.h"

namespace lumiq {

// 마지막 상태만 올린다(큐 없음). 성공 20s. 실패 뒤 대기는 20s, 40s, 80s, 160s, 상한 CLOUD_BACKOFF_MAX_MS 순서.
// 스레드 안전하지 않다: 호출하는 쪽이 잠금으로 감싼다.
class UploadPacer {
 public:
  static constexpr uint32_t kMinGapMs = 15000;  // ThingSpeak 무료 계정 한도

  void markDirty() { dirtyGen_++; }

  bool dirty() const { return dirtyGen_ != sentGen_; }

  // 시도 시작 시점의 상태를 기억한다. 시도 중 markDirty가 또 오면 성공해도 dirty가 남는다.
  void beginAttempt() {
    inflightGen_ = dirtyGen_;
    hasInflight_ = true;
  }

  // dirty이고 직전 시도로부터 현재 간격이 지났으면 true. uint32 wrap에 안전한 뺄셈 비교.
  bool due(uint32_t nowMs) const {
    if (!dirty()) return false;
    if (!attempted_) return true;
    return (uint32_t)(nowMs - lastAttemptMs_) >= gap();
  }

  void onResult(bool ok, uint32_t nowMs) {
    attempted_ = true;
    lastAttemptMs_ = nowMs;
    if (ok) {
      sentGen_ = hasInflight_ ? inflightGen_ : dirtyGen_;
      waitMs_ = nextMs_ = CLOUD_UPLOAD_INTERVAL_MS;
    } else {
      waitMs_ = nextMs_;  // 이번 대기는 현재 값, 그다음 실패에 대비해 두 배로 올린다
      uint32_t next = nextMs_ * 2;
      nextMs_ = (next > CLOUD_BACKOFF_MAX_MS || next < nextMs_) ? (uint32_t)CLOUD_BACKOFF_MAX_MS : next;
    }
    hasInflight_ = false;
  }

  // 다음 시도까지의 현재 대기(due가 쓰는 값)
  uint32_t intervalMs() const { return waitMs_; }

 private:
  uint32_t gap() const { return waitMs_ < kMinGapMs ? kMinGapMs : waitMs_; }

  uint32_t dirtyGen_ = 0, sentGen_ = 0, inflightGen_ = 0;
  uint32_t lastAttemptMs_ = 0;
  uint32_t waitMs_ = CLOUD_UPLOAD_INTERVAL_MS;
  uint32_t nextMs_ = CLOUD_UPLOAD_INTERVAL_MS;
  bool attempted_ = false;
  bool hasInflight_ = false;
};

// 본문: api_key=<키>&field1=<c1>&field2=<c2>&field3=<c3>&field4=<합>&field5=<라운드>
// 반환: 길이(>0). 버퍼 부족, 빈 키, 영숫자 아닌 키 문자는 -1 (잘린 본문은 절대 돌려주지 않는다).
inline int formatUploadBody(char* buf, size_t cap, const char* apiKey, uint8_t c1, uint8_t c2, uint8_t c3,
                            uint16_t round) {
  if (!buf || cap == 0 || !apiKey || !*apiKey) return -1;
  for (const char* p = apiKey; *p; p++) {
    bool ok = (*p >= '0' && *p <= '9') || (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z');
    if (!ok) return -1;
  }
  int n = snprintf(buf, cap, "api_key=%s&field1=%u&field2=%u&field3=%u&field4=%u&field5=%u", apiKey,
                   (unsigned)c1, (unsigned)c2, (unsigned)c3, (unsigned)c1 + c2 + c3, (unsigned)round);
  if (n <= 0 || (size_t)n >= cap) {
    buf[0] = '\0';
    return -1;
  }
  return n;
}

// /update 응답: HTTP 200 이고 본문이 1 이상의 정수일 때만 성공. "0", 빈 본문, 비정수, 그 외 상태는 실패.
inline bool parseUploadResponse(int httpStatus, const char* body) {
  if (httpStatus != 200 || !body) return false;
  while (*body == ' ' || *body == '\r' || *body == '\n' || *body == '\t') body++;
  size_t digits = 0;
  bool nonzero = false;
  const char* p = body;
  for (; *p >= '0' && *p <= '9'; p++) {
    digits++;
    if (*p != '0') nonzero = true;
  }
  if (digits == 0 || digits > 12) return false;
  while (*p == ' ' || *p == '\r' || *p == '\n' || *p == '\t') p++;
  if (*p != '\0') return false;
  return nonzero;
}

}  // namespace lumiq
