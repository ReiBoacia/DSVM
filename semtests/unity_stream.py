"""Independent writers for short, synthetic Unity object directories.
Only exercise external descriptor correlation. No texture/audio content."""
from contracts import U,Q,execute,snapshot,rows,png
import tempfile,sys,struct,json
from pathlib import Path
def be32(n):return n.to_bytes(4,'big')
def be64(n):return n.to_bytes(8,'big')
def pad(b,n=4):return b+bytes(-len(b)%n)
def string(b):return U(len(b))+pad(b)
def make(v,kind,tag,name,*,compact=False,extent=256):
    audio=kind==83
    flavor={17:'2018.4.20f1',21:'2019.4.1f1',22:'2021.3.4f1',23:'6000.3.1f1'}[v]
    objs=[]
    length=128 if audio else extent
    for j in range(3):
        start=j*length
        count=length
        if tag=='overflow' and j==1:start=2**(64 if (v>=22 or audio) else 32)-3
        if tag=='bounds' and j==2:count+=120
        if tag=='overlap' and j==2:start=length+8
        if tag=='repeat':start=0
        if tag=='gap' and j==0:start=16;count-=16
        if tag=='gap2' and j==2:start+=32
        if tag=='zero' and j==2:count=0
        ref=name if tag!='redirect' else b'private/stream.raw'
        data=string(b'descriptor'+str(j).encode())
        if audio:
            data+=U(1,2,44100,16,0x3f800000,0,0,1)+string(ref)+Q(start,count)+U(1)
        else:
            if compact:data+=U(1,8,8,length+(8 if tag=='declared' and j==1 else 0))
            else:data+=U(0,1,8 if tag!='nodim' else 0,8,length)
            if v>=22:data+=U(0)
            data+=U(4,1,0,1,1,2)+U(1,1,0,0,0,0)+U(0,1)
            if v>=22:data+=U(0)
            data+=U(4 if tag=='embedded' else 0)+(Q(start) if v>=22 else U(start))+U(count)+string(ref)
        if tag=='malformed':data=data[:-4]
        objs.append(data)
    meta=flavor.encode()+b'\0'+U(19)+bytes([1 if tag=='tree' else 0])+U(1)
    meta+=U(1 if tag=='other-class' else kind)+b'\0\xff\xff'+bytes(range(16))
    meta=pad(meta+U(0x7ffffffe if tag=='huge' else len(objs)))
    raw=b''
    for i,obj in enumerate(objs):
        ix=len(raw) if tag!='outside' or i!=2 else 0x0fffffff
        meta+=Q(i+3)+(Q(ix) if v>=22 else U(ix))+U(len(obj),1 if tag=='wrong-kind' else 0)
        raw=pad(raw+obj,8)
    meta+=U(0,0)+(U(0) if v>=20 else b'')+b'\0'
    at=1024
    n=len(raw)+at
    header=(be32(0)+be32(0)+be32(v)+be32(0)+U(0)+be32(len(meta))+be64(n)+be64(at)+be64(0)
      if v>=22 else be32(len(meta))+be32(n)+be32(v)+be32(at)+U(0))
    assert len(header)+len(meta)<at
    return (header+meta).ljust(at,b'\0')+raw
def main():
    exe=Path(sys.argv[1]).resolve(strict=True)
    baseline='--observe' in sys.argv
    with tempfile.TemporaryDirectory(prefix='p6-stream-test-',dir=sys.argv[2]) as d:
        top=(Path(d)/'selected').resolve()
        expected={}
        for v in (17,21,22,23):
            for kind in (28,83):
                audio=kind==83
                tags=['ok','overflow','bounds','overlap','repeat','gap','zero','foreign','redirect','malformed',
                      'tree','other-class','huge','outside','wrong-kind','missing-index','padded','mismatch','hardlink']
                if not audio:tags+=['nodim','embedded']
                for tag in tags:
                    folder=f'{kind}-{v}-{tag}/Demo_Data/'
                    place=top/folder
                    place.mkdir(parents=True)
                    owner='sharedassets3.assets'
                    name='sharedassets3.resource' if audio else owner+'.resS'
                    index=make(v,kind,tag,name.encode())
                    if tag!='missing-index':(place/owner).write_bytes(index)
                    data=(b'FSB5' if audio else b'\x99\x11#%')+bytes(3*(128 if audio else 256)-4)
                    if tag=='padded':data+=bytes(310)
                    if tag=='foreign':data=png().ljust(len(data),b'\0')
                    if tag=='mismatch':name='sharedassets4'+('.resource' if audio else '.assets.resS')
                    (place/name).write_bytes(data)
                    if tag=='hardlink':(place/'alias').hardlink_to(place/name)
                    expected[folder+name]=tag=='ok'
        before=snapshot(top)
        counts={}
        for mode,extra in [('basic',[]),('smart',[]),('cache_off',['--no-cache']),('no_probe_pair',['--probes','1'])]:
            a=execute(exe,top,'basic' if mode=='basic' else 'smart','--paths',*extra)
            r=rows(a,top);yes={k for k in expected if r[k]['role_id']!=255}
            roles={k for k in yes if expected[k] and r[k]['role_id']==4 and r[k]['format']=='Unity stream'}
            counts[mode]=dict(correct=len(roles),wrong=len(yes-roles),wrong_bytes=sum(r[k]['size'] for k in yes-roles),
                 bytes=sum(r[k]['size'] for k in roles),probes=a['probes'],read_bytes=a['read_bytes'])
            if mode in ('basic','no_probe_pair'):assert not yes
            if not baseline and mode in ('smart','cache_off'):
                assert roles==yes=={k for k,v in expected.items() if v},(sorted(yes-roles),[k for k,v in expected.items() if v and k not in roles])
                assert all(bool(r[k]['format'])==v for k,v in expected.items())
                assert all(not r[k]['member_name'] and r[k]['flags']&4 for k in roles)
        assert before==snapshot(top)
        print(json.dumps(dict(n=len(expected),positives=sum(expected.values()),files=len(before),unchanged=True,modes=counts)))
if __name__=='__main__':main()
