"""Declared layout and denial cases. No downloaded program or project is executed.
The only identity fixtures are independent local PE resources. Guard comparisons
by both semantic layer and mode: a location hint must never alter a file claim."""
from pathlib import Path
import json,os,sys,tempfile,zlib,collections,hashlib
from contracts import execute,rows,snapshot,png,U
from b3_roots import put
from b3_layout import check_tuple
from b3_vendor import known
C=collections.Counter

def inputs(p,b):
    named=lambda n:(b/n).read_bytes()
    app=named('Meadow.exe');dll=named('semantic_fixture.dll')
    targets={};denied=set();pictures=set()
    def mark(base,k,want='',*,pic=True,body=None):
        j=base/k;rel=j.relative_to(p).as_posix()
        assert rel not in targets and rel not in denied
        if body is not None:put(base,k,body)
        elif pic:put(base,k,png())
        if pic:pictures.add(rel)
        if want:targets[rel]=want
        else:denied.add(rel)
    # A package must not prove all of its siblings. Test isolated packages
    # and invalid metadata as well as multiple installed tool generations.
    for case in ('Good','Moved','NoTools','NoNotes','NoVersion','Duplicate','Double','EmbeddedZero','Long','Mismatch',
                 'MissingPeer','Weak','WrongKind','Single','BadCli','Unlisted','Incomplete','BadPath'):
        home=p/'Sdk'/case
        if case=='Moved':home=home/'子目录'/'tools moved'
        def addrecord(sub,desc,version):
            body=(f'Pkg.Desc={desc}\r\nPkg.Revision = {version}\r\n').encode()
            if case=='NoNotes':return
            if case=='NoVersion':body=body.split(b'Pkg.Revision')[0]
            if case=='Duplicate':body+=b'Pkg.Revision=3.0.0\n'
            if case=='Double':body+=b'pkg.desc=other\n'
            if case=='EmbeddedZero':body+=b'\x00'
            if case=='Long':body+=b'#'*70000
            if case=='BadPath':body+=b'Pkg.Path = ../suite\n'
            put(sub,'source.properties',body)
        platform=home/'platform-tools'
        addrecord(platform,'Android SDK Platform-Tools','36.0.1')
        if case!='NoTools':
            put(platform,'adb.exe',dll if case=='WrongKind'else app)
            if case!='Weak':put(platform,'fastboot.exe',app)
        valid=case in ('Good','Moved','Mismatch','MissingPeer','BadCli','Unlisted','Incomplete')
        mark(platform,'user.png','android.platform' if valid else '')
        if case=='Single':continue
        build=home/'build-tools/36.0.0'
        addrecord(build,'Android SDK Build-Tools','35.0.0'if case=='Mismatch'else'36.0.0')
        if case!='NoTools':
            put(build,'aapt2.exe',dll if case=='WrongKind'else app)
            if case not in ('Weak','MissingPeer'):put(build,'zipalign.exe',app)
        mark(build,'sample.png','android.build' if valid and case not in ('Mismatch','MissingPeer')else '')
        cli=home/'cmdline-tools/latest'
        addrecord(cli,'Android SDK Command-line Tools','17.0')
        if case not in ('NoTools','WrongKind'):
            put(cli,'bin/sdkmanager.bat',b'@rem inert check\r\n')
            if case!='Weak':put(cli,'bin/avdmanager.bat',b'@rem additional check\r\n')
            if case not in ('BadCli','Incomplete'):put(cli,'lib/sdkmanager-classpath.jar',jar())
            elif case=='BadCli':put(cli,'lib/sdkmanager-classpath.jar',b'PK-invalid')
        mark(cli,'bin/extra.png','android.cli'if valid and case not in ('BadCli','Incomplete')else'')
        # Random docs, incomplete generations, and backup branches must stay out.
        mark(home,'build-tools/broken/work.png')
        mark(home,'platform-tools/backup/new.png')
        mark(home,'cmdline-tools/old/bin/foreign.png')
        if case in ('Good','Unlisted'):
            alt=home/'build-tools/34.0.2'
            addrecord(alt,'Android SDK Build-Tools','34.0.2')
            put(alt,'aapt2.exe',app);put(alt,'zipalign.exe',app)
            mark(alt,'extra.png','android.build')
    for case in ('Good','Moved','Extra','NoVersion','Conflicting','Duplicate','Wrong','DocOnly','NoMain','NoPeer','BadText',
                 'NoProject','EmbeddedZero','Disabled','Remapped','Repeat','Comment','Empty','One','OtherApp'):
        top=p/'Models'/case
        if case=='Moved':top=top/'Archive_2'/'便携版'
        if case!='NoMain':put(top,'main.py',b'# synthetic launcher\n')
        if case!='NoPeer':put(top,'comfy/cli_args.py',b'# synthetic library\n')
        if case!='NoProject':
            manifest=b'[project]\nname = "ComfyUI"\nversion = "0.49.0"\n'
            if case=='Duplicate':manifest+=b'name = "Unrelated"\n'
            if case=='DocOnly':manifest=b'[other]\n'+manifest.split(b'\n',1)[1]
            if case=='OtherApp':manifest=manifest.replace(b'ComfyUI',b'Other')
            if case=='EmbeddedZero':manifest+=b'\0'
            put(top,'pyproject.toml',manifest)
        if case!='NoVersion':
            put(top,'comfyui_version.py',b'__version__ = "0.48.0"\n'if case=='Conflicting'else b'# Example release\n__version__="0.49.0"\n')
        mapping={'checkpoints':'comfy.checkpoints','loras':'comfy.lora','controlnet':'comfy.control','text_encoders':'comfy.text','vae':'comfy.vae'}
        built=[]
        for k,rid in mapping.items():
            if case=='One' and k!='vae':continue
            ref='other' if case in ('Wrong','Remapped') and (case=='Wrong'or k=='vae') else k
            line=f'folder_names_and_paths["{k}"] = ([os.path.join(models_dir,"{ref}")], supported_pt_extensions)\n'
            if case=='Comment':line='# '+line
            if case=='Disabled':line='    '+line
            built.append(line)
            allow=case in ('Good','Moved','Remapped','Repeat')and not(case in ('Remapped','Repeat')and k=='vae')
            mark(top,f'models/{k}/user.png',rid if allow else '')
        if case=='Repeat':built.append(built[-1])
        put(top,'folder_paths.py',b'bad\xff'if case=='BadText'else b''if case=='Empty'else ''.join(built).encode())
        mark(top,'models/checkpoints/backup/foreign.png')
        mark(top,'models/ControlNetX/sample.png')
        if case=='Extra':
            mark(top,'extra_model_paths.yaml','comfy.extra',pic=False,body=b'# opaque reference only, no values read\n')
            mark(top,'shared/checkpoints/picture.png')
    for case in ('Good','Relocated','NoCore','NoRuntime','Renamed','NoExe','NoPeer','Misleading','AsDll','FakeGame','Partial'):
        r=p/'Runtime'/case
        if case=='Relocated':r=r/'例子'/'New Title'
        if case!='NoCore':
            put(r,'renpy/bootstrap.py',b'# sample library\n')
            if case!='Partial':put(r,'renpy/__init__.py',b'# package marker\n')
        if case!='NoRuntime':
            put(r,'lib/py3-windows-x86_64/pythonw.exe',app)
            if case!='NoPeer':put(r,'lib/py3-windows-x86_64/python313.dll',dll)
        if case!='NoExe':put(r,'Demo.exe',dll if case=='AsDll'else app)
        if case!='FakeGame':put(r,'Other.py'if case=='Renamed'else 'Demo.py',b'# main module\n')
        root=r/('gamefiles'if case=='Misleading'else'game')
        good=case in ('Good','Relocated')
        mark(root,'picture.png','renpy.files'if good else '')
        mark(root,'images/guide.png','renpy.files'if good else '')
        mark(root,'Projects/vacation.png')
        payload=b'RPA-3.0 '+b'%016x'%48+b' 00000000\n'+bytes(14)+zlib.compress(b'harmless opaque index placeholder')
        assert payload[48]==120
        mark(root,'archive.rpa','renpy.archive' if good else '',pic=False,body=payload)
        for k,body in enumerate([b'bad',payload[:39],payload.replace(b'0030',b'0002'),payload.replace(b'0030',b'ffff'),
            payload[:24]+b'@'+payload[25:],payload[:-7][:48]+b'zzzzzzzz',payload.replace(b'00000000\n',b'0000000Q\n')]):
            mark(root,f'Invalid{k}.rpa',pic=False,body=body)
    for i,case in enumerate(('Good','Moved','NoGame','WrongProduct','NoTool','Mismatch','WrongTool','OnlyMod','NoDescription',
        'NoApp','NoRecord','Stale','Clash','Corrupt','OtherVersion','Nested','EmbeddedZero','MissingTitle','MovedManifest')):
        root=p/'Tools'/case
        if case=='Moved':root=root/'长目录'/'New Library'
        put(root,'Steam.exe',named('scope_steam.exe'));put(root,'steamclient.dll',dll)
        n=str(401340000+i);title='Sample'+str(i);place='Elsewhere' if case=='MovedManifest'else title
        display='Different game'if case=='Mismatch'else'Cyberpunk 2077'
        state='1' if case=='Stale'else'4'
        if case not in ('OnlyMod','NoApp'):
            put(root,'steamapps/appmanifest_'+n+'.acf',
                ('"AppState" { "appid" "'+n+'" "StateFlags" "'+state+'" "name" "'+display+'" "installdir" "'+place+'" }').encode())
        record='"libraryfolders" { "0" { "path" "'+str(root.absolute()).replace(chr(92),chr(92)*2)+'" "apps" { "'+n+'" "901" } } }'
        if case!='NoRecord':put(root,'steamapps/libraryfolders.vdf',record.encode())
        g=root/'steamapps/common'/title
        if case not in ('NoGame','OnlyMod'):
            put(g,'bin/x64/Cyberpunk2077.exe',app if case=='WrongProduct'else named('scope_red.exe'))
        if case not in ('NoTool','OnlyMod'):
            put(g,'tools/redmod/bin/redmod.exe',app if case=='WrongTool'else named('scope_redtool.exe'))
        tool=case in ('Good','Moved','NoDescription','Clash','Corrupt','OtherVersion','Nested','EmbeddedZero','MissingTitle')
        mark(g,'tools/redmod/banner.png','redmod.tools' if tool else '')
        m=g/'mods/UnverifiedTitle'
        desc=b'{"name":"Fixture Pack","version":"1.2.0","description":"sample"}'
        if case=='Clash':desc=desc[:-1]+b',"Name":"Conflict"}'
        if case=='Corrupt':desc=desc[:-1]
        if case=='OtherVersion':desc=desc.replace(b'"1.2.0"',b'null')
        if case=='MissingTitle':desc=desc.replace(b'Fixture Pack',b'   ')
        if case=='EmbeddedZero':desc+=b'\x00'
        if case!='NoDescription':put(m,'info.json',desc)
        if case=='Nested':put(m,'pyproject.toml',b'[project]\nname="demo"\n')
        ok=case in ('Good','Moved')
        for k,rid in (('','collection'),('archives/','archives'),('scripts/','scripts'),('customSounds/','audio'),('tweaks/','tweaks')):
            mark(m,k+'sample.png','redmod.'+rid if ok else '')
        mark(g,'mods/Elsewhere/archives/unrelated.png')
        mark(m,'archives/Backup/sample.png')
    return targets,denied,pictures

