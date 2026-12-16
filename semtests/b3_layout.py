"""Consumer contract for the independent layout index. Generated files only."""
from pathlib import Path
from contracts import U,Q,png,execute,rows,snapshot
from b3_roots import bins,put,APP
from b3_proofs import pck,wheel,add_mod
from b3_vendor import inventory
from deps import module
import json,sys,tempfile,os,hashlib,collections,shutil
def weight(k):
 meta=json.dumps({k:dict(dtype='F32',shape=[1],data_offsets=[0,4])}).encode()
 meta=meta.ljust((len(meta)+7)//8*8,b' ')
 return Q(len(meta))+meta+bytes(4)

def model_groups(p):
 cases=['Set','Incomplete','Foreign','Repeat','Duplicate','Escape','HiddenNul','DataGap','Zero','SameShard','Leading','WrongCount','Unlisted','Corrupt','CaseConflict','Truncated','Absent','Elsewhere']
 checks=[]
 for case in cases:
  num=3 if case=='Incomplete' else 2
  r=p/case
  first='model-00001-of-%05d.safetensors'%num
  second='model-00002-of-%05d.safetensors'%num
  if case=='Zero':first='model-00000-of-00002.safetensors'
  if case=='WrongCount':second='model-00002-of-00004.safetensors'
  if case=='Leading':second='model-2-of-2.safetensors'
  put(r,first,weight('first'));checks.append((case,case+'/'+first))
  if case!='Absent':
   put(r,second,weight('alien' if case=='Foreign' else 'second')[:-1]if case=='Truncated'else weight('alien' if case=='Foreign'else'second'))
  table={'first':first,'second':second}
  if case=='DataGap':table['third']=second
  if case=='Escape':table['second']='../'+second
  if case=='Unlisted':table.pop('second')
  if case=='HiddenNul':table['second\u0000']=table.pop('second')
  if case=='CaseConflict':table['second']=first.upper()
  if case=='Elsewhere':table['second']='Child/'+second
  body=json.dumps(dict(weight_map=table))
  if case=='Repeat':body=body.replace('"second":','"first":')
  if case=='Duplicate':body=body[:-1]+',"weight_map":{}}'
  if case=='SameShard':body=body.replace('"second":','"first":').replace(second,first)
  if case=='Corrupt':body=body[:-2]
  put(r,'model.safetensors.index.json',body.encode())
  put(r,'model-00008-of-00002.safetensors',weight('unused'))
 return checks
def prepare(p,bin,work):
 exe=(bin/'Meadow.exe').read_bytes();dll=(bin/'semantic_fixture.dll').read_bytes()
 inventory(p/'Vendor',bin)
 for name in ('python313.dll','python312.dll'):
  put(p,'Vendor/Portable/Single/'+name,(bin/'scope_pylib.dll').read_bytes())
 put(p,'Vendor/Portable/改名后/python313.dll',dll)
 u=p/'Build'/APP
 bins(u,exe,dll,'unity')
 put(u,APP+'_Data/StreamingAssets/screen.png',png())
 put(u,'Fake_Data/StreamingAssets/copy.png',png())
 put(u,APP+'_Data/StreamingAssets/Projects/user.png',png())
 put(u,APP+'_Data/StreamingAssets/Sub/project.godot',b'config_version=5\n')
 put(u,APP+'_Data/StreamingAssets/Sub/next.txt',b'opaque')
 put(u,'Sample.exe',exe)
 ue=p/'EngineBuild'/APP;bins(ue,exe,dll,'ue')
 put(ue,'Engine/Binaries/Win64/plugin.dll',dll)
 put(ue,'Engine/Config/test.ini',b'[Render]\nQuality=1\n')
 put(ue,'Engine/Content/Docs/test.png',png())
 put(ue,'Engine/Source/Unit/sample.c',b'/* demo */\nint demo(void){return 5;}\n')
 put(ue,'Engine/Binaries/ThirdParty/foreign.dll',dll)
 put(ue,'Scene/Config/input.ini',b'[Demo]\nDemo=True\n')
 put(ue,'Scene/Saved/Logs/no.log',b'neutral sample')
 put(ue,'Scene/Intermediate/step.obj',b'demo')
 put(ue,'Scene/Source/Sample/module.txt',b'other')
 put(ue,'Scene/Content/Projects/readme.txt',b'test')
 pl=ue/'Engine/Plugins/Sample'
 put(pl,'Sample.uplugin',b'{"FileVersion":3,"Version":1,"CanContainContent":true,"FriendlyName":"Public example"}')
 put(pl,'Binaries/Win64/module.dll',dll);put(pl,'Content/Example.png',png());put(pl,'Source/notes.txt',b'n')
 add_mod(ue,'Example','Demo module')
 put(p,'Loose/Engine/Config/test.ini',b'[Render]\nQuality=1\n')
 put(p,'Loose/Engine/Binaries/Test.dll',dll)
 put(p,'Loose/Mods/Tools/Sample.uplugin',b'{"FileVersion":3,"Version":1}')
 put(p,'Godot/Meadow.exe',exe);put(p,'Godot/Meadow.pck',pck(2));put(p,'Godot/other.pck',pck(2))
 model_groups(p/'Weights')
 for k in ['Good','Escape','Hash','NoIndex','Repeat','Partial','NoSelf']:
  r=p/'Wheel'/k/'Lib/site-packages';code=b'def work():\n    return 42\n'
  src=put(r,'demo/main.py',code);stamp=int(src.stat().st_mtime)
  put(r,'demo/__pycache__/main.cpython-312.pyc',b'\xcb\r\r\n'+U(0,stamp,len(code))+b'\xe3'+bytes(56))
  a={'demo/main.py':code}
  if k=='Escape':a['../out.py']=code
  if k=='Hash':a['demo/main.py']=code.replace(b'42',b'65')
  if k!='Partial':
   a.update({'demo-1.dist-info/METADATA':b'Metadata-Version: 2.2\nName: demo\nVersion: 1\n\n','demo-1.dist-info/WHEEL':b'Wheel-Version: 1.0\nTag: py3-none-any\n'})
  if k!='NoIndex':
   wheel(r,'demo',a)
   if k in ('Repeat','NoSelf'):
    idx=r/'demo-1.dist-info/RECORD'
    lines=idx.read_bytes().splitlines(keepends=True)
    idx.write_bytes(b''.join(lines+lines[0:1] if k=='Repeat'else lines[:-1]))
  else:put(r,'demo-1.dist-info/RECORD',b'bad')
 for field in ('Good','Stale','Foreign','Mismatch','Incomplete'):
  root=p/'Library'/field;folder=root/'steamapps'
  put(root,'Steam.exe',(bin/'scope_steam.exe').read_bytes());put(root,'steamclient.dll',dll)
  app='Sample';disk=str(root.absolute())if field!='Foreign'else str(p/'different')
  num='4000123456';status='1' if field=='Stale'else '4'
  manifest='"AppState" { "appid" "'+num+'" "StateFlags" "'+status+'" "name" "Sample client" "installdir" "'+app+'" }'
  record='"libraryfolders" { "0" { "path" "'+disk.replace(chr(92),chr(92)*2)+'" "apps" { "'+num+'" "9000" } } }'
  if field!='Incomplete':put(folder,'libraryfolders.vdf',record.encode())
  put(folder,'appmanifest_'+(num if field!='Mismatch' else '12345')+'.acf',manifest.encode())
  put(folder,'common/Sample/user_picture.png',png());put(folder,'common/Sample/Backup/content.png',png())
 for role in ('word','excel'):
  put(p,'Suite/Office16/'+('WINWORD'if role=='word'else'EXCEL')+'.EXE',(bin/('scope_'+role+'.exe')).read_bytes())
 for name in ('XLSTART','Library','STARTUP'):put(p,'Suite/Office16/'+name+'/notes.txt',b'Sample')
 r=p/'Managed';image=module(work,'Demo')
 put(r,'Demo.dll',image)
 put(r,'Demo.runtimeconfig.json',b'{"runtimeOptions":{"tfm":"net9.0","framework":{"name":"Microsoft.NETCore.App","version":"9.0.0"}}}')
 active='.NETCoreApp,Version=v9.0/win-x64';name='Example/9.0.2'
 put(r,'Demo.deps.json',json.dumps({'runtimeTarget':{'name':active},'targets':{active:{name:{'runtime':{'Demo.dll':dict(fileVersion='9.7.5.31',assemblyVersion='9.0.0.0')}}}},'libraries':{name:{'type':'package','path':name.lower()}}}).encode())
 # Remaining independent providers. No proprietary binaries, installer records or user caches.
 import io,zipfile
 def pack(o):return json.dumps(o).encode()
 def zipped():
  f=io.BytesIO()
  with zipfile.ZipFile(f,'w')as z:z.writestr('META-INF/MANIFEST.MF','Manifest-Version: 1.0\r\n')
  return f.getvalue()
 for case in ('Fake','MissingWord','WrongLevel'):
  r=p/'Suite'/case/('Office16' if case!='WrongLevel' else 'Tools')
  put(r,'EXCEL.EXE',exe if case=='Fake' else (bin/'scope_excel.exe').read_bytes())
  if case!='MissingWord':put(r,'WINWORD.EXE',exe if case=='Fake'else (bin/'scope_word.exe').read_bytes())
  put(r,'XLSTART/note.pdf',b'%PDF-inert')
 for name in ('source','source2'):
  bins(p/'Valve'/name/APP,exe,dll,name)
 put(p,'Valve/source/Meadow/Demo/Nested/gameinfo.txt',b'not a manifest')
 for name in ('models--Light','datasets--Plain','spaces--Ex','models--','models--Isolated','projects--Other'):
  r=p/'Hub'/name
  put(r,'blobs/image.png',png())
  if name!='models--Isolated':put(r,'refs/main',b'f'*40)
  put(r,'snapshots/'+('e'*40)+'/part.txt',b'sample')
  put(r,'snapshots/wrongId/part.txt',b'note')
  put(r,'blobs/Backup/part.txt',b'note')
 for name in ('Good','Bad','Conflict','Different'):
  r=p/'UG'/name
  put(r,'Assets/Media/item.png',png())
  put(r,'ProjectSettings/ProjectVersion.txt',b'm_EditorVersion: 2021.3.3f1\n')
  put(r,'ProjectSettings/ProjectSettings.asset',b'%YAML 1.1\n')
  body=pack({'dependencies':{'com.unity.timeline':'1.6.4'}})
  if name=='Bad':body=b'{"dependencies":{"com.unity.timeline":{}}}'
  if name=='Conflict':body=b'{"dependencies":{"com.unity.timeline":"1"},"Dependencies":{}}'
  if name=='Different':body=pack({'dependencies':{'other': '1.2'}})
  put(r,'Packages/manifest.json',body)
  put(r,'Packages/other.png',png())
  put(r,'Assets/Deep/package.json',b'{"name":"nested"}')
  put(r,'Assets/Deep/note.txt',b'user data')
 for name in ('Live','BadManifest','Decoy','Stale','Missing','Conflict','Changed','HiddenDuplicate','DoubleProject'):
  r=p/'JS'/name
  active={'name':'demo','version':'1.2.0','dependencies':{'thing':'1.0.0'}}
  dep={'name':'thing','version':'1.0.0'}
  lock={'name':'demo','version':'1.2.0','lockfileVersion':3,'packages':{'':active,'node_modules/thing':dep}}
  hidden={'name':'demo','version':'1.2.0','lockfileVersion':3,'packages':{'node_modules/thing':dep}}
  put(r,'package.json',b'{ "name":1 }' if name=='BadManifest' else pack(active))
  if name=='Stale':lock['version']='2.0.0'
  if name=='Changed':hidden['packages']['node_modules/unrelated']={'version':'1.0.1'}
  if name=='DoubleProject':
   put(r,'project.godot',b'config_version=5\n')
   put(r,'.godot/editor/note.txt',b'inert')
   put(r,'.godot/global_script_class_cache.cfg',b'list=[]')
   put(r,'.godot/imported/example.res',b'abc')
  put(r,'package-lock.json',pack(lock)if name!='Conflict'else pack(lock)[:-1]+b',"lockfileVersion":3}')
  put(r,'node_modules/.package-lock.json',pack(hidden)if name!='HiddenDuplicate'else pack(hidden)[:-1]+b',"name":"demo"}')
  if name!='Missing':put(r,'node_modules/thing/package.json',pack(dep if name!='Decoy'else {'name':'foreign','version':'1.0.0'}))
  put(r,'node_modules/notice.txt',b'example')
 for name in ('Good','NoPeer','Broken','Two'):
  r=p/'Gradle'/name
  put(r,'settings.gradle.kts',b'// fixture')
  put(r,'build.gradle.kts',b'// example')
  if name=='Two':put(r,'settings.gradle',b'// sample')
  if name!='NoPeer':put(r,'gradlew.bat',b'@rem metadata fixture\r\n')
  put(r,'.gradle/record.txt',b'note')
  put(r,'gradle/wrapper/gradle-wrapper.jar',zipped()if name!='Broken'else b'no')
  put(r,'gradle/wrapper/gradle-wrapper.properties',b'distributionBase=GRADLE_USER_HOME')
 for name in ('Good','Empty'):
  r=p/'GodotProject'/name
  if name=='Good':
   put(r,'.godot/global_script_class_cache.cfg',b'list=[]')
   put(r,'.godot/editor/item.cfg',b'sample')
  put(r,'project.godot',b'config_version=5\n')
  put(r,'.godot/imported/a.res',b'sample')
 import struct
 u16=lambda i:struct.pack('<H',i)
 pak=U(5,1)+u16(2)+u16(1)+u16(1)+U(34)+u16(3)+U(35)+u16(0)+U(37)+u16(7)+u16(0)+bytes(3)
 ih=u16(24)+b'\xda\x27'+u16(20)+b'\0'*4+b'\2\0CmnD'+U(1,0)
 icu=ih+U(1,12,16)+b'abc\0'+ih
 for name in ('Good','Moved','Wrong','NoIdentity','BadExtension','NoUser','BadResource'):
  r=p/'CodePortable'/name
  put(r,'Code.exe',exe if name=='NoIdentity'else(bin/'scope_code.exe').read_bytes())
  put(r,'bin/code.cmd',b'@rem sample')
  put(r,'ffmpeg.dll',dll);put(r,'resources.pak',pak if name!='BadResource'else b'abc');put(r,'icudtl.dat',icu)
  put(r,'resources/app/product.json',b'{}');put(r,'resources/app/package.json',b'{}')
  ext='data/extensions/mock.tool-1.0.0/'
  put(r,ext+'package.json',pack(dict(publisher='other'if name=='Wrong'else'mock',name='tool',version='1.0.0',engines={'vscode':'*'if name=='BadExtension' else '^1.74.0'})))
  put(r,'data/extensions/example.txt',b'neutral')
  if name!='NoUser':put(r,'data/user-data/User/example.png',png())
 for name in ('Good','Uncertain','Wrong'):
  r=p/'Effects'/name/'Support Files'
  put(r,'AfterFX.exe',exe if name=='Wrong'else (bin/'scope_ae.exe').read_bytes())
  if name!='Uncertain':put(r,'Plug-ins/sample.dll',dll)
  put(r,'Scripts/Sample.jsx',b'// sample')
  put(r,'Scripts/ScriptUI Panels/note.txt',b'note')
  put(r,'Scripts/Documents/photo.png',png())

def labels(obj,items,mode,counts=None):
 index=items['Weights/Set/model.safetensors.index.json']
 assert index['format']=='JSON' and all(index['layers'][k]['trust']==3 for k in (0,1,3,4)),(index['format'],index['layers'])
 assert index['product_evidence']['trust']!=3
 assert obj['layout_loaded']and not obj['layout_error']and obj['inventory_only']
 advanced=mode!='basic'
 assert bool(obj['layout_ties'])==advanced
 assert obj['layout_bytes']<8192 and (not obj['layout_documents'])==(not advanced)
 targets={
 'Build/Meadow/Meadow.exe':'unity.entry','Build/Meadow/UnityPlayer.dll':'unity.engine',
 'Build/Meadow/Meadow_Data/StreamingAssets/screen.png':'unity.streaming',
 'Build/Meadow/Meadow_Data/globalgamemanagers':'unity.content',
 'EngineBuild/Meadow/Engine/Config/test.ini':'ue.engine.config',
 'EngineBuild/Meadow/Engine/Binaries/Win64/plugin.dll':'ue.engine.binaries',
 'EngineBuild/Meadow/Engine/Content/Docs/test.png':'ue.engine.content',
 'EngineBuild/Meadow/Engine/Source/Unit/sample.c':'ue.engine.source',
 'EngineBuild/Meadow/Scene/Config/input.ini':'ue.config',
 'EngineBuild/Meadow/Scene/Binaries/Win64/Meadow.exe':'ue.binaries',
 'EngineBuild/Meadow/Scene/Content/Paks/a.utoc':'ue.content',
 'EngineBuild/Meadow/Scene/Saved/Logs/no.log':'ue.log',
 'EngineBuild/Meadow/Scene/Intermediate/step.obj':'ue.intermediate',
 'EngineBuild/Meadow/Scene/Source/Sample/module.txt':'ue.project.source',
 'Library/Good/steamapps/appmanifest_4000123456.acf':'steam.manifest',
 'Library/Good/steamapps/common/Sample/user_picture.png':'steam.scope',
 'Managed/Demo.runtimeconfig.json':'dotnet.runtime',
 'Godot/Meadow.pck':'godot.pack',
 'Suite/Office16/Library/notes.txt':'excel.library',
 'Suite/Office16/XLSTART/notes.txt':'excel.start',
 'Suite/Office16/STARTUP/notes.txt':'office.start',
 'Weights/Set/model.safetensors.index.json':'hf.index',
 'Weights/Set/model-00001-of-00002.safetensors':'hf.weights',
 'Vendor/Moved/工具实例/vmware.exe':'vmware.entry',
 'Vendor/Portable/Single/python313.dll':'python.library',
 'Vendor/Portable/Single/python.exe':'python.console',
 'Vendor/Portable/Single/pythonw.exe':'python.window',
 'Vendor/Env/Primary/pyvenv.cfg':'venv.config',
 'Vendor/Env/Primary/Scripts/python.exe':'venv.interpreter',
 'Vendor/Env/Primary/Scripts/tool.exe':'venv.scripts',
 'Vendor/Env/Primary/Lib/site-packages/weak.json':'venv.packages',
 'Wheel/Good/Lib/site-packages/demo-1.dist-info/METADATA':'python.metadata',
 'Wheel/Good/Lib/site-packages/demo/__pycache__/main.cpython-312.pyc':'python.bytecode',
 }
 more={
 'Wheel/Good/Lib/site-packages/demo-1.dist-info/RECORD':'python.record',
 'Managed/Demo.deps.json':'dotnet.deps',
 'EngineBuild/Meadow/Engine/Plugins/Sample/Sample.uplugin':'ue.plugin.record',
 'EngineBuild/Meadow/Engine/Plugins/Sample/Binaries/Win64/module.dll':'ue.plugin.modules',
 'EngineBuild/Meadow/Engine/Plugins/Sample/Content/Example.png':'ue.plugin.content',
 'EngineBuild/Meadow/Engine/Plugins/Sample/Source/notes.txt':'ue.plugin.source',
 'Effects/Good/Support Files/Scripts/Sample.jsx':'aftereffects.scripts',
 'Effects/Good/Support Files/Scripts/ScriptUI Panels/note.txt':'aftereffects.panels',
 'Gradle/Good/.gradle/record.txt':'gradle.local',
 'Gradle/Good/gradle/wrapper/gradle-wrapper.jar':'gradle.wrapper',
 'GodotProject/Good/.godot/imported/a.res':'godot.import',
 'Hub/datasets--Plain/blobs/image.png':'hf.dataset',
 'Hub/models--Light/blobs/image.png':'hf.blobs',
 'Hub/models--Light/refs/main':'hf.refs',
 'Hub/models--Light/snapshots/'+'e'*40+'/part.txt':'hf.revision',
 'Hub/spaces--Ex/refs/main':'hf.space',
 'JS/Live/node_modules/.package-lock.json':'node.hidden',
 'JS/Live/node_modules/notice.txt':'node.dependencies',
 'JS/Live/package-lock.json':'node.lock',
 'UG/Good/Assets/Media/item.png':'unity.project.assets',
 'UG/Good/Packages/manifest.json':'unity.project.manifest',
 'UG/Good/Packages/other.png':'unity.project.packages',
 'UG/Good/ProjectSettings/ProjectVersion.txt':'unity.project.settings',
 'Valve/source/Meadow/Demo/gameinfo.txt':'source.info',
 'CodePortable/Moved/data/extensions/example.txt':'vscode.portable.extensions',
 'CodePortable/Good/data/user-data/User/example.png':'vscode.portable.profile',
 }
 if advanced:targets.update(more)
 for key,rule in targets.items():assert items[key]['layout_id']==rule,(mode,rule,items[key]['layout_id'])
 excluded=['Build/Meadow/Fake_Data/','Build/Meadow/Meadow_Data/StreamingAssets/Projects/',
  'Build/Meadow/Meadow_Data/StreamingAssets/Sub/','Build/Meadow/Sample.exe','Loose/',
  'EngineBuild/Meadow/Engine/Binaries/ThirdParty/', 'EngineBuild/Meadow/Scene/Content/Projects/',
  'Godot/other.pck','Library/Good/steamapps/common/Sample/Backup/','Library/Foreign/',
  'Library/Mismatch/','Library/Stale/','Library/Incomplete/','Weights/Set/model-00008',
  'Vendor/Portable/Single/python312.dll','Vendor/Portable/改名后/python313.dll',
  'Wheel/Escape/Lib/site-packages/demo-1.dist-info/RECORD','Wheel/Hash/Lib/site-packages/demo-1.dist-info/RECORD',
  'CodePortable/NoIdentity/','CodePortable/NoUser/','CodePortable/BadExtension/data/extensions/',
  'CodePortable/Wrong/data/extensions/','CodePortable/BadResource/','Effects/Wrong/','Effects/Uncertain/',
  'Effects/Good/Support Files/Scripts/Documents/','GodotProject/Empty/','Gradle/Broken/','Gradle/NoPeer/','Gradle/Two/',
  'Hub/models--/','Hub/models--Isolated/','Hub/projects--Other/','Hub/models--Light/snapshots/wrongId/',
  'JS/Conflict/','JS/DoubleProject/','JS/Missing/','JS/Stale/','JS/BadManifest/','JS/Decoy/',
  'JS/HiddenDuplicate/node_modules/.package-lock.json','JS/Changed/node_modules/.package-lock.json',
  'UG/Bad/','UG/Conflict/','UG/Different/','UG/Good/Assets/Deep/','Valve/source2/','Valve/source/Meadow/Demo/Nested/',
  'Suite/MissingWord/','Suite/Fake/','Suite/WrongLevel/']
 for f in excluded:assert any(i.startswith(f)for i in items),('missing negative fixture',f)
 events=collections.Counter()
 for key,r in items.items():
  v=r['layout_id'];loc=r['layout_location_only']
  if key.startswith(tuple(excluded))or'/blobs/Backup/'in key:assert not v,(mode,key,v)
  if key.startswith('Wheel/')and key.endswith('/RECORD')and not(advanced and '/Good/'in key):assert not v
  if key.startswith('Weights/')and '/Set/'not in key:
   assert not v and not r['peer'] and r['layers'][4]['trust']!=3,(mode,key)
  if key.startswith(('Suite/Fake/','CodePortable/NoIdentity/','Suite/WrongLevel/')):assert r['layers'][2]['trust']!=3
  assert bool(v)==bool(r['layout_candidate'])==bool(r['layout_hint'])==bool(r['layout_evidence'])
  if v:
   assert not any(x['conflict']for x in r['layers']+[r['product_evidence'],r['module_evidence']])
   events['positions'if loc else'files']+=1
   if key.endswith(('notes.txt','user_picture.png','user.png')):assert loc and r['product_evidence']['trust']!=3
 assert events=={'files':obj['layout_files'],'positions':obj['layout_locations']}
 if counts is not None:
  negatives=[k for k in items if k.startswith(tuple(excluded))or'/blobs/Backup/'in k]
  assert not set(negatives).intersection(targets)
  counts.update(expected_targets=len(targets),expected_matched=sum(items[k]['layout_id']==v for k,v in targets.items()),
                negative_prefixes=len(excluded),negative_paths=len(negatives),negative_bytes=sum(items[k]['size'] for k in negatives),
                negative_hints=sum(bool(items[k]['layout_id'])for k in negatives),rules_requested=len(set(targets.values())))
 return len(set(targets.values())),len(excluded)

def check_tuple(row):
 fields=['layers','product_evidence','module_evidence','format','description','purpose','scope_title','file_product','product_name','proposal']
 return [row[k]for k in fields]
def compare(a,b):
 assert a.keys()==b.keys()
 different=[k for k in a if check_tuple(a[k])!=check_tuple(b[k])]
 assert not different,('classification changed by layout asset',len(different),different[:3])
def fallback(cli,p,work,baseline):
 # A separate, minimal launch tree. No replacement of files next to the real program.
 dir=work/'Side desk 新目录';dir.mkdir()
 blob=dir/'packs/knowledge';blob.mkdir(parents=True)
 copy=dir/'DSVM-CLI.exe';shutil.copyfile(cli,copy)
 for name in ['public.sqlite','semantics.sqlite']:shutil.copyfile(cli.parent/'packs/knowledge'/name,blob/name)
 full=(cli.parent/'packs/knowledge/layout.dkl').read_bytes()
 name=blob/'layout.dkl'
 cases={'missing':None,'truncated':full[:-1],'damaged':full[:45]+bytes([full[45]^1])+full[46:],
  'too_long':full+b'X','unknown':b'N/A'+full[3:],'recovered':full}
 logs={}
 for tag,b in cases.items():
  if b is not None:name.write_bytes(b)
  obj=execute(copy,p,'smart','--inventory-only','--no-so','--no-lrm','--paths')
  assert obj['dkb']and obj['public_loaded']and (obj['layout_loaded']==(tag=='recovered'))
  assert bool(obj['layout_error'])!=(tag=='recovered')
  tested=rows(obj,p);compare(tested,baseline)
  assert all((x['layout_candidate'] if tag=='recovered'else 0)==tested[k]['layout_candidate'] for k,x in baseline.items())
  logs[tag]=[obj['layout_loaded'],obj['layout_error'],obj['layout_files'],obj['layout_locations']]
 return logs
def main():
 cli=Path(sys.argv[1]);base=Path(sys.argv[2]);base.mkdir(exist_ok=True,parents=True)
 with tempfile.TemporaryDirectory(dir=base,prefix='LayoutKit-')as temp:
  work=Path(temp);p=work/'Scope';prepare(p,cli.parent,work)
  before=snapshot(p)
  common=('--inventory-only','--no-lrm')
  for mode in ('basic','smart','deep'):
   obj=execute(cli,p,mode,*common,'--paths')
   items=rows(obj,p)
   coverage=labels(obj,items,mode)
   print(mode,obj['files'],coverage,obj['layout_files'],obj['layout_locations'])
  raw=execute(cli,p,'smart',*common,'--no-so','--paths');baseline=rows(raw,p)
  logs=fallback(cli,p,work,baseline)
  anonymous=execute(cli,p,'smart',*common,'--rows')
  for x in anonymous['rows']:
   assert not set(x).intersection(('layout_id','layout_hint','layout_evidence','path','file_product','scope_title'))
   assert not x['layout_candidate']and not x['layout_location_only']
  for arg in ('--no-public','--legacy-layers','--metadata-only'):
   x=execute(cli,p,'smart',*common,arg)
   assert not any(x[k]for k in ('layout_loaded','layout_files','layout_locations','layout_bytes'))
   if arg=='--metadata-only':assert not x['read_bytes']and not x['probes']
  assert snapshot(p)==before
  print('isolated modes OK',logs)
if __name__=='__main__':main()
