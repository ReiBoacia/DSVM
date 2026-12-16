"""Independent positive layouts, nested program rebasing and broad-root controls."""
from contracts import execute,rows,snapshot,png,toc
from pathlib import Path
from game import vpk,pak
from unity_stream import make
import sys,tempfile,os
APP='Meadow'
def put(base,k,v):
    f=base/k;f.parent.mkdir(exist_ok=True,parents=True);f.write_bytes(v);return f
def bins(r,exe,dll,kind,*,title=APP):
    put(r,title+'.exe',exe)
    if kind=='ue':
        put(r,'Engine/runtime.bin',b'')
        put(r,'Scene/Binaries/Win64/Meadow.exe',exe)
        put(r,'Scene/Content/Paks/a.utoc',toc())
        put(r,'Scene/Content/Paks/a.ucas',bytes(65536))
        put(r,'Scene/Content/Paks/a.pak',pak())
    elif kind=='unity':
        put(r,'UnityPlayer.dll',dll)
        put(r,'steam_api64.dll',dll)
        put(r,title+'_Data/globalgamemanagers',bytes(256))
        put(r,title+'_Data/Managed/runtimes.dll',dll)
        put(r,title+'_Data/sharedassets0.assets',make(22,28,'normal',b'sharedassets0.assets.resS'))
        put(r,title+'_Data/sharedassets0.assets.resS',bytes(768))
    elif kind in ('source','source2'):
        modern=kind=='source2';prefix=r/'game'if modern else r
        put(prefix,('bin/win64/engine2.dll'if modern else'bin/engine.dll'),dll)
        if modern:put(prefix,'bin/win64/'+title+'.exe',exe)
        q=prefix/'Demo'
        put(q,'gameinfo.gi'if modern else'gameinfo.txt',b'"GameInfo" { // ignored\n FileSystem { SearchPaths { Game "SomePublicKey" } } }')
        put(q,'resources_dir.vpk',vpk())
        put(q,'resources_000.vpk',bytes(256))
        put(q,'resources_001.vpk',bytes(256))
    elif kind=='app':
        put(r,'python.exe',(Path(sys.argv[1]).parent/'scope_py.exe').read_bytes());put(r,'pythonw.exe',(Path(sys.argv[1]).parent/'scope_pyw.exe').read_bytes());put(r,'Lib/abc.py',b'# example\n')
    return put(r,'unfamiliar.z9zz',b'\x9f'*40)
def setup(p,exe,dll):
    for k in ('ue','unity','source','source2','app'):
        r=p/k/'Games'/APP
        bins(r,exe,dll,k)
        put(r,'Photos/mixed.png',png())
    p1=p/'nested'/'Games'/APP
    bins(p1,exe,dll,'ue')
    bins(p1/'Extras'/'ToolKit',exe,dll,'app')
    put(p1,'Downloads/extra.png',png());put(p1,'Desktop/item.png',png())
    for n in ('SteamLibrary','Downloads','下载','Apps','Program Files','Games','Mods','Software'):
        bins(p/'broad'/n,exe,dll,'ue')
    bins(p/'dead'/'Unity',exe,dll,'unity')
    (p/'dead'/'Unity'/'UnityPlayer.dll').write_bytes(png())
    bins(p/'dead'/'UE',exe,dll,'ue')
    (p/'dead'/'UE'/'Scene/Content/Paks/a.pak').write_bytes(b'bad')
    (p/'dead'/'UE'/'Scene/Content/Paks/a.ucas').write_bytes(b'bad')
    bins(p/'dead'/'Valve',exe,dll,'source2')
    (p/'dead'/'Valve'/'game/Demo/gameinfo.gi').write_bytes(b'GameInfo {NoFileSystem "SearchPaths"}')
    bins(p/'dead'/'Different',exe,dll,'ue',title='Other title')
    put(p,'false/Engine/foo.xml',b'<xml>Not a product</xml>')
    put(p,'false/Mods/Extra.png',png())
    put(p,'false/Apps/Launcher.exe',exe)
    put(p,'false/Photos/unlabeled.unknown',b'x')
def main():
    cli=Path(sys.argv[1]);base=Path(sys.argv[2]);base.mkdir(exist_ok=True,parents=True)
    module=Path(sys.argv[3]);exe=Path(sys.argv[4]).read_bytes();dll=module.read_bytes()
    with tempfile.TemporaryDirectory(prefix='root-layer-',dir=base)as directory:
        p=Path(directory);setup(p,exe,dll);snap=snapshot(p)
        out=execute(cli,p,'smart','--no-lrm','--paths');data=rows(out,p)
        confirm=lambda row,k:row['layers'][k]['trust']==3 and not row['layers'][k]['conflict']
        verify=lambda r:r['product_evidence']['trust']==3 and not r['product_evidence']['conflict']
        for k in ('ue','unity','source','source2','app'):
            top=k+'/Games/'+APP+'/'
            any_file=data[top+'unfamiliar.z9zz']
            assert confirm(any_file,2) and any_file['group']==(1 if k=='app'else 2),('scope',k,any_file['group'],any_file['layers'][2],out['root_matches'])
            assert not any(confirm(any_file,j)for j in (1,3,4)) and not verify(any_file)
            photo=data[top+'Photos/mixed.png']
            assert confirm(photo,1) and confirm(photo,3) and not verify(photo)
            if k in ('source','source2'):
                q=top+('game/'if k=='source2'else '')+'Demo/'
                assert all(verify(data[q+n]) for n in ('resources_dir.vpk','resources_000.vpk')),('source_pairs',k)
                assert not verify(data[q+'resources_001.vpk'])
            if k=='unity':
                assert verify(data[top+'UnityPlayer.dll'])
                assert verify(data[top+APP+'_Data/sharedassets0.assets'])
            if k=='ue':
                assert verify(data[top+'Scene/Content/Paks/a.ucas'])
        top='nested/Games/'+APP+'/'
        a,b=data[top+'unfamiliar.z9zz'],data[top+'Extras/ToolKit/unfamiliar.z9zz']
        assert a['group']==2 and b['group']==1 and a['scope']!=b['scope']
        assert not data[top+'Downloads/extra.png']['scope'] and not data[top+'Desktop/item.png']['scope']
        for key,x in data.items():
            if key.startswith(('false/','broad/','dead/')):
                assert not confirm(x,2) and not verify(x),('overreach',key,x['group'])
        assert out['layout_broad_rejected']>=8 and out['root_overrides']>0
        narrow=execute(cli,p/'unity/Games'/APP,'smart','--no-lrm')
        assert narrow['location_groups'][2]['files']==narrow['files']
        assert snapshot(p)==snap
        print('layouts positive=5 broad=8 damaged=4 nested=yes control=yes unchanged=yes')
if __name__=='__main__':main()
