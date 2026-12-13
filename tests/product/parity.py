"""Same bounded Temp input, compare actual GUI worker and production CLI without touching user files."""
import json,os,pathlib,subprocess,sys,uuid
gui,cli,base=sys.argv[1:]
root=pathlib.Path(base)/str(uuid.uuid4())/"Temp"
root.mkdir(parents=True)
target=root/"sample.tmp"
target.write_bytes(b"x"*9187)
(root/"notes.pdf").write_bytes(b"private")
env=dict(os.environ,TEMP=str(root),TMP=str(root))
p=subprocess.run([gui,"cleanup-parity"],env=env,timeout=55,capture_output=True)
assert p.returncode==0,(p.stdout,p.stderr)
line=next(line for line in p.stdout.splitlines() if line.startswith(b"measurement "))
q=subprocess.run([cli,"cleanup","detect","--category","system"],env=env,timeout=30,capture_output=True)
assert q.returncode in (0,3)
row=next(r for r in json.loads(q.stdout)["items"] if r["rule"]=="system.user-temp")
assert list(map(int,line.split()[1:]))==[row[k] for k in ("files","logical","known_allocated","unknown_allocation_files","incomplete")]
assert row["files"]==1 and row["logical"]==9187 and target.read_bytes()==b"x"*9187
assert (root/"notes.pdf").read_bytes()==b"private"
