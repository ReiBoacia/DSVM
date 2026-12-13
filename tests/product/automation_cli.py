"""Exercise the release diagnostic against the same file as the Win32 editor."""
import pathlib
import subprocess
import sys
import tempfile

gui, cli, work = sys.argv[1:]
with tempfile.TemporaryDirectory(dir=work) as temp:
    subprocess.run([gui, "auto-export"], cwd=temp, check=True)
    config = pathlib.Path(temp, "fixture.dat")
    original = config.read_bytes()
    result = subprocess.run([cli, "automation", config], cwd=temp, capture_output=True, check=True)
    assert b"tasks=1" in result.stdout and b"name=Sample enabled=1" in result.stdout
    assert b"next_local=" in result.stdout and config.read_bytes() == original
    config.write_bytes(original[:-1])
    result = subprocess.run([cli, "automation", config], cwd=temp, capture_output=True)
    assert result.returncode == 1 and not result.stdout
    assert config.read_bytes() == original[:-1]
