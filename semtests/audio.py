"""Same-name ZIP plus declared audio XML, corruption and scope isolation."""
import io,sys,tempfile,zipfile,json
from pathlib import Path
from contracts import execute,snapshot,rows
def payload():
    b=io.BytesIO()
    with zipfile.ZipFile(b,'w',compression=zipfile.ZIP_STORED) as z:
        z.writestr(zipfile.ZipInfo('clip.pcm'),bytes(132))
    return b.getvalue()
def build(root):
    xml=b'<?xml version="1.0" encoding="utf-8"?>\n<EngineSynthSettings>\n<Part mode="voice" />\n</EngineSynthSettings>\n'
    out={}
    for label in ['Media/Audio/EngineSynth','Audio/EngineSynth','Media/Effects/EngineSynth','Media/Audio/SoundBank','Media/Audio/EngineSynth/other','solo/Media/Audio/EngineSynth']:
        folder=root/label;folder.mkdir(parents=True,exist_ok=True)
        base=payload()
        good={'intro':xml,'other':b'\xef\xbb\xbf'+xml.replace(b'\n',b'\r\n'),'config':xml.replace(b'EngineSynthSettings',b'EngineSynth')}
        cases={**good,'decoy':xml.replace(b'EngineSynthSettings',b'CustomerRecord'),'short':xml[:-17],
            'broken':xml[:-4]+b'Z>\n','no-tag':xml.replace(b'<?xml',b'<?noo'),
            'dtd':xml.replace(b'?>',b'?><!DOCTYPE EngineSynthSettings>'),'noise':bytes(len(xml)),
            'nul':xml.replace(b'Part',b'\0art'),'missing':xml,'damaged':xml,'empty':xml}
        if label.startswith('solo/'):cases={'intro':xml}
        for name,data in cases.items():
            file=folder/(name+'.xml');file.write_bytes(data)
            out[file.relative_to(root).as_posix()]=(label.startswith('Media/Audio/EngineSynth') and len(label.split('/'))==3 and name in good)
            if name!='missing':
                file.with_suffix('.zip').write_bytes(base[:-10] if name=='damaged' else b'PK\5\6'+bytes(18) if name=='empty' else base)
    return out
def main():
    exe=Path(sys.argv[1]).resolve(strict=True)
    with tempfile.TemporaryDirectory(dir=sys.argv[2]) as work:
        root=Path(work)/'tagged'
        y=build(root);before=snapshot(root);d=execute(exe,root,'smart','--paths');a=rows(d,root)
        failed=[k for k,g in y.items() if (a[k]['format'],a[k]['role_id'])!=(('XML',4) if g else ('',255))]
        errors=[k for k,g in y.items() if not g and a[k]['role_id']!=255]
        assert before==snapshot(root) and not d['member']['files']
        print(json.dumps(dict(xml=len(y),known=sum(y.values()),correct=sum(1 for k,g in y.items() if g and a[k]['role_id']==4),
            wrong=len(errors),wrong_bytes=sum(a[k]['size'] for k in errors),mismatches=len(failed),read=d['read_bytes'],untouched=True)))
        if '--baseline' not in sys.argv:assert not failed,failed
if __name__=='__main__':main()