def jar():
    import io,zipfile
    stream=io.BytesIO()
    with zipfile.ZipFile(stream,'w')as z:z.writestr('META-INF/MANIFEST.MF','Manifest-Version: 1.0\n')
    return stream.getvalue()

def run(cli,b,work,strict=True,debug=False):
    assert os.environ.get('DSVM_INVENTORY_ONLY')=='1'
    with tempfile.TemporaryDirectory(prefix='public-providers-',dir=work)as tmp:
        root=Path(tmp)/'Project'
        positive,negative,images=inputs(root,b);snapshot0=snapshot(root)
        terms=set(positive.values())
        result={}
        for mode in ('smart','basic','deep'):
            doc=execute(cli,root,mode,'--paths','--inventory-only','--no-lrm','--no-so',timeout=180)
            assert doc['layout_loaded'] and not doc['limited'] and not doc['partial'] and doc['inventory_only']
            data=rows(doc,root)
            assert len(data)==len(snapshot0)and set(positive)|negative<=data.keys()
            hints={k:v['layout_id']for k,v in data.items()if v['layout_id']in terms}
            required=positive if mode!='basic' else {}
            errors=[k for k,v in required.items() if hints.get(k)!=v]
            false=[k for k in negative if k in hints]
            bad_pic=[k for k in images if data[k]['layers'][3]['value']!=3 or data[k]['layers'][3]['trust']!=3]
            direct=[k for k in images if data[k]['layout_id']in terms and not data[k]['layout_location_only']]
            undesired=[k for k in images if known(data[k].get('product_evidence')) or known(data[k].get('module_evidence'))]
            results=dict(files=len(data),bytes=sum(x['size']for x in data.values()),
                targets=len(required),negative=len(negative),hits=len(required)-len(errors),false=len(false),pictures=len(images),
                missing_picture=len(bad_pic),wrong_scope_level=len(direct),unsupported_product=len(undesired),matched=dict(C(hints.values())),
                required_by_rule=dict(C(required.values())),missed_by_rule=dict(C(required[k]for k in errors)),wrong_by_rule=dict(C(hints[k]for k in false)),
                by_family={})
            for family in ('Models','Sdk','Tools','Runtime'):
                a=[k for k in required if k.split('/')[0]==family]
                m=[k for k in negative if k.split('/')[0]==family]
                results['by_family'][family]=dict(n=len(a),nbytes=sum(data[k]['size']for k in a),
                    matched=sum(k not in errors for k in a),b=sum(data[k]['size']for k in a if k not in errors),
                    deny=len(m),deny_bytes=sum(data[k]['size']for k in m),errors=sum(k in false for k in m))
            if debug:
                for n,v in [('missing',errors),('false',false),('picture',bad_pic),('level',direct),('product',undesired)]:
                    print(mode,n,len(v),sorted(v)[:5])
            if strict:
                assert not(errors or false or bad_pic or direct or undesired)
                assert mode!='basic' or not hints
            result[mode]=results
            if mode=='smart':
                from shutil import copyfile
                shadow=Path(tmp)/'offline'
                blobs=shadow/'packs/knowledge';blobs.mkdir(parents=True)
                copyfile(cli,shadow/cli.name)
                for asset in ('semantics.sqlite','public.sqlite'):copyfile(cli.parent/'packs/knowledge'/asset,blobs/asset)
                other=execute(shadow/cli.name,root,mode,'--inventory-only','--no-so','--no-lrm','--paths',timeout=180)
                unchanged=rows(other,root)
                diff=[k for k in data if check_tuple(unchanged[k])!=check_tuple(data[k])]
                results['changed_primary_when_pack_absent']=len(diff)
                assert not other['layout_loaded'] and not any(t['layout_id'] for t in unchanged.values())
                if strict:assert not diff
            assert snapshot0==snapshot(root)
        return result
if __name__=='__main__':
    cli=Path(sys.argv[1]);d=Path(sys.argv[2]);d.mkdir(exist_ok=True,parents=True)
    r=run(cli,cli.parent,d)
    print('templates verified',r['smart']['hits'],r['smart']['negative'],r['smart']['pictures'])
