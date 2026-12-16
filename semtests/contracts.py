"""Reproducible read-only CLI contracts with freshly owned Windows fixtures."""
import sys,json,struct,os,stat,hashlib,zlib,sqlite3,subprocess,zipfile,shutil,tempfile,time,base64
from pathlib import Path
U=lambda *v:struct.pack('<'+'I'*len(v),*v)
Q=lambda *v:struct.pack('<'+'Q'*len(v),*v)
def digest(f):
    with open(f,'rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()
def snapshot(root):
    return {str(p.relative_to(root)):(p.stat().st_size,p.stat().st_mtime_ns,p.stat().st_ino,
        p.stat().st_nlink,p.stat().st_file_attributes,digest(p)) for p in root.rglob('*') if p.is_file()}
def execute(exe,base,mode,*flags,allowed=(0,),timeout=60):
    c=subprocess.run([str(exe),'semantic',str(base),'--mode',mode,*flags],capture_output=True,timeout=timeout)
    if c.returncode not in allowed:raise RuntimeError((c.returncode,c.stderr[:180]))
    return json.loads(c.stdout) if c.stdout else None
def rows(obj,root):
    result={}
    for a in obj['rows']:
        key=Path(a['path'].removeprefix('\\\\?\\')).relative_to(root).as_posix()
        assert key not in result
        result[key]=a
    assert len(result)==obj['files']
    return result
def png():
    def chunk(tag,p):return struct.pack('>I',len(p))+tag+p+struct.pack('>I',zlib.crc32(tag+p))
    return (b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',2,1,8,2,0,0,0))+
            chunk(b'IDAT',zlib.compress(bytes.fromhex('0001d4f9f7dc52')))+chunk(b'IEND',b''))
def tensor(body=b'\1\2\3\4'):
    h=json.dumps({'proj.weight':dict(dtype='F32',shape=[1],data_offsets=[0,4])}).encode()
    h=h.ljust((len(h)+7)//8*8,b' ')
    return Q(len(h))+h+body
def toc():
    h=bytearray(144);h[:16]=b'-==--==--==--==-';h[16]=5
    h[20:56]=U(144,1,1,12,0,32,65536,0,1)
    return bytes(h)+bytes(22)+bytes(5)+(65536).to_bytes(3,'little')+(65536).to_bytes(3,'little')+b'\0'
def create(root,exe):
    sys.path.insert(0,str(Path(__file__).resolve().parent))
    from layouts import disk,pdf
    entries={}
    def put(name,b):
        p=root/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(b)
        return p
    def expected(name,b,fmt,role=None):
        put(name,b);entries[name]=(fmt,role)
    expected('图片/晴天.png',png(),'PNG')
    expected('混合/程序.png',exe.read_bytes(),'PE','Unknown')
    expected('混合/伪装.dll',exe.read_bytes(),'PE','Unknown')
    expected('混合/组件.exe',exe.read_bytes(),'PE','Runtime')
    expected('混合/图像.exe',png(),'PNG','Unknown')
    expected('混合/截断.png',png()[:-12],'','Unknown')
    expected('混合/乱序.png',png()[:17]+bytes(6)+png()[23:],'','Unknown')
    expected('混合/空.png',b'','','Unknown')
    expected('混合/README.txt',b'No file content is to be submitted to inference.','','Unknown')
    expected('外部/未知.zzz',b'opaque'*24,'','Unknown')
    expected('模型/model-00001-of-00001.safetensors',tensor(),'Safetensors','Model weights')
    put('模型/model.safetensors.index.json',b'{"weight_map":{"proj.weight":"model-00001-of-00001.safetensors"}}')
    expected('模型/bad.safetensors',tensor(b'\1\2'),'','Unknown')
    expected('模型/huge.safetensors',Q(2**64-1)+b'{'+bytes(64),'','Unknown')
    expected('模型/test.gguf',b'GGUF'+U(3)+Q(2**64-1,55)+bytes(64),'','Unknown')
    expected('隔离/shard.safetensors',tensor(),'Safetensors','Unknown')
    put('隔离/model.safetensors.index.json',b'{"weight_map":{"a":"../shard.safetensors"}}')
    expected('资源/main.utoc',toc(),'IoStore TOC','Application assets')
    expected('资源/main.ucas',bytes(65536),'IoStore data','Application assets')
    expected('资源/wrong.utoc',toc(),'IoStore TOC','Unknown')
    expected('资源/wrong.ucas',bytes(512),'','Unknown')
    expected('资源/invalid.utoc',b'-==--==--==--==-'+bytes(128),'','Unknown')
    expected('资源/invalid.ucas',bytes(131072),'','Unknown')
    expected('资源/orphan.ucas',bytes(131072),'','Unknown')
    expected('资源/notverified.bdt',bytes(120),'','Unknown')
    expected('资源/iso.vmdk',disk(),'VMDK sparse','Virtual disk')
    expected('资源/notdisk.vmdk',b'KDMV'+bytes(508),'','Unknown')
    expected('资源/test.pdf',pdf(),'PDF','Document')
    expected('资源/invalid.zip',b'PK\x03\x04'+bytes(200),'','Unknown')
    with zipfile.ZipFile(root/'资源/test.zip','x') as z:z.writestr('dummy',b'abc')
    entries['资源/test.zip']=('ZIP','Package')
    db=sqlite3.connect(root/'资源/test.sqlite')
    db.execute('create table fixture(n integer)');db.close()
    entries['资源/test.sqlite']=('SQLite','Database')
    wheel='pub/Demo_Project-1.2.dist-info/'
    put(wheel+'METADATA',b'Metadata-Version: 2.2\nName: Demo-Project\nVersion: 1.2\n\n')
    put(wheel+'WHEEL',b'Wheel-Version: 1.0\nTag: py3-none-any\n')
    code=b'def example():\n    return 42\n'
    src=put('pub/demo/main.py',code)
    put('pub/demo/moved.py',code+b'#')
    put('pub/elsewhere.py',code)
    put('elsewhere.py',code)
    h=base64.urlsafe_b64encode(hashlib.sha256(code).digest()).decode().rstrip('=')
    put(wheel+'RECORD',''.join(f'{path},sha256={h},{len(code)}\r\n' for path in
         ['demo/main.py','demo/moved.py','../elsewhere.py','/elsewhere.py','./elsewhere.py']).encode())
    stamp=int(src.stat().st_mtime)
    expected('pub/demo/__pycache__/main.cpython-312.pyc',b'\xcb\r\r\n'+U(0,stamp,len(code))+b'\xe3'+bytes(56),'Python bytecode','Cache')
    entries['pub/demo/main.py']=('Python source','Source code')
    put('steamapps/appmanifest_512.acf',b'"AppState"\n{\n "appid" "512"\n"installdir" "Sample Game"\n}\n')
    put('steamapps/common/Sample Game/data/main.dat',bytes(765))
    put('steamapps/common/Sample Game/vendor/bin/invalid.dll',bytes(128))
    put('steamapps/common/NotTheGame/data/main.dat',bytes(765))
    link=put('aliases/one.png',png());os.link(link,root/'aliases/two.png')
    put('conflict/one-1.dist-info/WHEEL',b'Wheel-Version: 1.0\n')
    put('conflict/one-1.dist-info/METADATA',b'Metadata-Version: 2.2\nName: one\nVersion: 1\n')
    put('conflict/two-1.dist-info/WHEEL',b'Wheel-Version: 1.0\n')
    put('conflict/two-1.dist-info/METADATA',b'Metadata-Version: 2.2\nName: two\nVersion: 1\n')
    for n in ['one','two']:put('conflict/'+n+'-1.dist-info/RECORD',f'demo/main.py,sha256={h},{len(code)}\r\n'.encode())
    put('conflict/demo/main.py',code)
    return entries
def main():
    exe=Path(sys.argv[1]).resolve(strict=True);home=Path(sys.argv[2]).resolve()
    home.mkdir(parents=True,exist_ok=True)
    scratch=tempfile.TemporaryDirectory(prefix='sem-',dir=home)
    folder=Path(scratch.name);root=folder/'input'
    expected=create(root,exe);before=snapshot(root)
    basic=execute(exe,root,'basic')
    assert basic['files']==len(before) and basic['probes']>0 and basic['read_bytes']>0
    assert not basic['so_calls'] and not basic['lrm_calls'] and basic['format']['files']>=8
    assert basic['levels'][3]['checked']['files']>0 and basic['levels'][0]['checked']['files']>0
    raw=execute(exe,root,'basic','--metadata-only')
    assert raw['files']==len(before) and raw['probes']==raw['read_bytes']==0 and not raw.get('rows')
    assert raw['purpose']['files']==raw['format']['files']==0
    smart=execute(exe,root,'smart','--paths','--no-lrm')
    results=rows(smart,root)
    bad=[]
    for k,(fmt,role) in expected.items():
        r=results[k]
        if r['format']!=fmt or (role!=None and r['purpose']!=role):bad.append([k,fmt,role,r['format'],r['purpose'],r['reason']])
    assert not bad,bad
    assert results['pub/demo/main.py']['member_name']=='Demo-Project'
    assert not any(results[k]['member'] for k in ['pub/demo/moved.py','pub/elsewhere.py','elsewhere.py','conflict/demo/main.py'])
    assert results['conflict/demo/main.py']['flags']&(1<<21)
    assert results['steamapps/common/Sample Game/data/main.dat']['context_name']=='Steam #512'
    assert not results['steamapps/common/Sample Game/data/main.dat']['member']
    assert not results['steamapps/common/NotTheGame/data/main.dat']['context']
    assert smart['aliases']['files']==2 and not results['aliases/one.png']['format']
    assert smart['purpose']['bytes']+smart['unresolved']['bytes']==smart['logical']
    assert smart['logical']==sum(v[0] for v in before.values())
    small=execute(exe,root,'smart','--probes','1')
    assert small['limited'] and small['probes']==1
    alt=folder/'fallback';alt.mkdir()
    other=alt/exe.name;shutil.copyfile(exe,other)
    degraded=execute(other,root,'smart')
    assert not degraded['dkb'] and degraded['dkb_error'] and not degraded['probes']
    (alt/'packs/knowledge').mkdir(parents=True)
    (alt/'packs/knowledge/semantics.sqlite').write_bytes(b'not SQLite')
    degraded=execute(other,root,'smart')
    assert not degraded['dkb'] and degraded['dkb_error'] and not degraded['probes']
    for arg in [('smart','--read-mib','0'),('smart','--budget-ms','-1'),('auto',),('deep','--invalid')]:
        c=subprocess.run([str(exe),'semantic',str(root),'--mode',*arg],capture_output=True)
        assert c.returncode==2 and not c.stdout
    assert before==snapshot(root)
    scratch.cleanup()
    smart.pop('rows')
    print(json.dumps(dict(files=len(before),format_contracts=len(expected),control='unchanged',smart=smart),ensure_ascii=True))
if __name__=='__main__':main()
