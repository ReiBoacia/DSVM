"""Managed fixtures are built, never loaded. Tests use only temp settings,
a separate dotnet-style manifest and explicit versioned membership evidence."""
from contracts import snapshot,execute,rows
from pathlib import Path
import json,sys,os,tempfile,subprocess
def module(work,title):
    f=work/(title+'.cs');target=f.with_suffix('.dll')
    code='[assembly:System.Reflection.AssemblyFileVersion("9.7.5.31")]\n[assembly:System.Reflection.AssemblyVersion("9.0.0.0")]\npublic sealed class Empty {}'
    f.write_text(code,encoding='ascii')
    compiler=Path(os.environ['WINDIR'])/'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
    subprocess.run([str(compiler),'/nologo','/target:library','/out:'+str(target),str(f)],cwd=work,
                   check=True,timeout=45,creationflags=subprocess.CREATE_NO_WINDOW)
    return target.read_bytes()
def fixture(root,mods):
    owners={};records={}
    for shared in [True,False]:
        for scenario in ['valid','unicode-sig','nested','bad-target','bad-tfm','unbound','bad-name','missing','other-version',
                         'dupe-file','dupe-publisher','wrong-library','no-config','assigned-elsewhere','relative','partial',
                         'outside','replace-image','dupe-key','type-error','non-lib','hardlink','empty-table']:
            home=root/('declared' if shared else 'local')/scenario/'9.0.2'
            home.mkdir(parents=True)
            base='Microsoft.NETCore.App' if shared else 'Garden'
            label='Microsoft.NETCore.App.Runtime.win-x64' if shared else 'Garden.Utilities'
            if scenario=='wrong-library' and shared:label='Microsoft.WindowsDesktop.App.Runtime.win-x64'
            pkg=label+'/9.0.2'
            active='.NETCoreApp,Version=v9.0/win-x64'
            entry=dict(fileVersion='9.7.5.31',assemblyVersion='9.0.0.0')
            runtime={'System.Private.CoreLib.dll':dict(entry),'System.Ledger.dll':dict(entry)}
            valid=scenario in ('valid','unicode-sig','nested','assigned-elsewhere','partial','hardlink','replace-image','other-version','relative','bad-name','dupe-file','non-lib')
            if not shared and scenario=='wrong-library':valid=True
            if scenario=='bad-name':runtime['System.Wrong.dll']=runtime.pop('System.Ledger.dll')
            if scenario=='other-version':runtime['System.Ledger.dll']['fileVersion']='9.7.5.35'
            if scenario=='relative':runtime['../System.Ledger.dll']=runtime.pop('System.Ledger.dll')
            if scenario=='partial':runtime['System.Ledger.dll'].pop('fileVersion')
            if scenario=='empty-table':runtime={}
            if scenario=='non-lib':runtime['System.Ledger.dll']['fileVersion']=7
            deps={'runtimeTarget':{'name':active},'targets':{active:{pkg:{'runtime':runtime}}},
                  'libraries':{pkg:{'type':'package','path':pkg.lower()}}}
            if scenario=='outside':deps['runtimeTarget']={'name':active+'-not-a-target'}
            if scenario=='bad-target':deps['runtimeTarget']={'name':active.replace('v9','v8')}
            if scenario=='wrong-library' and not shared:deps['libraries']['not/0']={'type':'project'}
            if scenario=='missing':deps['libraries']={}
            if scenario=='dupe-file':runtime['SYSTEM.LEDGER.DLL']=dict(entry);valid=False
            if scenario=='assigned-elsewhere':deps['targets']['elsewhere']={pkg:{'runtime':{'Another.dll':entry}}}
            if scenario=='nested':deps['notes']={'runtime':{'Another.dll':entry}}
            if scenario=='dupe-publisher':
                other='Second/9.0.0'
                deps['targets'][active][other]={'runtime':{'System.Ledger.dll':dict(entry)}}
                deps['libraries'][other]={'type':'package'}
                valid=False
            if scenario=='type-error':deps['libraries'][pkg]['type']='project'
            if scenario=='unbound':deps['libraries'][pkg]['path']='separate/4'
            tfm='net8.0' if scenario=='bad-tfm' else 'net9.0'
            conf=dict(runtimeOptions=dict(tfm=tfm,framework=dict(name='Microsoft.NETCore.App',version='9.0.0')))
            if scenario!='no-config':(home/(base+'.runtimeconfig.json')).write_text(json.dumps(conf),encoding='utf8')
            tokens=json.dumps(deps,separators=(',',':'))
            if scenario=='dupe-key':tokens=tokens[:-1]+',"libraries":{}}'
            prefix=b'\xef\xbb\xbf' if scenario=='unicode-sig' else b''
            tag=home/(base+'.deps.json');tag.write_bytes(prefix+tokens.encode())
            if not shared:
                (home/'Garden.dll').write_bytes(mods['Garden'])
            for name in ('System.Private.CoreLib','System.Ledger'):
                f=home/(name+'.dll')
                raw=mods['Garden'] if scenario=='replace-image' and name=='System.Ledger' else mods[name]
                f.write_bytes(raw)
                if scenario=='hardlink' and name=='System.Ledger':(home/'clone.bin').hardlink_to(f)
                good=valid and (name!='System.Ledger' or scenario not in ['bad-name','replace-image','other-version','relative','partial','hardlink','non-lib'])
                owners[f.relative_to(root).as_posix()]=label if good else ''
            records[tag.relative_to(root).as_posix()]=valid
    return owners,records
def main():
    exe=Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix='dotpack-',dir=sys.argv[2]) as d:
        root=Path(d).resolve()/'selected'
        mods={n:module(root.parent,n) for n in ['Garden','System.Ledger','System.Private.CoreLib']}
        owners,records=fixture(root,mods);before=snapshot(root)
        data=execute(exe,root,'smart','--paths');a=rows(data,root)
        fp=[k for k,v in a.items() if v['member_name'] and v['member_name']!=owners.get(k)]
        missed=[k for k,v in owners.items() if v and a[k]['member_name']!=v]
        manifests=[k for k,v in records.items() if (a[k]['format']=='.NET dependencies' and a[k]['role_id']==2)!=v]
        assert not fp and snapshot(root)==before,fp[:6]
        assert all(not a[k]['member_name'] or a[k]['role_id']==0 for k in owners)
        basic=execute(exe,root,'basic')
        assert not basic['member']['files'] and basic['read_bytes']>0 and not basic['so_calls'] and not basic['lrm_calls']
        assert basic['format']['files']>=len(owners)-2
        dormant=execute(exe,root,'basic','--metadata-only')
        assert not dormant['member']['files'] and not dormant['read_bytes'] and not dormant['probes']
        n=sum(bool(v) for v in owners.values())
        print(json.dumps(dict(files=len(before),tested_images=len(owners),known_owners=n,correct=n-len(missed),
          owner_errors=len(fp),missing=len(missed),checked_manifests=len(records),positive_manifests=sum(records.values()),
          manifest_differences=len(manifests),read=data['read_bytes'],unchanged=True)))
        if '--observe' not in sys.argv:assert not (missed or manifests),(missed[:8],manifests[:10])
if __name__=='__main__':main()
