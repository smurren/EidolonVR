[CmdletBinding()]
param([Parameter(Mandatory)][string]$Zip,[Parameter(Mandatory)][string]$Expected,[Parameter(Mandatory)][string]$Destination)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$Zip=(Resolve-Path -LiteralPath $Zip).Path
$name=Split-Path $Zip -Leaf
$hash=(Get-FileHash -LiteralPath $Zip).Hash
$info=Get-Content -LiteralPath "$Zip.json" -Raw|ConvertFrom-Json
if($hash -cne $Expected.ToUpperInvariant() -or $info.archive -cne $name -or $info.archiveSha256 -cne $hash -or
   (Get-Content -LiteralPath "$Zip.sha256" -Raw).TrimEnd() -cne "$hash  $name"){throw 'Archive mismatch'}
$names=@(Get-Content "$PSScriptRoot/../release/files.txt")+@('SHA256SUMS.txt')
if($info.members.Count -ne $names.Count -or (Test-Path $Destination)){throw 'Expected new directory and exact inventory'}
Add-Type -AssemblyName System.IO.Compression,System.IO.Compression.FileSystem
$zipFile=[IO.Compression.ZipFile]::OpenRead($Zip)
try{
    if($zipFile.Entries.Count -ne $names.Count){throw 'Unexpected inventory'}
    $rows=@()
    $sha=[Security.Cryptography.SHA256]::Create()
    for($i=0;$i -lt $names.Count;++$i){
        $entry=$zipFile.Entries[$i]
        $file=$names[$i]
        $meta=$info.members[$i]
        if($entry.FullName -cne $file -or $meta.name -cne $file -or $entry.Length -ne $meta.bytes -or
           $entry.Length -gt 16MB -or $file.Contains('..') -or $file -notmatch '^(Mod/|licenses/)?[A-Za-z0-9_.-]+$'){throw $file}
        $data=$entry.Open()
        try{$h=[BitConverter]::ToString($sha.ComputeHash($data)).Replace('-','')}finally{$data.Dispose()}
        if($h -cne $meta.sha256){throw $file}
        if($file -ne 'SHA256SUMS.txt'){$rows+="$h  $file"}
    }
    $reader=[IO.StreamReader]::new($entry.Open())
    try{if($reader.ReadToEnd().TrimEnd() -cne ($rows -join [Environment]::NewLine)){throw 'Inner checksum mismatch'}}finally{$reader.Dispose()}
    foreach($item in $zipFile.Entries){
        $to=Join-Path $Destination $item.FullName
        [void][IO.Directory]::CreateDirectory((Split-Path $to))
        [IO.Compression.ZipFileExtensions]::ExtractToFile($item,$to)
        if((Get-FileHash $to).Hash -cne $info.members[$zipFile.Entries.IndexOf($item)].sha256){throw $to}
    }
}finally{$zipFile.Dispose()}
"Verified $($names.Count) files. $name $hash"
