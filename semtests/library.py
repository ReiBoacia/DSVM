"""Controlled Python install, incomplete copies and sibling boundary tests."""
from pathlib import Path
import json,sys,struct,tempfile,ast
from contracts import execute,rows,snapshot,U
def make(root):
    y={}
    for label,valid in [('layout',True),('embedded',True),('partial-pairs',False),('clone',False),('missing-site',False),('no-pair',False)]:
        lib=root/label/'Python'/'Lib'
        def put(name,data,role=255,fmt=''):
            location=lib/name
            location.parent.mkdir(parents=True,exist_ok=True)
            location.write_bytes(data)
            y[location.relative_to(root).as_posix()]=(role,fmt,len(data))
            return location
        embedded=label in ('embedded','partial-pairs')
        for k in ('os','abc','site','codecs','queue','locale','timeit'):
            if k=='site' and label=='missing-site':continue
            pair=k in ('os','abc','site') and label!='no-pair'
            if embedded:pair=k in ('queue','locale') or (k=='timeit' and valid)
            good=pair and label!='clone'
            path=put(k+'.py',b'import sys\n\ndef entry():\n    return 5\n',
                5 if good or valid else 255,'Python source' if good or valid else '')
            if pair:
                s=path.stat()
                code=b'\xcb\r\r\n'+U(0,int(s.st_mtime)+(label=='clone'),s.st_size)+bytes([227])+bytes(64)
                put('__pycache__/'+k+'.cpython-312.pyc',code,6 if good else 255,'Python bytecode')
        if embedded:
            for package in ('email','collections','importlib'):
                put(package+'/__init__.py',b'')
        for where in ['encodings','json','json/extras','site-packages/stock','vendor/tools','bin','samples/opaque','extensions/foreign','separate','common']:
            allowed=valid and where in ['encodings','json','json/extras','site-packages/stock']
            if where not in ('bin','common'):
                put(where+'/__init__.py',b'from .codec import api\n',5 if allowed else 255,'Python source' if allowed else '')
            if where=='separate':continue
            put(where+'/codec.py',b'import errno\n\ndef api():\n    return 1\n',5 if allowed else 255,'Python source' if allowed else '')
            put(where+'/map.py',b'class Table:\n    pass\n',5 if allowed else 255,'Python source' if allowed else '')
            put(where+'/extra.py',b'from math import ceil\n__all__=["ceil"]\n',5 if allowed else 255,'Python source' if allowed else '')
            put(where+'/fault.py',b'import struct\n:invalid!\n')
            put(where+'/trace.py',b'import time\n'+b'#\n'*170+b'\x00')
            put(where+'/notes.ini',b'list')
        put('site-packages/other.py',b'import os\nimport zipfile\n')
        put('site-packages/unrelated.json',b'{}')
        put('site-packages/fake/__init__.py',b'from . import missing\n')
        put('site-packages/fake/a.py',b'import io\nload = io\n')
    return y
def main():
    with tempfile.TemporaryDirectory(dir=sys.argv[2],prefix='module-') as base:
        root=Path(base)/'tools';exe=Path(sys.argv[1]).resolve()
        target=make(root);before=snapshot(root)
        x=execute(exe,root,'smart','--paths');a=rows(x,root)
        def predicted(k):return (a[k]['role_id'],a[k]['format'])
        faults=[(k,v,predicted(k),a[k]['reason']) for k,v in target.items() if v[:2]!=predicted(k)]
        errors=[k for k,v in target.items() if a[k]['role_id'] not in (255,v[0])]
        assert not x['member']['files'] and snapshot(root)==before
        print(json.dumps(dict(n=len(a),known=sum(v[0]!=255 for v in target.values()),correct=x['purpose']['files']-len(errors),
            wrong=len(errors),wrong_bytes=sum(target[k][2] for k in errors),rejected=x['unresolved']['files'],mismatches=len(faults),
            false_members=x['member']['files'],probes=x['probes'],read=x['read_bytes'],preserved=True)))
        if '--baseline' not in sys.argv:assert not faults,faults[:10]
if __name__=='__main__':main()
