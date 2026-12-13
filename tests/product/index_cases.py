"""Only mutate fixtures in this run's TemporaryDirectory. USNs are controlled inputs."""
import contextlib
import os
from pathlib import Path
import sqlite3
import struct
import subprocess
import sys
import tempfile

def fid(p):
    return p.stat().st_ino.to_bytes(16, "little")

def emit(stream, p, reason=0x80000001, directory=False, identity=None):
    stream.write(struct.pack("<16s16sII", identity or fid(p), fid(p.parent), reason, 16 if directory else 32))

def run(exe, folder, kind="apply", pos=200, scope="data", expected=(1, 0, 2), phase=6):
    proc = subprocess.run([exe, scope, kind, str(pos)], cwd=folder, capture_output=True, encoding="utf8")
    assert not proc.returncode, (proc.returncode, proc.stdout, proc.stderr)
    d = {k:float(v) if "." in v else int(v) for k,v in (z.split("=") for z in proc.stdout.split())}
    assert d["phase"] == phase and (d["actual"],d["reason"],d["state"]) == expected, (d,expected)
    assert phase != 6 or kind == "unknown" or d["same"] == 1
    return d

def test(exe, cli, folder, case):
    db = folder/"index.db"
    data = folder/"data"
    other = folder/"elsewhere"
    a,b = data/"a",data/"b"
    sub = a/"sub"
    for p in [sub,b,other]:
        p.mkdir(parents=True)
    x,y = a/"x.bin",b/"y.md"
    x.write_bytes(b"abc")
    y.write_text("unrelated", encoding="utf8")
    (sub/"child.jpg").write_bytes(b"sub")
    z = other/"private-entry-out-of-scope.dat"
    z.write_bytes(b"private")
    log = folder/"events.bin"
    log.touch()
    def sql(query):
        with contextlib.closing(sqlite3.connect(db)) as conn,conn:
            return conn.execute(query).fetchall()
    def call(*args, code=0, database=db):
        result = subprocess.run([cli,*args,"--db",database],cwd=folder,capture_output=True,encoding="utf8")
        assert result.returncode == code, (result.returncode,result.stdout,result.stderr)
        return result.stdout
    def scan(kind="apply", **kw):
        return run(exe,folder,kind,**kw)
    def fallback(reason, state=2, kind=case):
        return scan(kind,expected=(0,reason,state))
    def event(p, *args, **kw):
        with log.open("ab") as stream:
            emit(stream,p,*args,**kw)
    if case.startswith("cli-"):
        if case == "cli-invalid":
            call("index","rebuild",data,code=2)
            call("index","remove","1",code=2)
            call("scan",data,"--incremental","--days","0",code=2)
            call("scan",data,"--auto","--allow-index",database=folder/"history.db",code=2)
            assert not db.exists()
        elif case == "cli-off":
            for flag in ["--full","--incremental","--auto"]:
                assert 'actual=full index=absent reason="indexing off"' in call("scan",data,flag)
            assert not db.exists()
        else:
            # No native volume access in CTest. Only the separate, explicit live probe uses NTFS.
            scan(pos=100,expected=(0,2,2))
            assert "index_bytes=" in call("index","status")
            if case=="cli-remove":
                assert "removed=1" in call("index","remove","1","--confirm-remove")
                assert not sql("select * from names") and x.read_bytes()==b"abc"
            else:
                assert "index inside scope" in call("scan",data,"--auto","--allow-index",database=data/"index.db")
                assert not (data/"index.db").exists()
        return
    if case=="self":
        scan(scope=".",expected=(0,20,8))
        assert not db.exists()
        return
    if case=="pre":
        scan("pre",expected=(0,16,8),phase=8)
        assert not db.exists()
        return
    if case=="corrupt":
        db.write_bytes(b"not sqlite"*100)
        fallback(13,8)
        assert db.read_bytes()==b"not sqlite"*100
        return
    if case=="compensate":
        event(x)
        result=scan(case,pos=100,expected=(0,2,2))
        assert result["files"]==4 and result["examined"]>4 and sql("select pos from scopes")==[(101,)]
        return
    if case=="long":
        path=Path("\\\\?\\"+str(a))
        for i in range(6):
            path=path/("目录"*25)
            path.mkdir()
        (path/"长.txt").write_bytes(b"x")
    if case in ("alias","unlink"):
        os.link(x,b/"x.jpg")
    if case=="open-writer":
        with (a/"writing.log").open("wb") as writer:
            writer.write(b"start")
            writer.flush()
            first=scan(pos=100,expected=(0,2,2))
            writer.write(b"continued")
            writer.flush()
            again=scan(pos=100)
            assert again["logical"]==first["logical"]+9 and again["examined"]==2 and again["reused"]==2
        return
    first=scan(pos=100,expected=(0,2,2))
    assert sql("pragma user_version")==[(2,)] and sql("select pos from scopes")==[(100,)]
    if case=="baseline":
        assert first["files"]==3 and sql("select count(*) from dirs")==[(4,)]
        return
    if case=="no-change":
        r=scan(pos=100)
        assert r["examined"]==0 and r["reused"]==3
        return
    if case=="scopes":
        scan("page",scope="elsewhere",expected=(0,2,2))
        assert sql("select count(*) from scopes")==[(2,)]
        scan()
        return
    if case=="unknown":
        sql("update objects set alloc=NULL where fid=(select fid from names where name='x.bin')")
        sql("update scopes set unknown=1,alloc=(select sum(alloc) from objects)")
        scan(case)
        assert sql("select unknown from scopes")==[(1,)]
        return
    if case=="snapshot":
        scan(case)
        hist=folder/"history.db"
        before=hist.read_bytes()
        scan("force",expected=(0,3,2))
        call("index","remove","2","--confirm-remove")
        assert before==hist.read_bytes()
        with contextlib.closing(sqlite3.connect(hist)) as h:
            assert h.execute("select mode,complete,finish>=start from snapshots").fetchall()==[(3,1,1)]
        return
    if case=="crash":
        p=subprocess.run([sys.executable,"-I","-c",
           "import os,sqlite3; c=sqlite3.connect('index.db'); c.execute('begin immediate'); c.execute('update scopes set pos=999'); c.execute('delete from names'); os._exit(77)"],cwd=folder)
        assert p.returncode==77 and sql("select pos from scopes")==[(100,)]
        scan()
        return
    if case=="busy":
        with contextlib.closing(sqlite3.connect(db)) as conn:
            conn.execute("begin immediate")
            fallback(14,8)
        assert sql("select pos from scopes")==[(100,)]
        return
    if case=="migration":
        sql("alter table dirs drop column hot")
        sql("pragma user_version=1")
        fallback(2)
        assert sql("pragma user_version")==[(2,)]
        return
    if case=="rules":
        (folder/"rules.txt").write_text("on|999|format|Custom|bin\n",encoding="utf8")
        fallback(11)
        assert ("Custom",) in sql("select format from names")
        return
    invalidate={"volume":("update scopes set guid='other'",17,2),"root":("update scopes set rid=zeroblob(16)",17,2),
        "age":("update scopes set full_at=1",12,2),"token":("update scopes set token='different'",18,2),
        "schema":("pragma user_version=90",22,6),"damaged-size":("update objects set size=999",13,2),"missing-row":("delete from names where name='x.bin'",13,2)}
    if case in invalidate:
        cmd,why,state=invalidate[case]
        sql(cmd)
        fallback(why,state)
        return
    if case in ["denied","nolog","fs","jid","gap","lowest","badversion","force"]:
        why=dict(denied=5,nolog=6,fs=4,jid=7,gap=8,lowest=8,badversion=9,force=3)[case]
        fallback(why,5 if why in (4,5,6) else 2)
        return
    if case in ["transaction","cancel","unstable"]:
        x.write_bytes(b"pending")
        event(x)
        if case=="transaction":
            sql("create trigger fail before update on scopes begin select raise(abort,'forced rollback'); end")
            fallback(13,8)
            sql("drop trigger fail")
        elif case=="cancel":
            scan(case,expected=(1,16,8),phase=8)
        else:
            scan(case,expected=(0,15,4),phase=7)
        assert sql("select pos from scopes")==[(100,)] and sql("select size from objects where size=7")==[]
        scan()
        return
    if case=="insert" or case=="unicode":
        p=a/("目录🌙ß.txt" if case=="unicode" else "new.dat")
        p.write_bytes(b"insert")
        event(p,0x80000100)
    elif case=="delete":
        event(x,0x80000200)
        x.unlink()
    elif case in ["size","alias","repeat","hot","same-size"]:
        x.write_bytes(b"xyz" if case=="same-size" else b"different size")
        event(x,1 if case=="hot" else 0x80000003)
        if case=="repeat":
            event(x)
    elif case in ["rename","move","in","out","tree","folder","folder-in","folder-out"]:
        old,new={"rename":(x,a/"X.TXT"),"move":(x,b/"moved.txt"),"in":(z,b/"arrived.jpg"),"out":(x,other/"away"),
            "tree":(sub,b/"moved"),"folder":(sub,a/"renamed"),"folder-in":(other,a/"inside"),"folder-out":(sub,other/"sub")}[case]
        event(old,0x80001000,old.is_dir())
        old.rename(new)
        event(new,0x80002000,new.is_dir())
    elif case=="link":
        os.link(x,b/"alias.pdf")
        event(b/"alias.pdf",0x80010000)
    elif case=="unlink":
        event(b/"x.jpg",0x80010000)
        (b/"x.jpg").unlink()
    elif case=="link-out":
        os.link(x,other/"link")
        event(other/"link",0x80010000)
    elif case=="replace":
        event(x,0x80000200)
        z.replace(x)
        event(x,0x80000100)
    elif case=="directory":
        p=b/"new";p.mkdir();(p/"inside.txt").write_bytes(b"x")
        event(p,0x80000100,True)
    elif case=="times":
        os.utime(x,(1700000000,1700000000))
        event(x,0x80008000)
    elif case=="attributes":
        import ctypes
        assert ctypes.windll.kernel32.SetFileAttributesW(str(x),2)
        event(x,0x80008000)
    elif case=="security":
        event(a,0x80000800,True)
        fallback(21)
        return
    elif case=="all-dirty":
        for p in [x,y,sub/"child.jpg"]:
            event(p)
        fallback(21)
        return
    elif case=="outside":
        event(z)
    elif case!="long":
        raise RuntimeError(case)
    result=scan()
    if case in ["outside","long"]:
        assert result["examined"]==0 and b"private-entry-out-of-scope" not in db.read_bytes()
    if case=="repeat":
        assert result["examined"]==1 and result["reused"]==2
    if case=="hot":
        x.write_bytes(b"continued writes with no new event")
        assert scan()["examined"]==1

if __name__=="__main__":
    with tempfile.TemporaryDirectory(prefix="ix-",dir=sys.argv[3]) as tmp:
        test(sys.argv[1],sys.argv[2],Path(tmp),sys.argv[4])
