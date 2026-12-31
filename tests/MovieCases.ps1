# Compile the two functions directly from the player source with the player flags.
$menu=[IO.File]::ReadAllText("$root/src/render/menu-transfer.h")
$role=[regex]::Matches($menu,'(?s)inline bool toolSelector\(.*?inline unsigned movieRole\(.*?\n\}(?=\s*inline bool pointerMovie\()')
if($role.Count -ne 1){throw 'Movie classifier boundaries changed'}
[IO.File]::WriteAllText("$out/movie-role.inc",$role[0].Value)
& $compiler @flags "-I$out" "$PSScriptRoot/MovieCases.cpp" -o "$out/MovieCases.exe"
if($LASTEXITCODE){throw 'Compile movie cases'}
& "$out/MovieCases.exe" | Tee-Object "$out/MovieCases.txt"
if($LASTEXITCODE){throw 'Failed movie classifier'}
