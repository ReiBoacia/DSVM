"""Native hidden-window exercise with private, disposable settings and owned files."""
from pathlib import Path
from contracts import create,snapshot,png
from game import create as games
import subprocess,sys,json,tempfile,os
exe,cli=map(lambda x:Path(x).resolve(strict=True),sys.argv[1:3])
home=Path(sys.argv[3]).resolve()
home.mkdir(parents=True,exist_ok=True)
out=Path(sys.argv[4]).resolve() if len(sys.argv)>4 else home/'previews'
out.mkdir(parents=True,exist_ok=True)
with tempfile.TemporaryDirectory(dir=home,prefix='visual-') as d:
    settings=Path(d)/'settings.ini'
    root=Path(d)/'Example'
    create(root,cli);games(root/'Library')
    for i in range(9):
        f=root/'src'/('module%d.py'%i);f.parent.mkdir(exist_ok=True);f.write_bytes(b'def run(): pass\n')
    f=root/'tools'/'renamed.dll';f.parent.mkdir(exist_ok=True);f.write_bytes(png())
    # A controlled Steam layout. Labels on this screen are example folders.
    for app,title in [(365670,'Blender'),(99100342,'Aurora Valley'),(99100343,'Studio Light')]:
        steam=root/'steamapps';d=steam/'common'/title
        d.mkdir(parents=True,exist_ok=True)
        (steam/('appmanifest_%d.acf'%app)).write_text('"AppState"\n{\n"appid" "%d"\n"installdir" "%s"\n"name" "%s"\n"StateFlags" "4"\n}\n'%(app,title,title),encoding='utf8')
        (d/(title+'.exe')).write_bytes(exe.read_bytes())
        if app==99100342:
            (d/'Engine').mkdir();(d/'Aurora'/'Binaries').mkdir(parents=True)
            D=d/'Aurora/Content/Paks'
            from contracts import toc
            D.mkdir(parents=True)
            (D/'meadow.utoc').write_bytes(toc());(D/'meadow.ucas').write_bytes(bytes(65536))
            for base,display in [('Sky','天空花园'),('Spring','Blossom Fields'),('Coast','夏日海岸')]:
                mod=d/'Aurora'/'Mods'/'Local'/base
                files=mod/'Content'/'Paks'/'Windows'
                files.mkdir(parents=True)
                (mod/(base+'.uplugin')).write_text(json.dumps(dict(FileVersion=3,Version=1,FriendlyName=display,CanContainContent=True),ensure_ascii=False),encoding='utf8')
                (files/(base+'.utoc')).write_bytes(toc());(files/(base+'.ucas')).write_bytes(bytes(65536))
                from game import pak
                (files/(base+'.pak')).write_bytes(pak())
            import struct
            cache=d/'xpak_cache';cache.mkdir()
            table=bytearray(98304)
            struct.pack_into('<4sHHQQQ',table,0,b'KAPI',3,23,0,1,len(table))
            struct.pack_into('<QQQ',table,1952,220,32768,220*20)
            for i in range(220):
                struct.pack_into('<QIII',table,32768+20*i,i+1,7500,i*32,3750)
            (cache/'cache_1_2.xpak').write_bytes(table)
            (cache/'cache_1_2.xpakdata').write_bytes(bytes(4096*220))
        (d/'resources.dat').write_bytes(bytes(190000+(app%6)*55000))
    import struct,base64
    def atom(k,b):return struct.pack('>I',len(b)+8)+k+b
    def media(kind):
        m=atom(b'mdhd',bytes(24))+atom(b'hdlr',bytes(8)+kind+bytes(12))+atom(b'minf',atom(b'free',b''))
        return atom(b'ftyp',b'isom'+bytes(4)+b'iso2')+atom(b'moov',atom(b'trak',atom(b'mdia',m)))+atom(b'mdat',bytes(1250000))
    (root/'旅行短片.mp4').write_bytes(media(b'vide'))
    (root/'钢琴练习.m4a').write_bytes(media(b'soun'))
    (root/'过渡动画.gif').write_bytes(base64.b64decode('R0lGODlhAQABAIAAAAAAAP///ywAAAAAAQABAAACAUwAOw=='))
    before=snapshot(root)
    p=subprocess.run([str(exe),str(settings),str(root),str(out)],capture_output=True,
                     env=dict(os.environ,DSVM_SYNTHETIC_UI='1',DSVM_INVENTORY_ONLY='1'),timeout=240,creationflags=subprocess.CREATE_NO_WINDOW)
    if p.returncode:raise RuntimeError((p.returncode,p.stdout[-600:],p.stderr[:360]))
    result=json.loads(p.stdout)
    import csv
    report=json.loads(Path(str(settings)+'-insights.json').read_bytes())
    filtered=json.loads(Path(str(settings)+'-subset.json').read_bytes())
    assert report['report']=='semantics' and len(report['rows'])==result['files']
    assert report['paths']=='hidden' and report['scope'] is None
    for x in (report,filtered):
        assert not any(q in json.dumps(x,ensure_ascii=False) for q in ('Aurora Valley','Studio Light','天空花园','Blossom Fields','夏日海岸','旅行短片','Example','visual-'))
        assert all(set(row[k]for k in ['layout_rule','layout_hint','layout_scope','layout_evidence'])=={None} for row in x['rows'])
        assert all("catalog_note" in row and "engine_check" in row for row in x["rows"])
        assert all(set(row[k] for k in ('path','summary','file_owner','module'))=={None} for row in x['rows'])
    assert {r['row'] for r in filtered['rows']}=={r['row']for r in report['rows']if r['purpose_state']!='checked'}
    assert filtered['selection']=='filtered'
    assert sum(int(r['logical_bytes'])for r in report['rows'])==result['bytes']
    assert sum(int(r['charged_bytes'])for r in report['rows'])==result['disk']
    assert sum(r['purpose_state']=='checked'for r in report['rows'])==result['L4']
    with Path(str(settings)+'-insights.csv').open(encoding='utf-8-sig',newline='') as fp:
        table=csv.DictReader(fp)
        assert len(table.fieldnames)==len(set(table.fieldnames))
        assert "catalog_note" in table.fieldnames and "engine_check" in table.fieldnames
        next(table)
        data=list(table)
        assert len(data)==result['files']
        assert all(all((expected[k] or '')==r[k] for k in expected)for expected,r in zip(report['rows'],data))
    assert len(table.fieldnames)==58 and len(report['rows'][0])==45
    assert table.fieldnames[13:56]==list(report['rows'][0])[:43] and table.fieldnames[55]=='layout_evidence'
    assert table.fieldnames[-2:]==list(report['rows'][0])[-2:]==['allocation_state','membership_state']
    explicit=json.loads(Path(str(settings)+'-fixture.json').read_bytes())
    with Path(str(settings)+'-fixture.csv').open(encoding='utf-8-sig',newline='')as fp:
        export=csv.DictReader(fp);next(export);sheet=list(export)
    assert len(sheet)==len(explicit['rows'])==result['files']
    from contracts import execute,rows
    check=execute(cli,root,'smart','--inventory-only','--no-lrm','--paths')
    original=rows(check,root)
    ok=0
    for item,record in zip(explicit['rows'],sheet):
        assert all((item[k]or '')==record[k] for k in ('layout_hint','layout_scope','layout_rule','layout_evidence'))
        key=Path(item['path'].removeprefix('\\\\?\\')).relative_to(root).as_posix()
        obs=original[key]
        for field,words in [('allocation_state',('已知实际占用','硬链接，已在另一处计入','实际占用未知')),
                            ('membership_state',('归属未定','已核实归属','候选归属','仅知安装位置','归属证据冲突'))]:
            assert 0<=obs[field]<len(words)
            assert item[field]==record[field]==words[obs[field]],(field,obs[field])
        assert obs['layout_id']==(item['layout_rule']or'')
        if obs['layout_id']:
            assert obs['layout_hint']==item['layout_hint'] and obs['layout_evidence']==item['layout_evidence']
            assert item['layout_scope']==('location_only' if obs['layout_location_only']else'candidate')
            ok+=1
    assert ok==result['layout_files']+result['layout_locations'] and ok>=2
    result['semantic_export']=dict(full=len(data),pending=len(filtered['rows']),hidden=True,matched=True)
    after=snapshot(root)
    if result['files']!=len(before) or before!=after:
        from contracts import execute,rows
        probe=execute(cli,root,'smart','--paths',allowed=(0,3))
        names=set(rows(probe,root))
        missing=[k for k in before if Path(k).as_posix() not in names]
        raise AssertionError((result['files'],len(before),list(after.keys()-before.keys()),[k for k in before if before[k]!=after.get(k)],missing))
    assert all((out/(name+'.png')).stat().st_size>5120 for name in ['start','smart','dark','narrow','layout','evidence'])
    print(json.dumps(dict(**result,unchanged=True)))
