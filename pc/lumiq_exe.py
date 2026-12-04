"""루미Q 대시보드 exe 진입점 (PyInstaller 단일 exe용)."""
import sys

from pc.lumiq_dashboard import main, _force_utf8_output

USAGE = """루미Q 대시보드

사용법 (명령 프롬프트나 PowerShell에서):
  lumiq.exe COM3                            보드가 연결된 COM 포트로 실행
  lumiq.exe --sim --sim-scenario normal     보드 없이 가짜 데이터로 실행
  lumiq.exe --list-ports                    보이는 시리얼 포트 목록 보기
  lumiq.exe --help                          모든 옵션 보기
"""


def run(argv=None):
    _force_utf8_output()
    argv = list(sys.argv[1:] if argv is None else argv)
    if not argv:
        print(USAGE)
        try:
            input("Enter 키를 누르면 닫힙니다")
        except EOFError:
            pass
        return 2
    if "--no-browser" not in argv:
        argv.append("--open")
    return main(argv)


if __name__ == "__main__":
    sys.exit(run())
