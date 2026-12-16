"""Only bounded prefixes of declared members reach the language check."""
from pathlib import Path
import sys,json,ast,tempfile,base64,hashlib
from contracts import snapshot,rows,execute
def main():
    exe=Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(dir=sys.argv[2],prefix='lexcheck') as d:
        base=Path(d);root=base/'site-packages';pkg=root/'cobalt'
        info=root/'cobalt-0.7.dist-info';info.mkdir(parents=True);pkg.mkdir()
        content={
          '__init__':b'from . import main\n',
          'main':b'def main(x):\n    return x != "$?!" # stray ] \x60\n',
          'alias':b'import logging as log\nfrom .. import left, right\n',
          'plus':b'from decimal import Decimal\n-Decimal("0.5")\n',
          'syntax':b'import os\nif name not in values:\n    raise KeyError(name)\n',
          'lambda_expr':b'import functools\n-(lambda x: x)(7)\n',
          'continued':b'import io\nx = (2\n     % 3)\n',
          'ann':b'class State:\n    name: str = "entry"\n',
          'late':b'import math\n# test\nvalue = math.pi\n'+b'# extra\n'*66,
          'multiple':b'import time\r\n# comments\r\nnow = time.time()\r\n',
          'close':b'from mypkg import *\n# comment',
          'slash':b'import math\ns = 4 \\\n / 2\n',
          'literal':b'__name__ = "!"\n',
          'escaped':b'class User:\n    value="escaped \\" dollar $\\n"\n',
          'brackets':b'from os import (\n    path,\n)\n',
          'multi':b'"""syntax? \n! warnings $x"""\nimport os\n',
          'long':b'# SPDX\n'+b'# license notes\n'*43+b'import collections\n',
          'truncated':b'import os\nmessage = "'+b'p'*266+b'"\n',
          'continuation':b'def combine(a, b):\n    return a + \\\n        b\n'}
        for blob in content.values():assert ast.parse(blob).body
        invalid={
          'odd':b'import os\n $external: document\n','stray':b'import sys\nif a > 5!\n',
          'unclosed':b'import csv\nprint(33\n','balance':b'from os import path\nx=(s]\n',
          'quote':b'class C:\n    z="abc\n', 'marker':b'from io import TextIOWrapper\nx = \x60echo\x60\n',
          'invalid':b'from pathlib import Path\nprint(1)\\x\n','question':b'def f():\n    return unknown?\n',
          'tag':b'import gzip\n<feed>\n',
          'operator':b'import collections\n| unsupported text\n',
          'heading':b'import io\n  :toc:\n',
          'lines':b'"""title"""\n- record: label\n',
          'nobody':b'def requested():\n# no body\n',
          'broken_assign':b'from pathlib import Path\nrecord =\r\n',
          'pair':b'import hashlib\nplain notes elsewhere\n',
          'tail':b'import contextlib\n'+b'#' * 600+b'\n\x04',
          'trailing':b'from decimal import Decimal\n'+b'\t\r\n'*117+b'\x00',
          'control':b'import sys\n'+bytes(64)}
        for blob in invalid.values():
            try:ast.parse(blob)
            except (ValueError,SyntaxError):continue
            raise AssertionError("invalid control parsed")
        weak={'blank':b'import locale\n'+b'# comment\n'*42,'heading_only':b'"""Notes"""\n'+b'\r\n'*144}
        for blob in weak.values():assert ast.parse(blob).body
        records=[]
        for name,raw in {**content,**invalid,**weak}.items():
            p=pkg/(name+'.py');p.write_bytes(raw)
            dig=base64.urlsafe_b64encode(hashlib.sha256(raw).digest()).decode().rstrip('=')
            records.append(f'cobalt/{p.name},sha256={dig},{len(raw)}\n')
        (info/'METADATA').write_text('Metadata-Version: 2.3\nName: cobalt\nVersion: 0.7\n')
        (info/'WHEEL').write_text('Wheel-Version: 1.0\nRoot-Is-Purelib: true\nTag: py3-none-any\n')
        (info/'RECORD').write_text(''.join(records)+'cobalt-0.7.dist-info/RECORD,,\n')
        plain=base/'other'/'nonmember.py';plain.parent.mkdir();plain.write_bytes(content['main'])
        before=snapshot(base)
        data=execute(exe,base,'smart','--paths');a=rows(data,base)
        assert snapshot(base)==before
        verified=0;errors=0;errors_bytes=0;denied=0
        for name in [*content,*invalid,*weak]:
            row=a['site-packages/cobalt/'+name+'.py']
            assert row['member_name']=='cobalt'
            if name in invalid and row['role_id']!=255:errors+=1;errors_bytes+=row['size']
            if name in weak and row['role_id']==255:denied+=1
            if '--baseline' in sys.argv:
                verified+=int(name in content and row['role_id']==5)
                continue
            if name in weak:assert row['reason'] not in ('Supported','Conflicting evidence')
            assert (row['role_id']==5)==(name in content) and row['role_id'] in (5,255),name
            assert (row['format']=='Python source')==(name in content),name
            if name in content:verified+=1
        assert a['site-packages/cobalt-0.7.dist-info/RECORD']['member_name']=='cobalt'
        assert not a['other/nonmember.py']['format'] and not a['other/nonmember.py']['member']
        print(json.dumps(dict(correct=verified,known=len(content),invalid_rejected=len(invalid)-errors,wrong=errors,wrong_bytes=errors_bytes,insufficient_rejected=denied,log_read=data['read_bytes'],claims_preserved=data['member']['files'],unchanged=True)))
if __name__=='__main__':main()
