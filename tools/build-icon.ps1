$ErrorActionPreference="Stop"
Add-Type -AssemblyName System.Drawing
[xml]$doc=Get-Content -LiteralPath "$PSScriptRoot\..\src\gui\dsvm.svg" -Raw -Encoding utf8
$paths=foreach($shape in $doc.svg.path){
 $curve=[Drawing.Drawing2D.GraphicsPath]::new()
 $p=$shape.d.Split(' ')
 $i=0
 while($i -lt $p.Length){
    $op=$p[$i++]
    if($op -eq 'M'){ $x=[int]$p[$i++]; $y=[int]$p[$i++] }
    elseif($op -eq 'L'){ $xx=[int]$p[$i++]; $yy=[int]$p[$i++];$curve.AddLine($x,$y,$xx,$yy);$x=$xx;$y=$yy }
    elseif($op -eq 'C'){
      $a=[int]$p[$i++];$b=[int]$p[$i++];$c=[int]$p[$i++];$d=[int]$p[$i++];$xx=[int]$p[$i++];$yy=[int]$p[$i++]
      $curve.AddBezier($x,$y,$a,$b,$c,$d,$xx,$yy);$x=$xx;$y=$yy
    }elseif($op -eq 'Z'){$curve.CloseFigure()}else{throw "Unsupported SVG operation $op"}
 }
 [pscustomobject]@{Shape=$curve;Brush=[Drawing.SolidBrush]::new([Drawing.ColorTranslator]::FromHtml($shape.fill))}
}
$sizes=@(16,24,32,48,64,128,256)
$icons=foreach($n in $sizes){
  $bmp=[Drawing.Bitmap]::new($n,$n)
  $g=[Drawing.Graphics]::FromImage($bmp)
  $g.SmoothingMode=[Drawing.Drawing2D.SmoothingMode]::HighQuality
  $g.ScaleTransform($n/256.0,$n/256.0)
  foreach($p in $paths){$g.FillPath($p.Brush,$p.Shape)}
  $g.Dispose()
  $stream=[IO.MemoryStream]::new()
  $bmp.Save($stream,[Drawing.Imaging.ImageFormat]::Png)
  [pscustomobject]@{Edge=[byte]($n%256);Bytes=$stream.ToArray()}
  $bmp.Dispose();$stream.Dispose()
}
foreach($p in $paths){$p.Shape.Dispose();$p.Brush.Dispose()}
$out=[IO.BinaryWriter]::new([IO.File]::Create("$PSScriptRoot\..\src\gui\dsvm.ico"))
try{
  $out.Write([uint16]0);$out.Write([uint16]1);$out.Write([uint16]$sizes.Count)
  $pos=6+16*$sizes.Count
  foreach($icon in $icons){
    $out.Write($icon.Edge);$out.Write($icon.Edge);$out.Write([uint16]0);$out.Write([uint16]1);$out.Write([uint16]32)
    $out.Write([uint32]$icon.Bytes.Length);$out.Write([uint32]$pos);$pos+=$icon.Bytes.Length
  }
  foreach($icon in $icons){$out.Write([byte[]]$icon.Bytes)}
}finally{$out.Dispose()}
