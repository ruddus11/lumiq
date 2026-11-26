import csv
import json
import subprocess
import sys

import pytest

import lumiq_dashboard as D
import lumiq_sim_feed as F
import lumiq_state as S

HEADER = ["시각", "파일명", "슬라이드", "종류", "단계", "1단계 수", "2단계 수", "3단계 수"]


class Clock:
    def __init__(self):
        self.t = 0.0

    def __call__(self):
        return self.t


def make_state(tmp_path, slide=None, mode="serial"):
    clock = Clock()
    box = [slide]
    state = S.DashboardState(
        str(tmp_path / "s.csv"), clock, lambda: "2026-01-01T00:00:00",
        slide_provider=lambda: ("lec.pptx" if box[0] else "", box[0] if box[0] else ""),
        mode=mode, out=lambda *_: None,
    )
    state.clock_obj, state.slide_box = clock, box
    return state


def rows(state):
    state.logger.f.flush()
    with open(state.csv_path, newline="", encoding="utf-8-sig") as f:
        return list(csv.reader(f))


# ---- 파싱 ----
def test_parse_status_line():
    assert S.parse_status_line("S,3,4200,2") == (3, 4200, 2)
    assert S.parse_status_line("S,1,,0") == (1, None, 0)   # 전압 없음
    assert S.parse_status_line("S,1,0,1") == (1, None, 1)  # 0도 없음
    assert S.parse_status_line(" S , 6 , 3650 , 3 ") == (6, 3650, 3)


@pytest.mark.parametrize("bad", ["S,0,4200,1", "S,7,4200,1", "S,1,4200,4", "S,1,x,1", "S,1,4200", "S,1,-5,1", "R,1,1,0,0"])
def test_parse_status_line_rejects(bad):
    assert S.parse_status_line(bad) is None


# ---- 집계 ----
def test_counts_follow_latest_r_and_revote_does_not_add(tmp_path):
    st = make_state(tmp_path)
    st.handle_line("R,1,1,0,0")
    st.handle_line("R,2,1,1,0")
    assert st.snapshot()["counts"] == [1, 1, 0]
    st.handle_line("R,3,0,1,1")  # 1단계 학생이 3단계로 바꿈: 총원 그대로
    snap = st.snapshot()
    assert snap["counts"] == [0, 1, 1] and snap["total"] == 2
    assert snap["connected"] == 2 and snap["connected_source"] == "R"
    assert len(st.timeline) == 3


def test_reset_clears_counts_and_writes_c_row(tmp_path):
    st = make_state(tmp_path)
    st.handle_line("R,3,0,0,1")
    st.reset()
    snap = st.snapshot()
    assert snap["counts"] == [0, 0, 0] and snap["level"] == "none"
    assert snap["resets"] == [0.0]
    assert rows(st)[-1][3:] == ["C", "", "0", "0", "0"]
    assert st.timeline[-1]["k"] == "C" and st.timeline[-1]["c"] == [0, 0, 0]
    st.handle_line("R,1,1,0,0")  # 새 라운드
    assert st.snapshot()["counts"] == [1, 0, 0]


def test_hardware_c_line_resets_same_way(tmp_path):
    st = make_state(tmp_path)
    st.handle_line("R,2,0,1,0")
    st.handle_line("C,0,0,0")
    assert st.snapshot()["counts"] == [0, 0, 0] and len(st.resets) == 1


def test_malformed_lines_ignored(tmp_path):
    st = make_state(tmp_path)
    for bad in ["R,9,1,0,0", "R,1,x,0,0", "C,1", "S,9,1,1", "garbage", ""]:
        st.handle_line(bad)
    assert st.snapshot()["counts"] == [0, 0, 0] and st.timeline == []
    assert rows(st) == [HEADER]


def test_timeline_points_have_time_and_counts(tmp_path):
    st = make_state(tmp_path)
    st.clock_obj.t = 12.5
    st.handle_line("R,1,1,0,0")
    st.clock_obj.t = 40
    st.handle_line("R,3,1,0,1")
    assert [(p["t"], p["c"]) for p in st.timeline] == [(12.5, [1, 0, 0]), (40, [1, 0, 1])]


