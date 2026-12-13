param(
    [Parameter(Mandatory)][string] $Exe,
    [ValidateSet('space','classify','large','duplicates','arguments','cross')][string] $Case,
    [string] $SecondParent,
    [string] $RulesFile
)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = New-Object System.Text.UTF8Encoding($false)
$base = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../test-work'))
$dirs = New-Object 'System.Collections.Generic.List[string]'
$files = New-Object 'System.Collections.Generic.List[string]'
function Check-Parents([string]$path) {
    $node = [IO.DirectoryInfo]::new($path)
    while ($node) {
        if (!$node.Exists -or ($node.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw "Unsafe parent $node" }
        $node = $node.Parent
    }
}
function New-Fixture([string]$parent) {
    Check-Parents $parent
    $path = Join-Path $parent ('DSVM-test-' + [guid]::NewGuid().ToString('N'))
    $dir = New-Item -ItemType Directory -Path $path -ErrorAction Stop
    $dirs.Add($dir.FullName)
    return $dir.FullName
}
function New-Data([string]$dir,[string]$leaf,[byte[]]$bytes) {
    $path = Join-Path $dir $leaf
    $stream = [IO.File]::Open($path,'CreateNew','Write','None')
    $files.Add($path)
    try { $stream.Write($bytes,0,$bytes.Length) } finally { $stream.Dispose() }
}
function Run([string[]]$arguments,[int]$code,[string[]]$patterns) {
    # Separate stdout from native diagnostics without merging the two streams.
    $old = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try { $lines = @(& $Exe @arguments); $actual = $LASTEXITCODE } finally { $ErrorActionPreference = $old }
    $result = $lines -join [char]10
    if ($actual -ne $code) { throw "code=$actual expected=$code $result" }
    foreach ($pattern in $patterns) { if ($result -notmatch $pattern) { throw "missing $pattern in $result" } }
    $lines
}
Check-Parents ([IO.Path]::GetDirectoryName($base))
[void][IO.Directory]::CreateDirectory($base)
try {
    $a = New-Fixture $base
    if ($Case -eq 'cross') {
        if (!$SecondParent -or ([IO.Path]::GetPathRoot($SecondParent) -eq [IO.Path]::GetPathRoot($base))) { throw 'An authorized second volume is required' }
        $b = New-Fixture $SecondParent
    } else { $b = New-Fixture $a }
    $leaf = ([string][char]0x6A21) + [char]0x578B + '.GGuF'
    New-Data $a $leaf ([Text.Encoding]::ASCII.GetBytes('abc'))
    New-Data $b 'copy.dsvmdata' ([Text.Encoding]::ASCII.GetBytes('abc'))
    New-Data $b 'different.bin' ([Text.Encoding]::ASCII.GetBytes('abd'))
    switch ($Case) {
        space { Run @('scan',$a,$b,'--deep','--top','1') 0 @('files=3 ','allocation_known=3 ','unique_logical_known=9 ','directory\s+path_tree=9') }
        classify {
            $rules = if ($RulesFile) { $RulesFile } else { Join-Path $PSScriptRoot '../config/classification.rules' }
            Run @('classify',$a,'--by','format','--rules',$rules) 0 @('category=ai-model','category=project-dataset')
            Run @('classify',$a,'--by','usage') 0 @('category=','logical=9')
        }
        large { Run @('large',$a,'--min-size','3B','--ext','gguf','--order','asc','--top','1') 0 @('file\s+logical=3','format=ai-model',[regex]::Escape($leaf)) }
        duplicates { Run @('duplicates',$a,$b) 0 @('groups=1 ','objects=2\s+paths=2','redundant_logical=3','sha256=ba7816bf','compare_read=6') }
        arguments {
            foreach ($arg in '-1','18446744073709551616','1XB') { Run @('large',$a,'--min-size',$arg) 2 @('^$') }
            Run @('duplicates') 2 @('^$')
        }
        cross {
            $lines = @(Run @('duplicates',$a,$b) 0 @('groups=1 ','objects=2\s+paths=2','sha256=ba7816bf','compare_read=6'))
            $guids = @($lines | ForEach-Object { if ($_ -match '\tguid=([^\t]+)') { $Matches[1] } } | Sort-Object -Unique)
            if ($guids.Count -ne 2) { throw 'Expected two actual volume GUIDs' }
            $lines
            'real_distinct_volume_guids=2'
        }
    }
} finally {
    foreach ($path in $files) {
        $parent = [IO.Path]::GetDirectoryName($path)
        if (!$dirs.Contains($parent)) { throw 'Unowned path' }
        Check-Parents $parent
        [IO.File]::Delete($path)
    }
    for ($i=$dirs.Count-1; $i -ge 0; --$i) {
        Check-Parents $dirs[$i]
        [IO.Directory]::Delete($dirs[$i],$false)
    }
}
