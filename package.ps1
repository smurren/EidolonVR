[CmdletBinding()]
param([Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$root=$PSScriptRoot
$out=(Resolve-Path -LiteralPath $Output).Path
$stage="$out/player"
$archive="EidolonVR-1.0.0-Windows.zip"
$members=Get-Content "$root/release/files.txt"
$bin=@('EidolonVR.exe','EidolonVR-Manage.exe','Mod/d3d9.dll','Mod/openxr_loader.dll')
function Inventory([string]$folder){
    Get-ChildItem -LiteralPath $folder -Recurse -File -Force | ForEach-Object {
        if($_.Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Unexpected redirect'}
        $_.FullName.Substring($folder.Length+1).Replace('\','/')
    }
}
function MatchList($left,$right){
    if(Compare-Object -ReferenceObject @($left) -DifferenceObject @($right) -CaseSensitive){throw 'Wrong package contents'}
}
if(Test-Path "$out/$archive"){throw 'Output occupied'}
# Match build.ps1's complete source inventory before changing the player folder.
$current=foreach($path in Inventory $root){
    if($path -notmatch '(^|/)\.git/'){
        "$((Get-FileHash -LiteralPath "$root/$path").Hash)  $path"
    }
}
if(Compare-Object (Get-Content -LiteralPath "$out/source.sha256") $current -CaseSensitive){
    throw 'Source tree differs from the build inventory. Rebuild in a fresh output directory.'
}
MatchList $bin (Inventory $stage)
if($members.Count -ne 14 -or ($members | Sort-Object -Unique).Count -ne $members.Count){throw 'Release list'}
MatchList ($members | Where-Object {$_ -notin $bin}) (Inventory "$root/release" | Where-Object {$_ -ne 'files.txt'})
# Require exactly the audited build, including sources and license texts.
foreach($line in Get-Content "$out/player.sha256"){
    $sha,$relative=$line -split '  ',2
    if($bin -cnotcontains $relative -or (Get-FileHash -LiteralPath "$stage/$relative").Hash -cne $sha){throw 'Payload changed'}
}
if((Get-Content "$out/player.sha256").Count -ne 4){throw 'Binary inventory'}
# Packaging hashes files as data. Never invoke the launcher or compiler here.
foreach($name in $members){
    if($name -notmatch '^(Mod/|licenses/)?[A-Za-z0-9_.-]+$' -or $name.Contains('..')){throw $name}
    if($name -notin $bin){
        $null=[IO.Directory]::CreateDirectory((Split-Path "$stage/$name"))
        [IO.File]::Copy("$root/release/$name","$stage/$name")
    }
}
$rows=foreach($name in $members){"$((Get-FileHash -LiteralPath "$stage/$name").Hash)  $name"}
$rows | Set-Content "$stage/SHA256SUMS.txt" -Encoding ASCII
$members+=@('SHA256SUMS.txt')
MatchList $members (Inventory $stage)
Add-Type -AssemblyName System.IO.Compression,System.IO.Compression.FileSystem
function Archive([string]$path,[string]$folder,$files){
    $stream=[IO.Compression.ZipFile]::Open($path,[IO.Compression.ZipArchiveMode]::Create)
    try{
        foreach($name in $files){
            $entry=$stream.CreateEntry($name,[IO.Compression.CompressionLevel]::Optimal)
            $entry.LastWriteTime=[DateTimeOffset]::new(2000,1,1,0,0,0,[TimeSpan]::Zero)
            $to=$entry.Open()
            try{[byte[]]$bytes=[IO.File]::ReadAllBytes("$folder/$name")
                $to.Write($bytes,0,$bytes.Length)
            }finally{$to.Dispose()}
        }
    }finally{$stream.Dispose()}
}
Archive "$out/$archive" $stage $members
$hash=(Get-FileHash "$out/$archive").Hash
"$hash  $archive" | Set-Content "$out/$archive.sha256" -Encoding ASCII
$record=[ordered]@{
    archive=$archive
    archiveSha256=$hash
    sourceSha256=(Get-FileHash "$out/source.sha256").Hash
    compiler=([IO.File]::ReadAllText("$out/compiler.txt")).Trim()
    recipe=([IO.File]::ReadAllText("$root/input/versions.json")|ConvertFrom-Json)
    configuration='Windows x64 launcher, x86 OpenXR D3D12, OpenXR recommended stereo dimensions at startup, single sample, OpenXR display-relative pacing'
    members=@(foreach($name in $members){[ordered]@{name=$name.ToString();sha256=(Get-FileHash "$stage/$name").Hash;bytes=(Get-Item "$stage/$name").Length}})
}
$record|ConvertTo-Json -Depth 6|Set-Content "$out/$archive.json" -Encoding ASCII
& "$root/tools/verify.ps1" -Zip "$out/$archive" -Expected $hash -Destination "$out/extracted"
