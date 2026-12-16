"""Inert public fixtures only. No JavaScript, app or bundled program is launched."""
from pathlib import Path
import json,struct,sys,tempfile,collections
from contracts import U,execute,rows,snapshot,png
from b3_roots import put
from b3_vendor import known
def dump(obj):return json.dumps(obj,ensure_ascii=False,separators=(',',':')).encode()
def block(payload,body=b'0123456789'):
 text=payload if isinstance(payload,bytes)else dump(payload)
 pad=(-len(text))%4;size=8+len(text)+pad
 return U(4,size,size-4,len(text))+text+bytes(pad)+body
def pc(off=0,size=4):return {'size':size,'offset':str(off)}
def good():
 rec={'files':{'package.json':pc(),'main.js':pc(4,6)}}
 return block(rec)
def variant():
 return {'one':block({'files':{'note':pc(0,10)}}),'ordinary':good(),
  'empty-file':block({'files':{'zero':pc(10,0),'data':pc(0,10)}}),
  'integrity':block({'files':{'index.js':dict(pc(0,10),executable=True,integrity={'algorithm':'SHA256','hash':'a'*64,'blockSize':16,'blocks':['b'*64]})}}),
  'reordered':block({'files':{'b':pc(4,6),'a':pc(0,4)}}),
  'nested':block({'files':{'界面':{'files':{'view.dat':pc(0,10)}},'empty':{'files':{}}}}),
  'dedup':block({'files':{'A':pc(0,10),'B':pc(0,10)}}),
  'sidecar':block({'files':{'addon.node':{'size':25,'unpacked':True},'readme':pc(0,10)}}),
  'large':block({'files':{str(i):pc(i,1)for i in range(2049)}},b'x'*2049)}
def malformed():
 body=good();bad=[png(),b'MZ'+bytes(138),body[:-1],body+b'n',body[:16],body[:15],b'payload',body.replace(b'files',b'\xfeiles')]
 for pos in (0,4,8,12):
  for value in (0,0x7fffffff,0xffffffff):bad.append(body[:pos]+U(value)+body[pos+4:])
 for a in ['../x','C:side','a/b','a\\b','..','.','a.','a ','a\x00p','a\x04','a*','*','']:
  bad.append(block({'files':{a:pc(0,10)}}))
 for i in ('00','-1','1.5','1e0','0a','01','20','18446744073709551617',0,None,'+0',' 0','０',''):
  bad.append(block({'files':{'x':{'size':10,'offset':i}}}))
 for n in (-1,0,3,11,'10',10.0,True,None,2**64):
  bad.append(block({'files':{'x':pc(0,n)}}))
 for obj in [{},[],{'files':[]},{'other':{'x':pc(0,10)}},
             {'files':{'x':pc(0,10)},'extra':1},{'files':{}},
             {'files':{'X':pc(),'x':pc(4,6)}},{'files':{'one':pc(),'two':pc(3,7)}},
             {'files':{'one':pc(),'two':pc(5,5)}},{'files':{'one':pc(1,9)}},
             {'files':{'a':pc(0,10),'link':{'link':'outside'}}},
             {'files':{'a':dict(pc(0,10),files={})}},
             {'files':{'a':dict(pc(0,10),unpacked=True)}},{'files':{'b':dict(pc(0,10),other=True)}}]:
  bad.append(block(obj))
 for text in [b'{"files":{"a":{"offset":"0","size":10,"size":10}}}',
  b'{"files":{"a":{"offset":"0","size":10}},"files":{}}',
  b'{"files":{"a":{"offset":"0","size":10},"\\u0061":{"offset":"0","size":10}}}']:
  bad.append(block(text))
 nested={'a':pc(0,10)}
 for _ in range(26):nested={'d':{'files':nested}}
 bad.append(block({'files':nested}))
 return bad
