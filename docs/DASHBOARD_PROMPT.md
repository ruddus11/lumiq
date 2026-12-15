# 루미Q 교수용 실시간 대시보드 구현

맥에서 로컬로만 작업한다. git push 금지. git commit은 하지 마라(나중에 사람이 한다).
비밀키를 만들지 마라. 네트워크는 OFL 서체 다운로드와 pip 설치에만 쓴다.

## 위치

기존 저장소: `/Users/gyeong-yeon/Documents/학교문서/마이크로프로세서/루미Q/code/`

디자인 스킬(반드시 읽고 DESIGN.md를 템플릿대로 작성):
- `/Users/gyeong-yeon/.claude/skills/design-md/SKILL.md`
- `/Users/gyeong-yeon/.claude/skills/design-md/references/DESIGN.template.md`
- `/Users/gyeong-yeon/.claude/skills/design-md/references/standing-rules.md`

스펙: `../guide.md`, 기존 분석: `../개발분석.md`
기존 로거: `pc/lumiq_logger.py`
기존 시뮬레이터: `host/sim_main.cpp`  (**인자 없이 실행하면 출력이 바뀌면 안 된다.** 기존 pytest가 stdout의 R/C/# 순서를 고정한다.)

## 디자인 (먼저, 구현 전)

`code/DESIGN.md`를 템플릿을 복사해 **이 프로젝트만의 원본**으로 채운다. 카탈로그 파일을 붙여 넣지 않는다. 토큰마다 이유를 한 줄.

이 화면은 교수가 강의실 뒤에서 프로젝터로 보는 집계판이다. SaaS 관리자 카드 그리드가 아니다. Figma 목업은 건너뛴다.

조사한 레퍼런스(이미 조사함. 레이아웃/로고/카피를 복사하지 말고, 관찰한 원칙만 가져와 DESIGN.md에 출처 URL과 함께 적어라):

1. Brahmjit Singh, MyClassroom 실시간 퀴즈(85인치 교실 화면): 큰 글자, 고대비, 넓은 간격, 미응답 학생을 한눈에. https://www.brahmjitsingh.com/projects/designing-a-real-time-quiz-system-for-hybrid-classrooms
2. jonwallacedesign, ESPN Between the Lines 라이브 투표 결과: 스튜디오 플라즈마·방송용 큰 결과 막대. https://jonwallacedesign.com/work/espn-results-ui.html
3. Cattani Design, 2020 Elections: 표 숫자(tabular figures), 라이브 타임라인, 숫자와 상태를 섞지 않음. https://cattaidesign.com/projects/election
4. Gahan N Rao, Unacademy 라이브 수업 폴: 강사 화면은 누적 결과와 응답 추적, 수업 방해를 줄임. https://uxplanet.org/enhancing-polls-experience-in-live-classes-at-unacademy-a-product-design-case-study-3acdcbaf1d5b
5. DAZN iOS Football Scores (Mobbin): 큰 스코어와 라이브 상태 표시. https://mobbin.com/explore/screens/77632026-3b2c-4560-b1b5-0da84deefe42

시각 방향: 방송/강의실 스코어보드. 어두운 쿨 톤(따뜻한 크림·베이지·페이퍼 금지). 하드웨어 LED와 맞춘 단계색: 1=노랑, 2=주황, 3=빨강. 숫자 세 개가 화면의 주인공. 카드 그리드·퍼플 그라데이션·글로우·이모지 배지·그라데이션 글자 금지. 한국어 라벨. 카피는 짧게("실시간 인사이트", "한눈에 파악" 같은 AI 문장 금지).

서체: IBM Plex Sans KR + IBM Plex Mono (SIL OFL). woff2를 `pc/static/fonts/`에 넣고 OFL 라이선스 텍스트도 번들. CDN 금지. 한글+라틴 서브셋을 공식/fontsource 등에서 받아 400·600·700 정도만.

## 기능

교수 노트북에서 교탁 시리얼과 같은 줄을 읽고, CSV 로깅을 유지하면서 로컬 웹 대시보드를 띄운다. **한 프로세스가 로그와 서버를 함께** 하는 것을 기본으로 한다.

실행(맥/윈도우 동일, 오프라인):

```
# 보드 없이
.venv/bin/python -m pc.lumiq_dashboard --sim

# 실기기 (시리얼)
.venv/bin/python -m pc.lumiq_dashboard /dev/cu.usbserial-0001
.venv/bin/python -m pc.lumiq_dashboard COM3
```

`--sim`은 보드 없이 동작. 기본 C++ 시뮬레이터(`make sim`)의 무인자 출력은 바꾸지 말 것. 대시보드용 시나리오는 별도 인자/픽스처/파이썬 피더로 구현.

화면에 실시간으로:

1. 단계별 인원 (1 조금 헷갈림 / 2 내용이 어려움 / 3 어디서부터 봐야 할지 모름). 분모는 연결된 학생 수, 최대 6.
2. 강의 동안의 혼동 타임라인. 슬라이드 번호가 있으면 눈금/마커. (맥에서는 슬라이드가 비는 것이 정상. --sim 픽스처에서는 슬라이드 번호를 넣어 마커가 보이게.)
3. 장치 온라인/마지막 수신, 가능하면 전지(슈퍼캡) 상태. **현재 R 줄에는 MAC/전압이 없다**(익명성). 선택 줄 `S,<칸 1-6>,<vcapMv>,<stage>` 를 추가하라. 기존 로거는 R/C만 CSV에 넣으므로 S는 저장하지 않고 화면/대시보드만 쓴다. 기본 sim 출력에 S를 끼워 넣지 말 것(테스트 깨짐). 대시보드 --sim 피더만 S를 보낸다. vcap가 없으면 "전압 없음"으로 표시.
4. 초기화 버튼: 교탁 초기화와 같이 집계를 지우고 `C,0,0,0`을 세션/CSV에 남긴다. 교탁 펌웨어는 PC 명령을 받지 않으므로, 실기기에서는 "화면·기록 라운드만 초기화. 교탁 장치 버튼은 따로"라고 짧게 밝혀라.
5. 세션 CSV 보내기(다운로드). 로거가 쓰는 것과 같은 파일.

기술:

- FastAPI 또는 Flask + SSE(또는 WebSocket). 의존성은 requirements.txt. 한 명령으로 실행.
- 프론트는 로컬 정적 파일. CDN 금지. JS 라이브러리가 필요하면 파일을 벤더. 가능하면 바닐라 + SVG/canvas 차트.
- 호스트 `127.0.0.1`, 기본 포트 8765 (`--http-port`로 변경).
- 기존 `pc/lumiq_logger.py`의 parse/Logger를 재사용하거나, 깨지지 않게 확장.

## 시험

- 서버 데이터 경로 단위시험: R/C/S 파싱, 집계, 재투표, 초기화, 타임라인 점, 슬라이드 마커, S 줄이 CSV에 안 들어감, export CSV 형식.
- 가능하면 FastAPI/Flask TestClient로 `/api/state` 같은 엔드포인트도.
- 기존 `make pytest` 15개와 `make test` 34/34는 그대로 통과해야 한다.
- `make verify`에 새 시험을 포함하고, README에 실행법을 한국어로 추가. DESIGN.md / 스크린샷 경로도 안내.

## 스크린샷 (필수)

보드 없이 대시보드를 띄워 두 장을 `code/docs/screenshots/`에 저장:

- `docs/screenshots/normal.png` : 보통 상태 (예: 6명 중 응답이 퍼져 있고 3단계가 소수)
- `docs/screenshots/high-confusion.png` : 혼동이 큰 상태 (3단계·2단계가 대부분)

맥에 Google Chrome이 있다. Playwright를 써도 되고, 헤드리스 크롬도 된다:

```
"/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" --headless=new --disable-gpu \
  --window-size=1920,1080 --screenshot=docs/screenshots/normal.png http://127.0.0.1:8765/
```

픽스처로 상태를 채운 뒤 찍을 것. 빈 화면을 찍지 말 것. 한글이 깨지면 서체 로딩을 고친다. 찍은 다음 서버를 종료.

끝나면 실행 명령, 스크린샷 경로, 시험 통과 수를 요약하라.
