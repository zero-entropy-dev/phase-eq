# Pack existing test artifacts. Never starts a native executable or reads a device.
#Requires -Version 7.2
param([switch]$X64)
$ErrorActionPreference='Stop'
$folder=if($X64){'audio-x64'}else{'audio'}
$root=Join-Path (Split-Path $PSScriptRoot -Parent) "bin/$folder"
$files=[ordered]@{'README.md'="$PSScriptRoot/Guest.md";'activation/eq-check.peq'="$root/editor/eq-check.peq"}
foreach($file in 'InspectOutputs.ps1','GuestChecks.ps1','Guest.ps1'){
    $files[$file]="$PSScriptRoot/$file"
}
foreach($file in 'PhaseEQ.dll','PhaseEQ.deps.json','PhaseEQ.runtimeconfig.json','PhaseLab.dll'){
    $files["editor/$file"]="$root/editor/$file"
}
foreach($file in 'PhaseAudio.dll','CheckAudio.exe','Trial.exe','TestActivation.manifest'){
    $files["activation/$file"]="$root/activation/$file"
}
foreach($file in 'PhaseAudio/PhaseAudio.inf','PhaseAudio/PhaseAudio.dll','PhaseAudio/phaseaudio.cat','PhaseLab/PhaseLab.inf','PhaseLab/phaselab.cat'){
    $files["package/$file"]="$root/package/$file"
}
$hashes=[ordered]@{}
foreach($key in $files.Keys){$hashes[$key]=(Get-FileHash -LiteralPath $files[$key]).Hash}
if($hashes['package/PhaseAudio/PhaseAudio.dll'] -ne $hashes['activation/PhaseAudio.dll'] -or
   $hashes['activation/PhaseAudio.dll'] -ne (Get-FileHash -LiteralPath "$root/PhaseAudio.dll").Hash -or
   $hashes['activation/CheckAudio.exe'] -ne (Get-FileHash -LiteralPath "$root/CheckAudio.exe").Hash -or
   $hashes['activation/Trial.exe'] -ne (Get-FileHash -LiteralPath "$root/Trial.exe").Hash){
    throw 'Build and packaged binaries differ. Rerun PackageLab.ps1.'
}
$machine=foreach($file in 'activation/PhaseAudio.dll','activation/CheckAudio.exe','activation/Trial.exe','editor/PhaseLab.dll'){
    $bytes=[IO.File]::ReadAllBytes($files[$file])
    [BitConverter]::ToUInt16($bytes,4+[BitConverter]::ToInt32($bytes,60))
}
if($machine[0] -ne $machine[1] -or $machine[0] -ne $machine[2] -or $machine[0] -ne $machine[3]){throw 'Mixed architectures'}
$arch=switch($machine[0]){0xaa64{'ARM64'} 0x8664{'x64'} default{throw 'Unsupported architecture'}}
$nt=if($arch -eq 'x64'){'amd64'}else{'arm64'}
if((Get-Content -LiteralPath $files['package/PhaseAudio/PhaseAudio.inf']) -notcontains "[Models.NT$nt.10.0...22621]" -or
   (Get-Content -LiteralPath $files['package/PhaseLab/PhaseLab.inf']) -notcontains "[Targets.NT$nt.10.0...22621]"){
    throw 'INF architecture mismatch'
}
$id=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes(($hashes | ConvertTo-Json -Compress)))).Substring(0,12)
$path=Join-Path $root "PhaseEQ-$arch-unsigned-$id.zip"
if(!(Test-Path -LiteralPath $path)){
    $zip=[IO.Compression.ZipFile]::Open($path,[IO.Compression.ZipArchiveMode]::Create)
    try{
        foreach($key in $files.Keys){
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,$files[$key],$key)
        }
    }finally{$zip.Dispose()}
}
$zip=[IO.Compression.ZipFile]::OpenRead($path)
try{
    if($zip.Entries.Count -ne $files.Count){throw 'Unexpected archive contents'}
    foreach($key in $files.Keys){
        $stream=$zip.GetEntry($key).Open()
        try{if((Get-FileHash -InputStream $stream).Hash -ne $hashes[$key]){throw "Mismatch in $key"}}
        finally{$stream.Dispose()}
    }
}finally{$zip.Dispose()}
"PASS $($files.Count) verified entries in $path"
