# Native lab build only. No registration or playback. Device format query is opt-in.
param([string]$Compiler,[string]$Headers,[switch]$X64,[switch]$ProbeOutput,[switch]$GuestKit)
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot -Parent)
$globalCache=$env:ZIG_GLOBAL_CACHE_DIR
$localCache=$env:ZIG_LOCAL_CACHE_DIR
try {
    if(!$Compiler){$Compiler="$PWD\obj\zig-aarch64-windows-0.15.2\zig.exe"}
    if(!$Headers){$Headers="$PWD\obj\aposdk"}
    foreach($dep in $Compiler,"$Headers\audioenginebaseapo.h","$Headers\audiomediatype.h","$Headers\audioengineextensionapo.h","$Headers\mmdeviceapi.h"){
        if(!(Test-Path -LiteralPath $dep -PathType Leaf)){throw "Missing $dep. See audio/README.md."}
    }
    $env:ZIG_GLOBAL_CACHE_DIR="$PWD\obj\zig-native-cache"
    $env:ZIG_LOCAL_CACHE_DIR="$PWD\obj\zig-local"
    $output=if($X64){'bin/audio-x64'}else{'bin/audio'}
    [IO.Directory]::CreateDirectory("$PWD/$output")|Out-Null
    $runtime='dotnet'
    if($X64 -and [Runtime.InteropServices.RuntimeInformation]::ProcessArchitecture -eq 'Arm64'){
        $runtime="$env:ProgramFiles\dotnet\x64\dotnet.exe"
    }
    $restoreArgs=@()
    if($ProbeOutput){$restoreArgs=@('--source',"$PWD\obj\packages")}
    & dotnet build Equaliser/PhaseEQ.csproj @restoreArgs -c Release -o "$output/editor" -p:UseSharedCompilation=false -p:NativeLab=true "-p:RestorePackagesPath=$PWD\obj\packages" --nologo -v:q
    if($LASTEXITCODE){throw 'Editor build failed'}
    $flags=@('-O2','-fno-exceptions','-fno-rtti','-nostdlib++',"-I$Headers",'-Wno-pragma-pack','-Wno-nonportable-include-path')
    $zigTarget=if($X64){'x86_64-windows-gnu'}else{'aarch64-windows-gnu'}
    $flags+=@('-target',$zigTarget)
    & $Compiler c++ @flags -shared audio/apo.cpp audio/exports.def -lole32 -luuid -o "$output/PhaseAudio.dll"
    if($LASTEXITCODE){throw 'APO build failed'}
    & $Compiler c++ @flags -shared -DPHASE_EDITOR audio/live.cpp audio/trial.cpp -lole32 -luuid -lpropsys -lcfgmgr32 -o "$output/editor/PhaseLab.dll"
    if($LASTEXITCODE){throw 'Editor host build failed'}
    & $runtime "$output/editor/PhaseEQ.dll" --test
    if($LASTEXITCODE){throw 'Editor test failed'}
    & $Compiler c++ @flags audio/check.cpp -lole32 -luuid -lpropsys -o "$output/CheckAudio.exe"
    if($LASTEXITCODE){throw 'Test host build failed'}
    $checkArgs=@("$output/editor/eq-check.peq")
    if($ProbeOutput){$checkArgs+='--probe-output'}
    & "$output/CheckAudio.exe" @checkArgs
    if($LASTEXITCODE){throw "Audio check failed ($LASTEXITCODE)"}
    & $Compiler c++ @flags -municode audio/trial.cpp audio/live.cpp -lole32 -luuid -lpropsys -lcfgmgr32 -o "$output/Trial.exe"
    if($LASTEXITCODE){throw 'Guest trial build failed'}
    Push-Location $output
    try {
        & .\Trial.exe --offline
        if($LASTEXITCODE){throw 'Offline render trial failed'}
    } finally { Pop-Location }
    # Logging build for a real output. Kept apart so it never enters a package.
    [IO.Directory]::CreateDirectory("$PWD/$output/trial")|Out-Null
    & $Compiler c++ @flags -shared -DPHASE_TRACE audio/apo.cpp audio/exports.def -lole32 -luuid -o "$output/trial/PhaseAudio.dll"
    if($LASTEXITCODE){throw 'Trial engine build failed'}
    Copy-Item -LiteralPath "$output/Trial.exe" -Destination "$output/trial"
    Push-Location "$output/trial"
    try {
        [IO.File]::WriteAllText("$PWD/PhaseAudio.dll.log",'')
        & .\Trial.exe --offline
        if($LASTEXITCODE){throw 'Trial engine render failed'}
        if((Get-Content PhaseAudio.dll.log -Raw) -notmatch 'unlocked after blocks=500 with sound=500 live curve changes=4'){
            throw 'Trial engine did not log its load and live edits'
        }
        'PASS trial engine logs its load, processed blocks and live edits'
    } finally { Pop-Location }
    $hostIsArm=[Runtime.InteropServices.RuntimeInformation]::OSArchitecture -eq 'Arm64'
    if($hostIsArm -ne [bool]$X64){ & "$PSScriptRoot/TestAttach.ps1" -Engine "$output/trial/PhaseAudio.dll" }
    else{ 'SKIP attach rehearsal: this build is not for this PC' }
    if($GuestKit){ & "$PSScriptRoot/TestGuest.ps1" }
    if($GuestKit -or (Test-Path -LiteralPath 'obj/wdk/c' -PathType Container)){
        & "$PSScriptRoot/PackageLab.ps1" -X64:$X64 -ProbeOutput:$ProbeOutput
    } else {
        Write-Warning 'SKIPPED unsigned package checks: no WDK at obj/wdk/c.'
    }
    if($GuestKit){ & "$PSScriptRoot/GuestKit.ps1" -X64:$X64 }
    if($ProbeOutput){
        $outputs=@(& "$PSScriptRoot/InspectOutputs.ps1")
        Write-Host 'Windows outputs (read-only; registration does not prove processing):'
        foreach($item in ($outputs | Sort-Object State,Output)){
            Write-Host "  $($item.State) | $($item.Registration) | $($item.Output)"
        }
    }
} finally {
    $env:ZIG_GLOBAL_CACHE_DIR=$globalCache
    $env:ZIG_LOCAL_CACHE_DIR=$localCache
    Pop-Location
}
