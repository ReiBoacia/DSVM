"""Use only temporary NTFS fixtures. Does not change journal or system settings."""
from pathlib import Path
import ctypes as c
import hashlib
import json
import msvcrt
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

k=c.WinDLL("kernel32",use_last_error=True)
def fsctl(fp,code,param=None):
    count=c.c_ulong()
    if not k.DeviceIoControl(c.c_void_p(msvcrt.get_osfhandle(fp.fileno())),code,
        c.byref(param) if param else None,c.sizeof(param) if param else 0,None,0,c.byref(count),None):
        raise c.WinError(c.get_last_error())

def alloc(path):
    high=c.c_ulong()
    k.GetCompressedFileSizeW.restype=c.c_ulong
    lo=k.GetCompressedFileSizeW(str(path),c.byref(high))
    assert lo!=0xffffffff
    return high.value*2**32+lo

def measure(folder,large):
    n=2**32+131075 if large else 524291
    names=[folder/f"数据 {i}.dat" for i in range(3)]
    for i,path in enumerate(names):
        with path.open("xb") as f:
            if large:
                fsctl(f,0x900c4)
            f.write(b"start")
            f.seek(n-32768)
            f.write(b"b" if i==2 else b"a")
            f.seek(n-4)
            f.write(b"tail")
    t=time.perf_counter()
    rows=subprocess.check_output([probe,"dup",folder,rules],encoding="utf8")
    d=json.loads(rows.splitlines()[2])
    sums=[]
    for p in names:
        with p.open("rb") as f:
            sums.append(hashlib.file_digest(f,"sha256").hexdigest())
    assert sums[0]==sums[1]==d["sha"]!=sums[2]
    assert d["files"]==3 and d["objects"]==3 and d["groups"]==1 and d["members"]==2
    assert d["logical"]==3*n==d["hash"] and d["compare"]==2*n and d["sample"]==9*4096
    if large:
        assert sum(map(alloc,names))==d["allocated"]<2**20
    print(json.dumps(dict(sparse=large,bytes_each=n,oracle=sums,wall_s=time.perf_counter()-t,**d)),flush=True)

def check_cli(folder):
    data=folder/"范围"
    data.mkdir()
    x=data/"one.txt"
    x.write_bytes(b"bytes")
    sub=data/"sub"
    sub.mkdir()
    y=sub/"b.bin"
    y.write_bytes(b"12345")
    db=folder/"index.db"
    def scan(event):
        def query(mode):
            cmd=[cli,"scan",data,mode,"--db",db]
            if mode!="--full":
                cmd.append("--allow-index")
            return subprocess.check_output(cmd,encoding="utf8").splitlines()
        a=query("--incremental")
        b=query("--full")
        assert a[1]==b[1] and "phase=6 " in a[1],(event,a,b)
        paths=[p for p in data.rglob("*") if p.is_file()]
        counts=dict(re.findall(r"(\w+)=(\d+)",a[1]))
        assert int(counts["files"])==len(paths) and int(counts["logical"])==sum(p.stat().st_size for p in paths)
        assert int(counts["unique_logical"])==sum({p.stat().st_ino:p.stat().st_size for p in paths}.values())
        print(json.dumps(dict(event=event,status=a[0],result=a[1],full_equal=True)),flush=True)
    scan("initial")
    scan("stable")
    tmp=data/"extra.txt"
    tmp.write_bytes(b"added")
    scan("add")
    tmp.write_bytes(b"size changed")
    scan("resize")
    tmp=tmp.rename(data/"new.txt")
    scan("rename")
    sub=sub.rename(data/"renamed")
    scan("folder-rename")
    dest=data/"dest"
    dest.mkdir()
    sub=sub.rename(dest/"nested")
    scan("tree-move")
    tmp=tmp.rename(folder/"outside.txt")
    scan("out")
    tmp=tmp.rename(sub/"returned.txt")
    scan("in")
    os.link(x,sub/"alias.txt")
    scan("link")
    tmp.unlink()
    scan("removed")
    before=json.loads(subprocess.check_output([probe,"scan",data,rules],encoding="utf8").splitlines()[2])
    with (data/"compressed.bin").open("x+b") as f:
        f.write(b"C"*1048576)
        f.flush()
        os.fsync(f.fileno())
        fsctl(f,0x9c040,c.c_ushort(1))
    p=data/"compressed.bin"
    print(json.dumps(dict(attrs=p.stat().st_file_attributes,allocated=alloc(p),length=p.stat().st_size)),flush=True)
    assert p.stat().st_file_attributes&2048 and alloc(p)<p.stat().st_size
    p0=json.loads(subprocess.check_output([probe,"scan",data,rules],encoding="utf8").splitlines()[2])
    p1=data/"compressed.bin"
    assert p0["allocated"]-before["allocated"]==alloc(p1)
    print(json.dumps(dict(ntfs_compressed=p1.stat().st_size,compressed_alloc=alloc(p1))))
    scan("compression")

if __name__=="__main__":
    probe,cli,rules,base=map(lambda s:Path(s).resolve(),sys.argv[1:5])
    mode=sys.argv[5]
    with tempfile.TemporaryDirectory(dir=base,prefix="accuracy-") as tmp:
        folder=Path(tmp)
        if mode=="live":
            check_cli(folder)
        else:
            assert mode in ("large","regular")
            measure(folder,mode=="large")
