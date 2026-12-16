"""Counterfactual directory inheritance and clustering audit, no private data."""
from contracts import *
from layouts import pdf
from collections import Counter
base=Path(sys.argv[2]).resolve();base.mkdir(parents=True,exist_ok=True)
temp=tempfile.TemporaryDirectory(prefix='context-',dir=base)
root=Path(temp.name)
exe=Path(sys.argv[1]).resolve()
truth={}
def make(path,data,role=255,companion=False):
    p=root/path;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(data)
    if not companion:truth[path]=role
    return p
make('steamapps/appmanifest_70.acf',b'"AppState"\n{\n"appid" "70"\n"installdir" "Solid"\n}',companion=True)
parent='steamapps/common/Solid/'
for n in ['en','zh','patch']:
    for i in range(16):
        make(parent+f'assets/{n}/frame-{i:02}.png',png(),4)
make(parent+'assets/en/broken.png',b'fake'*980)
make(parent+'assets/zh/notes.txt',b'outside')
make(parent+'assets/patch/manual.pdf',pdf(),12)
make(parent+'assets/cache/personal.png',png())
make(parent+'assets/vendor/sample.png',png())
make(parent+'assets/extra/extra2/extra3/extra4/extra5/nohint.png',png())
make(parent+'assets/plugins/unknown.png',png())
make(parent+'assets/mixed/one.png',png())
make(parent+'assets/mixed/archive.zip',b'PK\x05\x06'+bytes(18),9)
make(parent+'assets/mixed/primary.sqlite',b'SQLite format 3\0'+bytes(496))
make('pictures/trip/a.png',png(),11)
make('assets/genuine_but_no_install.png',png())
make('assets/atlas.json',b'{}',companion=True)
for sub in ['one','two']:
    for i in range(3):
        make(f'project/{sub}/ref-{i}.pdf',pdf(),12)
make('project/data.dat',b'opaque')
make('logs/mixed/opaque.dat',bytes(1024))
make('logs/mixed/user.sav',bytes(4097))
make('logs/mixed/debug.log',b'unknown'*14)
make('logs/mixed/slotindex.json',b'{}',companion=True)
a=make(parent+'assets/link.png',png())
dst=root/'pictures/link.png';os.link(a,dst);truth['pictures/link.png']=255
for i in range(10):make(f'cache/build/part-{i}.bin',bytes(2048))
for i in range(10):make(f'config/build/part-{i}.bin',bytes(2048))
snap=snapshot(root)
normal=execute(exe,root,'smart','--paths')
plain=execute(exe,root,'smart','--paths','--no-cache')
assert snap==snapshot(root) and normal['logical']==plain['logical']
a=rows(normal,root);b=rows(plain,root)
for k in a:
    for field in ('purpose','format','member','product','context','reason','flags','mask','proposal','confidence_permille'):
        assert a[k][field]==b[k][field],(k,field,a[k],b[k])
assert plain['groups']==plain['files'] and normal['shared']['files']>=24
assert a[parent+'assets/vendor/sample.png']['context']==0
assert a[parent+'assets/cache/personal.png']['directory_hint']==6
assert a[parent+'assets/extra/extra2/extra3/extra4/extra5/nohint.png']['directory_hint']==255
assert a[parent+'assets/plugins/unknown.png']['directory_hint']==255
assert not (a[parent+'assets/patch/manual.pdf']['role_id']==4)
assert a['cache/build/part-1.bin']['representative']!=a['config/build/part-1.bin']['representative']
assert normal['bottom_up']>0 and normal['overrides']>0
def tally(pred):
    acc=[k for k in truth if pred(k)!=255]
    err=[k for k in acc if pred(k)!=truth[k]]
    return dict(n=len(truth),accepted=len(acc),correct=len(acc)-len(err),wrong=len(err),error_bytes=sum(a[k]['size'] for k in err),examples=err[:3])
naive=tally(lambda k:a[k]['directory_hint'])
actual=tally(lambda k:a[k]['role_id'])
out=dict(control_files=len(a),naive=naive,actual=actual,shared=normal['shared'],groups=normal['groups'],
    mixed=normal['mixed_dirs'],overrides=normal['overrides'],isolated=normal['isolated'],barriers=normal['boundaries'],
    bottom_up=normal['bottom_up'],cache_diffs=0,unchanged=True,so_calls=normal['so_calls'],uncached_calls=plain['so_calls'])
print(json.dumps(out,ensure_ascii=True))
assert actual['wrong']==0 and actual['correct']>=38 and naive['wrong']>actual['wrong']
temp.cleanup()
