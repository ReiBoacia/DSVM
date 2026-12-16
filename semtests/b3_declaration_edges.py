"""Independent additional denials. Test malformed declaration contexts and isolated lookalikes."""
from pathlib import Path
import tempfile,collections,sys,os
from b3_portable_layout import inputs,put
from contracts import execute,snapshot,rows,png
def clone_small(src,to):
    for x in src.rglob('*'):
        if x.is_file():
            assert x.stat().st_nlink==1 and not x.stat().st_file_attributes&0x541400
            put(to,x.relative_to(src),x.read_bytes())
    return to
def materialize(home,b):
    base=home/'Source';top=home/'Mutation'
    inputs(base,b)
    x=base/'Models/Good'
    rules={}
    def change(lab,name,edit,target=None,source=x,rule='comfy.'):
        stage=clone_small(source,top/lab)
        f=stage/name
        val=edit(f.read_bytes())
        f.write_bytes(val)
        rules[lab]=(rule,target or 'models/vae/user.png')
    for tag,f in [('Py','folder_paths.py'),('Toml','pyproject.toml')]:
        # A multiline literal is documentation, never a declaration.
        change(tag+'Text',f,lambda b:b'about = """\n'+b+b'"""\n')
        change(tag+'Raw',f,lambda b:b"description = '''\n"+b+b"'''\n")
        change(tag+'BOM',f,lambda b:b'\xef\xbb\xbf\xef\xbb\xbf'+b)
    for name,fn in [('Indent',lambda b:b'    '+b.replace(b'\n',b'\n    ')),('Escaped',lambda b:b'ignored = \\\n'+b.replace(b'\n',b'\nignored = \\\n')),
           ('Override',lambda b:b+b'folder_names_and_paths.update({"vae": other})\n'),
           ('Deleted',lambda b:b+b'del folder_names_and_paths["vae"]\n'),
           ('Quoted',lambda b:b.replace(b"'vae'",b"'other'").replace(b'"vae"',b'"other"')),
           ('Clear',lambda b:b+b'folder_names_and_paths.clear()\n'),
           ('Mixed',lambda b:b+b'folder_names_and_paths["vae"] = other\r\n')]:
        change(name,'folder_paths.py',fn)
    for name,fn in [('QuotedKey',lambda b:b+b'"name"="foreign"\n'),('DupTable',lambda b:b+b'[ project ]\nname="foreign"\n'),
           ('LineBreak',lambda b:b+b'bad = "\\\n'),('FakeRev',lambda b:b+b"'version' = '1.0.0'\n")]:
        change(name,'pyproject.toml',fn)
    other=base/'Sdk/Good'
    for lab,extra in [('Alias',b'pkg.revision=2.1.4\n'),('Broken',b'Pkg.Revision 1.2.3\n'),('Quoted',b'"Pkg.Desc"=Conflicting type\n'),
                       ('Overlong',b'X=\x00\n'),('OtherPath',b'Pkg.Path=platform-tools\n')]:
        change('Build'+lab,'build-tools/36.0.0/source.properties',lambda b:b+extra,'build-tools/36.0.0/sample.png',other,'android.')
    return top,rules

def run(cli,b,work,strict=True):
    assert os.getenv('DSVM_INVENTORY_ONLY')=='1'
    with tempfile.TemporaryDirectory(dir=work,prefix='layout-boundary-') as d:
        top,rules=materialize(Path(d),b)
        before=snapshot(top)
        obj=execute(cli,top,'smart','--paths','--no-lrm','--no-so','--inventory-only')
        assert not obj['partial'] and obj['inventory_only'] and obj['layout_loaded'] and not obj['limited']
        docs=rows(obj,top);bad=[]
        for label,(rule,path)in rules.items():
            key=label+'/'+path
            assert docs[key]['layers'][3]['value']==3
            if docs[key]['layout_id'].startswith(rule):bad.append(label)
        assert before==snapshot(top)
        print('more public controls',len(rules),'unexpected',len(bad),bad)
        if strict:assert not bad
        return dict(n=len(rules),incorrect_hints=bad,paths=len(before),unchanged=True)
if __name__=='__main__':run(Path(sys.argv[1]),Path(sys.argv[1]).parent,Path(sys.argv[2]))
