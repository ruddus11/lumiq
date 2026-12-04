// cloud_upload.h : ThingSpeak 2차 로그 (Arduino 전용). 네트워크는 별도 태스크에서만 한다.
// secrets.h 가 없거나 자리표시자면 완전히 꺼진 상태("disabled")이고 Wi-Fi를 켜 보지도 않는다.
#pragma once
#include <stddef.h>
#include <stdint.h>

// setup()에서 WiFi.mode(WIFI_STA)와 채널 고정 뒤에 한 번 부른다.
void cloudBegin();

// 메인 루프용. 스냅샷 복사와 dirty 표시만 한다. 블로킹/네트워크 없음.
// counts[1..3] 사용 (Aggregator::counts 형식), round = 초기화 횟수 + 1.
void cloudPublish(const uint8_t counts[4], uint16_t round);

// 상태가 바뀌었을 때만 true 와 함께 "# cloud ..." 한 줄을 buf에 쓴다. 시리얼 출력은 메인 루프가 한다.
bool cloudTakeStatusChange(char* buf, size_t cap);
