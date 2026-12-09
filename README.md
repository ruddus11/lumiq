# 루미Q 소프트웨어

원버튼 실시간 수업 이해도 피드백. 규칙의 기준은 `../guide.md`의 「개발자 명세」이다.
보드 없이 맥에서 핵심 로직과 로거를 먼저 시험하고, 보드가 오면 아래 목록만 확인한다.

## 폴더

```
shared/    packet.h(12바이트+CRC-8), config.h(핀·MAC·상수), lumiq_core.{hpp,cpp}(순수 C++17),
           lumiq_upload.hpp(ThingSpeak 업로드 순수 로직: 간격·백오프, 본문, 응답 해석)
firmware/student/   학생 버튼 (ESP32-C3)
firmware/teacher/   교탁 (NodeMCU-32S): display.h(인터페이스), display_hw.cpp(OLED+WS2812B),
                    display_null.cpp(호스트용), teacher_logic.h(집계+시리얼+표시 연결, 보드와 시뮬레이터 공용),
                    cloud_upload.{h,cpp}(선택 ThingSpeak 업로드 태스크), secrets.h.example
                    (복사해서 secrets.h로 쓴다. secrets.h는 gitignore)
pc/lumiq_logger.py  시리얼 -> CSV
pc/lumiq_dashboard.py  교수용 웹 대시보드 (로거 + 서버 한 프로세스), lumiq_state.py(집계), lumiq_sim_feed.py(--sim 피더), static/(화면, 서체)
host/      test_core.cpp(단위시험), sim_main.cpp(시뮬레이터), run_host_tests.sh
tests/     test_logger.py, test_dashboard.py (pytest)
DESIGN.md  대시보드 시각 언어. docs/screenshots/  normal.png, high-confusion.png
```

## 시험 실행

```
make verify      # 단위시험 + 시뮬레이터 + pytest(venv 자동 생성) + 두 스케치 컴파일
make test        # 호스트 단위시험만 (PASSED n/n)
make sim         # 시뮬레이터 출력 보기 (H,LUMIQ,1 / R / C 줄)
make pytest      # 로거 + 대시보드 시험 (tests/ 전체)
make dashboard-test  # 대시보드 시험만
make dashboard-sim   # 보드 없이 대시보드 실행
make arduino     # arduino-cli 컴파일 (student, teacher)
make arduino-teacher-cloud   # 자리표시자 secrets로 업로드 경로(Wi-Fi/TLS 포함)가 컴파일되는지만 확인
```

arduino-cli는 `--library shared`로 shared/를 잡는다. 학생 보드 옵션은 `esp32:esp32:esp32c3:CDCOnBoot=cdc`이다.
`--build-property build.extra_flags=-DARDUINO_USB_CDC_ON_BOOT=1`로 덮어쓰면 코어 자체가 컴파일되지 않아(`USBSerial` 오류) 이 옵션으로 바꿨다.

로거 실행: `.venv/bin/python pc/lumiq_logger.py <포트> [--csv 경로]`, 시리얼 없이는 `--input 파일` 또는 `--stdio`.

## 교수용 대시보드

Windows exe로 시연하는 방법은 [docs/시연_실행_안내.md](docs/시연_실행_안내.md)에 있다.

교탁 시리얼을 읽어 CSV로 저장하면서 같은 프로세스가 로컬 웹 화면을 띄운다. PC 화면은 인터넷을 쓰지 않는다(서체와 스크립트는 `pc/static/`에 들어 있음).

교탁 펌웨어는 선택적으로 단계별 인원 집계만 ThingSpeak에 올릴 수 있다(2차 로그). `secrets.h`가 없으면 꺼져 있고 ESP-NOW와 시리얼만 쓴다. 설정과 공유기 채널 제약은 [docs/시연_실행_안내.md](docs/시연_실행_안내.md) 9절에 있다.

