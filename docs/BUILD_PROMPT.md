# 루미Q 소프트웨어 구현 요청

당신은 맥에서 로컬로만 작업한다. 네트워크는 테스트용 pip 설치 외에 쓰지 마라. git push 하지 마라. git commit은 하지 마라(나중에 사람이 한다). 비밀키·자격증명을 만들지 마라.

## 작업 위치

모든 코드는 이 폴더에만 쓴다:

`/Users/gyeong-yeon/Documents/학교문서/마이크로프로세서/루미Q/code/`

스펙 원문(반드시 읽고 규칙을 맞춰라):

`/Users/gyeong-yeon/Documents/학교문서/마이크로프로세서/루미Q/guide.md`

특히 「개발자 명세 (펌웨어 · PC 프로그램)」, 학생 버튼 동작 규칙, 교탁 동작 규칙, packet.h, PC 프로그램 규칙, 시험 표를 따른다. 가이드의 코드는 뼈대이며 미검증이다. 동작 규칙은 지키되, 아래 추가 요구(CRC, 호스트 테스트, 디스플레이 인터페이스, 맥 로거)를 반영한다.

## 목표

보드 없이 소프트웨어를 먼저 완성하고, 나중에 하드웨어에 맞춘다. 호스트(맥)에서 핵심 로직 단위시험과 시뮬레이터→Python 로거 시험이 모두 통과해야 한다. 이 맥에는 이미 다음이 있다.

- g++ (Apple clang)
- Python 3.14
- arduino-cli 1.5.1
- esp32:esp32 코어 3.3.12
- 라이브러리: Adafruit NeoPixel, GFX, SSD1306, BusIO

프로젝트 안에 Python venv를 만들고 `pytest`, `pyserial`을 설치하라. (`requirements.txt`)

## 디렉터리 구조 (이대로)

```
code/
  README.md                 # 한국어
  Makefile
  requirements.txt
  shared/
    packet.h                # 공통 패킷 + CRC
    config.h                # MAC, 핀, 상수. 보드 도착 후 확인할 값을 주석으로 표시
    lumiq_core.hpp          # 순수 C++ 헤더(가능하면 header-only 또는 .cpp 분리)
    lumiq_core.cpp
  firmware/
    student/student.ino
    teacher/teacher.ino
    teacher/display.h       # 디스플레이 인터페이스만
    teacher/display_hw.cpp  # OLED + WS2812B 구현 (아두이노에서만 컴파일)
    teacher/display_null.cpp# 호스트/테스트용 빈 구현이 필요하면
  pc/
    lumiq_logger.py
  host/
    test_core.cpp           # g++ 단위시험 (자체 assert, 외부 프레임워크 불필요)
    sim_main.cpp            # 가짜 버튼 이벤트 시뮬레이터
    run_host_tests.sh
  tests/
    test_logger.py          # pytest
```

Arduino 스케치는 `shared/`를 include 할 수 있게 하라. 심볼릭 링크를 firmware 폴더에 두거나, 스케치 옆에서 `#include "../../shared/packet.h"`를 쓰거나, arduino-cli `--library`/`--build-property`로 shared를 넣어도 된다. `arduino-cli compile`이 실제로 성공해야 한다.

## 1) shared/packet.h

가이드의 12바이트 Packed 구조를 유지하되, 마지막 `reserved`를 **CRC-8**로 쓴다. 필드는 다음 순서로:

- magic 0x4C, ver 1, type 1, stage 1..3
- bootId u16, seq u16, vcapMv u16
- attempt u8
- crc u8  (앞 11바이트에 대한 CRC-8, 다항식 0x07)

`sizeof(LumiqPacket) == 12`가 되게 packed로 정의. encode 시 CRC를 채우고, decode 시 magic/ver/type/stage/CRC를 검사하는 함수는 `lumiq_core`에 둔다. 엔디안은 보드와 호스트가 같게(명시적으로 little-endian 직렬화를 권장) 한다.

`config.h`:

- WIFI 채널 1, CPU 80MHz, TX 8.5dBm, debounce 30ms, click gap 700ms, send timeout 200ms, max retry 3, hold 5000ms
- 학생 버튼 핀: BTN=3, LED_BTN=6, LED_OK=10. 깨우기는 GPIO3 LOW만. 버튼을 다른 핀으로 옮기지 말 것.
- 교탁 핀(가이드에 있는 것만 확정, 없는 것은 placeholder + 주석):
  - 밝기 가변저항 P34, 알림 LED P26
  - OLED는 ESP32 기본 I2C SDA=21, SCL=22로 두되 "보드에서 확인"
  - WS2812 DIN, 초기화 버튼 핀은 각각 13, 27을 기본값으로 두되 "가이드 핀맵 탭이 텍스트로 안 넘어왔으니 보드에서 확인"이라고 README와 주석에 적기
  - LED 16개, 밝기 8~64 (최대 25%)
