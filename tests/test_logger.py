import csv
import re
import subprocess
import sys

import pytest

import lumiq_logger as L

HEADER = ["시각", "파일명", "슬라이드", "종류", "단계", "1단계 수", "2단계 수", "3단계 수"]
TS = re.compile(r"^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}$")

SIM_EXPECTED = [
    ["R", "1", "1", "0", "0"],
    ["R", "2", "1", "1", "0"],
    ["R", "3", "1", "1", "1"],
    ["R", "3", "0", "1", "2"],
    ["R", "3", "0", "1", "2"],
    ["C", "", "0", "0", "0"],
    ["R", "1", "1", "0", "0"],
    ["R", "2", "1", "1", "0"],
]


def kinds(rows):
    return [r[3:] for r in rows[1:]]


# ---- 시뮬레이터 -> 로거 파이프 ----
def test_sim_exit_and_stream(sim_bin):
    p = subprocess.run([str(sim_bin)], capture_output=True, text=True, check=True)
    lines = p.stdout.splitlines()
    assert lines[0] == "H,LUMIQ,1"
    assert any(l.startswith("# ") for l in lines)


def test_sim_to_csv(sim_bin, run_logger):
    text = subprocess.run([str(sim_bin)], capture_output=True, text=True, check=True).stdout
    rows, screen = run_logger(text)
    assert rows[0] == HEADER
    assert all(len(r) == 8 for r in rows)
    assert kinds(rows) == SIM_EXPECTED
    assert all(TS.match(r[0]) for r in rows[1:])


def test_sim_duplicate_not_double_counted(sim_bin, run_logger):
    text = subprocess.run([str(sim_bin)], capture_output=True, text=True, check=True).stdout
    assert "# drop duplicate" in text
    rows, _ = run_logger(text)
    # B의 중복 패킷 뒤에도 총원이 2를 넘지 않는다
    second = rows[2]
    assert sum(int(x) for x in second[5:8]) == 2


def test_sim_revote_replaces(sim_bin, run_logger):
    text = subprocess.run([str(sim_bin)], capture_output=True, text=True, check=True).stdout
    rows, _ = run_logger(text)
    # A가 1 -> 3 으로 바꾼 뒤: 1단계 0, 2단계 1, 3단계 2 (총 3명, 늘지 않음)
    assert rows[4][5:8] == ["0", "1", "2"]
    assert sum(int(x) for x in rows[4][5:8]) == 3


def test_sim_h_and_hash_not_saved_but_shown(sim_bin, run_logger):
    text = subprocess.run([str(sim_bin)], capture_output=True, text=True, check=True).stdout
    rows, screen = run_logger(text)
    assert "H,LUMIQ,1" in screen
    assert "# drop not-registered" in screen
    flat = "\n".join(",".join(r) for r in rows)
    assert "LUMIQ" not in flat and "#" not in flat and "drop" not in flat
    assert {r[3] for r in rows[1:]} <= {"R", "C"}


# ---- 로거 단독 ----
def test_slide_blank_on_non_windows(run_logger):
    if sys.platform == "win32":
        pytest.skip("Windows에서는 PowerPoint 상태에 따라 달라짐")
    rows, _ = run_logger("R,1,1,0,0\nC,0,0,0\n")
    assert [(r[1], r[2]) for r in rows[1:]] == [("", ""), ("", "")]
    assert "win32com" not in sys.modules


def test_malformed_lines_do_not_crash_or_save(run_logger):
    text = "R,9,1,0,0\nR,1,x,0,0\nR,1\nC,1\n\nrandom\nR,2,1,1,0\n"
    rows, screen = run_logger(text)
    assert kinds(rows) == [["R", "2", "1", "1", "0"]]
    assert "random" in screen


def test_cloud_status_lines_pass_through_without_csv_rows(run_logger):
    text = (
        "H,LUMIQ,1\n# cloud disabled\nR,1,1,0,0\n# cloud ok\n"
        "# cloud fail wifi backoff 40s\n# cloud fail channel backoff 80s\nC,0,0,0\n"
    )
    rows, screen = run_logger(text)
    assert kinds(rows) == [["R", "1", "1", "0", "0"], ["C", "", "0", "0", "0"]]
    assert "# cloud ok" in screen
    assert "# cloud fail wifi backoff 40s" in screen
    assert "cloud" not in "\n".join(",".join(r) for r in rows)


def test_crlf_input(run_logger):
    rows, _ = run_logger("R,1,1,0,0\r\nC,0,0,0\r\n")
    assert len(rows) == 3


