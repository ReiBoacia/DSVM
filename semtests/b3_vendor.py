"""Local C17 CLI regression. Build tree consists solely of inert test resources and generated strings."""
import sys,json,tempfile,os,hashlib
from pathlib import Path
from contracts import execute,rows,snapshot,png
from b3_roots import put
APP='VMware Workstation';PY='Python';VENV='Python venv'
ISO=bytes(32768)+b'\x01CD001\x01'+bytes(2041)
def inventory(p,folder):
 def sample(n):return (folder/(n+'.exe')).read_bytes()
 py,pyw,vm,player,mgr,tool,other=map(sample,['scope_py','scope_pyw','scope_vm','scope_player','scope_vm_mgr','scope_pytool','Meadow'])
 anchor=[];guards=[];content=[]
 def check(k,label=None):
  key=k+'/unknown.zqu';put(p,key,b'\x99'*20);anchor.append((key,label))
 def work(k,label=APP,second=player):
  put(p,k+'/vmware.exe',vm)
  if second:put(p,k+('/vmplayer.exe' if second!=mgr else '/vmware-vdiskmanager.exe'),second)
  check(k,label)
 def python(k,label=PY,multi=True):
  put(p,k+'/python.exe',py);put(p,k+'/pythonw.exe',pyw)
  put(p,k+'/Lib/abc.py',b'"""sample standard fixture"""\nimport sys\n')
  if multi:put(p,k+'/tool.exe',tool)
  check(k,label)
 def env(k,label=VENV,invalid=False):
  put(p,k+'/pyvenv.cfg',b'bad\n'if invalid else b'home = .\ninclude-system-site-packages = false\nversion = 3.13.1\n')
  put(p,k+'/Scripts/python.exe',py);put(p,k+'/Scripts/pythonw.exe',pyw)
  put(p,k+'/Scripts/tool.exe',other)
  put(p,k+'/Lib/site-packages/weak.json',b'{"weak":1}')
  put(p,k+'/Launcher.exe',other);put(p,k+'/tool.exe',tool)
  check(k,label)
 def iso(k):
  put(p,k,ISO);guards.append(k)
 work('Moved/工具实例');work('NoMedia/Runtime')
 check('VendorParent');put(p,'VendorParent/Helper.exe',other)
 work('VendorParent/Workstation')
 for i in range(5):iso('VendorParent/Workstation/Media/Kit'+str(i)+'.iso')
 iso('VendorParent/Auxiliary/Setup.iso');iso('Moved/工具实例/guest.iso')
 work('Prior/Mgr',second=mgr)
 work('Shared/SteamLibrary',None);work('Shared/Downloads',None)
 work('Residue/Incomplete',None,None);iso('Residue/Incomplete/Packages/slot.iso')
 work('Residue/FakePeer',None,png())
 work('Mixed/Foreign',None,other)
 put(p,'Homonym/vmware.exe',other);put(p,'Homonym/vmplayer.exe',other);check('Homonym')
 work('Nested/Studio')
 python('Nested/Studio/Tools/Interpreter');env('Nested/Studio/Tools/Interpreter/.test')
 python('Portable/改名后');python('Portable/Single',multi=False)
 env('Env/Primary')
 env('Broken/BadCfg',None,True)
 put(p,'Broken/Names/python.exe',other);put(p,'Broken/Names/pythonw.exe',other)
 put(p,'Broken/Names/Lib/abc.py',b'# inert\n');check('Broken/Names')
 put(p,'Broken/Two/python.exe',py);put(p,'Broken/Two/pythonw.exe',other)
 put(p,'Broken/Two/Lib/abc.py',b'# inert\n');check('Broken/Two')
 python('Dual',None,multi=False);put(p,'Dual/vmware.exe',vm);put(p,'Dual/vmplayer.exe',player)
 check('Extras/Engine');iso('Extras/Engine/Large/large.iso')
 for place in ['Portable/改名后','Moved/工具实例','Nested/Studio/Tools/Interpreter/.test','VendorParent']:
  n=place+'/Notes/shared.png';put(p,n,png());content.append(n)
 for sub in ['Documents','Downloads','Backup','Desktop']:
  check('Prior/Mgr/'+sub)
 return anchor,guards,content
def known(t):return bool(t) and t['trust']==3 and not t['conflict'] and bool(t['value'])
def examine(cli,fixtures,base,modes,validate):
 with tempfile.TemporaryDirectory(dir=base,prefix='public-fixture-')as name:
  p=Path(name);anchors,isos,notes=inventory(p,fixtures);start=snapshot(p)
  result={}
  for mode in modes:
   obj=execute(cli,p,mode,'--no-lrm','--paths');items=rows(obj,p);summary=[]
   for i,(k,expected)in enumerate(anchors):
    r=items[k];q=known(r['layers'][2]);hit=q and r.get('scope_title')==expected
    summary.append([i,bool(expected),bool(q),bool(hit)])
    if validate:
     assert hit if expected else not q,('location',i,expected,q,r.get('scope_title'),mode)
     assert not known(r['layers'][3]) and not known(r.get('product_evidence',{})),('loose member',i)
   wrong=0;assumed=0;disk=0
   for key in isos+notes:
    r=items[key]
    wrong+=known(r.get('product_evidence',{}))
    assumed+=known(r['layers'][4])
    disk+=key in isos and known(r['layers'][1])
   if validate:assert not wrong and disk==len(isos),(wrong,disk,len(isos))
   result[mode]={'files':len(items),'matrix':summary,'targets':sum(z[1]for z in summary),'non_targets':sum(not z[1]for z in summary),
    'correct_scope':sum(z[3]for z in summary),'false_scope':sum(z[2] and not z[3]for z in summary),'foreign_owner':wrong if all('product_evidence'in x for x in items.values())else None,
    'iso_format':disk,'iso_count':len(isos),'other_detail':assumed,'layout_candidates':sum(bool(r.get('layout_candidate'))for r in items.values())}
  assert snapshot(p)==start
  return result
def main():
 cli=Path(sys.argv[1]);base=Path(sys.argv[2]);base.mkdir(parents=True,exist_ok=True)
 result=examine(cli,cli.parent,base,['basic','smart','deep'],True)
 print('vendor layout checks',len(result),'modes',result['smart']['files'],'items')
if __name__=='__main__':main()
