"""Headers, metadata and companions, without opening any dump or save payload."""
from contracts import U,Q,execute,rows,snapshot,png
from pathlib import Path
import sys,struct,io,zipfile,json,tempfile,os,subprocess
def dump():
    return b'MDMP'+U(42899,2,32,0,0)+Q(0)+U(7,56,56,3,4,112)+bytes(60)
def counted(w):
    return U(len(w)+1)+w+b'\0'
def gvas(v):
    b=b'GVAS'+U(v,522)+(U(1015) if v==3 else b'')+struct.pack('<HHHI',5 if v==3 else 4,2,1,77)
    return b+counted(b'branch')+U(3,1)+b'X'*16+U(1)+counted(b'/Script/Demo.Record')+counted(b'None')+U(0)
def package(kind,extra=None,missing=None):
    b=io.BytesIO()
    with zipfile.ZipFile(b,'w') as z:
        for part in ['[Content_Types].xml','_rels/.rels',kind]+([extra] if extra else []):
            if part==missing:continue
            z.writestr(zipfile.ZipInfo(part),b'<?xml version="1.0"?><sample/>',compress_type=zipfile.ZIP_DEFLATED)
    return b.getvalue()
def modify(data,pos,value):
    v=value if isinstance(value,bytes) else U(value)
    return data[:pos]+v+data[pos+len(v):]
def prepare(root,library,managed):
    y={}
    def put(path,raw,fmt='',role=255):
        f=root/path;f.parent.mkdir(parents=True,exist_ok=True);f.write_bytes(raw)
        y[path]=(fmt,role,len(raw))
    valid=dump()
    put('logs/crash.dmp',valid,'Windows minidump',7)
    put('Mixed/trial.mdmp',valid,'Windows minidump',7)
    for j,(at,n) in enumerate([(0,b'mdmp'),(4,3),(8,8000),(12,0),(12,111),(36,1),(40,48),(48,999),(44,7)]):
        put('logs/case%d.dmp'%j,modify(valid,at,n))
    put('logs/plain.dmp',b'stack')
    for v in (2,3):
        put(f'game/SaveGames/archive/{v}.sav',gvas(v),'Unreal GVAS',3)
        put(f'plain/{v}.sav',gvas(v),'Unreal GVAS')
    save=gvas(3)
    for j,(at,n) in enumerate([(0,b'PNG!'),(4,4),(8,0),(12,0),(16,8),(26,0xffffffff),(26,0x80000000),
            (36,b'A'),(37,6),(41,9000),(65,9000)]):
        put('game/SaveGames/altered%d.sav'%j,modify(save,at,n))
    put('game/SaveGames/project.sav',png())
    put('game/SaveGames/truncated.sav',save[:70])
    settings=b'{"runtimeOptions":{"tfm":"net9.0","framework":{"name":"Microsoft.NETCore.App","version":"9.0.0"}}}'
    options={'valid':settings,'bom':b'\xef\xbb\xbf'+settings,
             'embedded':settings.replace(b'"framework":{',b'"includedFrameworks":[{').replace(b'}}}',b'}]}}'),
             'cut':settings[:-1],'noise':b'{"runtimeOptions":7}','different':settings.replace(b'Microsoft',b'local'),
             'empty':b'{}','again':settings.replace(b'"tfm":',b'"tfm":"net4.5","tfm":'),
             'large':settings+b' '*16384,'missing':settings,'invalidmodule':settings,'native':settings}
    for name,data in options.items():
        if name=='invalidmodule':put('apps/'+name+'.dll',b'broken file')
        elif name!='missing':put('apps/'+name+'.dll',library if name=='native' else managed,'PE',0)
        exists=name in ('valid','bom','embedded')
        put('apps/'+name+'.runtimeconfig.json',data,'.NET runtime settings' if exists else '',2 if exists else 255)
    put('apps/valid.json',settings)
    for ext,part,fmt in [('docx','word/document.xml','Word Open XML'),('xlsx','xl/workbook.xml','Excel Open XML'),
           ('pptx','ppt/presentation.xml','PowerPoint Open XML')]:
        raw=package(part)
        put('docs/document.'+ext,raw,fmt,12)
        put('docs/no-index.'+ext,package(part,missing='[Content_Types].xml'),'ZIP')
        put('docs/orphan.'+ext,package(part,missing='_rels/.rels'),'ZIP')
        put('docs/mixed.'+ext,package(part,extra='xl/workbook.xml' if ext=='docx' else 'word/document.xml'),'ZIP')
        put('docs/not-content.'+ext,package('text/other.xml'),'ZIP')
        put('docs/broken.'+ext,raw[:-4])
        put('docs/renamed.'+ext,raw.replace(part.encode(),b'X'*len(part),1),'ZIP')
    put('docs/mislabelled.xlsx',package('word/document.xml'),'Word Open XML')
    return y
def main():
    exe,dll,temp=[Path(t).resolve(strict=True) for t in sys.argv[1:4]]
    with tempfile.TemporaryDirectory(dir=temp,prefix='fields-') as folder:
        root=Path(folder)/'test'
        # An existing Windows compiler creates a test-only CLR companion.
        # Neither the native nor the managed fixture is ever loaded or run.
        compiler=Path(os.environ['WINDIR'])/'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
        code=Path(folder)/'Fixture.cs'
        code.write_text('public sealed class Fixture { public const int Marker = 1; }',encoding='ascii')
        target=code.with_suffix('.dll')
        subprocess.run([str(compiler),'/nologo','/target:library','/out:'+str(target),str(code)],
            check=True,timeout=30,cwd=folder,creationflags=subprocess.CREATE_NO_WINDOW)
        y=prepare(root,dll.read_bytes(),target.read_bytes());prior=snapshot(root)
        data=execute(exe,root,'smart','--paths');a=rows(data,root)
        faults=[(k,v[:2],a[k]['format'],a[k]['role_id'],a[k]['reason']) for k,v in y.items() if (a[k]['format'],a[k]['role_id'])!=v[:2]]
        errors=[k for k,v in y.items() if a[k]['role_id'] not in (255,v[1])]
        assert prior==snapshot(root) and not data['member']['files'] and not data['application']['files']
        print(json.dumps(dict(n=len(a),known=sum(v[1]<255 for v in y.values()),correct=data['purpose']['files']-len(errors),
             wrong=len(errors),wrong_bytes=sum(y[k][2] for k in errors),mismatches=len(faults),read=data['read_bytes'],unchanged=True)))
        if '--baseline' not in sys.argv:assert not faults,faults[:12]
if __name__=='__main__':main()
