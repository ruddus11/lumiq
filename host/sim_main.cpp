// 가짜 버튼 이벤트 시뮬레이터. 교탁과 같은 시리얼 형식을 stdout으로 낸다. 난수/실시간 의존 없음.
#include <stdio.h>
#include <string.h>

#include <vector>

#include "../firmware/teacher/teacher_logic.h"
#include "lumiq_core.hpp"

using namespace lumiq;

static const uint8_t MACS[6][6] = {
    {0x02, 0, 0, 0, 0, 1}, {0x02, 0, 0, 0, 0, 2}, {0x02, 0, 0, 0, 0, 3},
    {0x02, 0, 0, 0, 0, 4}, {0x02, 0, 0, 0, 0, 5}, {0x02, 0, 0, 0, 0, 6}};
static const uint8_t STRANGER[6] = {0x02, 0, 0, 0, 0, 0x63};

static void toStdout(const char* line, void*) { puts(line); }

struct Student {
  int id;
  uint16_t bootId;
  uint16_t seq = 0;
};

// 버튼 n번 누름을 가상 타임라인으로 만들어 분류기에 넣고, 확정 단계를 돌려준다.
static uint8_t pressTimes(int n) {
  ClickClassifier c;
  c.begin(0, true);
  for (uint32_t t = 1; t < 5000 && !c.finished(); t++) {
    bool down = false;
    for (int i = 0; i < n; i++) {
      uint32_t s = (uint32_t)i * 200;
      if (t >= s && t < s + 80) down = true;
    }
    c.update(t, down);
  }
  return c.stage();
}

// 학생이 n번 눌러 새 응답을 만든다. lostBefore번째 시도까지는 공중에서 유실된다고 가정한다.
static void respond(TeacherLogic& t, Student& s, int presses, int lostAttempts, int extraCopies) {
  uint8_t stage = pressTimes(presses);
  PacketFields f;
  f.stage = stage;
  f.bootId = s.bootId;
  f.seq = ++s.seq;
  for (uint8_t a = 0; a <= MAX_RETRY; a++) {
    f.attempt = a;
    uint8_t b[LUMIQ_PACKET_LEN];
    encodePacket(f, b);
    if ((int)a < lostAttempts) continue;  // 유실: 교탁은 못 받음
    t.onPacket(MACS[s.id], b, sizeof(b));
    for (int k = 0; k < extraCopies; k++) t.onPacket(MACS[s.id], b, sizeof(b));  // 같은 패킷이 또 도착
    break;  // 수신 확인이 되면 재전송 중단
  }
}

int main() {
  TeacherLogic t(nullDisplay(), toStdout, nullptr, MACS, 6);
  t.begin();
  puts("# sim start");

  Student s[6] = {{0, 0x1001}, {1, 0x1002}, {2, 0x1003}, {3, 0x1004}, {4, 0x1005}, {5, 0x1006}};

  respond(t, s[0], 1, 0, 0);  // A: 1단계                 -> R,1,1,0,0
  respond(t, s[1], 2, 0, 1);  // B: 2단계, 같은 패킷 중복   -> R,2,1,1,0 + # drop
  respond(t, s[2], 3, 2, 0);  // C: 3단계, 두 번 유실 후 attempt 2 -> R,3,1,1,1
  respond(t, s[0], 3, 0, 0);  // A: 1 -> 3 재투표         -> R,3,0,1,2
  respond(t, s[2], 5, 0, 0);  // C: 5번 눌러도 3, 단계 그대로 -> R,3,0,1,2

  uint8_t stranger[LUMIQ_PACKET_LEN];
  PacketFields f;
  f.stage = 2; f.bootId = 0x9999; f.seq = 1;
  encodePacket(f, stranger);
  t.onPacket(STRANGER, stranger, sizeof(stranger));  // 미등록 MAC
  uint8_t bad[LUMIQ_PACKET_LEN];
  encodePacket(f, bad);
  bad[11] ^= 0x5A;
  t.onPacket(MACS[3], bad, sizeof(bad));  // CRC 오류

  t.onReset();                // C,0,0,0
  respond(t, s[3], 1, 0, 0);  // D: 새 라운드             -> R,1,1,0,0
  respond(t, s[0], 2, 0, 0);  // A: 새 라운드, 2단계       -> R,2,1,1,0
  puts("# sim end");
  return 0;
}
