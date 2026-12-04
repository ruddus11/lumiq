#!/usr/bin/env python3
"""루미Q 교수용 실시간 대시보드. 로그(CSV)와 웹 화면을 한 프로세스가 함께 처리한다.

  python -m pc.lumiq_dashboard --sim                            # 보드 없이
  python -m pc.lumiq_dashboard /dev/cu.usbserial-0001           # 맥/리눅스
  python -m pc.lumiq_dashboard COM3                             # Windows

브라우저에서 http://127.0.0.1:8765/ 를 연다(--http-port로 변경). 인터넷은 쓰지 않는다.
"""
import argparse
import datetime
import json
import os
import sys
import tempfile
import threading
import time
from pathlib import Path
from urllib.parse import urlparse

try:
    from . import lumiq_logger as L
    from . import lumiq_sim_feed as F
    from .lumiq_state import DashboardState
except ImportError:
    import lumiq_logger as L
    import lumiq_sim_feed as F
    from lumiq_state import DashboardState

if getattr(sys, "frozen", False):
    STATIC = Path(sys._MEIPASS) / "pc" / "static"
else:
    STATIC = Path(__file__).resolve().parent / "static"
HOST = "127.0.0.1"
SSE_MIN_GAP_S = 0.25   # 하트비트가 몰려도 화면 갱신은 이 간격 이상으로만
SSE_KEEPALIVE_S = 1.0  # 변화가 없어도 "몇 초 전" 표시를 갱신


def create_app(state):
    from flask import Flask, Response, abort, jsonify, request, send_file, send_from_directory

    app = Flask(__name__, static_folder=None)

    def same_origin_or_abort():
        origin = request.headers.get("Origin")
        if origin and urlparse(origin).netloc != request.host:
            abort(403)

    @app.after_request
    def no_store(resp):
        if request.path.startswith("/api/"):
            resp.headers["Cache-Control"] = "no-store"
        return resp

    @app.get("/")
    def index():
        return send_from_directory(STATIC, "index.html")

    @app.get("/favicon.ico")
    def favicon():
        return "", 204

    @app.get("/static/<path:name>")
    def static_files(name):
        return send_from_directory(STATIC, name)

    @app.get("/api/state")
    def api_state():
        return jsonify(state.snapshot())

    @app.post("/api/reset")
    def api_reset():
        same_origin_or_abort()
        state.reset()
        return jsonify(state.snapshot())

    @app.get("/api/export.csv")
    def api_export():
        with state.lock:
            state.logger.f.flush()
            path = state.csv_path
        name = "lumiq_%s.csv" % datetime.date.today().isoformat()
        return send_file(path, mimetype="text/csv", as_attachment=True, download_name=name)

    @app.get("/api/stream")
    def api_stream():
        def gen():
            rev = -1
            last_sent = 0.0
            while True:
                rev = state.wait_change(rev, SSE_KEEPALIVE_S)
                gap = SSE_MIN_GAP_S - (time.monotonic() - last_sent)
                if gap > 0:
                    time.sleep(gap)
                last_sent = time.monotonic()
                snap = state.snapshot()
                rev = snap["rev"]
                yield "data: %s\n\n" % json.dumps(snap, ensure_ascii=False)

        return Response(gen(), mimetype="text/event-stream",
                        headers={"Cache-Control": "no-store", "X-Accel-Buffering": "no"})

    return app


def build_sim(args):
    """--sim: 가상 시계와 피더를 만든다. (state 만들 재료, 시작 함수) 를 돌려준다."""
    scenario_name = args.sim_scenario
    preload = scenario_name != "demo"
    events = F.build_scenario(scenario_name)
    duration = F.ROUND_S * len(F.PLANS[scenario_name])
    clock = F.SimClock(speed=1.0 if preload else args.sim_speed)
    slide_box = [1]
    wall = F.wall_for(clock, duration, preload)
    provider = lambda: (F.SLIDE_FILE, slide_box[0])
    return clock, wall, provider, events, preload, slide_box


def list_ports():
    """--list-ports: 보이는 시리얼 포트를 "장치 이름 - 설명" 줄로 출력한다."""
    try:
        from serial.tools import list_ports as lp
        found = sorted(lp.comports(), key=lambda p: p.device)
    except Exception:
        found = []
    if not found:
        print("시리얼 포트가 보이지 않습니다")
    for p in found:
        print("%s - %s" % (p.device, p.description or "설명 없음"))


