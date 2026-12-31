[CmdletBinding()]
param([Parameter(Mandatory)][string]$Inputs,[Parameter(Mandatory)][string]$Output)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if(![Environment]::Is64BitProcess -or $PSVersionTable.PSEdition -ne 'Desktop'){throw 'Use Windows PowerShell x64.'}
$root=$PSScriptRoot
if($root -match '[,;]'){throw 'Source path must be free of comma and semicolon.'}
function SourceList {
    $base=$root.Length+1
    Get-ChildItem -LiteralPath $root -File -Recurse -Force |
        Where-Object {$_.FullName -notmatch '[\\/]\.git[\\/]' } |
        Sort-Object FullName | ForEach-Object {
            "$((Get-FileHash -LiteralPath $_.FullName).Hash)  $($_.FullName.Substring($base).Replace('\','/'))"
        }
}
$sourceList=SourceList
$inputs=(Resolve-Path -LiteralPath $Inputs).Path
$out=[IO.Path]::GetFullPath($Output)
if($out.StartsWith($root+'\',[StringComparison]::OrdinalIgnoreCase) -or $out.Length -gt 104 -or
   $out -match '[,;]' -or (Test-Path -LiteralPath $out)){throw 'Choose a short, new output directory outside source.'}
$null=New-Item -ItemType Directory -Path $out
$pin=Get-Content "$root/input/versions.json" -Raw|ConvertFrom-Json
function Verify($file,$hash){
    if((Get-FileHash -LiteralPath $file).Hash -cne $hash){throw "Unexpected input $file"}
}
$framework="$env:SystemRoot/Microsoft.NET/Framework64/v4.0.30319/csc.exe"
Verify $framework $pin.csc
if($pin.llvm -notmatch '^llvm-mingw-[0-9]+-ucrt-x86_64$' -or $pin.sdkCommit -notmatch '^[a-f0-9]{40}$'){throw 'Recipe identifier'}
Verify "$root/input/sdk.sha256" $pin.sdkList
Verify "$root\input\stock.sha256" $pin.launcherSource
Add-Type -AssemblyName System.IO.Compression,System.IO.Compression.FileSystem
$archive="$inputs/$($pin.llvm).zip"
Verify $archive $pin.llvmSha256
Verify "$inputs/sdk.zip" $pin.sdkSha256
# Only extract reviewed archives into the empty output. Select SDK entries by exact name.
$tool="$out/$($pin.llvm)"
[IO.Compression.ZipFile]::ExtractToDirectory($archive,$out)
$bin="$tool/bin"
$sdk="$out/sdk"
$zip=[IO.Compression.ZipFile]::OpenRead("$inputs/sdk.zip")
try{
    foreach($line in Get-Content "$root/input/sdk.sha256"){
        $h,$path=$line -split '  ',2
        if($path -notmatch '^[A-Za-z0-9_.+/-]+$' -or $path.Contains('..')){throw $path}
        $entry=$zip.GetEntry("OpenXR-SDK-$($pin.sdkCommit)/$path")
        if(!$entry -or $entry.Length -gt 16MB){throw $path}
        [void][IO.Directory]::CreateDirectory((Split-Path "$sdk/$path"))
        [IO.Compression.ZipFileExtensions]::ExtractToFile($entry,"$sdk/$path")
        Verify "$sdk/$path" $h
    }
}finally{$zip.Dispose()}
$compiler="$bin/i686-w64-mingw32-clang++.exe"
$reader="$bin/llvm-readobj.exe"
$cpp=@('--no-default-config','-stdlib=libc++','-rtlib=compiler-rt','-unwindlib=libunwind','-fuse-ld=lld','-O2','-static','-D_WIN32_WINNT=0x0A00',"-B$bin")
$common=$cpp+@('-std=c++17','-Wall','-Wextra','-Werror',"-I$sdk/include","-I$root/src","-I$root/src/render",'-Wl,--dynamicbase,--nxcompat,--no-insert-timestamp')
$native="$root/src/native/hooks"
$player=New-Item -ItemType Directory "$out/player"
$mod=New-Item -ItemType Directory "$out/player/Mod"
# PowerShell scripts run in this process. Restore the caller's environment even on failure.
$old=@{}
Push-Location $out
try{
    foreach($k in 'PATH','TEMP','TMP','TMPDIR','INCLUDE','LIB','LIBPATH','CPATH','CPLUS_INCLUDE_PATH','C_INCLUDE_PATH','LIBRARY_PATH','CLANG_CONFIG_FILE_USER_DIR','SDKROOT','COMPILER_PATH','CCC_OVERRIDE_OPTIONS','GCC_EXEC_PREFIX','CCACHE'){
        $old[$k]=[Environment]::GetEnvironmentVariable($k,'Process')
        [Environment]::SetEnvironmentVariable($k,$null,'Process')
    }
    $env:Path=[Environment]::SystemDirectory
    $env:TEMP=$env:TMP=$env:TMPDIR=$out
    Verify "$bin/i686-w64-mingw32-clang++.exe" $pin.clangWrapper
    Verify "$bin/clang.exe" $pin.clangDriver
    Verify "$bin/llvm-readobj.exe" $pin.llvmReader
    Verify "$bin/ld.lld.exe" $pin.llvmLinker
    $toolVersion=& $compiler --no-default-config --version
    if($LASTEXITCODE -or $toolVersion[0] -cne $pin.llvmVersion){throw 'Tool version'}
    $toolVersion[0] | Set-Content "$out/compiler.txt" -Encoding ASCII
    & "$root/tools/tests.ps1"
    & "$root/tools/loader.ps1"
    Verify "$mod/openxr_loader.dll" $pin.sdkLoaderNormalized
    & "$root/tools/renderer.ps1"
    $manifest="$out\mod.sha256"
    foreach($dll in 'd3d9.dll','openxr_loader.dll'){
        $path="$mod/$dll"
        "$((Get-FileHash $path).Hash) $dll" | Add-Content $manifest -Encoding ASCII
    }
    $units='Install','HudPackage','HudMovie','HudArt','Session','Launcher','Maintenance','Problem','Profile','Removal' | ForEach-Object {"$root\launcher\$_.cs"}
    $win=@('/nologo','/optimize+','/platform:x64','/target:winexe','/r:System.Windows.Forms.dll')
    & $framework @win /r:System.Drawing.dll "/resource:$manifest,mod" "/resource:$root\input\stock.sha256,stock" "/out:$player\EidolonVR.exe" @units
    if($LASTEXITCODE){throw 'Launcher compilation'}
    & $framework @win "/out:$player\EidolonVR-Manage.exe" "$root\launcher\ManageEntry.cs"
    if($LASTEXITCODE){throw 'Manager compilation'}
    & "$root/tools/inspect.ps1"
    foreach($file in "EidolonVR.exe","EidolonVR-Manage.exe","Mod/d3d9.dll","Mod/openxr_loader.dll"){
        "$((Get-FileHash "$player/$file").Hash)  $file"| Add-Content "$out/player.sha256" -Encoding ASCII
    }
}finally{
    Pop-Location
    foreach($k in $old.Keys){[Environment]::SetEnvironmentVariable($k,$old[$k],'Process')}
}
if(Compare-Object $sourceList (SourceList) -CaseSensitive){throw 'Sources changed during build'}
$sourceList | Set-Content "$out/source.sha256" -Encoding ASCII
"Built $player"
