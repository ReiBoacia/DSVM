"""New bounded readers and controlled damaged indexes. All data generated here."""
from contracts import execute,png,rows,snapshot,U
from unity_stream import make
from pathlib import Path
import tempfile,sys,struct
def corpus(top,exe,module):
    def put(k,data):
        p=top/k;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(data)
    expected={};reject=set()
    def fixture(k,data,caption):
        expected[k]=caption;put(k,data)
    def bad(k,data):
        reject.add(k);put(k,data)
    game='Steam/steamapps/common/North/'
    put('Steam/steamapps/appmanifest_99100399.acf',b'"AppState"\n{\n"appid" "99100399"\n"installdir" "North"\n"name" "North"\n"StateFlags" "4"\n}\n')
    put(game+'North.exe',exe)
    put(game+'UnityPlayer.dll',module)
    # FSB5, no sound. The header must account for every byte.
    bank=(b'FSB5'+U(1,1,8,0,8,2)).ljust(60,b'\0')+U(0,32)+bytes(8)
    fixture('ok.fsb',bank,'FMOD FSB5')
    # RFC 8878 framing. These examples never require decompression.
    zh=b'\x28\xb5\x2f\xfd\x20\x04'
    raw=zh+b'\x21\0\0ABCD'
    rle=zh+b'\x23\0\0Z'
    fixture('plain.zst',raw,'Zstandard');fixture('joined.zstd',raw+rle,'Zstandard')
    fixture('zero.zst',zh[:-1]+bytes([0,1,0,0]),'Zstandard')
    bad('lost.zst',raw+rle[:-1]);bad('overflow.zst',zh+b'\xfb\xff\xffA\0\0\0')
    bad('count.zst',zh+b'\x19\0\0ABC');bad('ending.zst',raw+b'garbage')
    bad('empty.fsb',bank[:60]+bytes(16));bad('damaged.fsb',bank[:-1])
    fixture(game+'bank.bytes',bank,'FMOD FSB5')
    bad('elsewhere.bytes',bank)
    # MO descriptor pairs, integer order, out of range, and truncated table.
    for le in ('<','>'):
        name='lang'+('1' if le=='<' else '2')
        mo=struct.pack(le+'11I',0x950412de,0,1,28,36,0,0,1,44,1,46)+b'X\0Y\0'
        fixture(name+'.mo',mo,'GNU MO')
        bad(name+'-limit.mo',mo[:-1]);bad(name+'-overlap.mo',mo[:16]+mo[12:16]+mo[20:])
    # Simple V5 Chromium pack with two IDs and one alias. Deliberate
    # mismatches at every table boundary must not turn into an Unreal pak.
    u16=lambda i:struct.pack('<H',i)
    pak=U(5,1)+u16(2)+u16(1)+u16(1)+U(34)+u16(3)+U(35)+u16(0)+U(37)+u16(7)+u16(0)+bytes(3)
    fixture('strings.pak',pak,'Chromium DataPack')
    for i in [0,4,8,10,14,18,20,24,26,32]:
        bad('invalid-%d.pak'%i,pak[:i]+(b'\1' if i==18 else b'\xff')+pak[i+1:])
    bad('truncated.pak',pak[:-1])
    # ICU Common Data with one embedded data subheader.
    ih=u16(24)+b'\xda\x27'+u16(20)+b'\0'*4+b'\2\0CmnD'+U(1,0)
    icu=ih+U(1,12,16)+b'abc\0'+ih
    fixture(game+'icudtl.dat',icu,'ICU CmnD')
    bad(game+'corrupt.dat',icu[:32]+U(0xffffffff)+icu[36:])
    # KAPI active index pairs. Deliberately do not populate cached bytes.
    def table(tag):
        t=bytearray(98304)
        struct.pack_into('<4sHHQQQ',t,0,b'KAPI',3,23,0,1,len(t))
        count=16
        struct.pack_into('<QQQ',t,1952,count,32768,count*20)
        for j in range(count):
            key=j+1;length=3600;offset=4096*j
            if j==7:
                if tag=='order':key=3
                if tag=='offset':offset+=128
                if tag=='overlap':offset=4096
                if tag=='short':length=0
                if tag=='overrun':offset=100*4096
            struct.pack_into('<QIII',t,32768+j*20,key,length<<1,offset>>7,3600)
        if tag=='type':struct.pack_into('<Q',t,16,2)
        if tag=='count':struct.pack_into('<Q',t,1952,0x7fffffff)
        if tag=='bytes':struct.pack_into('<Q',t,1968,319)
        if tag=='inactive':struct.pack_into('<Q',t,1960,65536)
        if tag=='truncated':del t[35000:]
        return t
    for j,tag in enumerate(['ok','overlap','offset','short','type','count','bytes','order','inactive','overrun','truncated','smaller','larger','uninstalled','orphan']):
        stem=('outsider/' if tag=='uninstalled' else game)+f'xpak_cache/cache_{j}_2.'
        data=bytes(61440 if tag=='smaller' else 98304 if tag=='larger' else 65536)
        if tag!='orphan':put(stem+'xpak',table(tag))
        put(stem+'xpakdata',data)
        if tag!='ok':reject.add(stem+'xpakdata')
        if tag not in ('ok','uninstalled','orphan'):reject.add(stem+'xpak')
    # Bounded UE4 summary. No engine assets or code.
    header=U(0x9e2a83c1,0xfffffff9,864,512,0,0,128,1)+b'\0'+U(0,2,90)
    for ext in ('uasset','umap'):
        fixture('map.'+ext,header.ljust(150,b'\0'),'Unreal asset package')
        bad('broken.'+ext,(header[:-4]+U(129)).ljust(150,b'\0'))
        bad('overflow.'+ext,(header[:20]+U(0xffffffff)+header[24:]).ljust(150,b'\0'))
    for i in range(4):
        bad(f'away/{i}.ff',b'IWffa100'+U(24)+bytes(1024))
    bad(game+'isolated.ff',b'IWffa100'+U(24)+bytes(1024))
    # Modern compact texture descriptors. Index references are retained as
    # basic use only for partial coverage with a corroborated installation.
    src=b'/* shipped file */\nconst x = require("utils");\nexports.echo = function(s) { return x.echo(s); };\n'
    put(game+'node_modules/example/main.cjs',src)
    bad('elsewhere.js',src)
    bad(game+'node_modules/example/blank.js',b'"use strict";\n'+b' '*100)
    bad(game+'node_modules/example/empty.js',b'const thing = ; function abc() {return 42;}')
    bad(game+'node_modules/example/truncated.js',src[:-4])
    bad(game+'node_modules/example/broken.js',png())
    bad(game+'node_modules/example/comment.js',b'/* '+src[21:]+b' */')
    bad(game+'node_modules/example/quote.js',b"'"+src[21:].replace(b'\n',b' ')+b"'")
    bad(game+'node_modules/example/extra.js',src+b'\x00'*4)
    bad(game+'fake.dlsss',exe)
    fixture(game+'Doc/html/start.html',b'<!DOCTYPE html>\n<html lang="zh"><head><title>Guide</title></head><body></body></html>','HTML')
    bad(game+'Doc/html/invalid.html',b'<!DOCTYPE html><html><body>neither structure nor header</body></html>')
    owner='sharedassets0.assets'
    stream=owner+'.resS'
    index=lambda tag:make(22,28,tag,stream.encode(),compact=True,extent=400000)
    player=game+'North_Data/'
    fixture(player+'globalgamemanagers',index('ok'),'Unity serialized file')
    unity=(b'UnityFS\0'+struct.pack('>I',7)+b'5.x.x\0'+b'2022.2.0f1\0'+struct.pack('>QIII',256,32,32,0)).ljust(256,b'\0')
    fixture(player+'StreamingAssets/Windows/artwork',unity,'UnityFS')
    bad(player+'StreamingAssets/Windows/small',unity[:-1])
    bad(player+'StreamingAssets/Windows/foreign',png().ljust(512,b'\0'))
    bad(game+'outside/asset',unity);bad('external/StreamingAssets/list',unity)
    glsl=b'#version 440\nlayout(location=0) out vec4 colour;\nvoid main() {colour = vec4(1.0);}\n'
    osl=b'/* example */\nshader test(output color c = color(0.0)) {c = color(1.0);}'
    put(game+'shaders/main.glsl',glsl)
    put(game+'shaders/example.osl',osl)
    bad('outside/shaders/main.glsl',glsl);bad(game+'notes/example.osl',osl)
    bad(game+'shaders/broken.osl',osl[:-1]);bad(game+'shaders/empty.glsl',b'/*'+glsl+b'*/')
    bad(game+'shaders/plain.glsl',b'#version 330\nvoid main();\nstring;\n')
    bad(game+'shaders/asset.glsl',png())
    fixture(player+'level1',index('ok'),'Unity serialized file')
    bad(player+'level10a',index('ok'));bad(player+'level2',bytes(2048))
    put(player+owner,index('ok'))
    partial=player+stream
    put(partial,bytes(1210000))
    for j,tag in enumerate(('overlap','gap2','repeat','malformed','declared','redirect','short','long','foreign','nodll','external')):
        base=(game if tag!='external' else 'outside/')+'set%d/'%j
        if tag!='nodll':put(base+'UnityPlayer.dll',module)
        folder=base+'Game_Data/'
        put(folder+'globalgamemanagers',index('ok'))
        put(folder+owner,index(tag))
        size=1199999 if tag=='short' else 1400000 if tag=='long' else 1210000
        data=(png() if tag=='foreign' else b'').ljust(size,b'\0')
        bad(folder+stream,data)
    full='outside/Full_Data/'
    put(full+owner,index('ok'))
    fixture(full+stream,bytes(1200000),'Unity stream')
    return expected,reject,partial
