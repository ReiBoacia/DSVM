"""Create and retain a unique, enumerated fixture. No test removes or rewrites targets."""
import ctypes
import hashlib
import json
import os
import subprocess
import sys
import uuid
from collections import defaultdict
from ctypes import wintypes
from pathlib import Path

driver, cli, base, case = sys.argv[1:]
root = Path(base) / str(uuid.uuid4())
root.mkdir(parents=True, exist_ok=False)
paths = {
    "Temp/one.tmp": b"a" * 9200, "Temp/Sub/two.log": b"b" * 8000, "Temp/two.temp":b"b"*8000,
    "Temp/personal.pdf": b"protected", "Temp/Cookies": b"protected",
    "Windows/Temp/system.tmp": b"abcd", "Windows/WinSxS/core.tmp": b"outside",
    "Windows/SoftwareDistribution/Download/update.cab": b"u" * 9000,
    "ProgramData/Microsoft/Windows/WER/ReportArchive/crash.wer": b"wer",
    "Local/Microsoft/Windows/Explorer/thumbcache_32.db": b"icon",
    "Local/Microsoft/Windows/Explorer/other.db": b"outside",
    "Local/D3DSCache/abc01234/01234567-0123-4567-89ab-0123456789ab_GPU_1.dxcache": b"abc",
    "Windows/ServiceProfiles/NetworkService/AppData/Local/Microsoft/Windows/DeliveryOptimization/Cache/"+"b"*40+"/"+"a"*64: b"update", "Recent/item.lnk": b"recent",
    "Recent/AutomaticDestinations/a.automaticDestinations-ms": b"auto",
    "Recent/CustomDestinations/b.customDestinations-ms": b"custom",
    "Local/Microsoft/Edge/User Data/Default/Cache/Cache_Data/f_00000f": b"edge",
    "Local/Microsoft/Edge/User Data/Default/Cache/Cookies": b"private",
    "Local/Microsoft/Edge/User Data/Default/Cache/Login Data": b"private",
    "Local/Microsoft/Edge/User Data/Default/Cache/Sessions/data": b"private",
    "Local/Microsoft/Edge/User Data/Profile 2/Cache/Cache_Data/f_00000f": b"edgetwo",
    "Local/Microsoft/Edge/User Data/Default/Code Cache/js/abcdefabcdefabcd_0": b"code",
    "Local/Microsoft/Edge/User Data/Default/GPUCache/data_0": b"gpu",
    "Local/Microsoft/Edge/User Data/Default/History": b"H" * 9999,
    "Local/Google/Chrome/User Data/Default/Cache/index": b"chrome",
    "Local/Mozilla/Firefox/Profiles/test.default/cache2/entries/"+"a"*40: b"fx",
    "Roaming/Mozilla/Firefox/Profiles/test.default/places.sqlite": b"P" * 7777,
    "Local/示例应用/Cache/data.cache": b"custom data",
    "Local/示例应用/Cache/Keep/excluded.cache": b"excluded",
    "Local/示例应用/Cache/KeepMore/ok.cache": b"in scope",
}
if case=="personal":
    for folder in ["Local/Microsoft/Edge/User Data/Default/Cache/Cache_Data","Temp","Local/示例应用/Cache"]:
        for name in ["chat.db","data.json","game.sav","draft.docx","resume.pdf.tmp","Settings.ini",
                     "OneDrive/f_000001","OneDrive/test.cache","Saved Games/slot.cache","Cookies-journal",
                     "Documents/private.cache","WeChat Files/test.cache","Preferences","config.cache","chat.cache"]:
            paths[folder+"/"+name]=b"not a cache"
if case=="shapes":
    paths.update({
        "Local/Microsoft/Windows/Explorer/thumbcache_private.db":b"private",
        "Local/Microsoft/Windows/Explorer/Extra/thumbcache_48.db":b"nested",
        "Local/Mozilla/Firefox/Profiles/test.default/cache2/entries/notes.txt":b"doc",
        "Local/Microsoft/Edge/User Data/Profile X/Cache/index":b"unknown profile",
        "Local/Microsoft/Edge/User Data/Default/Code Cache/documents/index":b"private",
        "Local/Google/Chrome/User Data/Default/Cache/Cache_Data/f_zzzzzz":b"invalid",
        "Local/D3DSCache/a.dxcache":b"unrecognized", "Windows/Temp/unknown.log":b"log",
        "Windows/SoftwareDistribution/Download/arbitrary.bin":b"unknown",
        "Temp/other/sub.tmp":b"unknown",
    })
for rel, data in paths.items():
    path=root / rel
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("xb") as f: f.write(data)
(root / "ProgramData/Microsoft/Windows/WER/ReportQueue").mkdir()
link = root/"Temp/alias.tmp"
os.link(root/"Temp/one.tmp", link)
external = root/"outside-alias"
os.link(root/"Temp/two.temp", external)
junction = root/"Temp/loop"
if case=="junction":
    proc=subprocess.run(["cmd.exe","/d","/c","mklink","/J",str(junction),str(root/"Temp")],capture_output=True)
    assert proc.returncode==0, proc.stderr
