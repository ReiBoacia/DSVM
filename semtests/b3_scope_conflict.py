"""Catalog trust is scoped separately from file membership. No external sample data."""
from b3_roots import APP,bins,put
from b3_public import install
from b3_proofs import lines,own,ok
from contracts import execute,rows,snapshot
from pathlib import Path
import sys,tempfile,sqlite3
from contextlib import closing
def run(cli,base,module,program,before=False):
    pack=cli.parent/'packs/knowledge/public.sqlite'
    with closing(sqlite3.connect(pack.as_uri()+'?mode=ro&immutable=1',uri=True))as db:
        ids=[r[0]for r in db.execute('select app from steam group by app having count(distinct q)=1 and min(kind)=1 order by app limit 5')]
    assert len(ids)==5
    base.mkdir(exist_ok=True,parents=True)
    with tempfile.TemporaryDirectory(prefix='catalog-contrast-',dir=base)as tmp:
        root=Path(tmp)
        for n,key in enumerate(['unity','ue','unrelated','stage_dupe']):
            game=install(root,ids[n],'Local Trial '+str(n),key,4)
            if key=='unrelated':continue
            bins(game,program,module,'unity' if key=='unity'else'ue')
            if key=='unity':continue
            x='Engine/Binaries/Win64/ordinary.dll';y='Engine/Binaries/ThirdParty/demo.dll'
            put(game,x,module);put(game,y,module)
            put(game,'Manifest_NonUFSFiles_Win64.txt',lines(x,y,'unfamiliar.z9zz'))
            if key=='stage_dupe':put(game,'Manifest_DebugFiles_Win64.txt',lines(x,y))
        prev=snapshot(root)
        yes=execute(cli,root,'smart','--paths')
        no=execute(cli,root,'smart','--paths','--no-public')
        assert yes['public_disagree']==4 and not no['public_ids']
        a=rows(yes,root);b=rows(no,root)
        assert prev==snapshot(root)
        def fetch(pool,group,item):
            return pool[group+'/steamapps/common/Controlled/'+item]
        checked=[('unity','UnityPlayer.dll'),('unity',APP+'_Data/sharedassets0.assets'),
                 ('ue',x),('ue',y),('ue','unfamiliar.z9zz')]
        assert all(own(fetch(b,g,k))for g,k in checked)
        assert all(fetch(a,g,k)['catalog_state']==4 for g,k in checked)
        if before:
            losses=sum(not own(fetch(a,g,k)) for g,k in checked)
            print('before',losses,'of',len(checked),'strong answers blocked, membership conflicts',yes['owner_conflict']['files'])
            assert losses==len(checked)
            return
        for g,k in checked:
            t=fetch(a,g,k);u=fetch(b,g,k)
            assert own(t) and t['catalog_note'] and not t['product_evidence']['conflict']
            assert t['file_product']==u['file_product']==t['scope_title'] and t['file_product'].startswith('Local Trial ')
            assert t['product_evidence']['basis']==u['product_evidence']['basis']
        for g in ('unity','ue','unrelated','stage_dupe'):
            for k in ('unknown.unclassifiedxxx','photo.png'):
                z=fetch(a,g,k)
                assert not own(z) and not z['product_evidence']['conflict']
                assert not z['store_kind'] and z['catalog_note'] and ok(z,2)
                if k.endswith('xxx'):assert not ok(z,3)
        assert all(fetch(a,'stage_dupe',k)['product_evidence']['conflict']for k in (x,y))
        assert all(not row['catalog_note']for row in b.values())
        print('catalog-only differences isolated, independent stage and Unity links retained, real contradictions blocked')
if __name__=='__main__':
    run(Path(sys.argv[1]),Path(sys.argv[2]),Path(sys.argv[3]).read_bytes(),Path(sys.argv[4]).read_bytes())
