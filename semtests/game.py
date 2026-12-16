"""Use independent header fields, adjacent ranges and counterexamples."""
from contracts import U,Q,png,toc,execute,snapshot,rows
from pathlib import Path
import json,tempfile,sys,hashlib
def bink():
    return b'KB2j'+U(120,1,40,1,512,384,30,1,0,0,0,52)+bytes(76)
def pak():
    return bytes(64)+b'\1'*16+b'\0'+U(0x5a6f12e1,11)+Q(24,40)+b'\3'*20+b'Zlib'+bytes(156)
def vpk(gap=0,modern=False,bad=False):
    tree=b'png\x00 \x00tile\x00'+U(1)+b'\0\0\0\0'+U(0,256)+b'\xff\xff\0\0\0'
    block=U(0,0,128)+b'\3'*16+U(0,128+gap,128-gap)+b'\2'*16
    trailer=b''
    if modern:
        block=U(65536,0,128)+b'\3'*16+U(65536,128+gap,128-gap)+b'\2'*16
        trailer=U(0x55aa1234,1,288,256,0)+bytes(544)
    checksum=bytes(16) if bad else hashlib.md5(block,usedforsecurity=False).digest()
    return U(0x55aa1234,2,len(tree),0,len(block),48,20 if modern else 0)+tree+block+b'\x88'*16+checksum+b'\x99'*16+trailer
def create(root):
    out={}
    def put(k,data,fmt='',role=255):
        f=root/k;f.parent.mkdir(parents=True,exist_ok=True);f.write_bytes(data)
        out[k]=(fmt,role)
    for name,active in [('installed',True),('detached',False)]:
        d=name+'/Content/'
        put(d+'Paks/ref.utoc',toc(),'IoStore TOC',4 if active else 255)
        put(d+'Paks/ref.ucas',bytes(65536 if active else 12),'IoStore data' if active else '',4 if active else 255)
        extended=pak()[:-200]+U(12)+pak()[-196:]+b'\2'*8
        put(d+'Paks/ref.pak',extended,'Unreal PAK' if active else '',4 if active else 255)
        put(d+'Paks/lone.pak',extended)
        put(d+'Movies/sample.bk2',b'KB2n'+bink()[4:],'Bink',4 if active else 255)
        for part in ['Movies','Cinematics','Movies/intro','Cutscenes/season']:
            put(d+part+'/open.bk2',bink(),'Bink',4 if active else 255)
        for part in ['Music','Plugins/Movies','Movies/vendor','Movies/downloads','Movies/intro/sub/part/other']:
            put(d+part+'/foreign.bk2',bink(),'Bink')
        put(d+'Movies/story.bk2',b'KB2z'+bink()[4:])
    put('packs/contents.pak',pak(),'Unreal PAK',4)
    put('packs/invalid.pak',pak()[:-200]+U(19)+pak()[-196:])
    put('packs/past-end.pak',pak()[:-196]+Q(49,40)+pak()[-180:])
    put('packs/fake.pak',png(),'PNG')
    put('packs/fake.bk2',png(),'PNG')
    for case in ['correct','gap','short','bogus','without']:
        d=case+'/pak01'
        if case!='without':put(d+'_dir.vpk',vpk(int(case=='gap')),'VPK',4)
        data=bytes(250 if case=='short' else 256)
        if case=='bogus':data=b'MZ'+data[2:]
        put(d+'_000.vpk',data,'VPK data' if case=='correct' else '',4 if case=='correct' else 255)
        put(d+'_001.vpk',bytes(256))
    for k in ('modern','badmd5','truncated','trailing'):
        buf=vpk(0,True,k=='badmd5')
        if k=='truncated':buf=buf[:-1]
        if k=='trailing':buf+=b'X'
        valid=k in ('modern','badmd5')
        put(k+'/test_dir.vpk',buf,'VPK' if valid else '',4 if valid else 255)
        put(k+'/test_000.vpk',bytes(256),'VPK data' if k=='modern' else '',4 if k=='modern' else 255)
    return out
def main():
    exe=Path(sys.argv[1]).resolve(strict=True)
    with tempfile.TemporaryDirectory(dir=sys.argv[2]) as d:
        root=Path(d)/'case';expected=create(root);before=snapshot(root)
        data=execute(exe,root,'smart','--paths');a=rows(data,root)
        diffs=[(k,v,(a[k]['format'],a[k]['role_id']),a[k]['reason']) for k,v in expected.items()
               if v!=(a[k]['format'],a[k]['role_id'])]
        assert not diffs,diffs
        assert snapshot(root)==before
        print(json.dumps(dict(n=len(expected),wrong=0,accepted=data['purpose'],logical=data['logical'],untouched=True)))
if __name__=='__main__':main()
