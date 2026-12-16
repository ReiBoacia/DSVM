"""Positive and near-signature tests using owned, non-executable examples."""
from pathlib import Path
from contracts import execute,rows,U,Q,snapshot
import tempfile,sys,json,base64,gzip,io,wave,struct,zipfile,sqlite3
def pdf():
    body=b'%PDF-1.4\n%\xe2\xe3\xcf\xd3\n';starts=[]
    for k,p in enumerate([b'<< /Type /Catalog /Pages 2 0 R >>',
        b'<< /Type /Pages /Kids [3 0 R] /Count 1 >>',
        b'<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> >>'],1):
        starts.append(len(body))
        body+=str(k).encode()+b' 0 obj\n'+p+b'\nendobj\n'
    at=len(body)
    body+=b'xref\n0 4\n0000000000 65535 f \n'
    for start in starts:body+=('%010d 00000 n \n'%start).encode()
    body+=b'trailer\n<< /Size 4 /Root 1 0 R >>\nstartxref\n'+str(at).encode()+b'\n%%EOF\n'
    return body
def disk():
    return (b'KDMV'+U(1,1)+Q(1024,128,0,0)+U(512)+Q(0,1,128)+b'\0\n \r\n').ljust(65536,b'\0')
def main():
    exe=Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix='layouts-',dir=Path(sys.argv[2]).resolve()) as base:
        root=Path(base)/'root';root.mkdir()
        def put(k,p): (root/k).write_bytes(p)
        put('ok.pdf',pdf())
        put('empty.pdf',b'%PDF-1.4\n'+bytes(127)+b'\n%%EOF')
        put('offset.pdf',pdf().split(b'startxref')[0]+b'startxref\n1\n%%EOF\n')
        put('many.pdf',pdf().split(b'startxref')[0]+b'startxref\n'+b'9'*24+b'\n%%EOF\n')
        put('ok.vmdk',disk())
        put('stub.vmdk',b'KDMV'+U(1,0)+Q(1024,128)+bytes(484))
        put('short.vmdk',disk()[:1024])
        put('outside.vmdk',disk()[:56]+Q(65536)+disk()[64:])
        buf=io.BytesIO()
        with wave.open(buf,'wb') as f:
            f.setnchannels(1);f.setsampwidth(1);f.setframerate(24000);f.writeframes(bytes(100))
        put('ok.wav',buf.getvalue())
        put('stub.wav',b'RIFF'+U(120)+b'WAVE'+bytes(116))
        buf=io.BytesIO()
        with zipfile.ZipFile(buf,'w') as z:z.writestr('readme',b'abc')
        pack=buf.getvalue()
        put('ok.zip',pack)
        put('size.zip',pack[:18]+U(400000)+pack[22:])
        put('count.zip',pack[:-14]+b'\xff\x7f'*2+pack[-10:])
        put('ok.gz',gzip.compress(b'readonly',mtime=0))
        put('ok.gif',base64.b64decode('R0lGODlhAQABAIAAAAAAAP///ywAAAAAAQABAAACAUwAOw=='))
        put('stub.gif',b'GIF89a\x02\0\x02\0'+bytes(23)+b';')
        db=sqlite3.connect(root/'ok.db');db.execute('create table sample(id integer primary key)');db.close()
        h=(root/'ok.db').read_bytes()
        put('stub.db',h[:24]+bytes(len(h)-24))
        put('page.db',h[:28]+b'\xff'*4+h[32:])
        before=snapshot(root)
        r=execute(exe,root,'smart','--paths')
        a=rows(r,root)
        assert snapshot(root)==before
        missing=[k for k in a if k.startswith('ok.') and not a[k]['format']]
        false=[k for k in a if not k.startswith('ok.') and a[k]['format']]
        bad=[k for k in a if not k.startswith('ok.') and a[k]['role_id']!=255]
        print(json.dumps(dict(n=len(a),positives=sum(k.startswith('ok.') for k in a),missing=missing,
            false_format=false,false_purpose=bad,error_bytes=sum(a[k]['size'] for k in bad),
            read_bytes=r['read_bytes'],unchanged=True)))
        if '--measure' not in sys.argv:assert not missing and not false and not bad
if __name__=='__main__':main()
