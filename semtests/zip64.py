"""Ordinary and miniature ZIP64 archives made by Python, plus mutations."""
from pathlib import Path
import io,json,struct,tempfile,sys,zipfile
from contracts import U,Q,execute,snapshot,rows
def make(count,limit):
    archive=io.BytesIO()
    old=zipfile.ZIP64_LIMIT
    try:
        zipfile.ZIP64_LIMIT=limit
        with zipfile.ZipFile(archive,'w') as z:
            for number in range(count):
                info=zipfile.ZipInfo('part-%d.txt'%number,date_time=(2020,1,1,1,2,4))
                z.writestr(info,b'plain data'*24)
    finally:zipfile.ZIP64_LIMIT=old
    with zipfile.ZipFile(archive) as z:assert z.testzip()==None and len(z.namelist())==count
    return archive.getvalue()
def m(x,at,new):
    if at<0:at+=len(x)
    return x[:at]+new+x[at+len(new):]
def prepare(root):
    root.mkdir()
    good={'classic':make(2,1<<30),'directory':make(3,330),'all':make(5,1),'first':make(1,50),'empty':make(0,512)}
    sample=good['all']
    assert sample[-98:-94]==b'PK\x06\x06' and sample[-42:-38]==b'PK\x06\x07'
    record=sample.index(b'PK\1\2')
    good['sentinel']=m(sample,-14,b'\xff'*12)
    # Python will validate the full alternate directory using its locator.
    with zipfile.ZipFile(io.BytesIO(good['sentinel'])) as z:assert z.testzip()==None
    bad={}
    for n,(k,data) in enumerate([(-98,b'PK!!'),(-94,Q(4)),(-84,b'\x14\0'),(-82,U(3)),(-74,Q(8)),
        (-66,Q(0xffffffffffffffff)),(-58,Q(1)),(-50,Q(1<<63)),(-42,b'A'),(-38,U(3)),
        (-34,Q(2**64-1)),(-26,U(2)),(-6,U(0x4a2)),(-10,U(10)),(record+28,b'\0\0'),
        (record+46+len('part-0.txt'),b'\x05\x00'),(record+20,U(2)),(record+42,U(300)),
        (30+len('part-0.txt')+4,Q(2**64-1)),(30+len('part-0.txt')+12,Q(1))]):
        bad[str(n)]=m(sample,k,data)
    # The version-needed marker can be inconsistent with a complete 64-bit
    # directory. Requiring a second distinct local record prevents a prefix
    # plus a fake legacy end marker from masquerading as enough evidence.
    old=m(m(sample,-84,b'\x14\0'),-6,b'\xff'*4)
    with zipfile.ZipFile(io.BytesIO(old)) as z:assert z.testzip()==None
    good['legacy-offset']=old
    second=sample.index(b'PK\1\2',record+4)
    bad['alias_second']=m(old,second+42,U(0))
    bad['all-metadata']=m(old,second+46,b'bad')
    bad['no_next']=m(old,second,b'abcd')
    bad['legacy-overflow']=m(old,second+28,b'\xff\xff')
    for name,data in (good|bad).items():(root/(name+'.zip')).write_bytes(data)
    return good,bad
def main():
    with tempfile.TemporaryDirectory(dir=sys.argv[2]) as out:
        root=Path(out)/'archives'
        good,bad=prepare(root)
        before=snapshot(root)
        a=execute(Path(sys.argv[1]).resolve(),root,'smart','--paths')
        by=rows(a,root)
        hits=[k for k in good if by[k+'.zip']['format']=='ZIP' and by[k+'.zip']['role_id']==9]
        badhits=[k for k in bad if by[k+'.zip']['format'] or by[k+'.zip']['role_id']!=255]
        assert before==snapshot(root)
        print(json.dumps(dict(known=len(good),hits=len(hits),invalid=len(bad),false_accepts=len(badhits),
            probes=a['probes'],read=a['read_bytes'],preserved=True)))
        if '--baseline' not in sys.argv:assert len(hits)==len(good) and not badhits,(hits,badhits)
if __name__=='__main__':main()
