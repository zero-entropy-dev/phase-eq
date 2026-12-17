# Read-only by default. -Editor and -RenderFolder opt into SYSVAD profile writes.
#Requires -Version 7.2
param([Parameter(Mandatory)][ValidateSet('Before','Attached','Removed')][string]$Stage,$Baseline,
      [ValidateNotNullOrEmpty()][string]$RenderFolder,[switch]$Editor,[switch]$AfterExit)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot\GuestChecks.ps1"
if($AfterExit -and (!$RenderFolder -or $Editor)){throw 'AfterExit needs a render folder and the editor closed'}
if(($Editor -or $RenderFolder) -and $Stage -ne 'Attached'){throw 'Editor and render trials require Attached stage'}
$arch=[Runtime.InteropServices.RuntimeInformation]::OSArchitecture.ToString()
if($arch -notin 'Arm64','X64' -or [Environment]::OSVersion.Version.Build -lt 22621){throw 'Guest needs Windows 11 build 22621 or newer on ARM64 or x64'}
$directory="$PSScriptRoot\package"
$inf="$directory\PhaseAudio\PhaseAudio.inf"
$other="$directory\PhaseLab\PhaseLab.inf"
$model=if($arch -eq 'Arm64'){'NTarm64'}else{'NTamd64'}
if((Get-Content -LiteralPath $inf) -notcontains "[Models.$model.10.0...22621]" -or
   (Get-Content -LiteralPath $other) -notcontains "[Targets.$model.10.0...22621]"){throw 'Wrong kit architecture'}
$component=(Get-FileHash -LiteralPath $inf).Hash
$extension=(Get-FileHash -LiteralPath $other).Hash
$engine=(Get-FileHash -LiteralPath "$directory\PhaseAudio\PhaseAudio.dll").Hash

$devices=@(Get-CimInstance Win32_PnPEntity -Filter "PNPClass='MEDIA'" |
    Where-Object { $_.HardwareID -contains 'ROOT\sysvad_ComponentizedAudioSample' })
if($devices.Count -ne 1){throw 'Require exactly one componentized SYSVAD test device'}
$base=$devices[0]
$published=@(Get-ChildItem -LiteralPath "$env:windir\INF" -Filter 'oem*.inf' -File | ForEach-Object {
    [pscustomobject]@{Name=$_.Name;Hash=(Get-FileHash -LiteralPath $_.FullName).Hash}
})
$snapshot=[pscustomobject]@{
    Schema=2; Build="$component-$extension-$engine"; BaseId=$base.PNPDeviceID
    TargetCount=$devices.Count; Healthy=$base.ConfigManagerErrorCode -eq 0
    Drivers=$published
    Component=@($published | Where-Object Hash -eq $component | ForEach-Object Name)
    Extension=@($published | Where-Object Hash -eq $extension | ForEach-Object Name)
    Outputs=@(& "$PSScriptRoot\InspectOutputs.ps1" -TestParent $base.PNPDeviceID)
}
Test-PhaseStage $Stage $snapshot $Baseline
if(!$Editor -and !$RenderFolder){return}
$targetId=Get-PhaseTrialId $snapshot $Baseline
if($Editor){
    $editorPath="$PSScriptRoot\editor\PhaseEQ.dll"
    $dotnet="$env:ProgramFiles\dotnet\dotnet.exe"
    if(!(Test-Path -LiteralPath $dotnet -PathType Leaf)){throw 'Install the matching .NET 8 Desktop Runtime in the guest'}
    if(!$RenderFolder){
        & $dotnet $editorPath --sysvad-editor $targetId
        if($LASTEXITCODE){throw 'Editor failed. Check the guest profile and draft before continuing.'}
        'PASS editor closed with matching SYSVAD profile and draft. Audio not measured.'
        return
    }
}
if(!(Test-Path -LiteralPath $RenderFolder -PathType Container)){throw 'Require the SYSVAD render directory'}
$trial="$PSScriptRoot\activation\Trial.exe"
$pilot=10*(Get-Random -Minimum 600 -Maximum 901)
$measure=if($AfterExit){'--measure-held'}else{'--measure'}
$start=[datetime]::UtcNow
if($AfterExit){
    & $trial --after-exit $targetId $pilot
    if($LASTEXITCODE){throw 'After-exit render failed. Require the editor closed and the specified ten-band cut.'}
}elseif($Editor){
    & $dotnet $editorPath --sysvad-render $targetId $pilot
}else{
    & $trial --sysvad $targetId $pilot
}
if($LASTEXITCODE){throw 'SYSVAD render failed. Check the guest and flat profile before retrying.'}
# Wait for the driver to close the stream and finalize the WAV header.
$deadline=[datetime]::UtcNow.AddSeconds(15)
do {
    Start-Sleep -Milliseconds 500
    $files=@(Get-ChildItem -LiteralPath $RenderFolder -File -Filter 'STREAM_HOST_*.wav' |
        Where-Object { !$_.LinkType -and $_.LastWriteTimeUtc -ge $start })
    if($files.Count -gt 1){throw 'Ambiguous SYSVAD render. Stop other guest audio.'}
    if($files.Count -eq 1){
        $capture=$files[0]
        try{
            $handle=[IO.File]::Open($capture.FullName,'Open','Read','None')
            $handle.Dispose()
        }catch [IO.IOException]{continue}
        & $trial $measure $capture.FullName $pilot
        if($LASTEXITCODE){throw 'SYSVAD audio failed or incomplete. Inspect the captured WAV.'}
        $source=if($AfterExit){'held cut after exit'}elseif($Editor){'WPF editor'}else{'direct trial'}
        "PASS SYSVAD render sequence ($source). Recording $($capture.Name), SHA256 $((Get-FileHash -LiteralPath $capture.FullName).Hash)"
        return
    }
}while([datetime]::UtcNow -lt $deadline)
throw 'No finalized SYSVAD host WAV. Check render-file saving in the guest.'