- TEACHER_MAC, STUDENT_MACS[6] 는 `{0,0,0,0,0,0}` placeholder. allowlist 함수는 0.0.0.0.0.0 을 "아직 미등록"으로 보고 거부(또는 테스트 빌드에서만 통과)하게 하라. 호스트 시험용으로 테스트 MAC을 시뮬레이터/테스트에 넣고, 펌웨어 기본값은 보드 도착 후 채운다.
- 팀 기본 정책: 같은 학생이 다시 누르면 **앞 표를 지우고 새 단계로 교체**. ACK는 무선 칩 콜백(ESP_NOW_SEND_SUCCESS). 전압 감시 기본 끔(vcapMv=0).

## 2) 학생 버튼 펌웨어 (ESP32-C3, core 3.x)

`esp32:esp32:esp32c3`, USB CDC On Boot Enabled.

동작은 가이드 표 그대로:

- 첫 부팅(깨운 이유 없음): bootId 난수, seq=0, 무선 켜지 않고 즉시 sleep
- 타이머 깨움: 버튼 상태만 확인하고 보내지 않고 sleep
- GPIO 깨움: 그 누름을 1회로 치고 이후 누름을 700ms 조용하면 1~3 확정(4회 이상은 무시). debounce 30ms
- CPU 80MHz, 채널 1, 8.5dBm, 교탁 MAC 하나로만 송신
- 성공: 200ms 안 SEND_SUCCESS. 재전송 최대 3회, 대기 30→60→120ms, **seq는 유지**, attempt만 증가
- 결과 LED는 **무선을 끈 뒤에**: 성공 녹색 150ms 1회, 실패 버튼 LED 100ms×5
- sleep 전 버튼 뗌 확인 최대 5초. 여전히 눌려 있으면 10초 타이머 sleep. 아니면 GPIO3 LOW wakeup
- DEBUG 매크로가 0이면 시리얼 출력 없음
- ESP-NOW 콜백은 코어 3.x / ESP-IDF 5.5 분기 포함 (`esp_now_send_info_t` vs `const uint8_t *mac`)
- 공유기에 연결하지 않음

핵심 클릭 분류·패킷 인코드는 `lumiq_core`를 호출해서 펌웨어와 호스트 시험이 같은 코드를 쓰게 하라.

## 3) 교탁 펌웨어 (NodeMCU-32S)

FQBN `esp32:esp32:nodemcu-32s`.

- STA, 채널 1, AP 연결 없음. 시작 시 `H,LUMIQ,1`
- recv 콜백은 길이 확인 후 MAC+패킷을 큐(16)에 복사만. 꽉 차면 버림
- loop에서 검사: 12바이트, magic/ver/type/stage, CRC, allowlist(등록 6개 MAC만), 같은 MAC의 직전 (bootId,seq)면 중복 무시
- 라운드(초기화 버튼 사이)에서 학생 한 명 한 표. 다시 누르면 이전 단계를 줄이고 새 단계로 이동
- 시리얼: 집계 변경 시 `R,<stage>,<c1>,<c2>,<c3>` (방금 단계와 1·2·3 누적). 초기화 시 `C,0,0,0`. `#`는 사람용, PC는 저장 안 함
- OLED: 영어/숫자만, 예 `TOTAL 4` / `1:2 2:1 3:1`. 바뀔 때만 다시 그림
- LED 스틱: 학생 1명=LED 1개, 앞에서부터 1 노랑, 2 주황, 3 빨강, 나머지 끔. 밝기 제한. 색은 한 번에 전부 바꾸지 말고 단계적으로
- 알림 LED P26 150ms, 초기화 버튼 debounce 50ms
- delay는 10ms 이하
- **디스플레이는 인터페이스 뒤로:** `display.h`에 `showCounts`, `setBrightness`, `showNewVote`, `clear` 같은 순수 가상/함수 테이블. 하드웨어 구현은 `display_hw.cpp`에만 Adafruit 호출. 핵심 집계는 디스플레이 없이도 동작하고 시리얼을 뽑는다. 이 덕분에 로직을 호스트에서 시험할 수 있다.

