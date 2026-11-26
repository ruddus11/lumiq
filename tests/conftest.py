import shutil
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
LOGGER = ROOT / "pc" / "lumiq_logger.py"
sys.path.insert(0, str(ROOT / "pc"))


@pytest.fixture(scope="session")
def sim_bin():
    """시뮬레이터를 빌드하고 경로를 돌려준다."""
    if not shutil.which("g++"):
        pytest.skip("g++ 없음")
    subprocess.run(["make", "-C", str(ROOT), "build/sim"], check=True, capture_output=True)
    return ROOT / "build" / "sim"


@pytest.fixture
def run_logger(tmp_path):
    """텍스트를 --stdio 로 로거에 넣고 (CSV 행들, 화면 출력)을 돌려준다."""
    import csv

    def _run(text):
        out = tmp_path / "out.csv"
        p = subprocess.run(
            [sys.executable, "-I", str(LOGGER), "--stdio", "--csv", str(out)],
            input=text, capture_output=True, text=True, encoding="utf-8", check=True,
        )
        with open(out, newline="", encoding="utf-8-sig") as f:
            return list(csv.reader(f)), p.stdout

    return _run
