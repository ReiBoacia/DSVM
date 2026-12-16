"""P6 development regressions. These constructions are excluded from independent evaluation."""
import sys,json,tempfile,hashlib,base64,struct
from pathlib import Path
from contracts import snapshot,execute,rows,png
def main():
    exe,helper,work=[Path(k).resolve(strict=True) for k in sys.argv[1:4]]
    with tempfile.TemporaryDirectory(prefix='paired-',dir=work) as d:
        root=Path(d)/'scope'
        truth={};records=[]
        def put(name,data,role=None,claim=False):
            path=root/name
            path.parent.mkdir(parents=True,exist_ok=True)
            path.write_bytes(data)
            if role is not None:truth[name]=role
            if claim:
                h=base64.urlsafe_b64encode(hashlib.sha256(data).digest()).decode().rstrip('=')
                records.append(f'{name},sha256={h},{len(data)}\n')
        put('tool/test.exe',exe.read_bytes(),0)
        put('tool/module.exe',helper.read_bytes(),0)
        put('tool/exe.dll',helper.read_bytes(),255)
        put('script/annotation.py',b'#!odd-text-only\n# no language evidence\n',255,True)
        put('script/empty.py',b'# -*- arbitrary message -*-\n',255,True)
        put('script/read.py',b'__NOTICE__\nprivate notes\n',255,True)
        put('script/tentative.py',b'import a vase from the attic\n',255,True)
        put('script/__init__.py',b'from .factory import Factory\n',5,True)
        put('script/factory.py',b'# fixture license\n# zero secrets\n\nclass Factory:\n    pass\n',5,True)
        put('script/main.py',b'#!/usr/bin/python\nimport os, sys\n',5,True)
        put('script/cmd.py',b'from test.package import command\n',5,True)
        put('script/blank.py',b'\n \n',255,True)
        put('script/asset.py',png(),255,True)
        put('script/docs.py',b'__author__ = "Example"\n',5,True)
        put('script/alone.py',b'def f():\n    pass\n',255)
        put('Other-1.dist-info/WHEEL',b'Wheel-Version: 1.0\n')
        put('Other-1.dist-info/METADATA',b'Metadata-Version: 2.4\nName: Other\nVersion: 1\n')
        put('Other-1.dist-info/RECORD',''.join(records).encode())
        # Layout-only fixtures. No private asset data or object bodies.
        for version in [17,22]:
            header=struct.pack('>4I',0 if version==22 else 96,0 if version==22 else 4096,version,0 if version==22 else 256)+bytes(4)
            if version==22:header+=struct.pack('>IQQQ',96,4096,256,0)
            body=header+b'2022.3.8f1\0'+struct.pack('<IBI',19,0,3)
            put(f'game/test{version}.assets',body.ljust(4096,b'\0'),4)
            put(f'game/fake{version}.assets',body.ljust(2048,b'\0'),255)
            put(f'game/test{version}.assets.resS',bytes(2048),255)
        put('game/magic.bundle',b'UnityFS\0'+struct.pack('>I',6)+b'x'+bytes(112),255)
        blob=b'UnityFS\0'+struct.pack('>I',7)+b'5.x.x\0'+b'2020.3.2f1\0'+struct.pack('>QIII',1024,64,144,0x43)
        put('game/archive.bundle',blob.ljust(1024,b'\0'),4)
        put('game/partial.bundle',blob.ljust(768,b'\0'),255)
        put('game/single.png',png()[:33]+png()[-12:],255)
        put('game/magic.jpg',bytes.fromhex('ffd8ffe00006')+bytes(40)+b'\xff\xd9',255)
        put('game/plain.zip',b'PK\005\006'+bytes(18),9)
        put('game/magic.gz',b'\x1f\x8b\x08'+bytes(32),255)
        put('game/reset.ogg',b'OggS'+bytes(22)+b'\x01\xff',255)
        before=snapshot(root)
        run=execute(exe,root,'smart','--paths')
        a=rows(run,root)
        assert snapshot(root)==before
        known=[k for k,v in truth.items() if v!=255]
        weak=set(truth)-set(known)
        wrong=[k for k,v in truth.items() if a[k]['role_id'] not in (v,255)]
        deferred=[k for k in known if a[k]['role_id']==255]
        mistaken_member=[k for k in ('tool/test.exe','tool/module.exe','tool/exe.dll','script/alone.py') if a[k]['member']]
        fake_format=[k for k in ('game/magic.bundle','game/partial.bundle','game/single.png','game/magic.jpg','game/reset.ogg','game/magic.gz') if a[k]['format']]
        print(json.dumps(dict(inventory=len(a),known=len(known),weak=len(weak),emitted_known=len(known)-len(deferred),wrong=wrong,
            deferred=deferred,false_member=mistaken_member,false_format=fake_format,read_bytes=run['read_bytes'],unchanged=True,
            wrong_bytes=sum(a[k]['size'] for k in wrong),conflicts=run['conflict']['files'],conflict_rows=sum(row['reason']=='Conflicting evidence' for row in a.values()))))
        if '--measure' not in sys.argv:
            assert not wrong and not deferred and not mistaken_member and not fake_format
            assert a['tool/test.exe']['product'] and not a['tool/test.exe']['member']
            assert run['conflict']['files']==run['reasons'][2]['files']
            assert run['conflict']['bytes']==run['reasons'][2]['bytes']
if __name__=='__main__':main()
