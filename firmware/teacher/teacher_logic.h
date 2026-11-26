// teacher_logic.h : 교탁 집계 + 시리얼 출력 + 표시부 연결. teacher.ino와 호스트 시뮬레이터가 같이 쓴다.
#pragma once
#include <stdio.h>

#include "display.h"
#include "lumiq_core.hpp"

typedef void (*LineSink)(const char* line, void* ctx);

class TeacherLogic {
 public:
  TeacherLogic(IDisplay& d, LineSink sink, void* ctx, const uint8_t (*macs)[6], size_t n)
      : disp_(d), sink_(sink), ctx_(ctx), agg_(macs, n) {}

  void begin() {
    sink_("H,LUMIQ,1", ctx_);
    disp_.begin();
    disp_.clear();
  }

  // 큐에서 꺼낸 패킷 하나를 처리한다.
  lumiq::Verdict onPacket(const uint8_t mac[6], const uint8_t* data, size_t len) {
    lumiq::VoteResult r = agg_.handle(mac, data, len);
    char line[48];
    switch (r.verdict) {
      case lumiq::Verdict::Counted:
        lumiq::formatRLine(line, sizeof(line), r.stage, r.counts);
        sink_(line, ctx_);
        if (r.countsChanged) disp_.showCounts(r.counts[1], r.counts[2], r.counts[3]);
        disp_.showNewVote(r.stage);
        break;
      case lumiq::Verdict::Duplicate:
        sink_("# drop duplicate", ctx_);
        break;
      case lumiq::Verdict::NotAllowed:
        sink_("# drop not-registered", ctx_);
        break;
      default:  // MAC은 PC로 내보내지 않는다
        snprintf(line, sizeof(line), "# drop bad-%s", lumiq::decodeText(r.decode));
        sink_(line, ctx_);
        break;
    }
    return r.verdict;
  }

  void onReset() {
    agg_.clear();
    char line[16];
    lumiq::formatCLine(line, sizeof(line));
    sink_(line, ctx_);
    disp_.clear();
  }

  void tick(uint32_t nowMs) { disp_.update(nowMs); }
  void setBrightness(uint8_t b) { disp_.setBrightness(b); }
  const lumiq::Aggregator& aggregator() const { return agg_; }

 private:
  IDisplay& disp_;
  LineSink sink_;
  void* ctx_;
  lumiq::Aggregator agg_;
};
