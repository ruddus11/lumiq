"""비밀(Wi-Fi, ThingSpeak 키)이 저장소에 들어가지 않는지 확인한다."""
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
SECRETS = "firmware/teacher/secrets.h"
EXAMPLE = SECRETS + ".example"

pytestmark = pytest.mark.skipif(not shutil.which("git"), reason="git 없음")


def git(*args):
    return subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True, text=True, encoding="utf-8")


def tracked():
    p = git("ls-files", "-z")
    assert p.returncode == 0
    return [f for f in p.stdout.split("\0") if f]


def test_secrets_h_is_gitignored():
    assert git("check-ignore", "-q", SECRETS).returncode == 0


def test_example_is_not_ignored_and_secrets_not_tracked():
    files = tracked()
    assert SECRETS not in files
    assert not any(f.endswith("/secrets.h") or f == "secrets.h" for f in files)
    # 새 파일이라 아직 add 전일 수 있으므로 ls-files 대신 ignore 여부와 존재로 확인한다
    assert (ROOT / EXAMPLE).is_file()
    assert git("check-ignore", "-q", EXAMPLE).returncode == 1  # 무시되지 않음 = 추적 가능


def test_example_has_only_placeholders():
    text = (ROOT / EXAMPLE).read_text(encoding="utf-8")
    values = re.findall(r'^#define\s+LUMIQ_\w+\s+"([^"]*)"', text, re.M)
    assert len(values) == 3
    assert all(v.startswith("YOUR_") for v in values)
    assert not re.search(r"\b[A-Za-z0-9]{16}\b", re.sub(r"YOUR_[A-Z_]+", "", text))


def test_no_hardcoded_api_key_in_tracked_files():
    pat = re.compile(r"api_key=[A-Za-z0-9]{16}")
    files = set(tracked()) | {EXAMPLE}
    skip_ext = {".ttf", ".otf", ".woff", ".woff2", ".png", ".jpg", ".jpeg", ".gif", ".ico", ".pdf", ".exe", ".zip"}
    hits = []
    for rel in sorted(files):
        path = ROOT / rel
        if path.suffix.lower() in skip_ext or not path.is_file():
            continue
        data = path.read_bytes()
        if b"\0" in data:
            continue
        text = data.decode("utf-8", errors="ignore")
        # 시험용 가짜 키 TESTKEY(7자)는 16자 패턴에 걸리지 않으므로 별도 예외가 필요 없다
        if pat.search(text):
            hits.append(rel)
    assert hits == []
