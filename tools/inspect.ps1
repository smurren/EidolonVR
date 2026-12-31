$ErrorActionPreference='Stop'
function ReadPE([string]$file,[string]$mode){
    $details=& $reader --file-headers --coff-imports --coff-exports $file
    if($LASTEXITCODE){throw "Inspection failed for $file"}
    $name=Split-Path $file -Leaf
    $details | Set-Content "$out/$name.pe" -Encoding ASCII
    $info=$details -join "`n"
    if($info -notmatch ("Machine: IMAGE_FILE_MACHINE_"+$mode+"\b") -or
       $info -notmatch 'IMAGE_DLL_CHARACTERISTICS_DYNAMIC_BASE' -or
       $info -notmatch 'IMAGE_DLL_CHARACTERISTICS_NX_COMPAT'){throw "PE flags for $name"}
    $imports=$details | Where-Object {$_ -match '^  Name: .+\.dll$'}
    if($name.EndsWith('.exe')){
        $assembly=[Reflection.Assembly]::ReflectionOnlyLoad([IO.File]::ReadAllBytes($file))
        $refs=$assembly.GetReferencedAssemblies() | ForEach-Object {$_.Name}
        if(!$assembly.EntryPoint -or ($refs -match '^(?!System$|mscorlib$|System.Windows.Forms$|System.Drawing$|System.Core$)')){throw "Unexpected framework reference in $name"}
        if($name -eq 'EidolonVR.exe'){
            $records=@{stock="$root/input/stock.sha256";mod=$manifest}
            foreach($pair in $records.GetEnumerator()){
                $stream=$assembly.GetManifestResourceStream($pair.Key)
                try{
                    $hash=[Security.Cryptography.SHA256]::Create()
                    if([BitConverter]::ToString($hash.ComputeHash($stream)).Replace('-','') -ne (Get-FileHash $pair.Value).Hash){throw $pair.Key}
                }finally{$stream.Dispose()}
            }
        }
        return
    }
    if(!$imports){throw "Missing imports for $name"}
    foreach($line in $imports){
        if($line -notmatch '^  Name: (api-ms-win-crt-[a-z0-9-]+|advapi32|kernel32|bcrypt|gdi32|user32|d3d11|d3d12|d3dcompiler_47|dxgi|mscoree|shell32|shlwapi|ole32)\.dll$'){throw $line}
    }
    $exports=@($details | Where-Object {$_ -cmatch '^  Name: \w+$'} | ForEach-Object {$_.Trim().Substring(6)})
    if($name -eq 'd3d9.dll'){
        if(Compare-Object $exports @('D3DPERF_BeginEvent','D3DPERF_EndEvent','D3DPERF_SetOptions','Direct3DCreate9') -CaseSensitive){throw 'Unexpected exports'}
        $data=[Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($file))
        $profiles=0
        foreach($line in Get-Content "$root/src/render/ControllerProfiles.h"){
            if($line -match '^\s*\{"([^"]+)",Layout::'){$profiles++}
            if($line -match '^\s*\{"([^"]+)",Layout::' -and !$data.Contains($Matches[1])){throw 'Missing profile'}
        }
        if($profiles -ne 11){throw "Profile count"}
        if($data.Contains("EidolonTestPad") -or $data.Contains("EidolonTestEnd") -or !$data.Contains("xrGetInstanceProcAddr") -or $data.Contains("EidolonFixtureGetProc") -or !$data.Contains('eye extent limit')){throw 'Unexpected renderer'}
    }
    if($name -eq 'openxr_loader.dll' -and $exports -cnotcontains 'xrGetInstanceProcAddr'){throw 'Missing loader entry'}
}
foreach($dll in 'd3d9.dll','openxr_loader.dll'){ReadPE "$mod/$dll" 'I386'}
foreach($exe in 'EidolonVR.exe','EidolonVR-Manage.exe'){ReadPE "$player/$exe" 'AMD64'}
