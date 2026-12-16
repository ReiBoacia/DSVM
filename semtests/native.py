from pathlib import Path
import sys,subprocess,tempfile
from contracts import png,snapshot
home=Path(sys.argv[3]).resolve()
home.mkdir(parents=True,exist_ok=True)
temp=tempfile.TemporaryDirectory(prefix='native-',dir=home)
root=Path(temp.name)
(root/'image.png').write_bytes(png())
initial=snapshot(root)
subprocess.run([sys.argv[1],str(root),sys.argv[2]],check=True,timeout=60)
assert snapshot(root)==initial
temp.cleanup()

from unity_stream import make
with tempfile.TemporaryDirectory(prefix='matching-',dir=home) as block:
    pair=Path(block)
    (pair/'image.assets').write_bytes(make(22,28,'ok',b'image.assets.resS'))
    (pair/'image.assets.resS').write_bytes(bytes(768))
    original=snapshot(pair)
    subprocess.run([sys.argv[1],str(pair),sys.argv[2],'pair'],check=True,timeout=60)
    assert original==snapshot(pair)
