"""Bounded GGUF structural controls. No model inference, external assets or deserialization."""
from contracts import U,Q,execute,rows,snapshot
from pathlib import Path
import sys,tempfile
def string(x):
    return Q(len(x))+x
def meta(k,i,x):
    return string(k)+U(i)+x
arch=meta(b'general.architecture',8,string(b'demo'))
layers=meta(b'demo.block_count',4,U(1))
width=meta(b'demo.embedding_length',4,U(8))
base=(arch,layers,width)
def descriptor(key=b'demo.weight',dims=(8,),typ=0,off=0):
    return string(key)+U(len(dims))+Q(*dims)+U(typ)+Q(off)
def sample(tensors=None,fields=base,raw=bytes(32),a=32,ver=3):
    if tensors is None:tensors=[descriptor()]
    body=b'GGUF'+U(ver)+Q(len(tensors),len(fields))+b''.join(fields)+b''.join(tensors)
    return body+bytes(-len(body)%a)+raw
def controls():
    demo=sample()
    align=meta(b'general.alignment',4,U(64))
    names=meta(b'demo.labels',9,U(8)+Q(8194)+string(b'a')*8194)
    single=descriptor(b'first',(1,))
    secondary=descriptor(b'second',(8,),off=32)
    good={
        'complete':demo,'version2':sample(ver=2),
        'adapter':sample(fields=(arch,meta(b'general.type',8,string(b'adapter')))),
        'reverse':sample([secondary,single],raw=bytes(64)),
        'ordered':sample([single,secondary],raw=bytes(64)),
        'padded':sample([single],raw=bytes(32)),'unpadded':sample([single],raw=bytes(4)),
        'dimensions':sample([descriptor(dims=(2,2,2,2),typ=1)]),
        'wide':sample([single],fields=base+(align,),raw=bytes(4),a=64),
        'strings':sample(fields=base+(names,)),
        'array':sample(fields=base+(meta(b'demo.numbers',9,U(4)+Q(31)+bytes(124)),)),
        'plain':sample(fields=base+(meta(b'demo.flag',7,b'\x00'),)),
        'late_arch':sample(fields=tuple(meta(('p%d'%i).encode(),4,U(i))for i in range(84))+base),
    }
    # Independent unpadded dimensions per block. The last storage byte
    # is required even if the GGUF alignment would allow extra padding.
    tests=[(0,1,4),(1,1,2),(2,32,18),(3,32,20),(6,32,22),(7,32,24),(8,32,34),(9,32,36),
           (10,256,84),(11,256,110),(12,256,144),(13,256,176),(14,256,210),(15,256,292),
           (16,256,66),(17,256,74),(18,256,98),(19,256,50),(20,32,18),(21,256,110),
           (22,256,82),(23,256,136),(24,1,1),(25,1,2),(26,1,4),(27,1,8),(28,1,8),
           (29,256,56),(30,1,2),(34,256,54),(35,256,66)]
    bad={'metadata_only':b'GGUF'+U(3)+Q(1,3)+b''.join(base)+bytes(48),
        'zero_payload':sample(raw=b''),'partial':demo[:-1],
        'extra_bytes':demo+bytes(7),'too_many':b'GGUF'+U(3)+Q(32769,3)+bytes(100),
        'duplicate_meta':sample(fields=base+(arch,)),
        'missing_arch':sample(fields=base[1:]),
        'version':sample(ver=7),'empty_table':sample([]),'empty_key':sample([descriptor(key=b'')]),
        'empty_axis':sample([descriptor(dims=(0,))]),'rank_zero':sample([descriptor(dims=())]),
        'large_axis':sample([descriptor(dims=(1<<63,16))]),
        'bad_type':sample([descriptor(typ=4)]),'unknown_type':sample([descriptor(typ=999)]),
        'future_type':sample([descriptor(typ=99)]),'off_grid':sample([descriptor(off=1)]),
        'stray':sample([descriptor(off=64)],raw=bytes(96)),
        'same_name':sample([single,descriptor(b'first',(8,),off=32)],raw=bytes(64)),
        'overlap':sample([single,descriptor(b'other')],raw=bytes(64)),
        'partial_block':sample([descriptor(dims=(17,),typ=12)],raw=bytes(144)),
        'nested_array':sample(fields=base+(meta(b'value',9,U(9)+Q(42)),)),
        'broken_array':sample(fields=base+(meta(b'keys',9,U(8)+Q(3)+string(b'a')+Q(1<<52)),)),
        'length':sample(fields=base+(meta(b'labels',9,U(10)+Q((1<<64)-1)),)),
        'unframed':sample(fields=base+(meta(b'labels',8,Q(2**64-1)),)),
        'alignment_zero':sample(fields=base+(meta(b'general.alignment',4,U(0)),)),
        'alignment_odd':sample(fields=base+(meta(b'general.alignment',4,U(31)),)),
        'block_zero':sample(fields=(arch,meta(b'demo.block_count',4,U(0)),width)),
        'unterminated':b'GGUF'+bytes(91)}
    for typ,unit,n in tests:
        label='type%02d'%typ
        good[label]=sample([descriptor(dims=(unit,2),typ=typ)],raw=bytes(n*2))
        bad['short_'+label]=good[label][:-1]
    return good,bad

def inspect(exe,p,mode='smart',*options):
    good,bad=controls()
    for k,v in (good|bad).items():
        with (p/(k+'.gguf')).open('xb')as w:w.write(v)
    proof=snapshot(p)
    args=('--no-lrm',)if mode=='deep'else ()
    batch=execute(exe,p,mode,'--paths',*args,*options)
    out=rows(batch,p)
    assert snapshot(p)==proof and batch['files']==len(good)+len(bad)and not batch['limited']and not batch['partial']
    positive=[];negative=[];bad_use=[];scope=0
    for name,r in out.items():
        a=Path(name).stem
        def known(i):
            layer=r['layers'][i]
            return layer['trust']==3 and not layer['conflict']
        scope+=int(known(2))
        matched=known(1)and 'GGUF' in (r['format']or '')
        if a in good:
            if not (matched and known(3)):positive.append(a)
        else:
            if matched:negative.append(a)
            if known(3)or known(4):bad_use.append(a)
    return dict(cases=len(out),controls=len(good),invalid=len(bad),missed=sorted(positive),format_leak=sorted(negative),
                use_leak=sorted(bad_use),locations=scope,probes=batch['probes'],read=batch['read_bytes'],unchanged=True)
def main():
    exe=Path(sys.argv[1]);tmp=Path(sys.argv[2]);tmp.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=tmp,prefix='b3-gguf-')as name:
        report=inspect(exe,Path(name))
        print(report,flush=True)
        assert not report['locations']and not report['missed']
        assert not report['format_leak']and not report['use_leak']
if __name__=='__main__':main()
