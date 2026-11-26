# 루미Q 소프트웨어

원버튼 실시간 수업 이해도 피드백. 규칙의 기준은 `../guide.md`의 「개발자 명세」이다.
보드 없이 맥에서 핵심 로직과 로거를 먼저 시험하고, 보드가 오면 아래 목록만 확인한다.

## 폴더

```
shared/    packet.h(12바이트+CRC-8), config.h(핀·MAC·상수), lumiq_core.{hpp,cpp}(순수 C++17)
firmware/student/   학생 버튼 (ESP32-C3)
firmware/teacher/   교탁 (NodeMCU-32S): display.h(인터페이스), display_hw.cpp(OLED+WS2812B),
                    display_null.cpp(호스트용), teacher_logic.h(집계+시리얼+표시 연결, 보드와 시뮬레이터 공용)
pc/lumiq_logger.py  시리얼 -> CSV
host/      test_core.cpp(단위시험), sim_main.cpp(시뮬레이터), run_host_tests.sh
tests/     test_logger.py (pytest)
```

## 시험 실행

```
make verify      # 단위시험 + 시뮬레이터 + pytest(venv 자동 생성) + 두 스케치 컴파일
make test        # 호스트 단위시험만 (PASSED n/n)
make sim         # 시뮬레이터 출력 보기 (H,LUMIQ,1 / R / C 줄)
make pytest      # 로거 시험
make arduino     # arduino-cli 컴파일 (student, teacher)
```

arduino-cli는 `--library shared`로 shared/를 잡는다. 학생 보드 옵션은 `esp32:esp32:esp32c3:CDCOnBoot=cdc`이다.
`--build-property build.extra_flags=-DARDUINO_USB_CDC_ON_BOOT=1`로 덮어쓰면 코어 자체가 컴파일되지 않아(`USBSerial` 오류) 이 옵션으로 바꿨다.

로거 실행: `.venv/bin/python pc/lumiq_logger.py <포트> [--csv 경로]`, 시리얼 없이는 `--input 파일` 또는 `--stdio`.

## 정한 동작 (가이드에 없거나 해석한 부분)

- 응답이 정상 집계될 때마다 `R` 줄을 낸다. 같은 학생이 같은 단계를 다시 눌러 표 수가 안 변해도 낸다(OLED는 바뀔 때만 다시 그림).
- 재전송 중복 판정용 (bootId, seq)는 초기화 버튼 뒤에도 남긴다. 지연된 재전송이 새 라운드에 들어가지 않게 하기 위해서다. 표와 집계만 지운다.
- 버튼이 5초 넘게 눌린 채면 투표로 보지 않고 보내지 않는다(10초 타이머 잠들기).
- 뗀 뒤 700ms가 지나는 순간 새 누름을 확인 중(손떨림 30ms)이면 확정을 그 결과가 나올 때까지 미룬다.
- `R,<단계>,<1>,<2>,<3>`, `C,0,0,0`. CSV의 C 줄은 단계 칸이 비고 1~3단계 수는 0이다. 교탁은 MAC을 PC로 보내지 않는다(`#` 줄도 사유만).
- CSV 첫 줄은 열 이름(새 파일일 때만). 슬라이드 번호는 Windows + PowerPoint에서만 채우고 맥/리눅스는 빈 칸이다.

## 보드가 오면 확인할 것

1. 핀: 교탁 WS2812 DIN(기본 13), 초기화 버튼(기본 27), OLED I2C(SDA 21, SCL 22, 주소 0x3C). 가이드 핀맵 탭이 텍스트로 안 넘어와 가정한 값이므로 보드에서 확인한다. 확정된 값은 가변저항 P34, 알림 LED P26, 학생 BTN=3·LED_BTN=6·LED_OK=10.
2. MAC: 교탁은 부팅 시 `# MAC xx:xx:...`를 출력한다. `config.h`의 `TEACHER_MAC`, `STUDENT_MACS[6]`에 기입한다. 0.0.0.0.0.0은 미등록으로 거부되므로 기입 전에는 교탁이 모든 패킷을 버리고 학생은 보내지 않는다(실패 깜빡임).
3. USB CDC On Boot(학생 보드)와 시리얼 포트 이름.
4. 전력 실측: 대기전류(10 uA 이하), 1회 소비 에너지, 실내 수확, 무충전 10회.
5. 송신 8.5 dBm, 채널 1.
6. LED 밝기 상한(8~64)과 USB 전류.
7. 가이드 8번 시험표: 단계 인식 60회, 응답 1초, 10 m 98 %, 중복 없음, 눌린 채 10초, 무충전 10회, PC 재연결.
8. 보드 패키지 버전 기록 (이 컴퓨터는 esp32 3.3.12로 컴파일 확인).
