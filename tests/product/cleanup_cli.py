import json
import subprocess
import sys
exe,case=sys.argv[1:]
args={
    "help":["--help"],"no-category":["detect"],"no-command":[],
    "force":["detect","--all-categories","--force"],"delete":["delete"],
    "execute":["execute"],"plan":["detect","--category","recycle-bin","--select","shell.recycle-bin"],"missing-value":["detect","--category"],
    "bad-category":["detect","--category","anywhere"],"read-only":["detect","--category","system","--dry-run"],
    "apps":["detect","--category","applications"],"all":["detect","--all-categories"],
    "traces":["detect","--category","traces"],"bin":["detect","--category","recycle-bin"],
    "preview":["preview","--category","system"],"audit":["history"],
    "selection":["detect","--category","system","--select","system.user-temp"],
}
p=subprocess.run([exe,"cleanup",*args[case]],capture_output=True,timeout=30)
if case=="help":
    assert p.returncode==0 and b"read-only" in p.stdout.lower()
    for word in (b"execute",b"preview",b"history",b"traces",b"recycle-bin",b"select",b"permanent"):
        assert word not in p.stdout.lower()
elif case in ("read-only","apps","all"):
    data=json.loads(p.stdout)
    assert p.returncode in (0,3) and (data["state"]=="partial")==(p.returncode==3)
    assert data["read_only"] and data["schema"]==2 and "plan" not in data
    assert {r["category"] for r in data["items"]}=={"apps":{"applications"},"read-only":{"system"},"all":{"system","applications"}}[case]
    for row in data["items"]:
        assert "selected" not in row and "rule_action" not in row
        assert all(row[k] for k in ("purpose","purpose_zh","impact","impact_zh","match","group","name","name_zh"))
        assert row["management_uri"]==("ms-settings:storagesense" if row["category"]=="system" else None)
        if row["state"]=="AccessDenied":assert row["incomplete"]
    for row in [*data["items"],data["union"]]:
        missing=row.get("access","metadata-read")!="metadata-read"
        assert row["allocation_total"]==(None if missing or row["unknown_allocation_files"] or row["incomplete"] else row["known_allocated"])
        assert row["logical_total"]==(None if missing or row["incomplete"] else row["logical"])
else:assert p.returncode==2 and not p.stdout and b"read-only" in p.stderr