def open_browser_later(url, delay=0.8):
    def go():
        try:
            import webbrowser
            webbrowser.open(url)
        except Exception:
            pass

    try:
        t = threading.Timer(delay, go)
        t.daemon = True
        t.start()
    except Exception:
        pass


def main(argv=None):
    ap = argparse.ArgumentParser(description="루미Q 교수용 실시간 대시보드")
    ap.add_argument("port", nargs="?", help="시리얼 포트 (예: COM3, /dev/cu.usbserial-0001)")
    ap.add_argument("--port", dest="port_opt", help="포트 (위 인자 대신)")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--csv", help="CSV 출력 경로 (기본: lumiq_날짜.csv, --sim은 임시 폴더)")
    ap.add_argument("--http-port", type=int, default=8765, help="웹 화면 포트 (기본 8765)")
    ap.add_argument("--sim", action="store_true", help="보드 없이 가짜 강의 데이터로 실행")
    ap.add_argument("--sim-scenario", choices=["demo", "normal", "high"], default="demo",
                    help="demo: 빠르게 재생, normal/high: 끝까지 재생된 상태에서 시작")
    ap.add_argument("--sim-speed", type=float, default=30.0, help="demo 재생 배속 (기본 30)")
    ap.add_argument("--open", action="store_true", help="서버가 열리면 기본 브라우저로 화면을 연다")
    ap.add_argument("--no-browser", action="store_true", help="브라우저를 열지 않는다(--open보다 우선)")
    ap.add_argument("--list-ports", action="store_true", help="보이는 시리얼 포트를 출력하고 끝낸다")
    args = ap.parse_args(argv)

    if args.list_ports:
        if sys.stdout.encoding and sys.stdout.encoding.lower() != "utf-8":
            try:
                sys.stdout.reconfigure(encoding="utf-8")
            except Exception:
                pass
        list_ports()
        return 0

    port = args.port_opt or args.port or os.environ.get("LUMIQ_PORT")
    if not (args.sim or port):
        ap.error("포트를 인자, --port, 또는 환경변수 LUMIQ_PORT로 지정하세요 (--sim은 포트 불필요)")

    if sys.stdout.encoding and sys.stdout.encoding.lower() != "utf-8":
        try:
            sys.stdout.reconfigure(encoding="utf-8")
        except Exception:
            pass

    feeder = None
    if args.sim:
        clock, wall, provider, events, preload, slide_box = build_sim(args)
        csv_path = args.csv or os.path.join(tempfile.mkdtemp(prefix="lumiq_sim_"), "lumiq_sim.csv")
        state = DashboardState(csv_path, clock.now, wall, slide_provider=provider, mode="sim", out=lambda *_: None)
        feeder = F.Feeder(state, clock, events, preload, args.sim_speed, slide_box)
    else:
        t0 = time.monotonic()
        csv_path = args.csv or L.default_csv()
        wall = lambda: datetime.datetime.now().isoformat(timespec="seconds")
        state = DashboardState(csv_path, lambda: time.monotonic() - t0, wall, mode="serial", port=port)

    app = create_app(state)
    from werkzeug.serving import make_server

    try:
        server = make_server(HOST, args.http_port, app, threaded=True)
    except OSError as e:
        print("웹 포트 %d를 열 수 없습니다(%s). --http-port로 다른 번호를 지정하세요." % (args.http_port, e))
        state.close()
        return 1

    if args.open and not args.no_browser:
        open_browser_later("http://%s:%d/" % (HOST, args.http_port))

    if feeder:
        feeder.start()
    else:
        def link_log(msg):
            print(msg)
            state.set_link("up" if msg.startswith("연결됨") else "down")

        threading.Thread(target=L.run_serial, args=(state, port, args.baud),
                         kwargs={"log": link_log}, daemon=True).start()

    print("대시보드: http://%s:%d/" % (HOST, args.http_port))
    print("CSV: %s" % os.path.abspath(csv_path))
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        if feeder:
            feeder.close()
        server.server_close()
        state.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
