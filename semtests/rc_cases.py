"""Four-config RC gates. All data and preferences belong to this private test."""
import os, tempfile, sys, json, subprocess, shutil, struct
from pathlib import Path
from contracts import execute,rows,toc,png,snapshot
import game
exe,cli,home=map(lambda x:Path(x).resolve(),sys.argv[1:4])
which=sys.argv[4]
home.mkdir(parents=True,exist_ok=True)
out=home/'previews';out.mkdir(exist_ok=True)
os.environ['DSVM_INVENTORY_ONLY']='1'
def sample(root):
    steam=root/'steamapps'
    for i,title in ((365670,'Blender'),(99100342,'Aurora Valley'),(99100344,'River Lane')):
        d=steam/'common'/title
        d.mkdir(parents=True)
        (steam/f'appmanifest_{i}.acf').write_text('"AppState"\n{\n"appid" "%d"\n"installdir" "%s"\n"name" "%s"\n"StateFlags" "4"\n}\n'%(i,title,title),encoding='utf8')
        shutil.copyfile(cli,d/(title+'.exe'))
        if i==365670:
            (d/'notes.dat').write_bytes(bytes(1400));continue
        (d/'Engine').mkdir();(d/'Aurora/Binaries').mkdir(parents=True)
        packs=d/'Aurora/Content/Paks';packs.mkdir(parents=True)
        for tag in ('meadow','Harbour','Forest','Hills'):
            (packs/(tag+'.utoc')).write_bytes(toc());(packs/(tag+'.ucas')).write_bytes(bytes(65536))
        (packs/'orphan.ucas').write_bytes(bytes(65536))
        for tag,display in [('Sky','天空花园'),('Spring','Blossom Fields')]:
            m=d/'Aurora'/'Mods'/'Local'/tag
            x=m/'Content/Paks/Windows';x.mkdir(parents=True)
            (m/(tag+'.uplugin')).write_text(json.dumps(dict(FileVersion=3,Version=1,FriendlyName=display,CanContainContent=True),ensure_ascii=False),encoding='utf8')
            (x/(tag+'.pak')).write_bytes(game.pak())
            (x/(tag+'.utoc')).write_bytes(toc());(x/(tag+'.ucas')).write_bytes(bytes(65536))
    (root/'同名伪装.dll').write_bytes(png())
    (root/'海报.png').write_bytes(png())
    (root/'关联样本.dat').write_bytes(bytes(47000));os.link(root/'关联样本.dat',root/'同一对象.dat')
    (root/'用途待查.xyz').write_bytes(bytes(8420))
    for folder,n,m in [('相册',12,1),('混合',2,2)]:
        d=root/folder;d.mkdir()
        for i in range(n):(d/f'图 {i}.png').write_bytes(png())
        for i in range(m):(d/f'杂项 {i}.xxxnovel').write_bytes(bytes(193))
    (root/('宽字🔍'*33+'.png')).write_bytes(png())
    def atom(k,b):return struct.pack('>I',8+len(b))+k+b
    m=atom(b'mdhd',bytes(24))+atom(b'hdlr',bytes(8)+b'vide'+bytes(12))+atom(b'minf',atom(b'free',b''))
    (root/'日落时分.mp4').write_bytes(atom(b'ftyp',b'isom'+bytes(4)+b'iso2')+atom(b'moov',atom(b'trak',atom(b'mdia',m)))+atom(b'mdat',bytes(1650000)))
def ui(mode):
    z=subprocess.run([exe,case/'settings.ini',root,out,mode],creationflags=subprocess.CREATE_NO_WINDOW,
           timeout=100,capture_output=True,env=dict(os.environ,DSVM_SYNTHETIC_UI='1'))
    assert z.returncode==0,(z.returncode,z.stderr[-400:])
    return json.loads(z.stdout)