def inventory(root,folder):
 yes=variant();no=malformed()
 for k,v in yes.items():put(root,'loose/'+k+'.asar',v)
 for i,v in enumerate(no):put(root,'damaged/%03d.asar'%i,v)
 put(root,'other/untitled.dat',good())
 exe=(folder/'scope_electron.exe').read_bytes()
 dll=(folder/'semantic_fixture.dll').read_bytes()
 u16=lambda i:struct.pack('<H',i)
 pak=U(5,1)+u16(2)+u16(1)+u16(1)+U(34)+u16(3)+U(35)+u16(0)+U(37)+u16(7)+u16(0)+bytes(3)
 from b3_icu import data
 release=['Live','移动目录','Foreign','BadLibrary','BadICU','BadResource','NoManifest','NoEntry','Competing','Corrupt','Nested']
 unpacked=['App','AppNoEntry','AppConflict','AppWrongMain','AppUnknown','AppBadRecord','AppOtherRoot']
 for test in release+unpacked:
  p=root/'project'/test
  put(p,'electron.exe',(folder/'Meadow.exe').read_bytes()if test=='Foreign'else exe)
  put(p,'ffmpeg.dll',png()if test=='BadLibrary'else dll)
  put(p,'resources.pak',b'x'if test=='BadResource'else pak)
  put(p,'icudtl.dat',b'x'if test=='BadICU'else data(1))
  if test in release:
   place='resources/backup/'if test=='Nested'else 'resources/'
   if test!='NoEntry':put(p,place+'app.asar',yes['one']if test=='NoManifest'else good()[:-1]if test=='Corrupt'else good())
  if test in unpacked or test=='Competing':
   base=p/('resources/other'if test=='AppOtherRoot'else'resources/app')
   manifest=dict(name='public-example',version='1.0.0',main='../main.js'if test=='AppWrongMain'else 'main.js',dependencies={'module-name':'1.0.1'})
   doc=dump(manifest)
   if test=='AppConflict':doc=doc[:-1]+b',"main":"other.js"}'
   put(base,'package.json',doc)
   dep=dict(name='module-name',version='1.0.1')
   put(base,'package-lock.json',dump(dict(name='public-example',version='1.0.0',lockfileVersion=3,packages={'':manifest,'node_modules/module-name':dep})))
   if test!='AppUnknown':put(base,'node_modules/module-name/package.json',dump(dep if test!='AppBadRecord'else dict(dep,version='1.0.2')))
   if test!='AppNoEntry':put(base,'main.js',b'/* inert */')
   put(base,'notes/photo.png',png());put(base,'Documents/draft.png',png())
   put(base,'nested/package.json',b'{}');put(base,'nested/main.js',b'/* inert */')
  put(p,'resources/mixed.png',png())
 return len(yes),len(no)
def run(cli,folder,base,check):
 with tempfile.TemporaryDirectory(dir=base,prefix='desktop-')as tmp:
  root=Path(tmp);good_num,bad_num=inventory(root,folder);frozen=snapshot(root);results={}
  for mode in ('basic','smart','deep'):
   obj=execute(cli,root,mode,'--inventory-only','--no-lrm','--no-so','--paths')
   records=rows(obj,root)
   summary=dict(files=len(records),valid=good_num,damaged=bad_num,recognized=0,invalid_accepted=0,wrong_owner=0,wrong_scope=0)
   hits={};targets={
     'project/Live/resources/app.asar':'electron.archive','project/移动目录/resources/app.asar':'electron.archive',
     'project/App/resources/app/package.json':'electron.manifest','project/App/resources/app/main.js':'electron.loose',
     'project/App/resources/app/notes/photo.png':'electron.loose'}
   for k,v in records.items():
    ok=v['format']=='ASAR'
    if k.startswith('loose/'):
     summary['recognized']+=ok
     if ok:assert known(v['layers'][1]) and known(v['layers'][3])
    if k.startswith('damaged/'):summary['invalid_accepted']+=ok
    if k.endswith(('.asar','.png')):
     summary['wrong_owner']+=known(v['product_evidence']);summary['wrong_scope']+=known(v['layers'][2])
    if v['layout_id'].startswith('electron.'):
     hits[k]=v['layout_id']
     assert bool(v['layout_location_only'])==(v['layout_id']=='electron.loose')
   expected=targets if mode!='basic'else {}
   summary.update(layout_expected=len(expected),layout_hits=len(hits),correct_hint=sum(hits.get(k)==v for k,v in expected.items()),extra_hint=len(set(hits)-set(expected)))
   if check:
    assert hits==expected,(hits,mode)
    if mode!='basic':
     assert records['project/App/resources/app/package-lock.json']['layout_id']=='node.lock'
     assert not records['project/App/resources/app/package-lock.json']['layout_location_only']
     assert not records['project/App/resources/app/nested/package.json']['layout_id']
    assert summary['recognized']==(good_num if mode!='basic'else 0)
    assert not any(summary[k]for k in ('invalid_accepted','wrong_owner','wrong_scope'))
    assert not records['other/untitled.dat']['format']
    if mode=='smart':
     cold=rows(execute(cli,root,mode,'--inventory-only','--no-lrm','--no-so','--paths','--no-public'),root)
     assert all(v['layers']==cold[k]['layers']and not cold[k]['layout_id']for k,v in records.items())
   results[mode]=summary
  assert snapshot(root)==frozen
  return results
if __name__=='__main__':
 cli=Path(sys.argv[1]);base=Path(sys.argv[2]);base.mkdir(parents=True,exist_ok=True)
 print(run(cli,cli.parent,base,True))
