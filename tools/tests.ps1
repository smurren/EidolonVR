$ErrorActionPreference='Stop'
$test="$root/tests"
$controls=[IO.File]::ReadAllText("$root/src/render/gameplay-controls.h")
$a=$controls.IndexOf('struct Cursor {')
$b=$controls.IndexOf('inline Cursor cursor;')
if($a -lt 0 -or $b -le $a){throw 'Menu adapter boundary'}
[IO.File]::WriteAllText("$out/CursorCases.h",$controls.Substring($a,$b-$a))
foreach($name in 'ViewCases','GridCases','ResetCases','FactoryCallerTest','InputCases'){
    & $compiler @common "-I$out" "-I$test" "-I$native" "$test/$name.cpp" -o "$out/$name.exe"
    if($LASTEXITCODE){throw "Compile $name"}
    & "$out/$name.exe" | Tee-Object "$out/$name.txt"
    if($LASTEXITCODE){throw "Failed $name"}
}
