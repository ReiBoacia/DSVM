# DSVM 1.1.0 offline staging. Never loads or executes an input DLL.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Libraries,[Parameter(Mandatory)][string]$Application)
$ErrorActionPreference='Stop'
$source=(Resolve-Path -LiteralPath $Libraries).Path
$root=(Resolve-Path -LiteralPath $Application).Path
$to=Join-Path $root 'packs\lrm'
$expected=@{
    'ggml-cuda.dll'='6c5518c444be271e673d3307b835711becf7d7f68a22f1312fcf8b0297bf34c6'
    'cublas64_13.dll'='db5a1d5a0ed0ef126e005fc7449d3584353aaeb8739a18d716fe74be1254a3da'
    'cublasLt64_13.dll'='ca478e1ea932f883ef4fc284f8f33d910079df4e77f9a2ec38d9b4387795f96f'
}
function Test-DsvmLocal([string]$Path){
    $item=Get-Item -LiteralPath $Path -Force
    if(($item.Attributes -band 0x545400) -or $item.LinkType){throw 'A regular local file or directory is required.'}
    return $item
}
foreach($dir in @($source,$root,$to)){
    if($dir -notmatch '^[a-zA-Z]:\\'){throw 'Use a local drive.'}
    for($cur=$dir;$cur;$cur=(Split-Path -Parent $cur)){
        $obj=Test-DsvmLocal $cur
        if(-not $obj.PSIsContainer){throw 'Directory required.'}
    }
}
$worker=Test-DsvmLocal (Join-Path $root 'DSVM-Reason.exe')
if($worker.VersionInfo.FileVersion -ne '1.1.0' -or $worker.VersionInfo.IsPreRelease){throw 'DSVM 1.1.0 is required.'}
foreach($name in @('model.gguf','adapter.gguf')){$null=Test-DsvmLocal (Join-Path $to $name)}
foreach($name in $expected.Keys){
    $inputFile=Join-Path $source $name
    $null=Test-DsvmLocal $inputFile
    if((Get-FileHash -LiteralPath $inputFile -Algorithm SHA256).Hash -ne $expected[$name]){throw "Incorrect input: $name"}
    if(Test-Path -LiteralPath (Join-Path $to $name)){throw "Target exists: $name"}
}
foreach($name in @('cublasLt64_13.dll','cublas64_13.dll','ggml-cuda.dll')){
    $outputFile=Join-Path $to $name
    [System.IO.File]::Copy((Join-Path $source $name),$outputFile,$false)
    if((Get-FileHash -LiteralPath $outputFile -Algorithm SHA256).Hash -ne $expected[$name]){throw "Integrity failure: $name"}
}
Write-Output 'Three matching local libraries copied. Use DSVM diagnostics to check actual GPU execution.'
