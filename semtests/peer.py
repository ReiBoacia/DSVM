"""No game or user data. An index plus plausible length must not bless a substituted member."""
from pathlib import Path
from contracts import execute,rows,toc,U,png,snapshot
from game import bink
import sys,tempfile,json
def main():
    with tempfile.TemporaryDirectory(dir=Path(sys.argv[2]).resolve()) as d:
        root=Path(d)/'synthetic'
        expected={}
        for label,pre in [('plain',b''),('image',png()),('other-index',toc()),('program',b'MZ'+bytes(62)),('archive',b'PK\x03\x04'),('document',b'%PDF-2.0\n')]:
            for rel,b in [('Paks/data.utoc',toc()),('Paks/data.ucas',pre.ljust(65536,b'\x19')),('Movies/trailer.bk2',bink())]:
                name=label+'/Content/'+rel
                path=root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(b)
                expected[name]=4 if label=='plain' else 255
        before=snapshot(root)
        result=execute(Path(sys.argv[1]).resolve(),root,'smart','--paths')
        a=rows(result,root)
        assert snapshot(root)==before
        bad=[k for k in a if a[k]['role_id']!=expected[k]]
        prop=[k for k in bad if '/Movies/' in k]
        print(json.dumps(dict(n=len(a),wrong=len(bad),wrong_bytes=sum(a[k]['size'] for k in bad),propagated=len(prop),
            propagated_bytes=sum(a[k]['size'] for k in prop),accepted=result['purpose'],read_bytes=result['read_bytes'],unchanged=True)))
        if '--measure' not in sys.argv:assert not bad,bad
if __name__=='__main__':main()
