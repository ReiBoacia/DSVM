"""Application scope tests use inert resources built from test sources, never run them."""
from pathlib import Path
import sys,struct,tempfile,collections
from contracts import U,png,snapshot,execute,rows
from b3_roots import put
from b3_vendor import known
def controls(p,folder):
 exe=(folder/'Meadow.exe').read_bytes()
 dll=(folder/'semantic_fixture.dll').read_bytes()
 u16=lambda i:struct.pack('<H',i)
 pak=U(5,1)+u16(2)+u16(1)+u16(1)+U(34)+u16(3)+U(35)+u16(0)+U(37)+u16(7)+u16(0)+bytes(3)
 ih=u16(24)+b'\xda\x27'+u16(20)+b'\0'*4+b'\2\0CmnD'+U(1,0)
 icu=ih+U(1,12,16)+b'abc\0'+ih
 ordinary=[
  ('code','Visual Studio Code','Code.exe',{'ffmpeg.dll':dll,'resources.pak':pak,'icudtl.dat':icu,'bin/code.cmd':b'@rem sample','resources/app/product.json':b'{}','resources/app/package.json':b'{}'}),
  ('steam','Steam','Steam.exe',{'steamapps/marker':b'abc','steamclient.dll':dll}),
  ('node','Node.js','node.exe',{'node_modules/marker':b'abc','npm.cmd':b'@rem sample'}),
  ('chrome','Google Chrome','chrome.exe',{'chrome_proxy.exe':exe}),
  ('edge','Microsoft Edge','msedge.exe',{'msedge_proxy.exe':exe}),
  ('firefox','Mozilla Firefox','firefox.exe',{'xul.dll':dll}),
  ('obs','OBS Studio','obs64.exe',{'obs.dll':dll}),
  ('blender','Blender','blender.exe',{'blender-launcher.exe':exe}),
  ('devcpp','Dev-C++','devcpp.exe',{'TDM-GCC-64/marker':b'abc','Lang/marker':b'xyz'}),
 ]
 fake=[
  ('binary','none','devenv.exe',{'devenv.exe.config':b'<configuration/>'}),
  ('tool','none','bin/gcc.exe',{'bin/g++.exe':exe,'lib/sample.dll':dll}),
  ('rock','none','Launcher.exe',{'LauncherPatcher.exe':exe,'RockstarService.exe':exe}),
  ('adventure','none','RDR2.exe',{'PlayRDR2.exe':exe,'appdata0_update.rpf':b'xxxx'}),
  ('city','none','GTA5.exe',{'PlayGTAV.exe':exe,'common.rpf':b'xxxx'}),
  ('git','none','git-bash.exe',{'git-cmd.exe':exe,'cmd/git.exe':exe,'usr/x':b'x','mingw64/f':b'x'}),
  ('archive','none','7zFM.exe',{'7z.exe':exe,'7z.dll':dll,'Lang/n':b'x'}),
 ]
 probes=[]
 for index,(ident,label,name,peers) in enumerate(ordinary+fake):
  dual=ident in ('chrome','edge','blender')
  for case in (('Mirror','Full','Mixed') if dual else ('Mirror','Full')if index<len(ordinary)else ('Mirror',)):
   k=('app%02d'%index)+'/'+case
   good=case=='Full'
   put(p,k+'/'+name,(folder/('scope_'+ident+'.exe')).read_bytes()if case!='Mirror' else exe)
   for field,v in peers.items():
    if dual and good:v=(folder/('scope_'+ident+('_launcher.exe'if ident=='blender'else'_proxy.exe'))).read_bytes()
    put(p,k+'/'+field,v)
   probes.append((k,label if good else None,index))
   put(p,k+'/test.badfmt',b'\xa8'*16);put(p,k+'/attendee.png',png())
 return probes
def one(items,targets):
 cells=[]
 for k,label,id in targets:
  a=items[k+'/test.badfmt'];photo=items[k+'/attendee.png']
  bound=known(a['layers'][2]);good=bool(label and bound and a.get('scope_title')==label)
  cells.append([id,bool(label),bound,good,known(a['layers'][3]),known(photo.get('product_evidence',{}))])
 return dict(files=len(items),matrix=cells,positive=sum(r[1]for r in cells),negative=sum(not r[1]for r in cells),
  positive_hits=sum(r[3]for r in cells),false_scope=sum(r[2]and not r[3]for r in cells),
  unknown_use=sum(r[4]for r in cells),assumed_owner=sum(r[5]for r in cells) if all('product_evidence'in r for r in items.values())else None)
def assert_summary(s):
 assert s['positive_hits']==s['positive'] and not s['false_scope'],[r for r in s['matrix']if r[2]!=r[1]or r[2]!=r[3]]
 assert s['assumed_owner']==0 and s['unknown_use']==0
def main():
 cli=Path(sys.argv[1]);base=Path(sys.argv[2]);base.mkdir(parents=True,exist_ok=True)
 with tempfile.TemporaryDirectory(dir=base,prefix='app-identity-')as path:
  root=Path(path);probes=controls(root,cli.parent);before=snapshot(root)
  for mode in ['basic','smart','deep']:
   obj=execute(cli,root,mode,'--no-lrm','--inventory-only','--paths')
   summary=one(rows(obj,root),probes);assert_summary(summary)
  assert before==snapshot(root)
  print('app identity',len(probes),'cases',summary['files'],'files, three modes')
if __name__=='__main__':main()