config=root/"fixture.rules"
rule="custom.demo|1|applications|示例|%LOCALAPPDATA%\\示例应用\\Cache|*.cache|Keep|R2|Cache rebuild"
configs={
    "custom-traces":rule.replace("applications","traces"), "custom-wide":rule.replace("*.cache","*"),
    "invalid":"malformed", "duplicate":rule+"\n"+rule,
    "unknown-category":rule.replace("applications","anything"),
    "boundary":rule.replace("%LOCALAPPDATA%","%LOCALAPPDATA%More"),
    "traversal":rule.replace("示例应用\\Cache","示例应用\\..\\Cache"),
    "protected":rule.replace("示例应用\\Cache","Microsoft\\Edge\\Cache"),
    "disabled":rule.replace("|1|","|0|"), "risk4":rule.replace("R2","R4"),
    "priority":rule+"\n"+rule.replace("custom.demo","custom.deny").replace("R2","R4"),
    "overlap":rule+"\n"+rule.replace("custom.demo","custom.second"),
}
if case!="missing":
    with config.open("x",encoding="utf8") as f:f.write(configs.get(case,rule)+"\n")

def metadata(path):
    size=wintypes.DWORD()
    security=ctypes.windll.advapi32.GetFileSecurityW
    security(str(path),7,None,0,ctypes.byref(size))
    assert size.value
    sd=ctypes.create_string_buffer(size.value)
    assert security(str(path),7,sd,size,ctypes.byref(size))
    st=path.stat()
    return (st.st_ino, st.st_size, st.st_mtime_ns, st.st_file_attributes,
            hashlib.sha256(sd.raw).hexdigest(), hashlib.sha256(path.read_bytes()).hexdigest())
targets=[root/rel for rel in paths]+[link,external]
before={str(p.relative_to(root)):metadata(p) for p in targets}
def fileset():
    return {str(p.relative_to(root)) for p in root.rglob("*") if p.is_file()}
membership=fileset()
cmd=[driver,str(root),case,str(config)]
result=subprocess.run(cmd,capture_output=True,text=True,encoding="ascii",timeout=40,check=True)
assert before=={str(p.relative_to(root)):metadata(p) for p in targets}
assert membership==fileset()
(root/"evidence.json").write_text(json.dumps({"case":case,"targets":before,"unchanged":True,"stdout":result.stdout},ensure_ascii=False),encoding="utf8")
rows=defaultdict(list)
summary={}
for line in result.stdout.splitlines():
    v=line.split()
    if v[0]=="row":
        rows[v[1]].append(dict(zip(("state","files","logical","allocated","unknown","risk","protected","running","error","incomplete","unrecognized"),[v[2],*map(int,v[3:])])))
    else:summary[v[0]]=list(map(int,v[1:]))
error,line,partial,cancelled=summary["result"]
if case in {"invalid","duplicate","unknown-category","missing","boundary","traversal","protected","custom-wide","custom-traces"}:
    assert error and not rows
    if case in {"invalid","duplicate","unknown-category"}:assert line==(2 if case=="duplicate" else 1)
    sys.exit(0)
assert not error, summary
if case=="cancel":
    assert cancelled and all(r["incomplete"] for group in rows.values() for r in group)
    sys.exit(0)
def row(key):return rows[key][0]
assert not any(k.startswith(("trace.","shell.","system.wer")) for k in rows)
temp=row("system.user-temp")
assert row("system.update-download")["logical"]==9000
assert row("system.delivery-optimization")["logical"]==6
assert row("system.windows-temp")["logical"]==4
assert row("system.directx")["logical"]==3
assert row("system.thumbnails")["logical"]==4
assert row("app.chrome.cache")["logical"]==6 and row("app.firefox.cache2")["logical"]==2
edges=rows["app.edge.cache"]
assert sorted(r["logical"] for r in edges)==[4,7]
assert sum(r["protected"] for r in edges)>=3
assert sum(r["logical"] for k in ("app.edge.code-cache","app.edge.gpucache") for r in rows[k])==7
if case=="running":assert all(r["running"]==1 and r["state"]=="AppRunning" for r in edges)
if case=="denied":
    denied=row("app.chrome.gpucache")
    assert partial and denied["state"]=="AccessDenied" and denied["error"]==5 and denied["incomplete"]
if case=="locked":
    # A data lock may allow FILE_READ_ATTRIBUTES. Never attempt a content read to test the lock.
    assert temp["incomplete"] or (temp["files"]==2 and temp["logical"]==17200)
if case=="junction":assert partial and temp["protected"]>=3 and temp["incomplete"]
if case=="disabled":assert "custom.demo" not in rows
elif case=="priority":assert row("custom.demo")["state"]=="Unsupported" and not row("custom.demo")["files"] and "custom.deny" not in rows
elif case=="risk4":assert "custom.demo" not in rows and summary["union"][1]==17200+4+9000+6+4+3+4+7+4+3+6+2
else:assert row("custom.demo")["logical"]==len(b"custom data")+len(b"in scope")
if case!="locked":
    assert temp["files"]==2 and temp["logical"]==17200 and temp["allocated"]>0
if case in ("overlap","personal","shapes","normal"):
    if case=="overlap":assert row("custom.demo")["logical"]==row("custom.second")["logical"]
    expected=17200+4+9000+6+4+3+4+7+4+3+6+2+19
    assert summary["union"][1]==expected,(summary,expected)
    if case=="shapes":assert row("system.directx")["unrecognized"] and temp["unrecognized"]
