"""SO must propose, defer and fall back without claiming fabricated members."""
from contracts import snapshot,execute,rows,png
from pathlib import Path
import hashlib,base64,sys,subprocess,shutil,tempfile,json
def create(root):
    def put(name,data):
        f=root/name;f.parent.mkdir(parents=True,exist_ok=True);f.write_bytes(data)
    info='pkg/Demo-2.0.dist-info/'
    put(info+'METADATA',b'Metadata-Version: 2.2\nName: Demo\nVersion: 2.0\n')
    put(info+'WHEEL',b'Wheel-Version: 1.0\n')
    code=b'def run(a):\n    return a * 2\n'
    records=[];truth={}
    for i in range(24):
        for ext,value,ok,declared in [('py',code,True,True),('log',b'?'*35,False,True),('sav',b'????',False,True),
                ('ini',b'??',False,False),('json',b'{}',False,False),('py',png(),False,True),('py',code,False,False)]:
            kind='good' if ok else 'masked' if declared else 'free'
            f=f'{kind}/{i:04}.{ext}';put('pkg/'+f,value)
            truth['pkg/'+f]=5 if ok else 255
            if declared:
                sha=base64.urlsafe_b64encode(hashlib.sha256(value).digest()).decode().rstrip('=')
                records.append(f'{f},sha256={sha},{len(value)}\n')
    put(info+'RECORD',''.join(records).encode('ascii'))
    return truth
def measure(exe,root,truth,*opts):
    res=execute(exe,root,'smart','--paths',*opts);a=rows(res,root)
    keys=[k for k in truth if a[k]['role_id']!=255]
    wrong=[k for k in keys if a[k]['role_id']!=truth[k]]
    return dict(approved=len(keys),errors=len(wrong),error_bytes=sum(a[k]['size'] for k in wrong),
        wrong_examples=wrong[:2],**{k:res[k] for k in ('so','so_candidates','so_pass','so_calls','so_accepted','so_error','probes','read_bytes')}),a
def main():
    exe=Path(sys.argv[1]).resolve(strict=True);home=Path(sys.argv[2]).resolve()
    home.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='sop-',dir=home) as t:
        root=Path(t)/'subjects';truth=create(root);before=snapshot(root)
        base,_=measure(exe,root,truth,'--no-so')
        full,a=measure(exe,root,truth)
        uncached,b=measure(exe,root,truth,'--no-cache')
        assert all(a[k][f]==b[k][f] for k in a for f in ('role_id','proposal','flags','reason','confidence_permille'))
        alt=Path(t)/'copy';alt.mkdir()
        clone=alt/exe.name;shutil.copyfile(exe,clone)
        shutil.copytree(exe.parent/'packs/knowledge',alt/'packs/knowledge')
        missing,_=measure(clone,root,truth)
        shutil.copytree(exe.parent/'packs/so',alt/'packs/so')
        with (alt/'packs/so/model.bin').open('r+b') as f:
            f.seek(-1,2);b=f.read(1);f.seek(-1,2);f.write(bytes([b[0]^1]))
        corrupt,_=measure(clone,root,truth)
        assert before==snapshot(root)
        for x in (missing,corrupt):
            assert x['approved']==base['approved'] and not x['so'] and x['so_error']
        print(json.dumps(dict(n=len(truth),known=24,reject=len(truth)-24,disabled=base,full=full,
            uncached=uncached,missing=missing,corrupt=corrupt,unchanged=True,cache_diffs=0)))
        assert full['so'] and full['so_accepted']>0 and full['approved']>base['approved']
        assert not full['errors'] and full['so_calls']<uncached['so_calls']
if __name__=='__main__':main()