def main():
    exe=Path(sys.argv[1]);module=Path(sys.argv[2]);here=Path(sys.argv[3]);here.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=here) as tmp:
        root=Path(tmp)
        expected,reject,partial=corpus(root,exe.read_bytes(),module.read_bytes())
        before=snapshot(root)
        for mode,flags in [('basic',[]),('smart',[]),('smart',['--no-cache']),('deep',['--no-lrm'])]:
            reply=execute(exe,root,mode,'--paths',*flags)
            out=rows(reply,root)
            def ok(v):return v['trust']==3 and v['value'] and not v['conflict']
            for p in reject:
                l=out[p]['layers']
                assert not ok(l[1]) and not ok(l[3]) and not ok(l[4]),(p,l)
            for p,f in expected.items():
                t=out[p];l=t['layers']
                if mode=='basic' and p.endswith(('.bytes','.resS','.html','/artwork')):continue
                assert ok(l[1]) and ok(l[3]) and t['format']==f,(mode,p,t)
            for ext in ('xpak','xpakdata'):
                layers=out['Steam/steamapps/common/North/xpak_cache/cache_0_2.'+ext]['layers']
                assert bool(ok(layers[1]))==(ext=='xpak') and ok(layers[3]) and ok(layers[4]),(ext,layers)
                assert layers[3]['value']==17 and layers[3]['basis']==30,(ext,layers)
            g=out['Steam/steamapps/common/North/node_modules/example/main.cjs']['layers']
            if mode!='basic':assert ok(g[3]) and g[3]['value']==20 and not ok(g[1]),g
            for name in ('main.glsl','example.osl'):
                l=out['Steam/steamapps/common/North/shaders/'+name]['layers']
                assert not ok(l[1]) and not ok(l[4])
                assert bool(ok(l[3]))==(mode!='basic') and (mode=='basic' or l[3]['value']==20),(name,l)
            f=out[partial]['layers']
            assert ok(f[2]) and not ok(f[1]) and not ok(f[4]),f
            if mode=='basic':assert not ok(f[3])
            else:assert ok(f[3]) and f[3]['basis']==29 and f[3]['value']==22,(mode,f)
            for k,dim in [('scope_basis',2),('use_basis',3),('format_volume',1)]:
                for unit in ('files','bytes','charged'):
                    assert sum(q[unit] for q in reply[k])==reply['levels'][dim]['checked'][unit]
            assert snapshot(root)==before
            print(mode,len(expected),'fixtures',len(reject),'rejections, partial index, partitions, unchanged')
if __name__=='__main__':main()