def totals():
    obj=execute(cli,root,'smart','--inventory-only','--paths')
    flat=rows(obj,root)
    for state,keys,agg in [('membership_state',('unattributed','verified','candidate','location_only','conflict'),obj['membership_space']),
                            ('allocation_state',('allocation_known','allocation_alias','allocation_unknown'),obj)]:
        assert sum(agg[k]['files'] for k in keys)==obj['files']==len(before)
        assert sum(agg[k]['bytes'] for k in keys)==obj['logical']==sum(t[0] for t in before.values())
        assert sum(agg[k]['charged'] for k in keys)==obj['allocated']
        for j,key in enumerate(keys):
            part=[v for v in flat.values() if v[state]==j]
            assert agg[key]==dict(files=len(part),bytes=sum(v['size'] for v in part),charged=sum(v['charged'] for v in part))
    assert obj['objects']+1==obj['files'] and obj['allocation_alias']['files']==1
    assert obj['membership_space']['location_only']['files']>0
    assert {flat[q]['allocation_state'] for q in ('关联样本.dat','同一对象.dat')}=={0,1}
    assert flat['相册/图 0.png']['directory_majority_use']>0
    assert flat['相册/杂项 0.xxxnovel']['layers'][3]['trust']!=3
    assert flat['混合/图 0.png']['directory_majority_use']==0
    assert flat['同名伪装.dll']['layers'][3]['trust']!=3
    assert all(v['layers'][3]['trust']!=3 for k,v in flat.items()if k.endswith('/orphan.ucas'))
    return dict(partitions=2,files=obj['files'],objects=obj['objects'],charged=obj['allocated'],logical=obj['logical'])
def degraded():
    target=case/'Alternate';target.mkdir()
    app=target/cli.name;shutil.copyfile(cli,app)
    def run(mode='smart'):return execute(app,root,mode,'--inventory-only','--paths')
    k=target/'packs/knowledge';k.mkdir(parents=True)
    model=target/'packs/so/model.bin';model.parent.mkdir()
    for v in (b'',b'SQLite format 3\0'+bytes(600)):
        (k/'semantics.sqlite').write_bytes(v)
        obj=run()
        assert obj['files']==len(before) and obj['dkb_error'] and not obj['dkb'] and not obj['read_bytes']
    shutil.copyfile(cli.parent/'packs/knowledge/semantics.sqlite',k/'semantics.sqlite')
    for n in ('public.sqlite','layout.dkl'):(k/n).write_bytes(b'invalid')
    model.write_bytes(b'invalid')
    obj=run()
    assert obj['dkb'] and not obj['so'] and obj['so_error'] and obj['layout_error']
    assert not obj['lrm'] and obj['probes'] and obj['levels'][3]['checked']['files']>0
    shutil.copyfile(cli.parent/'packs/so/model.bin',model)
    obj=run('deep')
    assert obj['so'] and obj['dkb'] and not obj['lrm'] and obj['lrm_error']
    return dict(rejected_core=2,rejected_layout=True,rejected_model=True,missing_deep=True)
with tempfile.TemporaryDirectory(dir=home,prefix='rc-') as case:
    case=Path(case);root=case/'Owned-RC-Sample'
    sample(root);before=snapshot(root)
    if which=='totals':result=totals()
    elif which=='degraded':result=degraded()
    elif which.startswith('hub_'):
        result=ui(which)
        if which=='hub_groups':
            assert result['items']==len(before) and result['logical']==sum(b[0] for b in before.values())
            assert (case/'results.db').is_file()
            result.update(ui('hub_reopen'))
            assert result['reopened']==result['folders']
    else:
        assert which=='flow'
        result=ui('first');assert result['files']==len(before) and (case/'results.db').is_file()
        assert before==snapshot(root)
        (root/'new.png').write_bytes(png());before=snapshot(root)
        result.update(ui('resume'));assert result['stored']+1==len(before)
    assert before==snapshot(root)
    print(json.dumps(result))
