"""Per-run isolated browser layouts. Never derive the target from a real browser."""
import os,sys,subprocess,hashlib,shutil,_winapi
from pathlib import Path
exe,parent,case=sys.argv[1:]
parent=Path(parent).resolve(strict=True)
assert parent.name=='cleanup-fixtures' and (parent.parent/'CTestTestfile.cmake').is_file()
base=parent/'Case93'
base.mkdir() # exclusive. Do not touch any pre-existing tree.
local=base/'Local'
try:
    (base/'Temp').mkdir()
    (base/'Windows').mkdir()
    leaves=[]
    for j,sub in enumerate(('Microsoft/Edge/User Data/Default/Cache/Cache_Data','Google/Chrome/User Data/Default/Cache/Cache_Data','Mozilla/Firefox/Profiles/demo.default-release/cache2/entries')):
        folder=local/sub
        folder.parent.mkdir(parents=True)
        if case=='reparse' and not j:
            (base/'remote').mkdir()
            _winapi.CreateJunction(str(base/'remote'),str(folder))
        else:folder.mkdir()
        if case!='marker' or j:
            ((folder.parent if j==2 else folder)/'index').write_bytes(b'dedicated synthetic index')
        for k in range(3 if not j else 1):
            file=folder/(f'{k+17:016x}_0' if j<2 else 'a'*40)
            file.write_bytes(bytes([12+k+j])*((k+j+1)*209715+512))
            if not j:
                if case=='hardlink':os.link(file,base/f'alias-{k}')
                if case=='readonly':file.chmod(0o444)
                if case=='streams':Path(str(file)+':audit').write_bytes(b'test')
            leaves.append(file)
        (folder/'personal.docx').write_bytes(b'not a cache entry')
    def identity(path):
        return (path.stat().st_ino,hashlib.sha256(path.read_bytes()).digest())
    original={p:identity(p) for p in leaves}
    keep={p:identity(p) for p in local.rglob('*') if p.is_file() and p not in original}
    env=dict(os.environ,DSVM_VERIFY93='1')
    if case=='duplicate':env['DSVM_VERIFY_DUP']='1'
    rc=subprocess.run([exe,'final-'+case],env=env,timeout=48).returncode
    assert rc==(93 if case=='crash' else 0),(case,rc)
    assert all(identity(p)==v for p,v in keep.items())
    moved=0
    for p,v in original.items():
        if p.exists():
            assert identity(p)==v
        elif case=='missing' and p==leaves[0]:continue
        else:
            hits=list((local/'DSVM/Recovery').glob('*/'+p.relative_to(local).as_posix()))
            assert len(hits)==1 and identity(hits[0])==v and p!=leaves[1]
            moved+=1
    expected={'success':4,'retire':4,'cancel':1,'crash':1,'close':1,'late':3,'denied':3}.get(case,0)
    assert moved==expected,(case,moved,expected)
    print(case,'verified file IDs and SHA256, moved',moved)
finally:
    if case=='reparse':
        link=local/'Microsoft/Edge/User Data/Default/Cache/Cache_Data'
        if link.is_junction():link.rmdir()
    assert base.resolve()==parent/'Case93' and not base.is_junction()
    for p in base.rglob('*'):
        if p.is_file() and not p.is_symlink():p.chmod(0o600)
    shutil.rmtree(base)