def test_slide_markers_only_when_slide_changes(tmp_path):
    st = make_state(tmp_path, slide=3)
    st.clock_obj.t = 10
    st.handle_line("R,1,1,0,0")
    st.clock_obj.t = 20
    st.handle_line("R,2,1,1,0")  # 같은 슬라이드: 마커 늘지 않음
    st.slide_box[0] = 4
    st.clock_obj.t = 30
    st.reset()
    st.handle_line("R,1,1,0,0")
    snap = st.snapshot()
    assert snap["slide_marks"] == [{"t": 10, "slide": 3}, {"t": 30, "slide": 4}]
    assert snap["slide"] == 4
    assert [r[2] for r in rows(st)[1:]] == ["3", "3", "4", "4"]


def test_no_slide_on_mac_means_no_markers(tmp_path):
    st = make_state(tmp_path, slide=None)
    st.handle_line("R,1,1,0,0")
    snap = st.snapshot()
    assert snap["slide_marks"] == [] and snap["slide"] is None
    assert snap["timeline"][0]["slide"] is None


# ---- S 줄 ----
def test_s_lines_never_saved_to_csv_or_counted(tmp_path):
    st = make_state(tmp_path)
    st.handle_line("S,1,4200,0")
    st.handle_line("S,2,3600,1")
    st.handle_line("R,1,1,0,0")
    assert rows(st)[1:] and all(r[3] in ("R", "C") for r in rows(st)[1:])
    assert "S," not in open(st.csv_path, encoding="utf-8-sig").read()
    snap = st.snapshot()
    assert snap["counts"] == [1, 0, 0] and len(snap["timeline"]) == 1


def test_connected_from_s_and_device_states(tmp_path):
    st = make_state(tmp_path)
    st.handle_line("S,1,4200,0")
    st.handle_line("S,2,,0")           # 전압 없음
    st.handle_line("S,3,3600,0")       # 낮음
    snap = st.snapshot()
    assert snap["connected"] == 3 and snap["connected_source"] == "S"
    d = {x["slot"]: x for x in snap["devices"]}
    assert d[1]["state"] == "online" and d[1]["vcap_mv"] == 4200 and not d[1]["low"]
    assert d[2]["vcap_mv"] is None and d[2]["vcap_pct"] is None
    assert d[3]["low"] is True
    assert d[4]["state"] == "none"
    st.clock_obj.t = S.ONLINE_S + 1
    snap = st.snapshot()
    assert {x["slot"]: x["state"] for x in snap["devices"]}[1] == "offline"
    assert snap["devices"][0]["age"] == S.ONLINE_S + 1


def test_connected_never_below_responders_and_caps_at_six(tmp_path):
    st = make_state(tmp_path)
    st.handle_line("S,1,4200,0")
    st.handle_line("R,3,0,0,2")
    assert st.snapshot()["connected"] == 2
    st.handle_line("R,3,0,0,6")
    assert st.snapshot()["connected"] == 6
    assert st.snapshot()["unpressed"] == 0


def test_snapshot_does_not_expose_per_slot_stage(tmp_path):
    st = make_state(tmp_path)
    st.handle_line("S,1,4200,3")
    assert "stage" not in st.snapshot()["devices"][0]


@pytest.mark.parametrize("counts,connected,level", [
    ((0, 0, 0), 6, "none"), ((2, 0, 0), 6, "low"), ((2, 1, 1), 6, "mid"),
    ((0, 2, 3), 6, "high"), ((0, 1, 2), 6, "high"), ((0, 1, 0), 6, "mid"),
])
def test_level(counts, connected, level):
    assert S.level_of(counts, connected) == level


# ---- HTTP ----
@pytest.fixture
def client(tmp_path):
    st = make_state(tmp_path, slide=2)
    return st, D.create_app(st).test_client()


def test_api_state_and_index(client):
    st, c = client
    st.handle_line("R,2,0,1,0")
    r = c.get("/api/state")
    assert r.status_code == 200 and r.headers["Cache-Control"] == "no-store"
    data = r.get_json()
    assert data["counts"] == [0, 1, 0] and data["mode"] == "serial"
    idx = c.get("/")
    assert idx.status_code == 200 and "루미Q".encode() in idx.data
    assert c.get("/static/dashboard.js").status_code == 200
    assert c.get("/static/fonts/ibm-plex-mono-latin-700-normal.woff2").status_code == 200


def test_static_rejects_path_escape(client):
    _, c = client
    assert c.get("/static/../lumiq_state.py").status_code == 404


def test_api_reset_endpoint(client):
    st, c = client
    st.handle_line("R,3,0,0,1")
    r = c.post("/api/reset")
    assert r.status_code == 200 and r.get_json()["counts"] == [0, 0, 0]
    assert rows(st)[-1][3:] == ["C", "", "0", "0", "0"]
    assert c.get("/api/reset").status_code == 405


