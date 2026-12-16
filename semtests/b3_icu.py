"""Public header contract. No installed programs or language resources are read."""
from pathlib import Path
import sys,struct,tempfile
from contracts import U,execute,rows,png,snapshot
from b3_roots import put
from b3_vendor import known
def header(fmt):
 return struct.pack('<HBBHHBBBB4sII',24,218,39,20,0,0,0,2,0,fmt,1,0)
def data(n):
 first=4+8*n
 start=(first+n*8+7)//8*8
 chunk=header(b'ResB')+bytes(8)
 return (header(b'CmnD')+U(n)+b''.join(U(first+i*8,start+i*len(chunk))for i in range(n))+
   b''.join(('%07d'%i).encode()+b'\0'for i in range(n))+bytes(start-first-n*8)+chunk*n)
def controls(p,folder):
 old=data(3)
 direct=[data(1),old,data(17),data(513)]
 bad=[b'opaque'*17,old[:23],old[:-9],old[:35],png(),(folder/'Meadow.exe').read_bytes()]
 def change(i,value):return old[:i]+value+old[i+len(value):]
 for i in [2,3,8,9,10,12,15,16]:bad.append(change(i,b'\x03'))
 bad.extend([change(0,b'\x19\0'),change(4,b'\x15\0'),change(24,U(0)),change(24,U(131073)),
  change(28,U(12)),change(32,U(28)),change(36,U(28)),change(36,U(51)),change(40,U(56)),
  change(40,U(0xffffffff)),change(40,U(87)),change(44,U(55)),change(48,U(88)),change(48,U(128)),
  change(24+56+3,b'\x01'),change(24+120+2,b'\x00'),change(24+120,b'\xfe\xff')])
 for title,blobs in [('direct',direct),('invalid',bad)]:
  for i,x in enumerate(blobs):
   put(p,'%s/%03d/icuDtl.dat'%(title,i),x)
   put(p,'%s/%03d/other.dat'%(title,i),x)
   # In a trusted synthetic application, exercise the general pack recognizer too.
   base=p/'application'/title/('%03d'%i)
   put(base,'Node.exe',(folder/'scope_node.exe').read_bytes());put(base,'npm.cmd',b'@rem example')
   put(base,'node_modules/item',b'1')
   put(base,'icudtl.dat',x)
 return len(direct),len(bad)
def test(cli,folder,base,strict):
 with tempfile.TemporaryDirectory(dir=base,prefix='icu-')as tmp:
  root=Path(tmp);good,bad=controls(root,folder);frozen=snapshot(root)
  table={}
  for mode in ('basic','smart','deep'):
   obj=execute(cli,root,mode,'--no-lrm','--no-so','--paths');seen=rows(obj,root)
   result={'valid_shapes':good,'invalid_shapes':bad,'outside':0,'inside':0,'invalid_inside':0,'invalid_outside':0,'other_files':0,'wrong_scope':0,'wrong_product':0,'app_scope':0}
   for key,row in seen.items():
    isapp=key.startswith('application/')
    if key.endswith('other.dat'):
     result['other_files']+=bool(row['format']);continue
    if not key.casefold().endswith('icudtl.dat'):continue
    if isapp:result['app_scope']+=known(row['layers'][2])
    else:result['wrong_scope']+=known(row['layers'][2])
    result['wrong_product']+=known(row.get('product_evidence',{}))
    claimed=row['format']=='ICU CmnD'
    result[('invalid_'if 'invalid/'in key else '')+('inside'if isapp else 'outside')]+=claimed
    if strict and claimed:assert known(row['layers'][1])and known(row['layers'][3])
   table[mode]=result
   if strict:
    assert result['inside']==result['outside']==good,result
    assert result['app_scope']==good+bad,result
    assert not any(result[k]for k in ['invalid_inside','invalid_outside','wrong_product','wrong_scope','other_files']),result
  assert snapshot(root)==frozen
  return table
if __name__=='__main__':
 cli=Path(sys.argv[1]);base=Path(sys.argv[2]);base.mkdir(exist_ok=True,parents=True)
 print(test(cli,cli.parent,base,True))