```
# 설치 (한 번)
python3 -m venv .venv && .venv/bin/pip install -r requirements.txt     # Windows: .venv\Scripts\pip

# 보드 없이
.venv/bin/python -m pc.lumiq_dashboard --sim

# 실기기 (시리얼)
.venv/bin/python -m pc.lumiq_dashboard /dev/cu.usbserial-0001          # 맥
.venv\Scripts\python -m pc.lumiq_dashboard COM3                        # Windows
```

브라우저에서 `http://127.0.0.1:8765/`를 연다. 포트는 `--http-port`, CSV 경로는 `--csv`(기본 `lumiq_날짜.csv`, `--sim`은 임시 폴더에 만들고 경로를 출력).

화면 구성
- 1/2/3단계 인원: 분모는 연결된 학생 수(최대 6). `S` 줄이 오는 칸을 세고, 없으면 지금 라운드에서 응답한 최대 인원.
- 혼동 타임라인: 경과 분 기준 누적 계단. 세로 점선은 초기화, 위쪽 숫자는 슬라이드 번호(맥에서는 비는 것이 정상, 화면에 안내가 뜸).
- 장치 줄: 칸별 온라인/끊김(30초), 마지막 수신, 슈퍼캡 전압. 전압이 없으면 "전압 없음", 3.70 V 미만이면 "낮음".
- 초기화: 두 번 눌러야 한다. 집계를 지우고 `C,0,0,0`을 CSV에 남긴다. 교탁 펌웨어는 PC 명령을 받지 않으므로 교탁 장치의 버튼은 따로 눌러야 한다.
- CSV 받기: 로거가 쓰는 파일 그대로 내려받는다(BOM 포함, Excel에서 한글이 안 깨짐).

줄 형식: `R`, `C`는 기존과 같고 CSV에 저장한다. 선택 줄 `S,<칸 1-6>,<vcapMv>,<단계>`(vcapMv 비움/0 = 전압 없음)는 화면에만 쓰고 CSV에 저장하지 않는다. 현재 교탁 펌웨어는 `S`를 내지 않으므로 실기기에서는 전압이 "없음"으로 보인다. 단계는 익명성을 위해 화면에 칸별로 표시하지 않는다.

`--sim`은 파이썬 피더(`pc/lumiq_sim_feed.py`)이고 C++ 시뮬레이터(`make sim`)와 무관하다. 슬라이드 번호와 `S` 줄이 들어 있다.

```
--sim                          # 보통 강의를 30배속으로 재생(40분 -> 약 80초)
--sim --sim-scenario normal    # 40분 강의가 끝난 상태에서 시작 (3단계 소수)
--sim --sim-scenario high      # 혼동이 커진 상태에서 시작 (2, 3단계가 대부분)
```

디자인과 스크린샷
- 시각 언어: `DESIGN.md` (서체는 IBM Plex Sans KR / Plex Mono, SIL OFL. 라이선스는 `pc/static/fonts/OFL-*.txt`)
- `docs/screenshots/normal.png`, `docs/screenshots/high-confusion.png` (1920x1080, `--sim` 시나리오로 촬영)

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

## 참여와 역할

마이크로프로세서 수업 팀 프로젝트(루미Q)의 소프트웨어 저장소입니다. 코스 가이드는 작업을 프로그램, 하드웨어 조립, 전원 회로 담당으로 나눕니다. 이 저장소에는 프로그램 쪽만 있습니다: 학생 버튼과 교탁 펌웨어, 공용 패킷·로직, PC 로거, 교수용 대시보드, 시험 코드. 작성자는 추경연(Choo Gyeong-yeon)이고 커밋은 모두 이 계정으로 올렸습니다. 하드웨어 조립과 전원 회로 실측은 이 저장소에 포함되지 않습니다. 팀원 이름은 프로젝트 문서에서 확인할 수 없어 적지 않았습니다.

## Credits

Software repository for the Lumiq team project in the Microprocessor course. The course guide splits the work into software, hardware assembly and power-circuit roles; this repository covers the software only (student-button and teacher-desk firmware, shared packet logic, PC logger, professor dashboard, tests). Written by Choo Gyeong-yeon; all commits are from this account. Hardware assembly and power measurements are not part of this repository. Teammates' names are not listed because they are not recorded in the project documents.
