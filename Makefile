CXX      ?= g++
VENV     := .venv
PY       := $(VENV)/bin/python
BUILD    := build
CXXFLAGS := -std=c++17 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -Ishared -Ifirmware/teacher
CORE_SRC := shared/lumiq_core.cpp firmware/teacher/display_null.cpp
ARDUINO_CLI ?= arduino-cli

.PHONY: all test sim venv pytest dashboard-test dashboard-sim arduino arduino-student arduino-teacher arduino-teacher-cloud verify clean

all: verify

test:
	./host/run_host_tests.sh

$(BUILD)/sim: host/sim_main.cpp $(CORE_SRC) $(wildcard shared/*.h* firmware/teacher/*.h)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) host/sim_main.cpp $(CORE_SRC) -o $@

sim: $(BUILD)/sim
	$(BUILD)/sim

$(VENV)/.ok: requirements.txt
	python3 -m venv $(VENV)
	$(VENV)/bin/pip install -q -r requirements.txt
	@touch $@

venv: $(VENV)/.ok

pytest: venv $(BUILD)/sim
	$(PY) -m pytest -q

# 대시보드 시험만 (make pytest/verify에도 포함됨)
dashboard-test: venv $(BUILD)/sim
	$(PY) -m pytest -q tests/test_dashboard.py

# 보드 없이 대시보드 실행: http://127.0.0.1:8765/
dashboard-sim: venv
	$(PY) -m pc.lumiq_dashboard --sim

# shared/ 는 --library 로 넘긴다 (헤더와 lumiq_core.cpp가 같이 잡힘).
# CDCOnBoot=cdc 가 보드 메뉴의 'USB CDC On Boot: Enabled'. build.extra_flags 를 덮어쓰면 코어 빌드가 깨진다.
arduino-student:
	$(ARDUINO_CLI) compile --fqbn esp32:esp32:esp32c3:CDCOnBoot=cdc \
	  --library shared --build-path $(BUILD)/arduino-student firmware/student

arduino-teacher:
	$(ARDUINO_CLI) compile --fqbn esp32:esp32:nodemcu-32s \
	  --library shared --build-path $(BUILD)/arduino-teacher firmware/teacher

# 업로드 코드 경로 컴파일 확인용: 자리표시자 secrets.h 를 빌드 폴더의 복사본에만 둔다 (저장소에는 만들지 않음)
arduino-teacher-cloud:
	mkdir -p $(BUILD)/cloud-check/teacher
	cp -R firmware/teacher/. $(BUILD)/cloud-check/teacher/
	cp firmware/teacher/secrets.h.example $(BUILD)/cloud-check/teacher/secrets.h
	$(ARDUINO_CLI) compile --fqbn esp32:esp32:nodemcu-32s \
	  --library shared --build-path $(BUILD)/arduino-teacher-cloud $(BUILD)/cloud-check/teacher

arduino:
	@command -v $(ARDUINO_CLI) >/dev/null 2>&1 || { echo "arduino-cli 없음: 펌웨어 컴파일 건너뜀"; exit 0; }
	$(MAKE) arduino-student arduino-teacher

verify: test sim pytest arduino
	@echo "verify OK"

clean:
	rm -rf $(BUILD)