def test_reset_rejects_foreign_origin(client):
    st, c = client
    st.handle_line("R,3,0,0,1")
    r = c.post("/api/reset", headers={"Origin": "http://evil.example"})
    assert r.status_code == 403 and st.snapshot()["counts"] == [0, 0, 1]
    ok = c.post("/api/reset", headers={"Origin": "http://localhost"})
    assert ok.status_code == 200


def test_export_csv_matches_logger_file(client):
    st, c = client
    st.handle_line("R,1,1,0,0")
    st.handle_line("S,1,4200,1")
    st.reset()
    r = c.get("/api/export.csv")
    assert r.status_code == 200
    assert r.mimetype == "text/csv"
    assert "attachment" in r.headers["Content-Disposition"] and ".csv" in r.headers["Content-Disposition"]
    assert r.data.startswith(b"\xef\xbb\xbf")
    with open(st.csv_path, "rb") as f:
        assert r.data == f.read()
    parsed = list(csv.reader(r.data.decode("utf-8-sig").splitlines()))
    assert parsed[0] == HEADER and len(parsed) == 3
    assert parsed[1][1:] == ["lec.pptx", "2", "R", "1", "1", "0", "0"]
    assert parsed[2][3:] == ["C", "", "0", "0", "0"]


def test_stream_sends_state_json(client):
    st, c = client
    st.handle_line("R,2,0,1,0")
    r = c.get("/api/stream", buffered=False)
    assert r.mimetype == "text/event-stream"
    first = next(iter(r.response))
    r.close()
    text = first.decode() if isinstance(first, bytes) else first
    assert text.startswith("data: ")
    assert json.loads(text[6:])["counts"] == [0, 1, 0]


def test_wait_change_wakes_on_new_line(tmp_path):
    import threading

    st = make_state(tmp_path)
    rev = st.snapshot()["rev"]
    threading.Timer(0.05, lambda: st.handle_line("R,1,1,0,0")).start()
    assert st.wait_change(rev, 2) != rev


# ---- 피더(--sim) ----
def run_scenario(tmp_path, name):
    events = F.build_scenario(name)
    clock = F.SimClock()
    box = [1]
    st = S.DashboardState(str(tmp_path / "f.csv"), clock.now, F.wall_for(clock, 2400, True),
                          slide_provider=lambda: (F.SLIDE_FILE, box[0]), mode="sim", out=lambda *_: None)
    fd = F.Feeder(st, clock, events, True, 1, box)
    fd._feed_all()
    return st


def test_sim_normal_final_state(tmp_path):
    snap = run_scenario(tmp_path, "normal").snapshot()
    assert snap["counts"] == [2, 1, 1] and snap["connected"] == 6 and snap["level"] == "mid"
    assert snap["slide"] == 12 and len(snap["slide_marks"]) == 12
    assert all(d["state"] == "online" and d["vcap_mv"] for d in snap["devices"])


def test_sim_high_final_state(tmp_path):
    snap = run_scenario(tmp_path, "high").snapshot()
    assert snap["counts"] == [0, 2, 3] and snap["level"] == "high"
    assert any(d["low"] for d in snap["devices"])


def test_sim_csv_has_slides_and_no_s_lines(tmp_path):
    st = run_scenario(tmp_path, "high")
    rs = rows(st)
    assert rs[0] == HEADER and {r[3] for r in rs[1:]} == {"R", "C"}
    assert all(r[1] == F.SLIDE_FILE and r[2] for r in rs[1:])
    assert len([r for r in rs if r[3] == "C"]) == 11
    assert "S," not in open(st.csv_path, encoding="utf-8-sig").read()


def test_sim_scenario_rounds_are_consistent_with_teacher_rules():
    for name in ("normal", "high"):
        counts = None
        for _t, line, _slide in F.build_scenario(name):
            if line.startswith("C"):
                counts = (0, 0, 0)
            elif line.startswith("R"):
                _, stage, *c = line.split(",")
                assert 1 <= int(stage) <= 3 and sum(map(int, c)) <= 6


def test_cpp_sim_output_has_no_s_lines(sim_bin):
    out = subprocess.run([str(sim_bin)], capture_output=True, text=True, check=True).stdout
    assert not any(l.startswith("S,") for l in out.splitlines())


# ---- 실행 인자 ----
def test_cli_requires_port_or_sim():
    p = subprocess.run([sys.executable, D.__file__], capture_output=True, text=True, env={"PATH": ""})
    assert p.returncode != 0 and "포트" in p.stderr
