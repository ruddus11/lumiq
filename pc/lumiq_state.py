"""대시보드 집계 상태. 교탁 시리얼 줄(R/C/S)을 받아 화면용 데이터를 만든다.

- R, C 줄은 기존 lumiq_logger.Logger로 CSV에 쓰고(같은 파일이 내보내기 대상), 집계에도 반영한다.
- S 줄(`S,<칸 1-6>,<vcapMv>,<단계>`)은 화면에만 쓰고 CSV에 저장하지 않는다.
- 시간은 주입한다. clock()은 세션 시작부터의 초, wall()은 CSV용 ISO 시각.
"""
import collections
import os
import threading

try:
    from . import lumiq_logger as L
except ImportError:  # 단독 실행, pytest(pc/가 sys.path에 있음)
    import lumiq_logger as L

SLOTS = 6
ONLINE_S = 30          # 이 시간 안에 S 줄이 오면 온라인
LOW_MV = 3700          # shared/config.h VCAP_MIN_MV
EMPTY_MV = 3500        # 슈퍼캡 사용 구간 아래쪽(가이드 5.0 -> 3.5 V)
FULL_MV = 5000
TIMELINE_MAX = 20000

STAGE_NAMES = {1: "조금 헷갈림", 2: "내용이 어려움", 3: "어디서부터 봐야 할지 모름"}
LEVEL_LABELS = {"none": "응답 없음", "low": "조금 헷갈림", "mid": "혼동 있음", "high": "혼동 큼"}


def parse_status_line(line):
    """`S,<칸>,<vcapMv>,<단계>` -> (칸, vcapMv 또는 None, 단계). 형식이 틀리면 None.

    vcapMv가 비었거나 0이면 전압 없음(None). 단계는 0(없음) 또는 1~3.
    """
    parts = [p.strip() for p in line.split(",")]
    if len(parts) != 4 or parts[0] != "S":
        return None
    try:
        slot = int(parts[1])
        vcap = int(parts[2]) if parts[2] else 0
        stage = int(parts[3])
    except ValueError:
        return None
    if not 1 <= slot <= SLOTS or vcap < 0 or stage not in (0, 1, 2, 3):
        return None
    return slot, (vcap or None), stage


def _slide_value(v):
    if v in ("", None):
        return None
    try:
        return int(v)
    except (TypeError, ValueError):
        return None


def level_of(counts, connected):
    c1, c2, c3 = counts
    hard = c2 + c3
    if c1 + hard == 0:
        return "none"
    if hard and hard * 2 >= max(connected, 1):
        return "high"
    return "mid" if hard else "low"


