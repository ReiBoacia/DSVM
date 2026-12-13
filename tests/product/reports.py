"""Compare the production writers using native scans in an isolated test window."""
from pathlib import Path
import sys, csv, json, tempfile, subprocess

def read_json(name):
    return json.loads(Path(name).read_text(encoding="utf-8"))

def check():
    labels = "volumes categories directories files duplicates snapshots changes cache activity".split()
    for i, label in enumerate(labels):
        doc = read_json(f"报告 {i}.json")
        assert doc["report"] == label and doc["schema"] == "1"
        assert doc["dsvm_version"].startswith("v1.0.0") and doc["exported_utc"].endswith("Z")
        assert doc["paths"] == "hidden" and doc["selection"] == "all" and doc["accounting"]
        assert doc["rows"] and "test-work" not in json.dumps(doc, ensure_ascii=False)
        for row in doc["rows"]:
            assert all(row.get(k) is None for k in ("path","oldpath","newpath","scope","drives","volumes","label"))
        with open(f"报告 {i}.csv", encoding="utf-8-sig", newline="") as file:
            reader = csv.DictReader(file, strict=True)
            assert len(reader.fieldnames) == len(set(reader.fieldnames)), reader.fieldnames
            meta = next(reader)
            assert meta["row_type"] == "metadata" and meta["report"] == label
            rows = list(reader)
        assert len(rows) == len(doc["rows"])
        for row, other in zip(rows, doc["rows"]):
            assert row["row_type"] == "data" and None not in row
            for key, value in other.items():
                raw = value or ""
                if raw.lstrip().startswith(("=", "-", "+", "@")):
                    raw = "'" + raw
                assert raw == row[key], (i, key, raw, row[key])
        print(label, len(rows))
    files = read_json("报告 3.json")
    assert sum(int(row["logical_bytes"]) for row in files["rows"]) == 740
    assert files["observed_from_utc"] and files["observed_to_utc"]
    assert len(read_json("报告 4.json")["rows"]) == 2
    assert all(row["scope"] is None for row in read_json("报告 5.json")["rows"])
    assert all(row["oldpath"] is None and row["newpath"] is None for row in read_json("报告 6.json")["rows"])
    assert all(row["path"] is None for row in read_json("报告 7.json")["rows"])
    current = read_json("current.json")
    assert "资料 归档" in current["scope"] and len(current["rows"]) == 1
    assert current["selection"] == "filtered" and current["rows"][0]["name"] == "=表,中文.txt"
    assert len(read_json("selected.json")["rows"]) == 1
    matched = read_json("matched.json")
    assert len(matched["rows"]) == 1 and "新增" in matched["rows"][0]["newpath"]
    edge = read_json("edge.json")["rows"][0]
    assert edge["logical_bytes"] == str(2**64-1) and edge["allocated_bytes"] is None
    assert edge["allocation_known"] == "no" and edge["name"] == ' =1,"引号"\r\n第二行'
    with open("edge.csv", encoding="utf-8-sig", newline="") as file:
        row = list(csv.DictReader(file, strict=True))[1]
        assert row["name"] == "'" + edge["name"] and row["allocated_bytes"] == ""
    assert not list(Path().glob("*.tmp"))

with tempfile.TemporaryDirectory(prefix="DSVM 导出 ", dir=sys.argv[2]) as folder:
    import os
    start = os.getcwd()
    try:
        os.chdir(folder)
        subprocess.run([sys.argv[1], "product-reports"], check=True, timeout=45)
        check()
    finally:
        os.chdir(start)
