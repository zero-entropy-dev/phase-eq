# Build unsigned lab catalogs only. Never stages drivers or selects a live audio output.
param([switch]$X64,[string]$Kit="$PSScriptRoot\..\obj\wdk\c",[switch]$ProbeOutput)
$ErrorActionPreference='Stop'
$version='10.0.26100.0'
# An emulated PowerShell process need not match native Windows or its WDK tools.
$hostArch=[Runtime.InteropServices.RuntimeInformation]::OSArchitecture.ToString()
$target=if($X64){'X64'}else{'ARM64'}
$nt=if($target -eq 'X64'){'amd64'}elseif($target -eq 'ARM64'){'arm64'}else{throw "Unsupported target $target"}
$build=if($X64){'audio-x64'}else{'audio'}
$root=Join-Path (Split-Path $PSScriptRoot -Parent) "bin\$build"
$engine=Join-Path $root 'PhaseAudio.dll'
$bytes=[IO.File]::ReadAllBytes($engine)
$machine=[BitConverter]::ToUInt16($bytes,4+[BitConverter]::ToInt32($bytes,60))
$expectedMachine=if($target -eq 'ARM64'){0xAA64}else{0x8664}
if($machine -ne $expectedMachine){
    throw ('Wrong DLL architecture: expected {0} (0x{1:X4}), found 0x{2:X4}; Windows host {3}; DLL {4}' -f $target,$expectedMachine,$machine,$hostArch,$engine)
}
$kitPath=(Resolve-Path -LiteralPath $Kit).Path
$stamp="$kitPath\bin\$version\$hostArch\stampinf.exe"
# Emulated x64 PowerShell can report X64 on a machine with only ARM64 InfVerif.
$verifyPaths=@(
    foreach($arch in (@($hostArch,'ARM64','X64') | Select-Object -Unique)){
        "$kitPath\tools\$version\$arch\infverif.exe"
        "$kitPath\bin\$version\$arch\infverif.exe"
    }
)
$verify=$verifyPaths | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
if(!$verify){
    # Report other kit versions without silently running them.
    $found=foreach($dir in 'tools','bin'){
        Get-ChildItem -Path "$kitPath\$dir\*\*\infverif.exe" -File -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName }
    }
    if(!$found){$found='none found in versioned tools or bin directories'}
    throw "Missing InfVerif $version/$hostArch. Alternatives: $($found -join '; '). Checked: $($verifyPaths -join '; ')"
}
$catalog="$kitPath\bin\$version\x86\Inf2Cat.exe"
$validator="$kitPath\bin\$version\$hostArch\apivalidator.exe"
$apis="$kitPath\build\$version\universalDDIs\$target\UniversalDDIs.xml"
foreach($tool in $stamp,$verify,$catalog,$validator,$apis){
    if(!(Test-Path -LiteralPath $tool -PathType Leaf)){throw "Missing WDK tool $tool"}
}
"Using InfVerif: $verify"
& $validator "-BinaryPath:$engine" "-SupportedApiXmlFiles:$apis"
if($LASTEXITCODE){throw "Unsupported Universal driver API in $target engine"}
$clsid=([xml](Get-Content "$PSScriptRoot\TestActivation.manifest" -Raw)).assembly.file.comClass.clsid
foreach($name in 'PhaseAudio','PhaseLab'){
    $folder=Join-Path $root "package\$name"
    [IO.Directory]::CreateDirectory($folder)|Out-Null
    $allowed=@("$name.inf","$name.cat")
    if($name -eq 'PhaseAudio'){$allowed+='PhaseAudio.dll'}
    if(Get-ChildItem -LiteralPath $folder -Force | Where-Object { $_.Name -notin $allowed -or $_.PSIsContainer -or $_.LinkType }){
        throw "Unexpected file or directory in lab package $name"
    }
    $inf=Join-Path $folder "$name.inf"
    Copy-Item -LiteralPath "$PSScriptRoot\$name.inx" -Destination $inf
    if($name -eq 'PhaseAudio'){Copy-Item -LiteralPath $engine -Destination $folder}
    & $stamp -f $inf -a $nt
    if($LASTEXITCODE){throw "StampInf failed for $name"}
    # Check the lab target separately. A valid INF could still bind to the wrong device.
    $lines=Get-Content -LiteralPath $inf
    $model=if($name -eq 'PhaseAudio'){'%Label%=Install,SWC\VEN_PHASE&CID_PARAMETRICEQ'}else{'%Label%=Speaker,ROOT\sysvad_ComponentizedAudioSample'}
    $models=@($lines | Where-Object {$_ -match '^\s*[^;\[]+\s*=\s*[^,]+,\s*[^,]*\\'})
    if($models.Count -ne 1 -or $models[0] -ne $model -or $lines -notcontains ('Class="'+$clsid+'"')){
        throw "Unexpected target or registration in $name"
    }
    & $verify /h $inf
    if($LASTEXITCODE){throw "InfVerif failed for $name"}
    & $catalog "/driver:$folder" "/os:10_NI_$target,10_GE_$target"
    if($LASTEXITCODE -or !(Test-Path -LiteralPath "$folder\$name.cat")){throw "Inf2Cat failed for $name"}
    "PASS $name $target unsigned lab package"
}
# Isolate COM resolution from both the build directory and the driver catalogs.
$test=Join-Path $root 'activation'
[IO.Directory]::CreateDirectory($test)|Out-Null
Copy-Item -LiteralPath "$PSScriptRoot\TestActivation.manifest","$root\CheckAudio.exe","$root\Trial.exe","$root\package\PhaseAudio\PhaseAudio.dll" -Destination $test
Push-Location $test
try {
    $extra=if($ProbeOutput){'--probe-output'}
    # The check proves the class is absent before and after. It cannot while
    # Phase is attached to an output on this PC.
    if(Test-Path -LiteralPath 'HKLM:\SOFTWARE\Classes\CLSID\{D1407EA2-6804-4A65-99A5-47ED1B2488BC}'){
        Write-Warning 'SKIPPED private COM activation: Phase is attached on this PC. Undo it before relying on a package.'
    }else{
        & .\CheckAudio.exe --activation $extra
        if($LASTEXITCODE){throw 'Private COM activation or cleanup failed'}
    }
    & .\Trial.exe --offline
    if($LASTEXITCODE){throw 'Packaged engine render check failed'}
} finally { Pop-Location }
