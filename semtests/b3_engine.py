"""Dynamically select R4 public controls, never a private installation."""
from b3_public import *
from b3_roots import bins
def run():
    cli=Path(sys.argv[1]);base=Path(sys.argv[2]);base.mkdir(exist_ok=True,parents=True)
    dll=Path(sys.argv[3]).read_bytes();exe=Path(sys.argv[4]).read_bytes()
    pack=cli.parent/'packs/knowledge/public.sqlite'
    with closing(sqlite3.connect(pack.as_uri()+'?mode=ro&immutable=1',uri=True))as db:
        if db.execute('select revision from origin').fetchone()[0]!='r4':
            print('Compatibility fallback. No engine check in this snapshot.');return
        q="""select s.app,s.label,e.tag from engine e join steam s using(app,q)
             where s.kind=1 and e.tag in (1,2,3) and s.alias=0 and s.lang in ('en','mul')
             and s.app in (select app from steam group by app having count(distinct q)=1)
             and s.app in (select app from engine group by app having count(distinct engine)=1 and count(distinct tag)=1)
             order by s.app"""
        result={}
        for app,name,kind in db.execute(q):
            if re.fullmatch(r'[A-Za-z][A-Za-z0-9 -]{5,52}',name)and not re.search('demo|demo version|editor|test|playtest|sdk|launcher|server|tools?|dlc',name,re.I):
                result.setdefault(kind,(app,name))
    assert 2 in result
    with tempfile.TemporaryDirectory(dir=base,prefix='engine-')as work:
        top=Path(work)
        for key,style in [('same','ue'),('disagree','unity'),('no_layout',None),('wrong_title','unity')]:
            root=top/key;app,name=result[2]
            g=install(root,app,name if key!='wrong_title'else 'An unrelated title','library',4)
            if style:bins(g,exe,dll,style)
            snap=snapshot(root);output=execute(cli,root,'smart','--paths');files=rows(output,root)
            assert output['engine_proposals']==int(key!='wrong_title'),(key,output['engine_proposals'])
            assert output['engine_agree']==int(key=='same'),(key,output['engine_agree'])
            assert output['engine_review']==int(key=='disagree'),(key,output['engine_review'])
            assert not any(v['engine_check'] for p,v in files.items()if p.endswith(('unknown.unclassifiedxxx','photo.png')))
            if key=='same':
                assert any(v['evidence_flags']&(1<<28) and v['engine_check']for v in files.values())
            if key=='disagree':
                asset=next(x for k,x in files.items()if k.endswith('sharedassets0.assets'))
                assert asset['engine_check']and asset['evidence_flags']&(1<<29)
                assert asset['product_evidence']['trust']<3 and asset['layers'][1]['trust']==3 and asset['layers'][3]['trust']==3
            disabled=execute(cli,root,'smart','--paths','--no-public')
            assert not disabled['engine_proposals']and not any(f['engine_check']for f in disabled['rows'])
            assert snap==snapshot(root)
if __name__=='__main__':run()
