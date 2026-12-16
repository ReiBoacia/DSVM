"""Exercise deployed database with real public labels, no hardcoded installation answers."""
from contracts import execute,rows,png,snapshot
from pathlib import Path
import subprocess,sqlite3,sys,tempfile,shutil,re
from contextlib import closing
def install(r,app,title,slot,state):
    a=r/slot/'steamapps';q=a/'common'/'Controlled'
    q.mkdir(parents=True)
    (q/'unknown.unclassifiedxxx').write_bytes(b'private fixture'*10)
    (q/'photo.png').write_bytes(png())
    (a/('appmanifest_%s.acf'%app)).write_text('"AppState"\n{\n"appid" "%s"\n"installdir" "Controlled"\n"name" "%s"\n"StateFlags" "%s"\n}\n'%(app,title,state),encoding='utf8')
    return q
def main():
    cli=Path(sys.argv[1]);base=Path(sys.argv[2]);base.mkdir(exist_ok=True,parents=True)
    pack=cli.parent/'packs'/'knowledge'
    with tempfile.TemporaryDirectory(prefix='public-',dir=base)as tt:
        box=Path(tt);p=box/'context'
        with closing(sqlite3.connect((pack/'public.sqlite').as_uri()+'?mode=ro&immutable=1',uri=True))as db:
            rev=db.execute('select revision from origin').fetchone()[0]
            def choose(typ,alias):
                q="select app,label from steam where kind=? and alias=? and lang='en' and length(label) between 6 and 49 and app in(select app from steam group by app having count(distinct q)=1) order by app desc"
                return next((a,t)for a,t in db.execute(q,(typ,alias)) if re.fullmatch('[a-zA-Z][a-zA-Z0-9 -]{5,48}',t))
            game=choose(1,1);tool=choose(2,0);extra=choose(3,0)
        install(p,*game,'good',4);install(p,*tool,'app',4);install(p,*extra,'extra',4)
        (p/'loose'/'engine').mkdir(parents=True);(p/'loose'/'engine'/'unread.zzzz').write_bytes(b'demo')
        (p/'loose'/'engine'/'neutral').mkdir();(p/'loose'/'engine'/'neutral'/'unread.zzzz').write_bytes(b'demo')
        (p/'loose'/'textures'/'neutral').mkdir(parents=True)
        (p/'loose'/'textures'/'unread.zzzz').write_bytes(b'demo')
        (p/'loose'/'textures'/'neutral'/'unread.zzzz').write_bytes(b'demo')
        before=snapshot(p)
        data=execute(cli,p,'smart','--paths');r=rows(data,p)
        assert data['public_loaded'] and data['public_ids']>=3
        for slot,want in [('good',2),('app',1),('extra',6)]:
            key=slot+'/steamapps/common/Controlled/'
            row=r[key+'unknown.unclassifiedxxx']
            assert row['group']==want and row['layers'][2]['trust']==3,(slot,row['group'],row['catalog_state'])
            assert not row['product_evidence']['value'] and row['layers'][3]['trust']<3
            assert not r[key+'photo.png']['product_evidence']['value']
            if rev in ('r3','r4'):assert row['store_kind']
        note=r['loose/textures/unread.zzzz'];child=r['loose/textures/neutral/unread.zzzz']
        if rev in ('r3','r4'):assert not r['loose/engine/unread.zzzz']['directory_hint_id']
        assert note['directory_hint_id'] and not child['directory_hint_id'] and note['layers'][3]['trust']<3
        nocat=execute(cli,p,'smart','--no-public','--paths')
        assert not nocat['public_loaded'] and not nocat['public_ids'] and not nocat['directory_hints']
        assert before==snapshot(p)
        separate=box/'others'
        install(separate,*game,'partial',2)
        def read(q):return next(r for r in execute(cli,q,'smart','--paths')['rows']if r['path'].endswith('unclassifiedxxx'))
        x=read(separate);assert not x['store_kind'] and x['layers'][2]['trust']<3
        q=box/'mismatched';install(q,game[0],'Unrelated Product Name','false',4)
        x=read(q);assert x['catalog_state']==4 and x['product_evidence']['trust']<3 and not x['store_kind']
        q=box/'duplicate';install(q,*game,'first',4);install(q,*game,'second',4)
        obs=execute(cli,q,'smart','--paths')
        assert all(t['group']==2 and t['layers'][2]['trust']==3 and not t['file_product']==game[1] for t in obs['rows'] if t['path'].endswith('unclassifiedxxx'))
        q=box/'conflicting';install(q,*game,'first',4);install(q,game[0],'Contradictory Title','second',4)
        assert all(t['layers'][2]['trust']<3 or t['layers'][2]['conflict'] for t in execute(cli,q,'smart','--paths')['rows']if t['path'].endswith('unclassifiedxxx'))
        # Run an isolated copy. Never corrupt an installed component or development binary.
        app=box/'offline';k=app/'packs'/'knowledge';k.mkdir(parents=True)
        other=app/cli.name;shutil.copyfile(cli,other)
        shutil.copyfile(pack/'semantics.sqlite',k/'semantics.sqlite')
        for broken in (None,b'not SQLite',b'SQLite format 3\0'+bytes(1024)):
            if broken:(k/'public.sqlite').write_bytes(broken)
            ans=execute(other,p,'smart','--paths')
            assert ans['dkb'] and ans['public_error'] and not ans['public_loaded'] and not ans['so']
            assert all(not r['directory_hint_id'] and not r['suffix_hint'] for r in ans['rows'])
            assert any(r['format']=='PNG' for r in ans['rows'])
        print('Store alias, DLC, duplicate, conflicting, incomplete install, optional index missing, damaged and disabled OK')
if __name__=='__main__':main()
