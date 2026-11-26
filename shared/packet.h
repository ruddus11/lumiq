// packet.h : 학생 버튼과 교탁 장치가 공유하는 무선 메시지 (12바이트)
// 직렬화는 lumiq_core의 encodePacket/decodePacket이 little-endian으로 직접 한다.
// 이 구조체는 크기·필드 순서의 기준이고, 형식을 바꾸면 LUMIQ_VER를 올린다.
#pragma once
#include <stdint.h>

#define LUMIQ_MAGIC      0x4C   // 'L'
#define LUMIQ_VER        1
#define TYPE_RESPONSE    1
#define LUMIQ_PACKET_LEN 12

typedef struct __attribute__((packed)) {
  uint8_t  magic;    // 0x4C
  uint8_t  ver;      // 1
  uint8_t  type;     // 1 = 응답
  uint8_t  stage;    // 1..3
  uint16_t bootId;   // 전원이 처음 들어올 때 정한 난수
  uint16_t seq;      // 응답마다 +1, 재전송은 같은 값
  uint16_t vcapMv;   // 탱크 전압 mV, 모르면 0
  uint8_t  attempt;  // 0 = 처음, 1~3 = 재전송
  uint8_t  crc;      // 앞 11바이트의 CRC-8 (다항식 0x07, 초깃값 0)
} LumiqPacket;

#ifdef __cplusplus
static_assert(sizeof(LumiqPacket) == LUMIQ_PACKET_LEN, "LumiqPacket must be 12 bytes");
#endif
