"""Generated local layouts with independent expected membership, not real game data."""
from b3_roots import APP,put,bins
from b3_headers import pck
from contracts import png,toc,execute,rows,snapshot
from game import pak
from pathlib import Path
import os,sys,tempfile,base64,hashlib,json
def lines(*paths):
    return ''.join(x+'\t2026-01-19T06:37:15.789Z\r\n' for x in paths).encode()
def wheel(r,label,entries):
    info=r/(label+'-1.dist-info')
    put(info,'METADATA',('Metadata-Version: 2.2\nName: '+label+'\nVersion: 1\n\n').encode())
    put(info,'WHEEL',b'Wheel-Version: 1.0\nTag: py3-none-any\n')
    def row(path,data):
        token=base64.urlsafe_b64encode(hashlib.sha256(data).digest()).rstrip(b'=').decode()
        if ',' in path:path='"'+path+'"'
        return path+',sha256='+token+','+str(len(data))+'\r\n'
    put(info,'RECORD',(''.join(row(*t) for t in entries.items())+info.name+'/RECORD,,\r\n').encode())
def add_mod(g,k,title,duplicate=False,valid=True):
    rel='Scene/Mods/Workshop/ModSet/'+k+'/'
    r=g/rel
    bag=r/'Content/Paks/Windows'
    desc=dict(FileVersion=3,Version=1,CanContainContent=True)
    if title is not None:desc['FriendlyName']=title
    body=json.dumps(desc,ensure_ascii=False)
    if duplicate:body=body[:-1]+',"FriendlyName":"A different mod"}'
    put(r,k+'.uplugin',body.encode())
    put(bag,'piece.utoc',toc())
    put(bag,'piece.ucas',bytes(65536 if valid else 1))
    if valid:put(bag,'piece.pak',pak())
    put(r,'Other/mixed.png',png())
    put(r,'Manifest_NonUFSFiles_Win64.txt',lines(rel+k+'.uplugin'))
    put(r,'Manifest_UFSFiles_Win64.txt',lines(rel+'Content/sim.uasset',rel+'Content/sim.uexp'))
    return rel
