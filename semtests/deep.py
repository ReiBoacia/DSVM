from pathlib import Path
import sys,subprocess,json,time,shutil,tempfile
from contracts import execute,rows,snapshot,png
from predict import create
def main():
    exe,worker,cancel,root=[Path(x).resolve(strict=True) for x in sys.argv[1:]]
    with tempfile.TemporaryDirectory(prefix='deep-',dir=root) as d:
        d=Path(d);input=d/'scope';truth=create(input)
        def add(k,b):
            f=input/k;f.parent.mkdir(parents=True,exist_ok=True);f.write_bytes(b);truth[k]=255
        for folder,ext in [('logs','dat'),('cache','tmp'),('saves','sav'),('config','json'),('src','py'),('vendor/bin','dll'),('assets','bin')]:
            for size in (64,4200):
                add(folder+'/'+str(size)+'.'+ext,b'?'*size)
        add('cache/unknown.png',png())
        add('saves/slotindex.json',b'{}')
        for ext in ('dll','exe','zip','gguf'):
            add('mixed/disguised.'+ext,png())
        add('vendor/src/module.py',b'unknown')
        add('vendor/src/Makefile',b'?')
        add('vendor/cache/trace.dat',b'unknown')
        declared=input/'pkg/src';declared.mkdir()
        source=(input/'pkg/good/0000.py').read_bytes()
        (declared/'main.py').write_bytes(source)
        record=input/'pkg/Demo-2.0.dist-info/RECORD'
        with record.open('ab') as f:
            f.write(b'src/main.py,'+record.read_bytes().split(b'\n')[0].split(b',',1)[1]+b'\n')
        truth['pkg/src/main.py']=5
        add('pkg/src/Makefile',b'#')
        before=snapshot(input)
        multi=execute(exe,input/'pkg','smart','--root',str(input/'logs'))
        assert multi['roots']==2 and multi['files']==sum(1 for name in before if name.replace('\\','/').split('/')[0] in ('pkg','logs'))
        base=execute(exe,input,'smart','--paths')
        assert not base['lrm'] and not base['lrm_calls'] and not base['lrm_error']
        disabled=execute(exe,input,'deep','--paths','--no-lrm')
        assert not disabled['lrm'] and not disabled['lrm_candidates']
        short=execute(exe,input,'deep','--budget-ms','800','--paths')
        assert not short['lrm'] and short['limited'] and not short['lrm_calls']
        copy=d/'isolated';copy.mkdir()
        clone=copy/exe.name;shutil.copyfile(exe,clone)
        shutil.copytree(exe.parent/'packs/knowledge',copy/'packs/knowledge')
        shutil.copytree(exe.parent/'packs/so',copy/'packs/so')
        missing=execute(clone,input,'deep','--paths')
        assert missing['lrm_error'] in (2,3) and missing['purpose']==base['purpose']
        shard=copy/worker.name;shutil.copyfile(worker,shard)
        absent=execute(clone,input,'deep','--paths')
        assert absent['lrm_error'] in (2,3) and not absent['lrm'] and absent['purpose']==base['purpose']
        runtime=copy/'packs/lrm';runtime.mkdir()
        (runtime/'libomp.dll').write_bytes(b'not a library')
        rejected=execute(clone,input,'deep')
        assert not rejected['lrm'] and rejected['lrm_error'] in (13,24) and rejected['purpose']==base['purpose']
        with shard.open('r+b') as f:
            f.seek(-1,2);b=f.read(1);f.seek(-1,2);f.write(bytes([b[0]^1]))
        corrupt=execute(clone,input,'deep','--paths')
        assert not corrupt['lrm'] and corrupt['lrm_error']==13 and corrupt['purpose']==base['purpose']
        def tally(r):
            actual=rows(r,input)
            y={k:v['role_id'] for k,v in actual.items() if k in truth and v['role_id']!=255}
            errors=[k for k,v in y.items() if truth[k]!=v]
            return dict(n=len(truth),accepted=len(y),correct=len(y)-len(errors),errors=len(errors),
                error_bytes=sum(actual[k]['size'] for k in errors),**{k:v for k,v in r.items() if k.startswith('lrm')})
        results=dict(smart=tally(base),deep_without=tally(disabled),short_budget_ms=short['wall_ms'],
            fallback_errors=[r['lrm_error'] for r in (missing,absent,rejected,corrupt)])
        if (exe.parent/'packs/lrm/model.gguf').exists():
            # Two modes share exactly the same input. No-so is an ablation,
            # never available as the default via GUI.
            for key,params in [('deep',()),('lrm_only',('--no-so',))]:
                res=execute(exe,input,'deep','--paths','--max-lrm','32',*params,timeout=105)
                a=tally(res);results[key]=a
                assert res['lrm'] and not res['lrm_error'] and 0<res['lrm_calls']<=32 and res['lrm_tokens']
                assert res['lrm_scored']>=res['lrm_calls'] and res['lrm_checked']<=res['lrm_requests']
                assert all(x['origin']!=4 or (x['lrm_pass'] and x['role_id']==x['lrm_role'] and x['flags']&(1<<26))
                           for x in res['rows'])
                assert not a['errors'],a
            assert results['deep']['correct']>=results['smart']['correct']
            assert results['deep']['lrm_requests'] and results['deep']['lrm_checked']
            assert results['lrm_only']['lrm_accepted'] and results['deep']['lrm_scored']>results['deep']['lrm_calls']
            stop=subprocess.run([str(cancel),str(input),str(exe.parent)],capture_output=True,timeout=12)
            assert not stop.returncode,(stop.returncode,stop.stdout)
            results['cancel']=json.loads(stop.stdout)
        assert snapshot(input)==before
        print(json.dumps(dict(unchanged=True,**results)))
if __name__=='__main__':main()
