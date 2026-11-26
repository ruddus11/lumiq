#!/usr/bin/env python3
"""루미Q PC 로거: 교탁 장치의 시리얼 줄을 CSV로 저장한다.

  python lumiq_logger.py /dev/cu.usbserial-0001          # 맥/리눅스
  python lumiq_logger.py COM3                            # Windows
  python lumiq_logger.py --input capture.txt --csv out.csv
  some_command | python lumiq_logger.py --stdio

R, C 줄만 CSV에 저장한다. H와 # 줄은 화면에만 표시한다.
슬라이드 번호는 Windows + PowerPoint에서만 읽고, 그 밖에는 빈 칸이다.
"""
import argparse
import csv
import datetime
import os
import sys
import time

HEADER = ["시각", "파일명", "슬라이드", "종류", "단계", "1단계 수", "2단계 수", "3단계 수"]
RECONNECT_S = 2


def current_slide():
    """(파일명, 슬라이드 번호). 읽을 수 없으면 ("", "")."""
    if sys.platform != "win32":
        return "", ""
    try:
        import win32com.client  # Windows 전용

        app = win32com.client.Dispatch("PowerPoint.Application")
        pres = app.ActivePresentation
        return pres.Name, pres.SlideShowWindow.View.Slide.SlideIndex
    except Exception:
        return "", ""


def parse_line(line):
    """저장할 줄이면 (종류, 단계, c1, c2, c3), 아니면 None."""
    parts = [p.strip() for p in line.split(",")]
    try:
        if parts[0] == "R" and len(parts) == 5:
            stage, c1, c2, c3 = (int(x) for x in parts[1:])
            if stage not in (1, 2, 3) or min(c1, c2, c3) < 0:
                return None
            return "R", stage, c1, c2, c3
        if parts[0] == "C" and len(parts) == 4:
            c1, c2, c3 = (int(x) for x in parts[1:])
            return "C", "", c1, c2, c3
    except ValueError:
        pass
    return None


class Logger:
    def __init__(self, csv_path, slide_provider=current_slide, clock=None, out=print):
        self.csv_path = csv_path
        self.slide_provider = slide_provider
        self.clock = clock or (lambda: datetime.datetime.now().isoformat(timespec="seconds"))
        self.out = out
        new_file = not os.path.exists(csv_path) or os.path.getsize(csv_path) == 0
        self.f = open(csv_path, "a", newline="", encoding="utf-8-sig")
        self.w = csv.writer(self.f)
        if new_file:
            self.w.writerow(HEADER)
            self.f.flush()

    def handle_line(self, line):
        line = line.strip()
        if not line:
            return
        first = line.split(",", 1)[0]
        if first not in ("R", "C"):
            self.out(line)  # H, # 줄은 화면에만
            return
        rec = parse_line(line)
        if rec is None:
            self.out("무시(형식 오류): " + line)
            return
        try:
            name, slide = self.slide_provider()
        except Exception:
            name, slide = "", ""
        now = self.clock()
        self.w.writerow([now, name, slide, *rec])
        self.f.flush()
        self.out("%s %s %s %s" % (now, name, slide, line))

    def close(self):
        self.f.close()


def read_stream(logger, stream):
    for raw in stream:
        logger.handle_line(raw)


def run_serial(logger, port, baud, opener=None, sleep=time.sleep, log=print):
    """포트가 없거나 끊기면 2초마다 다시 연결한다. 프로세스는 계속 산다."""
    if opener is None:
        import serial

        opener = serial.Serial
        errors = (serial.SerialException, OSError)
    else:
        errors = (Exception,)
    while True:
        try:
            with opener(port, baud, timeout=1) as ser:
                log("연결됨: %s" % port)
                while True:
                    line = ser.readline().decode("utf-8", "ignore")
                    if line:
                        logger.handle_line(line)
        except errors as e:
            log("연결 끊김(%s). %d초 뒤 다시 시도" % (type(e).__name__, RECONNECT_S))
            sleep(RECONNECT_S)


def default_csv():
    return "lumiq_" + datetime.date.today().isoformat() + ".csv"


def main(argv=None):
    ap = argparse.ArgumentParser(description="루미Q 시리얼 로거")
    ap.add_argument("port", nargs="?", help="시리얼 포트 (예: COM3, /dev/cu.usbserial-0001)")
    ap.add_argument("--port", dest="port_opt", help="포트 (위 인자 대신)")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--csv", help="CSV 출력 경로 (기본: lumiq_날짜.csv)")
    src = ap.add_mutually_exclusive_group()
    src.add_argument("--input", help="시리얼 대신 텍스트 파일을 읽음")
    src.add_argument("--stdio", action="store_true", help="시리얼 대신 표준입력을 읽음")
    args = ap.parse_args(argv)

    port = args.port_opt or args.port or os.environ.get("LUMIQ_PORT")
    if not (args.input or args.stdio or port):
        ap.error("포트를 인자, --port, 또는 환경변수 LUMIQ_PORT로 지정하세요 (--input/--stdio는 포트 불필요)")

    if sys.stdout.encoding and sys.stdout.encoding.lower() != "utf-8":
        try:
            sys.stdout.reconfigure(encoding="utf-8")
        except Exception:
            pass

    logger = Logger(args.csv or default_csv())
    try:
        if args.input:
            with open(args.input, encoding="utf-8", errors="ignore") as f:
                read_stream(logger, f)
        elif args.stdio:
            read_stream(logger, sys.stdin)
        else:
            run_serial(logger, port, args.baud)
    except KeyboardInterrupt:
        pass
    finally:
        logger.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