def test_csv_has_bom_and_flushes_each_line(tmp_path):
    out = tmp_path / "a.csv"
    lg = L.Logger(str(out), out=lambda *_: None)
    lg.handle_line("R,1,1,0,0")
    raw = out.read_bytes()  # close 전에도 디스크에 있어야 한다
    assert raw.startswith(b"\xef\xbb\xbf")
    assert raw.rstrip().endswith(b",R,1,1,0,0")
    lg.close()


def test_append_keeps_single_header_and_bom(tmp_path):
    out = tmp_path / "a.csv"
    for _ in range(2):
        lg = L.Logger(str(out), out=lambda *_: None)
        lg.handle_line("R,2,0,1,0")
        lg.close()
    raw = out.read_bytes()
    assert raw.count(b"\xef\xbb\xbf") == 1
    rows = list(csv.reader(open(out, newline="", encoding="utf-8-sig")))
    assert rows[0] == HEADER and len(rows) == 3


def test_slide_provider_exception_is_swallowed(tmp_path):
    def boom():
        raise RuntimeError("no powerpoint")

    lg = L.Logger(str(tmp_path / "a.csv"), slide_provider=boom, out=lambda *_: None)
    lg.handle_line("R,1,1,0,0")
    lg.close()
    rows = list(csv.reader(open(tmp_path / "a.csv", newline="", encoding="utf-8-sig")))
    assert rows[1][1:3] == ["", ""]


def test_slide_provider_values_are_written(tmp_path):
    lg = L.Logger(str(tmp_path / "a.csv"), slide_provider=lambda: ("lec.pptx", 7), clock=lambda: "T", out=lambda *_: None)
    lg.handle_line("C,0,0,0")
    lg.close()
    rows = list(csv.reader(open(tmp_path / "a.csv", newline="", encoding="utf-8-sig")))
    assert rows[1] == ["T", "lec.pptx", "7", "C", "", "0", "0", "0"]


def test_input_file_option(tmp_path):
    src = tmp_path / "cap.txt"
    src.write_text("H,LUMIQ,1\n# hi\nR,3,0,0,1\n", encoding="utf-8")
    out = tmp_path / "o.csv"
    p = subprocess.run(
        [sys.executable, "-I", str(L.__file__), "--input", str(src), "--csv", str(out)],
        capture_output=True, text=True, encoding="utf-8",
    )
    assert p.returncode == 0
    rows = list(csv.reader(open(out, newline="", encoding="utf-8-sig")))
    assert kinds(rows) == [["R", "3", "0", "0", "1"]]


def test_port_required_without_input():
    p = subprocess.run([sys.executable, "-I", str(L.__file__)], capture_output=True, text=True, env={"PATH": ""})
    assert p.returncode != 0 and "포트" in p.stderr


# ---- 재연결 ----
class FakeSerial:
    def __init__(self, lines, then_fail=True):
        self.lines = list(lines)
        self.then_fail = then_fail

    def __enter__(self):
        return self

    def __exit__(self, *a):
        return False

    def readline(self):
        if self.lines:
            return self.lines.pop(0)
        raise OSError("device disconnected")


class Stop(Exception):
    pass


def test_reconnects_every_two_seconds_and_keeps_logging(tmp_path):
    import serial

    attempts = []
    sleeps = []
    sessions = [
        None,  # 처음엔 포트 없음
        FakeSerial([b"H,LUMIQ,1\n", b"R,1,1,0,0\n"]),
        FakeSerial([b"# note\n", b"R,2,1,1,0\n"]),
    ]

    def opener(port, baud, timeout=None):
        attempts.append((port, baud))
        s = sessions.pop(0) if sessions else None
        if s is None:
            raise serial.SerialException("no such port")
        return s

    def sleep(sec):
        sleeps.append(sec)
        if len(sleeps) >= 4:
            raise Stop

    lg = L.Logger(str(tmp_path / "a.csv"), out=lambda *_: None)
    with pytest.raises(Stop):
        L.run_serial(lg, "PORT", 115200, opener=opener, sleep=sleep, log=lambda *_: None)
    lg.close()
    assert sleeps == [2, 2, 2, 2]
    assert all(a == ("PORT", 115200) for a in attempts)
    rows = list(csv.reader(open(tmp_path / "a.csv", newline="", encoding="utf-8-sig")))
    assert kinds(rows) == [["R", "1", "1", "0", "0"], ["R", "2", "1", "1", "0"]]
