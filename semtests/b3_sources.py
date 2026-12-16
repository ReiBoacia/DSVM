"""Source structure is local to each file, does not prove who owns it."""
from contracts import png,execute,rows,snapshot
from pathlib import Path
import sys,struct,tempfile,os
def jpeg(normal=True):
    def segment(tag,body):
        return bytes([255,tag])+struct.pack('>H',len(body)+2)+body
    return (b'\xff\xd8'+segment(219,b'\0'+bytes([1])*64)+
        segment(192,b'\x08\0\x01\0\x01\x01\x01\x11\x00')+
        (segment(196,b'\0\x01'+bytes(16)+b'\x10\x01'+bytes(16)) if normal else b'')+
        segment(218,b'\x01\x01\0\0\x3f\0')+b'\x3f\xff\xd9')
def checked(t,i):
    x=t['layers'][i];return x['trust']==3 and not x['conflict'] and x['value']
def main():
    cli=Path(sys.argv[1]);tmp=Path(sys.argv[2]);tmp.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='editing-',dir=tmp) as base:
        p=Path(base)
        py=b'import sys\n\ndef echo(x):\n    return x\n'
        js=b'const sum = function(a,b){ return a + b; }; module.exports = sum;\n'
        header=b'/* example */\n#ifndef SAFE_IO_H\n#define SAFE_IO_H\n#include <stdio.h>\n#endif\n'
        pos={'sdk/include/demo.h':header,
             'sdk/include/graphics/options.hpp':b'// a\n#pragma once\ntypedef unsigned int scalar_t;\n',
             'client/lib/run.cjs':js, 'client/lib/alpha.mjs':b'const square = x => x*x; module.exports.square = square;\n',
             'repo/src/codec/alpha.py':py,'repo/src/codec/words.pyi':b'from pathlib import Path\nimport json\n'}
        neg={'sdk/include/graphics/bad.hpp':b'#ifndef ONE\n#define TWO\n#include <memory>\n#endif\n',
             'sdk/include/comments.h':b'/*\n#pragma once\n#include <stdint.h>\n*/\n',
             'sdk/include/not.h':b'#pragma once\ntypedef void *Object;\0\0\n',
             'sdk/include/note.h':b'This example is for illustration\n#pragma once\ntypedef int Integer;\n',
             'sdk/include/empty.h':b'','client/lib/data.js':b'{"language":"js","sample":"function f(){return f();}"}',
             'client/lib/binary.js':png(),'client/lib/malformed.js':b'const arg = function(){return bad;\n',
             'repo/src/codec/empty.py':b'# see also other\n','repo/src/codec/disguised.py':png(),
             'repo/src/codec/invalid.py':b'import time\n:bad text\n',
             'repo/src/codec/private_key.py':py, 'copy/bin/recent.py':py, 'copy/bin/utility.py':py,
             'copy/bin/fake.h':header,'copy/bin/fake.hpp':header,'copy/bin/a.js':js,'copy/bin/b.js':js,
             'client/node_modules/no_pkg/isolated.js':js,'client/node_modules/no_pkg/other.js':js}
        other={'client/package.json':b'{"name":"editor","version":"1.0.0"}',
               'repo/pyproject.toml':b'[project]\nname = "sample"\n','repo/src/codec/__init__.py':b'',
               'pics/a.png':jpeg(),'pics/b.jpg':png(),'pics/truncated.png':jpeg(False),
               'pics/end.png':jpeg()[:-2]+bytes(2),'pics/wrong.exe':png(),
               'pics/wrong.jpg':png()[:41]+b'\0\0'+png()[43:], 'pics/a.jpg':jpeg()}
        for name,data in {**pos,**neg,**other}.items():
            f=p/name;f.parent.mkdir(exist_ok=True,parents=True);f.write_bytes(data)
        f=p/'sdk/include/first.h';f.write_bytes(header)
        os.link(f,p/'sdk/include/twin.h');neg.update({'sdk/include/first.h':b'','sdk/include/twin.h':b''})
        before=snapshot(p)
        for mode in [(),('--no-public','--no-so')]:
            sample=rows(execute(cli,p,'smart','--paths',*mode),p)
            for k in pos:
                t=sample[k]
                assert all(checked(t,j) for j in (0,1,3)),(k,t['layers'])
                assert not t['product_evidence']['value'] and not t['module_evidence']['value']
                if k.startswith(('sdk/','client/')):assert checked(t,4)
            for k in neg:
                t=sample[k];assert not checked(t,1) and not checked(t,3),(k,t['layers'])
            for k in ['pics/a.png','pics/b.jpg']:
                t=sample[k]
                assert checked(t,0) and checked(t,1) and t['layers'][3]['conflict'] and not checked(t,3),(k,t['layers'])
            for k in ['pics/truncated.png','pics/end.png','pics/wrong.exe','pics/wrong.jpg']:
                t=sample[k];assert not checked(t,1) and not checked(t,3),(k,t['layers'])
            assert checked(sample['pics/a.jpg'],3)
        before_rows=rows(execute(cli,p,'smart','--paths','--legacy-layers'),p)
        for k in pos:assert not checked(before_rows[k],3),k
        assert not checked(before_rows['pics/a.png'],1)
        assert snapshot(p)==before
        print('sources',len(pos),'controls',len(neg),'image conflicts 6, modes 3, preserved')
if __name__=='__main__':main()