집계/중복제거도 `lumiq_core`를 사용.

## 4) Python PC 로거

`pc/lumiq_logger.py`

- pyserial, 115200, 포트는 인자 또는 설정. 코드에 COM3를 하드코딩하지 말 것
- 끊기면 2초마다 재연결, 프로세스는 유지
- R, C 줄만 CSV. 열: 시각, 파일명, 슬라이드, 종류, 단계, 1단계 수, 2단계 수, 3단계 수. utf-8-sig, 매 줄 flush
- H, `#` 줄은 화면에만
- 슬라이드 번호: Windows에서만 pywin32 시도. 실패하거나 **맥/리눅스에서는 빈 칸**을 넣고 예외로 죽지 말 것. `import win32com`은 Windows에서만.
- 시험용으로 `--input 파일` 또는 `--stdio`로 시리얼 없이 줄을 읽을 수 있어야 한다. pytest가 이걸 사용한다.
- `--csv`로 출력 경로를 지정할 수 있게.

## 5) 보드 없는 검증 (필수, 맥에서 통과)

`lumiq_core`는 Arduino 헤더에 의존하지 않는 순수 C++17.

최소 단위시험 (`host/test_core.cpp`, `make test`):

- 클릭 분류: 1회, 2회, 3회, 4회는 3으로 캡, debounce보다 짧은 튐은 무시, gap 전 추가 누름은 이어짐
- 패킷: encode/decode 왕복, 잘못된 CRC/magic/stage 거부, sizeof==12
- 중복: 같은 MAC+bootId+seq는 한 번만 집계, attempt만 다른 재전송도 한 표
- 집계: 세 학생이 1,2,3 → 카운트 1,1,1. 한 학생이 1에서 2로 바꾸면 1은 0, 2는 1. clear 후 0
- allowlist에 없는 MAC 거부

실패 시 non-zero, 통과 시 `PASSED n/n`을 stdout에 출력.

시뮬레이터 `host/sim_main.cpp` / `make sim`:

- 가짜 버튼 이벤트를 재생(중복 패킷, 유실 후 재전송, 재투표 포함)
- 집계기를 통과시켜 교탁과 같은 시리얼 형식(`H,LUMIQ,1`로 시작, R/C 줄)을 stdout으로 출력
- 종료 코드 0

파이프 시험: 시뮬레이터 출력을 로거에 넣고 CSV를 pytest로 확인.

`tests/test_logger.py`:

- 시뮬레이터를 서브프로세스로 돌리거나, fixture로 시리얼 텍스트를 로거에 주입
- CSV 행·컬럼, 중복이 두 표로 안 늘어나는지, 재투표가 교체되는지, H/#가 저장 안 되는지, 맥에서 슬라이드 칸이 비는지

한 줄로 전부 돌릴 수 있게 Makefile 타깃 `make verify`를 만들어라. 예:

```
make test
python3 -m venv .venv && .venv/bin/pip install -r requirements.txt
.venv/bin/pytest -q
# 그리고 가능하면:
make arduino
```

`make arduino`는 두 스케치를 컴파일:

```
arduino-cli compile --fqbn esp32:esp32:esp32c3 --build-property "build.extra_flags=-DARDUINO_USB_CDC_ON_BOOT=1" firmware/student
arduino-cli compile --fqbn esp32:esp32:nodemcu-32s firmware/teacher
```

shared 헤더가 안 잡히면 `--library shared` 또는 스케치 폴더에 헤더를 복사/링크하는 방식으로 고쳐서 **실제로 성공**시켜라. 실패하면 오류를 고치고, 정말 안 되면 README에 정확한 오류를 적어라. 이 맥에는 코어와 라이브러리가 이미 있다.

## 6) README.md (한국어, 짧게)

- 폴더 구조
- 테스트 실행 방법 (`make verify`)
- 보드가 오면 확인할 것: 핀(특히 교탁 DIN·초기화 버튼·I2C), 교탁/학생 MAC을 config.h에 기입, USB CDC, 전력 실측(대기전류, 1회 소비, 실내 수확, 무충전 10회), 전송 8.5dBm/채널 1, LED 밝기 상한, 가이드 8번 시험표

코드 주석은 필요한 곳만, 간결하게. AI 티 나는 장황한 주석 금지. 테스트는 플래키하지 않게(난수·시간에 의존하지 말 것. 클릭 분류는 가상 밀리초 타임라인).

작업이 끝나면 무엇을 컴파일·실행했고 몇 개가 통과했는지 요약해서 출력하라.
