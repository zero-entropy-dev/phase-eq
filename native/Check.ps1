# Builds and tests the native editor. It opens a window briefly and never touches sound.
param([string]$Compiler,[string]$Headers,[string]$Editor,[switch]$X64,[switch]$Measure)
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot -Parent)
$globalCache=$env:ZIG_GLOBAL_CACHE_DIR
$localCache=$env:ZIG_LOCAL_CACHE_DIR
try {
    if(!$Compiler){$Compiler="$PWD\obj\zig-aarch64-windows-0.15.2\zig.exe"}
    if(!$Headers){$Headers="$PWD\obj\aposdk"}
    foreach($need in $Compiler,"$Headers\audioenginebaseapo.h"){
        if(!(Test-Path -LiteralPath $need -PathType Leaf)){throw "Missing $need. See audio/README.md."}
    }
    $env:ZIG_GLOBAL_CACHE_DIR="$PWD\obj\zig-native-cache"
    $env:ZIG_LOCAL_CACHE_DIR="$PWD\obj\zig-local"
    $output=if($X64){'bin/native-x64'}else{'bin/native'}
    $parts="$output/parts"
    [IO.Directory]::CreateDirectory("$PWD/$parts")|Out-Null
    # -s also keeps the path of this folder out of the programs.
    $flags=@('-target',$(if($X64){'x86_64-windows-gnu'}else{'aarch64-windows-gnu'}),'-O2','-s',
        '-fno-exceptions','-fno-rtti','-nostdlib++')
    # The engine and its setup script first. The editor carries both.
    & $Compiler c++ @flags "-I$Headers" '-Wno-pragma-pack' '-Wno-nonportable-include-path' -shared audio/apo.cpp audio/exports.def `
        -lole32 -luuid -o "$parts/PhaseAudio.dll"
    if($LASTEXITCODE){throw 'Engine build failed'}
    foreach($file in 'audio/Attach.ps1','native/setup.rc'){Copy-Item -LiteralPath $file -Destination $parts -Force}
    $flags+='-fno-threadsafe-statics','-Wall','-Wno-unknown-pragmas'
    $window=@('native/app.cpp','native/app.rc',"$parts/setup.rc",'-municode','-ld2d1','-ldwrite','-ldwmapi','-luser32','-lgdi32','-lole32','-luuid',
        '-lcrypt32','-ladvapi32','-lshell32','-loleaut32','-luiautomationcore','-lwinhttp','-lpowrprof')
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
    & "$output/PhaseEQ.Test.exe" ask "$PWD/$output" | Where-Object {$_ -ne 'ready'}
    if($LASTEXITCODE){throw 'The question failed'}
    & "$output/PhaseEQ.Test.exe" unpack "$PWD/$output/unpacked"
    if($LASTEXITCODE){throw 'Unpacking failed'}
    foreach($file in 'PhaseAudio.dll','Attach.ps1'){
        if((Get-FileHash "$output/unpacked/$file").Hash -ne (Get-FileHash "$parts/$file").Hash){throw "The editor carries a different $file"}
    }
    'PASS the editor carries the engine and its setup script'
    if($Editor){& "$PSScriptRoot/Compare.ps1" -Editor $Editor -Check "$output/CheckCurve.exe"}
    else{'SKIP swapping files with the C# editor: pass -Editor bin/eq/PhaseEQ.dll'}
    "PhaseEQ.Native.exe is $((Get-Item "$output/PhaseEQ.Native.exe").Length) bytes"
} finally {
    $env:ZIG_GLOBAL_CACHE_DIR=$globalCache
    $env:ZIG_LOCAL_CACHE_DIR=$localCache
    Pop-Location
}