class DashboardState:
    def __init__(self, csv_path, clock, wall, slide_provider=L.current_slide,
                 mode="serial", port="", out=print):
        self.clock = clock
        self.mode = mode
        self.port = port
        self.out = out
        self.lock = threading.RLock()
        self.cond = threading.Condition(self.lock)
        self.rev = 0
        self._base_slide = slide_provider
        self._slide = None
        self.logger = L.Logger(csv_path, slide_provider=self._slide_hook, clock=wall, out=out)
        self.csv_path = csv_path
        self.counts = [0, 0, 0]
        self.round_peak = 0
        self.timeline = []
        self.slide_marks = []
        self.resets = []
        self.devices = {}
        self.last_rx = None
        self.link = "sim" if mode == "sim" else "down"
        self.notes = collections.deque(maxlen=20)

    # ---- 입력 ----
    def _slide_hook(self):
        name, slide = self._base_slide()
        self._slide = _slide_value(slide)
        return name, slide

    def _bump(self):
        self.rev += 1
        self.cond.notify_all()

    def handle_line(self, line):
        line = line.strip()
        if not line:
            return
        first = line.split(",", 1)[0].strip()
        with self.lock:
            now = self.clock()
            self.last_rx = now
            if first == "S":
                rec = parse_status_line(line)
                if rec is None:
                    self.out("무시(형식 오류): " + line)
                else:
                    slot, vcap, stage = rec
                    self.devices[slot] = {"seen": now, "vcap": vcap, "stage": stage}
                self._bump()
                return
            if first in ("R", "C"):
                rec = L.parse_line(line)
                self._slide = None
                self.logger.handle_line(line)  # CSV 저장 + 화면 출력
                if rec is not None:
                    self._apply(now, rec)
            else:
                self.logger.handle_line(line)  # H, # 줄은 화면에만
                if first == "#":
                    self.notes.append(line)
            self._bump()

    def _apply(self, now, rec):
        kind, _stage, c1, c2, c3 = rec
        slide = self._slide
        if kind == "C":
            self.counts = [0, 0, 0]
            self.round_peak = 0
            self.resets.append(round(now, 2))
        else:
            self.counts = [c1, c2, c3]
            self.round_peak = max(self.round_peak, c1 + c2 + c3)
        if slide is not None and (not self.slide_marks or self.slide_marks[-1]["slide"] != slide):
            self.slide_marks.append({"t": round(now, 2), "slide": slide})
        self.timeline.append({"t": round(now, 2), "k": kind, "c": list(self.counts), "slide": slide})
        if len(self.timeline) > TIMELINE_MAX:
            del self.timeline[: len(self.timeline) - TIMELINE_MAX]

    def reset(self):
        """초기화 버튼: 교탁 C 줄과 같은 효과. 집계를 지우고 C,0,0,0을 CSV에 남긴다."""
        self.handle_line("C,0,0,0")

    def set_link(self, state):
        with self.lock:
            if self.link != state:
                self.link = state
                self._bump()

    # ---- 출력 ----
    def wait_change(self, rev, timeout):
        with self.cond:
            self.cond.wait_for(lambda: self.rev != rev, timeout)
            return self.rev

    def snapshot(self):
        with self.lock:
            now = self.clock()
            counts = list(self.counts)
            total = sum(counts)
            devices = []  # 칸별 단계는 내보내지 않는다(익명성)
            online_n = 0
            for slot in range(1, SLOTS + 1):
                d = self.devices.get(slot)
                if d is None:
                    devices.append({"slot": slot, "state": "none", "age": None,
                                    "vcap_mv": None, "vcap_pct": None, "low": False})
                    continue
                age = max(0.0, now - d["seen"])
                online = age <= ONLINE_S
                online_n += online
                mv = d["vcap"]
                pct = None if mv is None else max(0.0, min(1.0, (mv - EMPTY_MV) / (FULL_MV - EMPTY_MV)))
                devices.append({"slot": slot, "state": "online" if online else "offline",
                                "age": round(age, 1), "vcap_mv": mv,
                                "vcap_pct": pct, "low": mv is not None and mv < LOW_MV})
            if self.devices:
                source = "S"
                connected = max(online_n, total)
            elif self.round_peak:
                source, connected = "R", max(self.round_peak, total)
            else:
                source, connected = "none", 0
            connected = min(SLOTS, connected)
            level = level_of(counts, connected)
            return {
                "mode": self.mode,
                "port": self.port,
                "link": self.link,
                "rev": self.rev,
                "now": round(now, 2),
                "counts": counts,
                "total": total,
                "connected": connected,
                "connected_source": source,
                "unpressed": max(connected - total, 0),
                "level": level,
                "level_label": LEVEL_LABELS[level],
                "last_rx_age": None if self.last_rx is None else round(max(0.0, now - self.last_rx), 1),
                "slide": self.slide_marks[-1]["slide"] if self.slide_marks else None,
                "devices": devices,
                "timeline": list(self.timeline),
                "slide_marks": list(self.slide_marks),
                "resets": list(self.resets),
                "csv_name": os.path.basename(self.csv_path),
            }

    def close(self):
        with self.lock:
            self.logger.close()
