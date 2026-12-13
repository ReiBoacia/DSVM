# Build a new release folder only. Never overwrite a prior artifact.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Build,[Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
$dest=[IO.Path]::GetFullPath($Output)
$binary=Join-Path $dest 'portable-v1.0.0'
$zip=Join-Path $dest 'DSVM-v1.0.0-x64.zip'
foreach($path in @($binary,$zip,"$zip.sha256")){
    if(Test-Path -LiteralPath $path){throw "Already exists: $path"}
}
$null=New-Item -ItemType Directory -Path $binary
cmake --install $Build --config Release --prefix $binary
if($LASTEXITCODE){throw 'CMake install failed'}
$allow=@('DSVM.exe','DSVM-CLI.exe','LICENSE','NOTICE.txt','THIRD_PARTY_NOTICES.md',
         'USAGE.md','USAGE_zh-CN.md','config/classification.rules','config/cleanup.rules',
         'locales/en-US.ini','locales/zh-CN.ini','third_party/sqlite/NOTICE.txt')
$items=Get-ChildItem -LiteralPath $binary -File -Force -Recurse
if($items.Count -ne $allow.Count){throw 'Unexpected payload count'}
$lines=foreach($name in $allow){
    $f=Join-Path $binary $name
    if($name.EndsWith('.exe')){
        $v=(Get-Item -LiteralPath $f).VersionInfo
        if($v.FileVersion -ne '1.0.0.0' -or $v.IsPreRelease -or $v.IsDebug -or $v.ProductVersion -ne '1.0.0.0' -or $v.CompanyName -ne 'Rei'){throw "Unexpected PE metadata: $name"}
    }
    (Get-FileHash -Algorithm SHA256 -LiteralPath $f).Hash.ToLowerInvariant()+'  '+$name
}
$lines|Set-Content -LiteralPath (Join-Path $binary 'SHA256SUMS.txt') -Encoding ascii
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::CreateFromDirectory($binary,$zip,[IO.Compression.CompressionLevel]::Optimal,$false)
((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()+'  '+[IO.Path]::GetFileName($zip)) |
    Set-Content -LiteralPath "$zip.sha256" -Encoding ascii
Get-Content -LiteralPath "$zip.sha256"
