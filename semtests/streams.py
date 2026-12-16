"""Structure, not decoder compliance. Check indices, optional sound chunks,
negative controls, and failure isolation for independent adjacent files."""
from pathlib import Path
import json,struct,sys,tempfile
from contracts import U,Q,execute,snapshot,rows,png
from game import bink
def pg(n,version=101,align=1):
    folders=2
    groups=(n+511)//512
    table=b'PGZP'+U(version,32,n,folders,512,groups,int(version==100),0,n//2,n,0)
    start=len(table)+8*groups+12*(n+1)
    table=bytearray(table)
    for i in range(n):
        if i%512==0:table+=Q(start+i*4)
        table+=struct.pack('<IIHH',(i%512)*4,4,0,int(i>=n//2))
    table+=U(((n-1)%512+1)*4,0,0)
    assert len(table)==start
    data=bytes(table)+b'Test'*n
    return data.ljust((len(data)+align-1)//align*align,b'\0')
def chunk(tag,data):
    return tag+U(len(data))+data
def fev(sound=0):
    children=chunk(b'BNKI',b'\1'*32)+chunk(b'LIST',b'WAVS')+chunk(b'LIST',b'EVTS')
    parts=b'FEV '+chunk(b'FMT ',U(142,140))+chunk(b'LIST',b'PROJ'+children)
    parts+=chunk(b'SND ',b'FSB5'+bytes(100))*sound
    return chunk(b'RIFF',parts)
def mutate(blob,at,what):
    if at<0:at+=len(blob)
    if isinstance(what,int):what=U(what)
    return blob[:at]+what+blob[at+len(what):]
def build(root):
    y={}
    def put(path,blob,fmt='',role=255):
        f=root/path;f.parent.mkdir(exist_ok=True,parents=True);f.write_bytes(blob)
        y[path]=(fmt,role,len(blob))
    for n in (2,512,513,1538):
        put(f'levels/area/east{n}.minizip',pg(n,100 if n==2 else 101,4096 if n>512 else 1),'PGZP MiniZip',4)
    body=pg(513)
    for i,(at,value) in enumerate([(0,b'ZIP!'),(4,110),(8,60),(12,0),(12,0xffffffff),(16,0),(16,514),(20,0),(20,511),
         (24,1),(32,5),(40,510),(48,Q(1024)),(48,Q(2**64-1)),(56,4),(60,0),(64,U(0x20000)),
         (48+8+512*12,Q(24)),(-513*4-12,0),(-513*4-8,1),(-513*4-4,1),(-513*4-24,8)]):
        put(f'levels/area/negative{i}.minizip',mutate(body,at,value))
    put('levels/area/cut.minizip',body[:-1])
    put('levels/area/over.minizip',body+b'X'*8192)
    put('levels/area/picture.minizip',png(),'PNG')
    put('levels/area/unrelated.tmp',body)
    for i in range(3):put(f'audio/samples/play{i}.bank',fev(i),'FMOD FEV bank',4)
    buf=fev(1)
    for i,(at,value) in enumerate([(4,3),(8,b'AVIX'),(12,b'FEV '),(16,0),(20,0),(24,999),(28,b'DATA'),
        (32,len(buf)),(36,b'NOPE'),(40,b'NOPE'),(44,0),(80,b'AAAA'),(84,999),(104,b'AAAA'),(108,0xffffffff)]):
        put(f'audio/samples/missing{i}.bank',mutate(buf,at,value))
    put('audio/samples/misnamed.bank',png(),'PNG')
    put('audio/samples/bad.bank',buf[:-10])
    put('audio/samples/misnamed.minizip',fev(),'FMOD FEV bank')
    put('levels/area/renamed.bank',pg(2),'PGZP MiniZip')
    for i in range(4):put(f'videos/local/group clip{i}.bk2',bink(),'Bink',11)
    put('videos/local/truncated.bk2',bink()[:-1])
    put('videos/isolated/bare.bk2',bink(),'Bink')
    put('music/test.bk2',bink(),'Bink')
    put('music/test2.bk2',bink(),'Bink')
    return y
def main():
    exe=Path(sys.argv[1]).resolve(strict=True)
    with tempfile.TemporaryDirectory(dir=sys.argv[2],prefix='archives-') as work:
        root=Path(work)/'cases'
        y=build(root)
        before=snapshot(root)
        d=execute(exe,root,'smart','--paths');a=rows(d,root)
        assert set(y)==set(a)
        off=[(k,(fmt,r),(a[k]['format'],a[k]['role_id'])) for k,(fmt,r,_) in y.items()
             if (fmt,r)!=(a[k]['format'],a[k]['role_id'])]
        good=[k for k,v in y.items() if v[1]!=255]
        wrong=[k for k,v in a.items() if v['role_id'] not in (255,y[k][1])]
        wrongfmt=[k for k,v in a.items() if v['format'] and v['format']!=y[k][0]]
        hit=[k for k in good if a[k]['role_id']==y[k][1]]
        assert snapshot(root)==before
        print(json.dumps(dict(n=len(y),known=len(good),correct=len(hit),wrong=len(wrong),wrong_bytes=sum(y[k][2] for k in wrong),
            wrong_format=len(wrongfmt),rejected=len(y)-d['purpose']['files'],read=d['read_bytes'],probes=d['probes'],
            format_or_role_mismatches=len(off),unchanged=True)))
        if '--baseline' not in sys.argv:assert not off,off
if __name__=='__main__':main()
