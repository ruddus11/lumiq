"""보드 없이 대시보드를 시험하는 파이썬 피더. R/C/S 줄을 만들어 DashboardState에 넣는다.

C++ 시뮬레이터(host/sim_main.cpp)와는 별개다. 그쪽 출력은 pytest가 고정하므로 건드리지 않는다.
슬라이드 번호가 들어가므로 타임라인의 슬라이드 눈금도 확인할 수 있다.

시나리오(모두 6명, 12슬라이드, 슬라이드당 200초 = 40분):
  demo    보통 강의를 빠르게 재생(기본 30배속). 화면이 천천히 채워진다.
  normal  보통 강의를 끝까지 재생한 상태에서 시작. 마지막 라운드: 3단계는 소수.
  high    혼동이 커지는 강의를 끝까지 재생한 상태에서 시작. 마지막 라운드: 3단계 3명, 2단계 2명.
"""
import datetime
import threading
import time

SLOTS = 6
ROUND_S = 200
HEARTBEAT_S = 10

# 라운드(슬라이드) 하나: 그 사이에 (칸, 단계) 순서로 누른다. 같은 칸이 또 나오면 재투표.
PLANS = {
    "normal": [
        [(4, 1)], [(1, 1)], [(2, 1), (5, 1)], [(3, 1)], [], [(1, 1), (4, 2)],
        [(2, 1), (4, 2), (2, 2)], [(5, 1)], [(3, 1), (6, 1)], [(1, 2)],
        [(4, 1), (1, 1), (6, 2)], [(1, 1), (3, 1), (5, 2), (2, 3)],
    ],
    "high": [
        [(4, 1)], [(2, 1)], [(1, 1), (4, 1)], [(3, 2)], [(1, 2), (5, 1)], [(2, 2), (4, 2), (6, 1)],
        [(3, 3), (1, 2)], [(2, 3), (5, 2), (4, 2)], [(1, 2), (3, 3), (6, 2), (4, 3)],
        [(2, 2), (5, 3), (1, 3)], [(4, 2), (6, 3), (3, 3), (2, 2)],
        [(1, 2), (4, 2), (2, 3), (3, 3), (5, 3)],
    ],
}
PLANS["demo"] = PLANS["normal"]

# 칸별 시작 전압(mV). 분당 3 mV씩 내려간다. VCAP_MONITOR가 켜진 보드를 흉내 낸다.
VCAP_BASE = {
    "normal": [4620, 4480, 4390, 3900, 4540, 4260],
    "high": [4600, 4470, 4380, 3760, 4520, 4250],
}
VCAP_BASE["demo"] = VCAP_BASE["normal"]
VCAP_DRAIN_MV_PER_MIN = 3

SLIDE_FILE = "sim_lecture.pptx"


def build_scenario(name):
    """[(t초, 줄, 슬라이드)] 시간순. 슬라이드는 그 줄이 처리될 때 보이는 슬라이드 번호."""
    plan, base = PLANS[name], VCAP_BASE[name]
    duration = len(plan) * ROUND_S
    items = []  # (t, 같은 시각 순서, 종류, 값)
    for r, votes in enumerate(plan):
        t0 = r * ROUND_S
        if r > 0:
            items.append((t0, 0, "C", None))
        n = len(votes)
        for i, (slot, stage) in enumerate(votes):
            t = t0 + ROUND_S * (0.22 + 0.5 * (i + 1) / (n + 1)) + slot % 3
            items.append((t, 1, "V", (slot, stage)))
    for slot in range(1, SLOTS + 1):
        t = float(slot)
        while t < duration:
            items.append((t, 2, "S", slot))
            t += HEARTBEAT_S
    items.sort(key=lambda x: (x[0], x[1]))

    stages = [0] * SLOTS
    events = []
    for t, _order, kind, val in items:
        slide = int(t // ROUND_S) + 1
        if kind == "C":
            stages = [0] * SLOTS
            line = "C,0,0,0"
        elif kind == "V":
            slot, stage = val
            stages[slot - 1] = stage
            line = "R,%d,%d,%d,%d" % (stage, stages.count(1), stages.count(2), stages.count(3))
        else:
            mv = base[val - 1] - int(VCAP_DRAIN_MV_PER_MIN * t / 60)
            line = "S,%d,%d,%d" % (val, mv, stages[val - 1])
        events.append((round(t, 2), line, slide))
    return events


class SimClock:
    """가상 시계. jump(t)로 시각을 옮기고, 그 뒤로는 speed배 속도로 흐른다."""

    def __init__(self, speed=1.0):
        self.speed = speed
        self._t = 0.0
        self._mono = time.monotonic()

    def now(self):
        return self._t + (time.monotonic() - self._mono) * self.speed

    def jump(self, t):
        self._t = t
        self._mono = time.monotonic()

    def set_speed(self, speed):
        self.jump(self.now())
        self.speed = speed


def wall_for(clock, duration_s, preload):
    """CSV 시각: 미리 재생하면 시나리오가 지금 끝나도록, 아니면 지금부터 시작하도록 맞춘다."""
    start = datetime.datetime.now()
    if preload:
        start -= datetime.timedelta(seconds=duration_s)
    return lambda: (start + datetime.timedelta(seconds=clock.now())).isoformat(timespec="seconds")


class Feeder:
    """시나리오를 state.handle_line에 넣는 스레드를 관리한다."""

    def __init__(self, state, clock, scenario, preload, speed, slide_box):
        self.state = state
        self.clock = clock
        self.scenario = scenario
        self.preload = preload
        self.speed = speed
        self.slide_box = slide_box  # [슬라이드] 한 칸짜리 리스트. 슬라이드 제공자가 읽는다.
        self.stop = threading.Event()
        self.thread = threading.Thread(target=self._run, daemon=True)

    def start(self):
        if self.preload:
            self._feed_all()  # 첫 요청 전에 화면이 이미 채워지도록 동기 처리
        self.thread.start()

    def _emit(self, ev):
        t, line, slide = ev
        self.clock.jump(t)
        self.slide_box[0] = slide
        self.state.handle_line(line)

    def _feed_all(self):
        for ev in self.scenario:
            self._emit(ev)
        end = self.scenario[-1][0] if self.scenario else 0.0
        self.clock.jump(end + 1)
        self.clock.set_speed(1.0)

    def _run(self):
        if not self.preload:
            for ev in self.scenario:
                wait = (ev[0] - self.clock.now()) / max(self.speed, 1e-6)
                if wait > 0 and self.stop.wait(wait):
                    return
                self._emit(ev)
        # 시나리오가 끝난 뒤에도 장치가 온라인으로 남도록 하트비트만 계속 보낸다(실시간).
        self.clock.set_speed(1.0)
        slots = list(range(1, SLOTS + 1))
        i = 0
        while not self.stop.wait(HEARTBEAT_S / SLOTS):
            slot = slots[i % SLOTS]
            i += 1
            last = self.state.devices.get(slot, {})
            mv = last.get("vcap")
            self.state.handle_line("S,%d,%s,%d" % (slot, mv or "", last.get("stage", 0)))

    def close(self):
        self.stop.set()
