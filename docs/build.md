# Build EidolonVR v1.0.0 from source

For the ready-made player, use the [Windows download and installation guide](../README.md). Building from source requires neither a prebuilt mod nor an installed game or headset. The build runs local device-free tests and never starts the game.

## 1. Prepare a clean workspace

Use x64 Windows 11, **Windows PowerShell 5.1 Desktop x64** and .NET Framework 4.8. Use a normal user account. The supported C# compiler is Framework64 v4.0.30319 csc.exe file version 14.8.10001.0. The native build uses LLVM-MinGW 20261202 UCRT x64 host, clang 23.1.7 and LLD targeting i686-w64-mingw32. The SDK is OpenXR-SDK 1.1.65. No Visual Studio solution, package restore or global tool installation is required.

Extract the [v1.0.0 source archive](https://github.com/smurren/EidolonVR/archive/refs/tags/v1.0.0.zip) or use the corresponding clean checkout. Confirm the source revision against the release record. Preserve file bytes including .gitattributes. Place the directory containing build.ps1 at the location named source below. Use a short writable path such as C:\VR on a fixed local drive outside Steam. Allow several GB of scratch space. Paths must have no comma or semicolon. Keep the absolute build path at most 104 characters.

## 2. Supply the two verified archives

Obtain the unmodified [LLVM-MinGW Windows UCRT x64 ZIP](https://github.com/mstorsjo/llvm-mingw/releases/download/20261202/llvm-mingw-20261202-ucrt-x86_64.zip) from the [publisher's release](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261202) and the [OpenXR SDK commit ZIP](https://codeload.github.com/KhronosGroup/OpenXR-SDK/zip/24a1f2b92d212501a2b1b8d30ffd53abf55fcfa8) from [Khronos](https://github.com/KhronosGroup/OpenXR-SDK/tree/24a1f2b92d212501a2b1b8d30ffd53abf55fcfa8). Save the latter as sdk.zip. Do not extract or repackage either input.

~~~text
workspace/
  source/       build.ps1, package.ps1, input/, launcher/, src/, tests/, tools/, release/, ...
  inputs/
    llvm-mingw-20261202-ucrt-x86_64.zip
    sdk.zip
~~~

Open PowerShell in **workspace**. All command blocks below use that same session. Start without build, checked or player directories. Review the scripts, [pins](../input/versions.json), [SDK subset](../input/sdk.sha256) and tests. Compare the hashes with an independently trusted revision and publisher records. A checksum next to a file does not authenticate its publisher.

~~~powershell
$ErrorActionPreference = 'Stop'
$work = (Get-Location).Path
$inputs = Join-Path $work 'inputs'
$out = Join-Path $work 'build'
Set-Location (Join-Path $work 'source')
$pin = Get-Content .\input\versions.json -Raw | ConvertFrom-Json
$csc = "$env:SystemRoot\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
$checks = @{
    "$inputs\llvm-mingw-20261202-ucrt-x86_64.zip" = $pin.llvmSha256
    "$inputs\sdk.zip" = $pin.sdkSha256
    $csc = $pin.csc
}
foreach ($file in $checks.Keys) {
    $hash = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash
    if ($hash -cne $checks[$file]) { throw "Unexpected input $file" }
    "$hash  $file"
}
~~~

| File | Expected SHA-256 |
|---|---|
| LLVM-MinGW ZIP | `89853CEEAE5863C9E69B13576D0DA910B586AFF5B250A3A4C2951CD71B497158` |
| sdk.zip | `B293BFBD9C042EE22E3DC0BF390FA0C578B6587F97A0B3F3E23BE839597EBA1D` |
| csc.exe | `ECA02E6B15CDE93009A59A3D129D5A77FB5008F2E1CF62CF573B6737C747ECC3` |

## 3. Build and package

~~~powershell
.\build.ps1 -Inputs $inputs -Output $out
.\package.ps1 -Output $out
~~~

The first script verifies inputs, builds the 32-bit loader and renderer and both 64-bit launchers, runs tests and records inspections. The second script rechecks the complete source inventory and the four binary digests, adds documentation and notices, packages the player and verifies a fresh extraction. Run each once per output path. If you change any files, including documentation or notices, rebuild in a fresh output directory before packaging.

## 4. Verify the result

The build folder holds EidolonVR-1.0.0-Windows.zip, its .sha256 and .json sidecars, player/, extracted/, source.sha256, player.sha256, test results and tool intermediates. Keep the intermediates private. For an independent second extraction of your own output use the following commands.

~~~powershell
$zip = Join-Path $out 'EidolonVR-1.0.0-Windows.zip'
$hash = (Get-FileHash $zip -Algorithm SHA256).Hash
$hash
if ((Get-FileHash "$out\source.sha256").Hash -cne
    (Get-Content "$zip.json" -Raw | ConvertFrom-Json).sourceSha256) { throw 'Source inventory mismatch' }
.\tools\verify.ps1 -Zip $zip -Expected $hash -Destination "$work\checked"
~~~

Expect 15 files matching [release/files.txt](../release/files.txt) plus the inner SHA256SUMS.txt counted in that total. The second check tests consistency. To verify a downloaded player, supply its externally trusted published hash instead of computing the expected value from the download. Keep all three assets together and use a new destination. A separate build can have different managed timestamps, module IDs and ZIP hashes.

## 5. Prepare and play your own build

~~~powershell
if (Test-Path "$work\player") { throw 'Choose an empty workspace for the player' }
Copy-Item -LiteralPath "$work\checked" -Destination "$work\player" -Recurse
~~~

Keep the complete player directory together. Follow [Before you start](../README.md#before-you-start), then double-click EidolonVR.exe inside that directory. Only this deliberate play step needs SteamVR, the supported game and a headset. Do not run from the build intermediates or copy a DLL into Steam.

## Development and tests

The default build runs the view-limit, timing, reset, factory caller, input, movie, reuse and x86 ABI tests. It checks loader identity, PE imports, renderer exports, XR dispatch, controller profiles and launcher resources. Inspect the resulting .txt and .pe reports locally. A passing test does not establish physical controller behavior or headset performance. See [architecture](architecture.md), [dependencies](dependencies.md) and [release procedure](release.md).

- **Unknown command or wrong shell** — open Windows PowerShell x64 in the documented directory. Confirm the scripts and both input filenames. Follow local security policy. Stop on a security warning.
- **Compiler or SDK hash mismatch** — compare file version, commit and archive bytes. A Windows update or upstream repackage can change a digest. Report the mismatch for review. Never copy framework binaries from another PC, disable protection or skip checks.
- **Path, occupied output or changed sources** — keep inputs and outputs outside source. Preserve line endings. Start from a clean extraction in a new directory and run the sequence again.
- **Test, link or verification failure** — retain the first failing command and relevant redacted output. Check the pinned toolchain, free space and permissions. Do not distribute partial output.
