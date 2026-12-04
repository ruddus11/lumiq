import os
import subprocess
import sys

import pytest

from conftest import ROOT

if str(ROOT) not in sys.path:
    sys.path.append(str(ROOT))

import lumiq_dashboard as D  # noqa: E402


@pytest.mark.parametrize("entry", [
    "from lumiq_dashboard import main; main(['--help'])",
    "from pc.lumiq_exe import run; run(['--help'])",
])
def test_help_with_cp1252_pipe(entry):
    code = (
        "import sys; "
        f"sys.path.insert(0, {str(ROOT / 'pc')!r}); "
        f"sys.path.append({str(ROOT)!r}); "
        "assert sys.stdout.encoding == 'cp1252'; "
        + entry
    )
    result = subprocess.run(
        [sys.executable, "-c", code],
        env={**os.environ, "PYTHONIOENCODING": "cp1252"},
        capture_output=True,
    )
    assert result.returncode == 0
    assert "루미Q" in result.stdout.decode("utf-8")
    assert result.stderr == b""


def test_list_ports_exits_zero(capsys):
    assert D.main(["--list-ports"]) == 0
    assert capsys.readouterr().out.strip()


def test_list_ports_without_serial(monkeypatch, capsys):
    from serial.tools import list_ports as lp

    monkeypatch.setattr(lp, "comports", lambda *a, **k: [])
    D.list_ports()
    assert "시리얼 포트가 보이지 않습니다" in capsys.readouterr().out


def test_port_still_required(monkeypatch):
    monkeypatch.delenv("LUMIQ_PORT", raising=False)
    with pytest.raises(SystemExit) as e:
        D.main([])
    assert e.value.code == 2


def test_browser_flags_parse(monkeypatch):
    # 서버를 띄우지 않고, 포트 오류 경로(make_server 실패)로 일찍 끝낸다.
    import werkzeug.serving as ws

    def boom(*a, **k):
        raise OSError("test")

    monkeypatch.setattr(ws, "make_server", boom)
    calls = []
    monkeypatch.setattr(D, "open_browser_later", lambda url, delay=0.8: calls.append(url))
    assert D.main(["--sim", "--open", "--no-browser"]) == 1
    assert D.main(["--sim", "--open"]) == 1
    assert calls == []  # 서버가 열리지 않으면 브라우저도 열지 않는다


def test_exe_no_args_returns_2(monkeypatch, capsys):
    from pc import lumiq_exe

    monkeypatch.setattr("builtins.input", lambda *_: "")
    assert lumiq_exe.run([]) == 2
    assert "--list-ports" in capsys.readouterr().out


def test_exe_no_args_eof(monkeypatch):
    from pc import lumiq_exe

    def eof(*_):
        raise EOFError

    monkeypatch.setattr("builtins.input", eof)
    assert lumiq_exe.run([]) == 2


def test_exe_adds_open(monkeypatch):
    from pc import lumiq_exe

    seen = []
    monkeypatch.setattr(lumiq_exe, "main", lambda argv: seen.append(argv) or 0)
    assert lumiq_exe.run(["COM3"]) == 0
    assert lumiq_exe.run(["COM3", "--no-browser"]) == 0
    assert "--open" in seen[0]
    assert "--open" not in seen[1]
