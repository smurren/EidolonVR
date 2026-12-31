$ErrorActionPreference='Stop'
$flags=$common+@('-DEIDOLON_HIGH','-DEIDOLON_WORLD','-DEIDOLON_GAMEPLAY','-DEIDOLON_MENU','-DEIDOLON_CONTROLS')
& "$root/tests/MovieCases.ps1"
& $compiler @flags "$root/tests/ReuseCases.cpp" -o "$out/ReuseCases.exe"
if($LASTEXITCODE){throw 'Compile renderer reuse cases'}
foreach($arg in 'create','begin'){
    if($arg -eq 'create'){& "$out/ReuseCases.exe" | Tee-Object "$out/ReuseCases.txt"}
    else{& "$out/ReuseCases.exe" begin | Tee-Object "$out/ReuseCases.txt" -Append}
    if($LASTEXITCODE){throw "Failed renderer reuse case $arg"}
}
$intAbi=@('-Wno-unused-command-line-argument','-mno-sse','-mno-sse2','-mno-mmx')
foreach($name in 'getter','orientation-getter','stereo-boundary','yaw'){
    & $compiler @flags @intAbi -c "$native/$name.cpp" -o "$name.o"
    if($LASTEXITCODE){throw $name}
}
& $compiler @flags @intAbi -DEIDOLONVR_ORIENTATION_FIXTURE -c "$native/getter.cpp" -o fixture-getter.o
if($LASTEXITCODE){throw 'Fixture getter'}
& $compiler @flags -Wno-unused-command-line-argument -msse2 -mfpmath=sse -ffp-contract=off -c "$native/yaw-matrix.cpp" -o yaw-matrix.o
if($LASTEXITCODE){throw 'Yaw math'}
$def=Get-Content "$root/src/d3d9-proxy/d3d9.def" -Raw
($def -creplace '=_(Proxy\w+@\d+)', '=$1') | Set-Content d3d9.def -Encoding ASCII
$shared=@("$native/orientation.cpp","$native/hmd-orientation.cpp","$native/thunk.S","$native/yaw-fp.S","$native/stereo-boundary.S","yaw.o","yaw-matrix.o","stereo-boundary.o")
& $compiler @flags "$native/fixture.cpp" "$native/fixture.S" "$native/orientation-fixture.cpp" "$native/boundary-fixture.cpp" "$native/boundary-fixture.S" @shared fixture-getter.o orientation-getter.o -o abi.exe
if($LASTEXITCODE){throw 'ABI fixture'}
foreach($mode in '','reject','orientation','boundary','headset','gameplay'){
    if($mode){$pass=& "$out/abi.exe" $mode}else{$pass=& "$out/abi.exe"}
    $pass | Tee-Object "$out/abi.txt" -Append
    if($LASTEXITCODE){throw "ABI $mode $LASTEXITCODE"}
}
& $compiler @flags '-Wl,--exclude-all-symbols,--disable-stdcall-fixup' -shared "$native/diagnostic-proxy.cpp" "$native/steamvr-worker.cpp" @shared getter.o d3d9.def -lbcrypt -ld3d11 -ld3d12 -ldxgi -ld3dcompiler_47 -lgdi32 -o "$mod/d3d9.dll"
if($LASTEXITCODE){throw 'Renderer build'}
