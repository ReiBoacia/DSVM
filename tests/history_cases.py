"""Black-box CLI plus explicitly labelled fault injection into private test databases."""
from pathlib import Path
import contextlib
import ctypes as C
import os
import sqlite3
import subprocess
import sys
import tempfile

exe, base, case = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3]
base.mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(prefix="history-",dir=base) as owned:
    root = Path(owned)
    folder = root / "资料 folder"
    folder.mkdir()
    db = root / "历史.db"
    def cli(*args, code=0, database=None):
        p=subprocess.run([exe,"history","--db",database or db,*args], capture_output=True,timeout=45)
        assert p.returncode==code,(p.returncode,p.stdout,p.stderr)
        return p.stdout.decode("utf8")+p.stderr.decode("utf8")
    def save(*more, scope=None):
        return cli("save",scope or folder,"--confirm-save",*more)
    @contextlib.contextmanager
    def sql():
        c=sqlite3.connect(db)
        try:
            with c:yield c
        finally:c.close()
    def read(s):
        with sql() as c:return c.execute(s).fetchall()
    def compare(a=1,b=2):
        raw=cli("compare",str(a),str(b)).splitlines()
        heads=raw[0].split("\t");values=raw[1].split("\t")
        events=[]
        for line in raw[3:]:
            if line.startswith("path\tkey\t"):break
            events.append(dict(zip(raw[2].split("\t"),line.split("\t"))))
        return dict(zip(heads,values)),events
    f=folder/"模型 'α'.onnx"
    if case=="consent":
        cli("save",folder,code=2);assert not db.exists()
        cli("save","--confirm-save",code=2);assert not db.exists()
    elif case=="corrupt":
        for blob in [b"truncated SQLite prefix",b""]:
            db.write_bytes(blob);cli("save",folder,"--confirm-save",code=1)
            assert db.read_bytes()==blob
        db.unlink()
        with sql() as c:c.execute("create table important(x)");c.execute("insert into important values('preserve')")
        cli("save",folder,"--confirm-save",code=1);assert read("select * from important")==[("preserve",)]
    elif case=="schema":
        save();save()
        assert read("pragma user_version")==[(2,)] and read("pragma journal_mode")==[("wal",)]
        assert read("select count(*) from snapshots")==[(2,)]
        assert read("pragma foreign_key_list(paths)") and read("pragma index_list(objects)")
        assert "integrity=ok" in cli("integrity") and "observed_objects" in cli("inspect","1")
        cli("inspect","999",code=1)
    elif case=="migration":
        f.write_bytes(b"sqlite migration");save()
        with sql() as c:
            for n, in c.execute("select name from sqlite_schema where type='index' and sql is not null").fetchall():
                assert n in ("object_identity","object_paths","dir_paths","volume_roots","snapshot_time")
                c.execute('drop index '+n)
            c.execute("pragma user_version=1")
        cli("list",code=1);save()
        assert read("pragma user_version")==[(2,)] and read("select count(*) from paths")==[(2,)]
        with sql() as c:c.execute("pragma user_version=99")
        cli("save",folder,"--confirm-save",code=1);assert read("pragma user_version")==[(99,)]
    elif case=="alias":
        save()
        original=root/"preserved";original.write_bytes(b"must survive")
        side=db.with_name(db.name+"-journal");os.link(original,side)
        try:
            cli("save",folder,"--confirm-save",code=1)
            assert original.read_bytes()==b"must survive" and os.path.samefile(original,side)
        finally:
            side.unlink()
        assert read("select count(*) from snapshots")==[(1,)]
    elif case=="rollback":
        f.write_bytes(b"atomic");save()
        with sql() as c:c.execute("create trigger fail before insert on paths begin select raise(abort,'fixture interruption'); end")
        cli("save",folder,"--confirm-save",code=1)
        assert read("select count(*) from snapshots")==[(1,)] and read("select count(*) from objects")==[(1,)]
        assert cli("integrity").startswith("integrity=ok")
    elif case=="wal":
        save()
        # Simulate a killed writer in a private database, retaining committed and uncommitted frames.
        subprocess.run([sys.executable,"-c","import sqlite3,sys,os;c=sqlite3.connect(sys.argv[1]);c.execute('pragma wal_autocheckpoint=0');c.execute('update snapshots set version=?',('preserved',));c.commit();c.execute('begin immediate');c.execute('delete from snapshots');os._exit(0)",db],check=True)
        assert db.with_name(db.name+"-wal").exists()
        assert "preserved" in cli("inspect","1")
        with sql() as c:
            c.execute("begin immediate")
            cli("list")
            cli("save",folder,"--confirm-save",code=1)
        assert read("select count(*) from snapshots")==[(1,)]
    elif case=="unicode":
        f.write_bytes(b"unicode");save()
        assert read("select name,format from paths")==[(f.name,"ai-model")]
        assert read("select path from paths")[0][0].endswith(str(f))
        assert str(folder) in cli("list") and str(folder) in cli("inspect","1")
    elif case=="objects":
        f.write_bytes(b"big");other=folder/"second";save()
        os.link(f,other);save();s,ev=compare()
        assert s["link_add"]=="1" and s["new_objects"]=="1" and s["new_paths"]=="2" and s["net_logical"]=="0"
        other.unlink();save();s,ev=compare(2,3);assert s["link_remove"]=="1" and s["removed"]=="0"
    elif case=="lifecycle":
        f.write_bytes(b"abc");(folder/"remove").write_bytes(b"gone")
        sub=folder/"moved";sub.mkdir();save()
        new=sub/"renamed.bin";f.rename(new);new.write_bytes(b"longer material")
        (folder/"add.txt").write_bytes(b"unique birth");(folder/"remove").unlink();save()
        s,ev=compare();assert s["added"]==s["removed"]==s["moved"]==s["resized"]=="1",s
        assert {x["kind"] for x in ev}>={"added","removed","moved-renamed","size"}
        new.write_bytes(b"x");save();s,ev=compare(2,3);assert s["net_logical"]==str(1-len(b"longer material"))
        new.rename(new.with_name("newname"));save();assert compare(3,4)[1][0]["kind"]=="renamed"
        moved=sub/"newname";destination=folder/moved.name;moved.rename(destination)
        save();assert [x["kind"] for x in compare(4,5)[1]]==["moved"]
    elif case=="metadata":
        f.write_bytes(b"same bytes");save();st=f.stat()
        os.utime(f,ns=(st.st_atime_ns,st.st_mtime_ns+4000000000))
        save();s,ev=compare()
        assert [x["kind"] for x in ev]==["metadata"] and s["resized"]=="0" and f.read_bytes()==b"same bytes"
        assert C.windll.kernel32.SetFileAttributesW(str(f),0x22)
        save();s,ev=compare(2,3)
        assert [x["kind"] for x in ev]==["metadata"] and s["resized"]=="0" and f.read_bytes()==b"same bytes"
    elif case=="partial":
        private=folder/"private";private.mkdir();(private/"inside").write_bytes(b"readable");save()
        k=C.WinDLL("kernel32",use_last_error=True);k.CreateFileW.restype=C.c_void_p
        h=k.CreateFileW(str(private),1,0,None,3,0x02000000,None);assert h!=C.c_void_p(-1).value
        try:
            cli("save",folder,"--confirm-save",code=3);save("--include-partial")
        finally:k.CloseHandle(C.c_void_p(h))
        s,ev=compare();assert s["coverage_complete"]=="0" and s["removed"]==s["net_logical"]=="unknown"
        assert [x["kind"] for x in ev]==["unobserved"] and read("select complete from snapshots order by id")==[(1,),(0,)]
        # Use a handle opened before applying an empty DACL to this owned directory.
        import ctypes.wintypes as W
        sec=C.WinDLL("advapi32",use_last_error=True)
        raw=k.CreateFileW(str(private),0x60000,7,None,3,0x02000000,None)
        assert raw!=C.c_void_p(-1).value
        h=W.HANDLE(raw);old=C.c_void_p();sd=C.c_void_p();empty=C.create_string_buffer(8)
        control=C.c_ushort();rev=W.DWORD()
        try:
            assert sec.GetSecurityInfo(h,1,4,None,None,C.byref(old),None,C.byref(sd))==0
            assert sec.GetSecurityDescriptorControl(sd,C.byref(control),C.byref(rev)) and sec.InitializeAcl(empty,8,2)
            assert sec.SetSecurityInfo(h,1,0x80000004,None,None,empty,None)==0
            try:
                save("--include-partial")
            finally:
                flags=0x80000004 if control.value&0x1000 else 0x20000004
                assert sec.SetSecurityInfo(h,1,flags,None,None,old,None)==0
        finally:
            if sd:k.LocalFree(sd)
            k.CloseHandle(h)
        s,ev=compare(1,3)
        assert s["removed"]==s["net_logical"]=="unknown" and [x["kind"] for x in ev]==["unobserved"]
        assert (private/"inside").read_bytes()==b"readable"
    elif case=="incompatible":
        f.write_bytes(b"identity");sub=folder/"sub";sub.mkdir();save();save(scope=sub)
        assert "roots" in cli("compare","1","2",code=1)
        rules=root/"rules";rules.write_bytes(b"# a private rules fingerprint\n");save("--rules",rules)
        assert "fingerprints" in cli("compare","1","3",code=1)
        # Inject a different volume identity with the same raw file ID. No cross-volume match.
        with sql() as c:c.execute("update roots set volume='another-volume' where s=3");c.execute("update snapshots set rules=(select rules from snapshots where id=1) where id=3")
        assert "volumes" in cli("compare","1","3",code=1)
        # Keep the same two-volume scope on both sides. Give the second object
        # the other volume while preserving its raw file ID and creation time.
        save()
        with sql() as c:
            for snap in (1,4):
                c.execute("insert into roots select s,'fixture-other-volume','fixture-second-root','fixture-volume-guid','X:',label,fs,total,used,free from roots where s=?",(snap,))
            c.execute("update objects set volume='fixture-volume-guid' where s=4")
        s,ev=compare(1,4)
        assert s["added"]==s["removed"]=="1" and s["moved"]=="0"
        assert {x["kind"] for x in ev}=={"added","removed"}
    elif case=="uncertainty":
        f.write_bytes(b"test");save();save()
        with sql() as c:
            c.execute("update objects set birth=birth+1 where s=2")
        s,ev=compare();assert s["added"]==s["removed"]=="1" and s["moved"]=="0"
        with sql() as c:c.execute("update objects set id=NULL,strong=0,alloc=NULL where s=2")
        s,ev=compare();assert s["moved"]=="0" and s["net_allocation"]=="unknown" and s["new_unknown_alloc"]=="1"
        assert any(x["kind"]=="uncertain-match" for x in ev)
        with sql() as c:c.execute("update objects set logical=5368709123 where s=2")
        s,ev=compare();assert any(x["new_bytes"]=="5368709123" for x in ev)
    elif case in ("lost-path","orphan","lost-directory"):
        f.write_bytes(b"unchanged")
        save()
        save()
        with sql() as c:
            if case=="lost-directory":
                c.execute("delete from dirs where s=2")
            elif case=="lost-path":
                c.execute("delete from paths where s=2")
            else:
                c.execute("delete from paths where s=2")
                c.execute("update snapshots set files=0 where id=2")
            assert c.execute("pragma quick_check").fetchall()==[("ok",)]
        before=read("select * from snapshots")
        result=cli("compare","1","2",code=1)
        assert "history_error=" in result and "removed" not in result
        assert "history_error=" in cli("integrity",code=1)
        assert before==read("select * from snapshots")
    elif case=="overlap":
        sub=folder/"sub";sub.mkdir();(sub/"f").write_bytes(b"1")
        save();cli("save",sub,folder,folder,"--confirm-save");s,ev=compare()
        assert not ev and s["net_logical"]=="0" and read("select count(*) from roots")==[(2,)]
    else:raise ValueError(case)
print(case,"passed")
