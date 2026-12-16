"""Only direct, consistent declarations can supply an application context.
Names are local in the GUI or explicit --paths, never in ordinary row output."""
from pathlib import Path
from contracts import execute,rows,snapshot,png
import json,sys,tempfile
def fixture(base):
    y={}
    def add(group,app,body,dirname='Sample',expected=0,title=''):
        d=base/group/'steamapps';root=d/'common'/dirname/'assets'
        root.mkdir(parents=True,exist_ok=True)
        (d/('appmanifest_'+str(app)+'.acf')).write_text(body,encoding='utf8')
        (root/'sample.png').write_bytes(png())
        y[(root/'sample.png').relative_to(base).as_posix()]=(expected,title)
    def declaration(n,inner=''):
        return '"AppState" {\n"appid" "'+str(n)+'"\n"installdir" "Sample"\n'+inner+'\n}'
    add('public',52,declaration(52,'"name" "Research Game : 演示"\n"Depots" { "name" "Unrelated" "appid" "111" }'),expected=52,title='Research Game : 演示')
    add('short',65,declaration(65),expected=65)
    add('hidden',66,declaration(66,'"name" "Invisible\u202eField"'),expected=66)
    add('top',67,declaration(67,'"name" "Application"\n"UserConfig" { "last" "never_report_this" }'),expected=67,title='Application')
    add('nested',68,'"AppState" { "Nested" {"appid" "68" "installdir" "Sample"} }')
    add('missing',69,declaration(69)[:-1])
    add('duplicate',70,declaration(70,'"appid" "70"'))
    add('trailer',71,declaration(71)+' "late" "value"')
    add('wrong',72,declaration(73))
    add('overflow',9999999999,declaration(9999999999))
    add('unsafe',74,declaration(74).replace('Sample','../escape'))
    add('redundant',75,declaration(75,'"name" "Duplicate" "name" "Another"'))
    add('ambiguous',76,declaration(76))
    add('ambiguous',77,declaration(77))
    add('left',78,declaration(78,'"name" "Scope A"'),expected=78)
    add('right',78,declaration(78,'"name" "Scope B"'),expected=78)
    return y
def main():
    with tempfile.TemporaryDirectory(dir=sys.argv[2]) as temp:
        base=Path(temp)/'cases';exe=Path(sys.argv[1]).resolve()
        y=fixture(base);before=snapshot(base)
        sample=execute(exe,base,'smart','--paths');a=rows(sample,base)
        hidden=execute(exe,base,'smart','--rows')
        assert not any(k in t for t in hidden['rows'] for k in ('application_title','context_name','path','member_name','product_name'))
        assert 'never_report_this' not in json.dumps(sample)
        desired=sum(bool(n) for n,t in y.values())
        bad=[k for k,(n,t) in y.items() if a[k]['context_name']!=('Steam #'+str(n) if n else '')]
        wrong=[k for k,(n,t) in y.items() if not n and a[k]['context']]
        assert before==snapshot(base) and not sample['member']['files']
        print(json.dumps(dict(groups=len(y),expected=desired,correct=sample['application']['files']-len(wrong),
              false_context=len(wrong),wrong_bytes=sum(a[k]['size'] for k in wrong),errors=len(bad),
              role_propagation=sum(a[k]['role_id']!=255 for k in wrong),preserved=True)))
        if '--baseline' in sys.argv:return
        assert not bad,bad
        for k,(n,t) in y.items():
            row=a[k]
            assert row['application_title']==t and row['platform']==('Steam' if n else ''),(k,row)
            assert row['basis']['format']=='File structure' and row['basis']['membership']=='Unverified'
            assert row['basis']['context']==('Platform manifest and folder' if n else 'Unverified')
            assert row['basis']['purpose']==('Corroborated observations' if n else 'Unverified')
            assert row['role_id']==(4 if n else 255)
            if n==78:
                assert row['layers'][2]['conflict'] and row['layers'][2]['trust']!=3
                assert row['layers'][3]['trust']==3 and row['layers'][4]['trust']!=3
        assert not any('Scope A' in json.dumps(t) or 'Scope B' in json.dumps(t) for t in a.values())
if __name__=='__main__':main()
