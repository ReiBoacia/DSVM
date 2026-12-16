"""Field-level regression, scopes, re-use, and controlled aliases, Windows only."""
from contracts import execute,png,rows,snapshot
from layouts import disk,pdf
from pathlib import Path
import tempfile,sys,hashlib,base64,os,struct
def sample(root,exe,module):
    def put(k,data):
        p=root/k;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(data);return p
    def atom(kind,x):return struct.pack('>I',len(x)+8)+kind+x
    def media(track):
        mdia=atom(b'mdhd',bytes(24))+atom(b'hdlr',bytes(8)+track+bytes(12))+atom(b'minf',atom(b'free',b''))
        return atom(b'ftyp',b'isom'+bytes(4)+b'iso2')+atom(b'moov',atom(b'trak',atom(b'mdia',mdia)))+atom(b'mdat',bytes(65537))
    expected={}
    def known(k,data,ty,use):
        put(k,data);expected[k]=(ty,use)
    known('图/单张.png',png(),3,3)
    known('图/动图.gif',base64.b64decode('R0lGODlhAQABAIAAAAAAAP///ywAAAAAAQABAAACAUwAOw=='),3,3)
    known('图/影像.mp4',media(b'vide'),2,2)
    known('图/纯音频.m4a',media(b'soun'),4,4)
    known('图/其他轨道.mp4',media(b'meta'),1,1)
    known('图/合约.pdf',pdf(),9,5)
    known('图/磁盘.vmdk',disk(),26,24)
    known('图/程序.exe',exe,14,12)
    known('图/模块.dll',module,15,13)
    known('图/Uninstall.exe',exe,14,12)
    put('图/Social-Club-Setup.exe',exe)
    put('图/错误.mp4',png())
    put('图/匿名.dat',bytes(400))
    kapi=b'KAPI'+struct.pack('<HHQQQ',3,23,44,3,4096)+bytes(4064)
    known('包/pack.xsub',kapi,24,22)
    for j in (4,6,16,24):put('包/bad%d.xsub'%j,kapi[:j]+b'\7'+kapi[j+1:])
    game='Steam/steamapps/common/North/'
    put('Steam/steamapps/appmanifest_99100399.acf',b'"AppState"\n{\n"appid" "99100399"\n"installdir" "North"\n"name" "North"\n"StateFlags" "4"\n}\n')
    put(game+'North.exe',exe)
    put(game+'Content/World/packed.dat',bytes(1000))
    known(game+'Content/Movie/假日.mp4',media(b'vide'),2,2)
    put(game+'Content/Movie/audio.m4a',media(b'soun'))
    put(game+'Content/Win64/North.exe',exe)
    gdk=b'<Game><Identity Name="RemoteTest"/><ExecutableList><Executable Name="North.exe"/></ExecutableList></Game>'
    put(game+'Content/Win64/MicrosoftGame.config',gdk)
    put(game+'Downloads/inner/side.dat',bytes(900))
    put(game+'Documents/user.png',png())
    put('XboxGames/North/Content/North.exe',exe)
    put('XboxGames/North/Content/MicrosoftGame.config',gdk)
    # Matching program names without a matching product cannot prove ownership.
    for name in ['git-bash.exe','git-cmd.exe','cmd/git.exe','usr/sub.bin','mingw64/sub.bin','7zFM.exe','7z.exe',
                 '7z.dll','Lang/demo.lang']:
        put('imitations/'+name,exe if name.endswith('exe') else module if name.endswith('dll') else b'n')
    def wheels(tag,kind):
        prefix='links/'+tag
        site=prefix+'/env/Lib/site-packages/'
        key='demo/member.py'
        code=b'import sys\n\ndef test_case(x):\n    return x + 5\n'
        dist=site+'demo-1.2.dist-info/'
        put(prefix+'/env/pyvenv.cfg',b'include-system-site-packages = false\n')
        put(prefix+'/env/Scripts/python.exe',exe)
        put(dist+'METADATA',b'Metadata-Version: 2.2\nName: demo\nVersion: 1.2\n\n')
        put(dist+'WHEEL',b'Wheel-Version: 1.0\nTag: py3-none-any\n')
        h=base64.urlsafe_b64encode(hashlib.sha256(code).digest()).decode().rstrip('=')
        put(dist+'RECORD',(f'{key},sha256={h},{len(code)}\r\n' if kind!='undeclared' else 'other.py,,\r\n').encode())
        main=put(site+key,code)
        name=prefix+'/cache/uv/archive-v0/abcdefgh1/'+('another/member.py' if kind=='wrong' else key)
        second=root/name;second.parent.mkdir(parents=True,exist_ok=True);os.link(main,second)
        if kind=='third':os.link(main,main.with_suffix('.side'))
        return site+key,name
    pairs={tag:wheels(tag,tag) for tag in ('pair','third','wrong','undeclared')}
    before=snapshot(root)
    basic=execute(sys.argv[1],root,'basic','--paths')
    smart=execute(sys.argv[1],root,'smart','--paths')
    res=rows(smart,root)
    def ok(x):return x['trust']==3 and not x['conflict'] and bool(x['value'])
    assert not basic['so_calls'] and not basic['lrm_calls'] and not smart['lrm_calls']
    for k,(ty,use) in expected.items():
        v=res[k]['layers']
        assert all(ok(v[i]) for i in (0,1,3)) and (v[0]['value'],v[3]['value'])==(ty,use),(k,ty,use,v)
    for k,r in res.items():
        v=r['layers']
        assert len(v)==5
        if k.startswith('包/bad'):assert not ok(v[1]) and not ok(v[3]),(k,v)
        if k.startswith('imitations/'):assert not ok(v[2]),(k,v)
    assert all(not ok(res['图/匿名.dat']['layers'][i]) for i in range(5))
    assert not ok(res['图/错误.mp4']['layers'][3]) and any(x['conflict'] for x in res['图/错误.mp4']['layers'])
    setup=res['图/Social-Club-Setup.exe'];u=setup['layers'][3]
    assert u['value']==14 and u['trust']==2 and '安装' in setup['description'] and '推断' in setup['description'],setup
    for k in ('North.exe','Content/World/packed.dat','Content/Win64/North.exe','Content/Movie/假日.mp4'):
        a=res[game+k]
        assert a['scope_title']=='North' and a['platform_title']=='Steam' and ok(a['layers'][2]),(k,a)
    assert not ok(res[game+'Content/World/packed.dat']['layers'][3])
    for k in ('Downloads/inner/side.dat','Documents/user.png'):
        a=res[game+k]
        assert not a['scope'] and not a['context_name'],(k,a)
    x=res['XboxGames/North/Content/North.exe']
    assert x['platform_title']=='Xbox' and ok(x['layers'][2]),x
    for tag,(a,b) in pairs.items():
        z=[res[a],res[b]];g=[v['layers'][3] for v in z]
        if tag=='pair' and root.drive.upper()!='C:':
            assert all(map(ok,g)) and [e['value'] for e in g]==[20,17],(tag,g,z)
        else:
            assert not any(ok(e) for e in g),(tag,g,z)
        assert sum(bool(e['charged']) for e in z)<=1
    for flag,k in [('--focus-file',game+'Content/Movie/假日.mp4'),('--focus-dir',game+'Content/Movie')]:
        focused=execute(sys.argv[1],root,'deep','--reuse',flag,str(root/k),'--no-lrm','--paths')
        r=rows(focused,root)
        current=[p for p in r if r[p]['assessed_mode']==2]
        assert len(current)==(1 if flag=='--focus-file' else 2),current
        assert 0<focused['probes']<smart['probes'],(focused['probes'],smart['probes'])
        for p in r:
            if p in current:
                assert (p==k or p.startswith(k+'/')) and ok(r[p]['layers'][3]),(p,r[p])
                continue
            for field in ('layers','description','assessed_mode','scope_title','platform_title','publisher_name','charged'):
                assert r[p][field]==res[p][field],(p,field,r[p][field],res[p][field])
    assert snapshot(root)==before
    print('B2 layers',len(res),'media, setup, game/backup, GDK, alias checks and focus passed')
if __name__=='__main__':
    here=Path(sys.argv[3]);here.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=here) as tmp:
        sample(Path(tmp),Path(sys.argv[1]).read_bytes(),Path(sys.argv[2]).read_bytes())