def known(f):return bool(f['value']) and f['trust']==3 and not f['conflict']
def own(r):return known(r['product_evidence'])
def ok(r,k=3):return known(r['layers'][k])
def main():
    cli=Path(sys.argv[1]);base=Path(sys.argv[2]);base.mkdir(parents=True,exist_ok=True)
    dll=Path(sys.argv[3]).read_bytes();exe=Path(sys.argv[4]).read_bytes()
    with tempfile.TemporaryDirectory(prefix='stage-',dir=base)as tmp:
        p=Path(tmp);g=p/'Games'/APP
        bins(g,exe,dll,'ue')
        put(g,'Meadow.pck',pck(2));put(g,'fall.pck',pck(2));put(g,'fall.exe',png())
        put(g,'user/photo.png',png());put(g,'Engine/Binaries/ThirdParty/vendor.dll',dll)
        put(g,'Engine/Binaries/Win64/library.dll',dll)
        put(g,'Engine/Binaries/Win64/symbols.sym',b'MODULE windows x86_64 00112233445566778899AABBCCDDEEFF0 sample.pdb\nFILE 0 src.cc\n')
        put(g,'Engine/Plugins/Rendering/Render/Binaries/Win64/render.dll',dll)
        non='Manifest_NonUFSFiles_Win64.txt';ufs='Manifest_UFSFiles_Win64.txt';debug='Manifest_DebugFiles_Win64.txt'
        a='Engine/Binaries/ThirdParty/vendor.dll';b='Engine/Binaries/Win64/library.dll'
        c='Engine/Binaries/Win64/symbols.sym';d='Engine/Plugins/Rendering/Render/Binaries/Win64/render.dll'
        put(g,non,lines(a,b,d,'unfamiliar.z9zz'))
        put(g,ufs,lines('Scene/Content/Virtual.uasset','Scene/Content/Virtual.uexp'))
        stray='Engine/Binaries/Win64/ordinary.sym';fake='Engine/Binaries/Win64/ordinary.pdb'
        put(g,stray,b'MODULE data in a text file\n'+b'word '*50);put(g,fake,b'not a symbol file\n'*9)
        put(g,debug,lines(c,stray,fake))
        m=add_mod(g,'NoTitleInPath','Fictional module')
        u=add_mod(g,'SuggestiveName',None)
        v=add_mod(g,'Duplicate','A title',duplicate=True)
        w=add_mod(g,'Incorrect','Fake',valid=False)
        add_mod(p/'Plain','NotAGame','Not installed')
        put(p/'Plain',non,lines(a,b))
        sg='Env/Lib/site-packages/';r=p/sg
        items={'shared/resource.bin':b'abc','shared/x,y.py':b'# demo\nvalue = 1\n',
               'shared/mislabeled.dll':png(),'shared/mutated.py':b'pass\n',
               'inner/Lib/site-packages/inside/mod.py':b'# Version 1\n',
               'shared/both.bin':b'123','other/alias.cfg':b'mode=123\n'}
        for path,data in items.items():put(r,path,data)
        put(r,'inner/pyvenv.cfg',b'home=.\n')
        put(r,'shared/mutated.py',b'PASS\n')
        wheel(r,'first',dict(items,**{'../escape.py':b'pass\n'}))
        wheel(r,'second',{'shared/both.bin':items['shared/both.bin']})
        wheel(r/'inner/Lib/site-packages','nested',{'inside/mod.py':items['inner/Lib/site-packages/inside/mod.py']})
        put(r.parent,'escape.py',b'pass\n')
        snap=snapshot(p);out=execute(cli,p,'smart','--no-lrm','--paths');all_=rows(out,p)
        assert snap==snapshot(p)
        lookup=lambda name:all_['Games/'+APP+'/'+name]
        mod=lambda name:known(lookup(name)['module_evidence'])
        assert out['stage_valid']==7 and out['stage_virtual']==6 and out['mod_checked']==2
        assert all(ok(lookup(k)) and ok(lookup(k),4) and own(lookup(k)) for k in [a,b,c,d,non,ufs,debug])
        assert len({lookup(k)['layers'][4]['value'] for k in (a,b,c,d)})==4
        assert all(lookup(k)['layers'][3]['value']==13 for k in [a,b,d])
        assert not ok(lookup(stray),4) and not ok(lookup(fake),4) and not ok(lookup(stray))
        assert all(lookup(m+'Content/Paks/Windows/piece.'+k)['layers'][3]['value']==22 for k in ['pak','ucas','utoc'])
        assert own(lookup('unfamiliar.z9zz')) and not ok(lookup('unfamiliar.z9zz')) and not ok(lookup('unfamiliar.z9zz'),1)
        assert not own(lookup('user/photo.png')) and ok(lookup('user/photo.png'))
        assert own(lookup('Meadow.pck')) and lookup('Meadow.pck')['peer']>0 and not own(lookup('fall.pck'))
        assert lookup('fall.pck')['peer']==0 and not own(lookup('fall.exe'))
        assert not ok(all_['Plain/'+non])
        for k in ['NoTitleInPath.uplugin',non,ufs,*['Content/Paks/Windows/piece.'+t for t in ['utoc','ucas','pak']]]:
            assert mod(m+k) and lookup(m+k)['module_title']=='Fictional module' and own(lookup(m+k)) and ok(lookup(m+k),4),k
        assert not own(lookup(m+'Other/mixed.png')) and not mod(m+'Other/mixed.png')
        assert ok(lookup(u+'SuggestiveName.uplugin')) and not mod(u+'SuggestiveName.uplugin')
        for k in (u,v,w):assert not mod(k+'Content/Paks/Windows/piece.utoc')
        assert not any(known(t['module_evidence'])for key,t in all_.items()if key.startswith('Plain/'))
        for rel in ['shared/x,y.py','shared/resource.bin','other/alias.cfg','shared/mislabeled.dll']:
            row=all_[sg+rel];assert own(row) and row['file_product']=='first',rel
        assert not ok(all_[sg+'shared/mislabeled.dll'])
        assert not own(all_['Env/Lib/escape.py'])
        for rel in ['shared/mutated.py','shared/both.bin']:
            row=all_[sg+rel];assert row['product_evidence']['conflict'] and not own(row),rel
        assert all_[sg+'inner/Lib/site-packages/inside/mod.py']['file_product']=='nested'
        for value in [lines(a,b,'../escape'),lines(a,b,'x:stream'),lines(a,b,'//outside'),lines(a,b,'x/./other'),
                      lines(a,b)+'x\t2024-02-31T06:00:00.000Z'.encode(),lines(a,b,a.upper()),
                      lines(a,b)+b'bad\n',lines(a,'ghost','lost'),b'x'*9000,b'just a name',lines(a,b)+b'\0']:
            put(g,non,value)
            result=execute(cli,p,'smart','--paths')
            z=rows(result,p)
            assert result['stage_rejected']>=3 and not ok(z['Games/'+APP+'/'+non]) and not own(z['Games/'+APP+'/'+a])
        put(g,non,lines(a,b));put(g,debug,lines(a))
        out=execute(cli,p,'smart','--paths');z=rows(out,p)
        assert out['stage_collisions']==1 and z['Games/'+APP+'/'+a]['product_evidence']['conflict']
        put(g,'Manifest_NonUFSFiles_Windows.txt',lines(a,b))
        assert not ok(rows(execute(cli,p,'smart','--paths'),p)['Games/'+APP+'/'+non])
        print('stage physical, virtual, 11 malformed + ambiguous + scope collision, 5 module layouts, nested RECORD, PCK links')
if __name__=='__main__':main()
