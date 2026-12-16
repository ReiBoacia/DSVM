"""Only close the test instance and only use its own isolated settings."""
import ctypes as c
from ctypes import wintypes as w
from pathlib import Path
import shutil, subprocess, sys, tempfile, time

user = c.WinDLL("user32", use_last_error=True)
enum = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
user.EnumWindows.argtypes = [enum, w.LPARAM]
user.GetWindowThreadProcessId.argtypes = [w.HWND, c.POINTER(w.DWORD)]
user.GetClassNameW.argtypes = [w.HWND, w.LPWSTR, c.c_int]
user.PostMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
gui, cli, source, work = map(Path, sys.argv[1:])
with tempfile.TemporaryDirectory(prefix="独立 路径 ", dir=work) as tmp:
    folder = Path(tmp)/"便携 DSVM"
    folder.mkdir()
    for binary in [gui, cli]:
        shutil.copyfile(binary, folder/binary.name)
    for item in ("config/classification.rules","config/cleanup.rules","locales/zh-CN.ini","locales/en-US.ini"):
        (folder/item).parent.mkdir(exist_ok=True)
        shutil.copyfile(source/item, folder/item)
    assert subprocess.check_output([folder/cli.name,"--version"],cwd=tmp).splitlines()[0] == b"DSVM v1.1.0"
    settings = Path(tmp)/"本地 配置.ini"
    start = subprocess.STARTUPINFO()
    start.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    start.wShowWindow = 0
    p = subprocess.Popen([folder/gui.name,"--settings",settings], cwd=tmp, startupinfo=start)
    window = []
    @enum
    def find(h, extra):
        pid = w.DWORD()
        user.GetWindowThreadProcessId(h, c.byref(pid))
        if pid.value == p.pid:
            label = c.create_unicode_buffer(80)
            if user.GetClassNameW(h,label,80) and label.value == "DSVM.StorageOverview":
                window.append(h)
                return False
        return True
    try:
        for _ in range(100):
            user.EnumWindows(find,0)
            if window or p.poll() is not None:
                break
            time.sleep(.05)
        assert window and p.poll() is None
        time.sleep(.35)
        assert user.PostMessageW(window[0],16,0,0)
        assert p.wait(timeout=10)==0
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()
    data = settings.read_text(encoding="utf-8")
    assert "index_consent=0" in data and "auto_history=0" in data
    assert not list(folder.rglob("*.db")) and not list(folder.rglob("settings.ini"))
