"""Synthetic declaration-vs-peer tests. Paths and values from controlled cases only."""
from pathlib import Path
import json,tempfile,sys
from contracts import snapshot,execute,rows
from b3_roots import put
from b3_vendor import known
def cases(p,folder):
 cfg=b'home = .\ninclude-system-site-packages = false\n'
 pv=[(True,cfg+b'version = 3.13.1\n'),(True,cfg),(True,cfg+b'version = 3.13.7\n'),
     (True,b'\xef\xbb\xbf'+cfg.replace(b'\n',b'\r\n')+b'vErSiOn\t= 3.13.0\r\n')]
 for version in [b'2.7.3',b'3.12.1',b'3.14.1',b'33.13.0',b'03.13.1',b'3..1',b'3.13',
                 b'3.13.0.2',b'3.13.0pre',b'3.13.x',b'-1.0.0',b'100000.13.1',b'3.13.4\x00']:
  pv.append((False,cfg+b'version = '+version+b'\n'))
 pv+=[(False,cfg+b'version = 3.13.1\nVERSION=3.12.1\n'),(False,cfg+cfg),(False,cfg+b'home = ..\n'),
      (False,cfg+b'version = 3.13.1\nversion=3.13.1\n'),(False,cfg+b'include-system-site-packages = false\n')]
 expected={}
 for idx,(valid,doc)in enumerate(pv):
  base='Python/%03d'%idx
  put(p,base+'/pyvenv.cfg',doc)
  put(p,base+'/Scripts/python.exe',(folder/'scope_py.exe').read_bytes())
  put(p,base+'/Lib/site-packages/other.txt',b'neutral')
  expected[base+'/pyvenv.cfg']=('venv',valid)
 js=[
  ('1.2.3','1.2.3',True),('~1.2.3','1.2.4',True),('^1.2.3','1.9.0',True),('^0.2.3','0.2.5',True),
  ('^0.0.3','0.0.3',True),('0.0.0','0.0.0',True),('^2.0.0','2.0.10',True),('~0.0.1','0.0.9',True),
  ('^1.2.3','2.0.0',False),('~1.1.1','1.2.0',False),('^0.0.1','0.0.2',False),('^0.2.3','0.3.0',False),
  ('^0.0.0','0.0.1',False),('1.2.4','1.2.3',False),('1.2.3','1.2.3-pre',False),
  ('^1.2.3','1.2.2',False),('1.02.0','1.02.0',False),('^1.2.30','1.2.4',False),
  ('file:../other','1.0.0',False),('','1.2.1',False),('1.2.-4','1.2.-4',False)]
 dump=lambda obj:json.dumps(obj,sort_keys=True).encode()
 for idx,(pattern,version,allowed)in enumerate(js+[('1.2.3','1.2.3',False)]*7):
  fault=idx-len(js)
  base='Js/%03d'%idx
  group='devDependencies'if idx in (0,1,7,10)else'dependencies'
  x=dict(name='study',version='3.1.2');x[group]={'one':pattern}
  y={**x}
  if fault==0:y[group]={'one':'2.2.3'}
  if fault==1:x[group]={'two':pattern}
  if fault==2:x[group]={}
  if fault==3:x[group]=y[group]={'two':pattern}
  if fault==4:y[group]={}
  if fault==5:y[group]=x[group]={'one':23}
  if fault==6:x[group]={'one':pattern,'other':'^2.0.6'}
  dep={'name':'one','version':version}
  z=dict(name=x['name'],version=x['version'],lockfileVersion=(idx%2)+2,packages={'':y,'node_modules/one':dep})
  put(p,base+'/package-lock.json',dump(z));put(p,base+'/package.json',dump(x))
  put(p,base+'/node_modules/one/package.json',dump(dep))
  expected[base+'/package-lock.json']=('node',allowed)
 return expected
def run(cli,folder,base,check):
 with tempfile.TemporaryDirectory(dir=base,prefix='declarations-')as tmp:
  p=Path(tmp);expected=cases(p,folder);frozen=snapshot(p);reports={}
  for mode in ('basic','smart','deep'):
   j=execute(cli,p,mode,'--no-lrm','--no-so','--inventory-only','--paths')
   items=rows(j,p);t={}
   for name in ('venv','node'):
    if name=='node'and mode=='basic':continue
    expected_label='venv.config' if name=='venv'else 'node.lock'
    cells=[]
    for k,(group,want)in expected.items():
     if name!=group:continue
     hit=items[k]['layout_id']==expected_label
     installed=known(items[k]['layers'][2])
     cells.append([int(k.split('/')[1]),want,hit,installed])
     if check:
      assert hit==want and installed==(want and name=='venv'),(mode,name,cells[-1])
    t[name]={'good':sum(x[1]for x in cells),'negatives':sum(not x[1] for x in cells),
         'supported':sum(x[1]and x[2]for x in cells),'false_hints':sum(not x[1]and x[2]for x in cells),
         'false_installs':sum(not x[1]and x[3]for x in cells),'ids':[x[0]for x in cells if x[1]!=x[2]]}
   reports[mode]=t
  assert snapshot(p)==frozen
  return reports
if __name__=='__main__':
 cli=Path(sys.argv[1]);base=Path(sys.argv[2]);base.mkdir(exist_ok=True,parents=True)
 print(run(cli,cli.parent,base,True))
