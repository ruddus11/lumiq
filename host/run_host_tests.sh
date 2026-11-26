#!/bin/sh
# 호스트(맥/리눅스)에서 핵심 로직 단위시험과 시뮬레이터 스모크를 빌드·실행한다.
set -eu
cd "$(dirname "$0")/.."
OUT=build
mkdir -p "$OUT"
CXX="${CXX:-g++}"
FLAGS="-std=c++17 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -Ishared -Ifirmware/teacher"
SRC="shared/lumiq_core.cpp firmware/teacher/display_null.cpp"

$CXX $FLAGS host/test_core.cpp $SRC -o "$OUT/test_core"
"$OUT/test_core"

$CXX $FLAGS host/sim_main.cpp $SRC -o "$OUT/sim"
first=$("$OUT/sim" | head -n 1)
[ "$first" = "H,LUMIQ,1" ] || { echo "sim: first line is '$first'"; exit 1; }
