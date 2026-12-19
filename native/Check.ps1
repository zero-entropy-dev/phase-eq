# Builds and tests the native editor. It opens a window briefly and never touches sound.
param([string]$Compiler,[string]$Editor,[switch]$X64,[switch]$Measure)
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot -Parent)
$globalCache=$env:ZIG_GLOBAL_CACHE_DIR
$localCache=$env:ZIG_LOCAL_CACHE_DIR
try {
    if(!$Compiler){$Compiler="$PWD\obj\zig-aarch64-windows-0.15.2\zig.exe"}
    if(!(Test-Path -LiteralPath $Compiler -PathType Leaf)){throw "Missing $Compiler. See audio/README.md."}
    $env:ZIG_GLOBAL_CACHE_DIR="$PWD\obj\zig-native-cache"
    $env:ZIG_LOCAL_CACHE_DIR="$PWD\obj\zig-local"
    $output=if($X64){'bin/native-x64'}else{'bin/native'}
    [IO.Directory]::CreateDirectory("$PWD/$output")|Out-Null
    $flags=@('-target',$(if($X64){'x86_64-windows-gnu'}else{'aarch64-windows-gnu'}),'-O2','-s',
        '-fno-exceptions','-fno-rtti','-nostdlib++','-fno-threadsafe-statics','-Wall','-Wno-unknown-pragmas')
    $window=@('native/app.cpp','native/app.rc','-municode','-ld2d1','-ldwrite','-ldwmapi','-luser32','-lgdi32','-lole32','-luuid',
        '-lcomctl32','-luxtheme','-lcrypt32','-ladvapi32','-lshell32','-loleaut32','-luiautomationcore')
    & $Compiler c++ @flags native/check.cpp -lcrypt32 -o "$output/CheckCurve.exe"
    if($LASTEXITCODE){throw 'Curve test build failed'}
    & $Compiler c++ @flags @window '-Wl,--subsystem,windows' -o "$output/PhaseEQ.Native.exe"
    if($LASTEXITCODE){throw 'Editor build failed'}
    & $Compiler c++ @flags @window -DPHASE_TEST -lpsapi -o "$output/PhaseEQ.Test.exe"
    if($LASTEXITCODE){throw 'Editor test build failed'}
    if($Measure){
        & "$output/PhaseEQ.Test.exe" measure "$PWD/$output"
        if($LASTEXITCODE){throw 'Timing failed'}
        return
    }
    & "$output/CheckCurve.exe" "$output/test-data"
    if($LASTEXITCODE){throw 'Curve test failed'}
    & "$output/PhaseEQ.Test.exe" check "$PWD/$output"
    if($LASTEXITCODE){throw 'Editor test failed'}
    & "$PSScriptRoot/Access.ps1" -Test "$output/PhaseEQ.Test.exe"
    if($Editor){& "$PSScriptRoot/Compare.ps1" -Editor $Editor -Check "$output/CheckCurve.exe"}
    else{'SKIP swapping files with the C# editor: pass -Editor bin/eq/PhaseEQ.dll'}
    "PhaseEQ.Native.exe is $((Get-Item "$output/PhaseEQ.Native.exe").Length) bytes"
} finally {
    $env:ZIG_GLOBAL_CACHE_DIR=$globalCache
    $env:ZIG_LOCAL_CACHE_DIR=$localCache
    Pop-Location
}
