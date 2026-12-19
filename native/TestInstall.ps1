# Installs, sets up, removes and uninstalls for real, on a made-up output. It changes the
# machine and restarts its audio, so it only runs on GitHub's, which are thrown away after.
param([switch]$X64)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
if($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted'){throw 'Only for a throwaway GitHub machine. Nothing was changed.'}
$msi=(Resolve-Path "$PSScriptRoot\..\bin\installer\PhaseEQ-$(if($X64){'x64'}else{'arm64'}).msi").Path
$exe="$env:LOCALAPPDATA\Programs\PhaseEQ\PhaseEQ.exe"
$files="$env:ProgramFiles\Phase EQ";$notes="$env:ProgramData\Phase EQ";$kit="$env:ProgramFiles\Phase EQ Setup"
$id='{11111111-2222-3333-4444-555555555555}'
$phase='{D1407EA2-6804-4A65-99A5-47ED1B2488BC}'
$slots='{d04e05a6-594b-4fb6-a80d-01af5eed7d1d}'
$render='SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Render'
$audio='SOFTWARE\Microsoft\Windows\CurrentVersion\Audio'
$hklm=[Microsoft.Win32.Registry]::LocalMachine
function Value([string]$Path,[string]$Name){$k=$hklm.OpenSubKey($Path);if($k){try{$k.GetValue($Name)}finally{$k.Dispose()}}}
function Put([string]$Path,[string]$Name,$Value,[string]$Kind='String'){
    $k=$hklm.OpenSubKey($Path,[Microsoft.Win32.RegistryKeyPermissionCheck]::ReadWriteSubTree,[Security.AccessControl.RegistryRights]'ReadKey,SetValue')
    try{$k.SetValue($Name,$Value,[Microsoft.Win32.RegistryValueKind]$Kind)}finally{$k.Dispose()}
}
function Dump([string]$Path){
    $k=$hklm.OpenSubKey($Path);if(!$k){return "[$Path] missing"}
    try{
        "[$Path]"
        foreach($n in ($k.GetValueNames() | Sort-Object)){
            $v=$k.GetValue($n);if($v -is [byte[]]){$v=[BitConverter]::ToString($v)}
            "$n|$($k.GetValueKind($n))|$($v -join ';')"
        }
        foreach($n in ($k.GetSubKeyNames() | Sort-Object)){Dump "$Path\$n"}
    }finally{$k.Dispose()}
}
$dropped=$false # Windows may forget the made-up output when its audio restarts.
function State{if(!$dropped){Dump "$render\$id"};Dump $audio;Dump "SOFTWARE\Classes\CLSID\$phase";Dump "SOFTWARE\Classes\AudioEngine\AudioProcessingObjects"}
function Same([string]$What,$Was){
    $diff=@(Compare-Object $Was @(State))
    if($diff){$diff | Format-Table -AutoSize | Out-String | Write-Host;throw "$What did not leave Windows as it was"}
    foreach($path in $files,$notes,$kit){if(Test-Path -LiteralPath $path){Get-ChildItem -LiteralPath $path | Out-String | Write-Host;throw "$What left $path"}}
    "PASS $What"
}
function Start-Wait([string]$File,[string[]]$With){
    $p=Start-Process -FilePath $File -ArgumentList $With -PassThru
    if(!$p.WaitForExit(180000)){throw "$File $With is still running"}
    $p.ExitCode
}
function Msi([string]$What){
    $log="$env:RUNNER_TEMP\phase-$([guid]::NewGuid().ToString('N')).log"
    $code=Start-Wait "$env:windir\System32\msiexec.exe" @($What,"`"$msi`"",'/qn','/l*v',"`"$log`"")
    if($code -notin 0,1603){Get-Content $log -Tail 60 | Write-Host}
    $code
}
function Installed{
    $links=@('Programs','DesktopDirectory' | ForEach-Object {Join-Path ([Environment]::GetFolderPath($_)) 'Phase EQ.lnk'})
    $there=@($exe)+$links | ForEach-Object {[bool](Test-Path -LiteralPath $_)} | Select-Object -Unique
    if(@($there).Count -ne 1){throw 'Only part of Phase EQ is installed'}
    $there
}
function SetUp([string[]]$More=@()){
    $code=Start-Wait $exe (@('--setup',$id)+$More)
    if(Test-Path -LiteralPath "$kit\setup.log"){Get-Content -LiteralPath "$kit\setup.log" -Raw | Write-Host;[IO.File]::Delete("$kit\setup.log");[IO.Directory]::Delete($kit)}
    $code
}

# Running the script once loads its helper, which can add a key where Windows otherwise refuses.
try{& "$PSScriptRoot\..\audio\Attach.ps1" -Stage Plan -Endpoint $id -Engine "$PSScriptRoot\..\audio\Attach.ps1"}catch{"As expected: $($_.Exception.Message)"}
foreach($key in "$render\$id","$render\$id\Properties","$render\$id\FxProperties"){[PhaseTrial.Keys]::Create($true,$key)}
Put "$render\$id" 'DeviceState' 1 'DWord'
Put "$render\$id\Properties" '{a45c254e-df1c-4efd-8020-67d146a850e0},2' 'Test speakers'
Put "$render\$id\FxProperties" "$slots,7" '{697DA8EE-64F9-4096-BEBC-7C1C42CC2876}'
$before=@(State)
function On-Output{@(Dump "$render\$id\FxProperties") -contains "$slots,5|String|$phase"}

# The real Windows keys first, without restarting audio, so the output is sure to stay.
$engine=(Resolve-Path "$PSScriptRoot\..\bin\native$(if($X64){'-x64'})\parts\PhaseAudio.dll").Path
$null=& "$PSScriptRoot\..\audio\Attach.ps1" -Stage Setup -Endpoint $id -Engine $engine -AllowUnsigned
if(!(On-Output) -or (Value $audio 'DisableProtectedAudioDG') -ne 1){State | Write-Host;throw 'Setup did not reach the output'}
$null=& "$files\Attach.ps1" -Stage Undo -Forget
Same 'Setup and undo on the real Windows keys' $before

if((Msi '/i') -ne 0 -or !(Installed)){throw 'The install failed'}
Same 'Installing the app' $before
if((Msi '/x') -ne 0 -or (Installed)){throw 'The uninstall failed'}
Same 'Uninstalling without the engine' $before

if((Msi '/i') -ne 0 -or !(Installed)){throw 'The second install failed'}
if((Value $audio 'DisableProtectedAudioDG') -ne 1){
    if((SetUp) -eq 0){throw 'Setup changed a Windows setting without consent'}
    Same 'Setup without consent' $before
}
$code=SetUp @('--allow-unsigned')
if($code){throw "Setup failed ($code)"}
if((Value $audio 'DisableProtectedAudioDG') -ne 1 -or !(Test-Path -LiteralPath "$files\PhaseAudio.dll")){throw 'Setup is incomplete'}
$planned=@(([IO.File]::ReadAllText("$notes\undo.json") | ConvertFrom-Json).Outputs | Where-Object {$_.Endpoint -eq $id})
if($planned.Count -ne 1){throw 'The undo record does not list the output'}
if(!(On-Output)){
    # Only a missing output is excused. One that stayed must have Phase on it.
    $left=@(Dump "$render\$id\FxProperties")
    if($left[0] -notlike '* missing'){Dump "$render\$id" | Write-Host;throw 'Phase is not on the output'}
    $dropped=$true;$before=@($before | Select-Object -Skip ([array]::IndexOf($before,"[$audio]")))
    'NOTE Windows forgot the made-up output when its audio restarted'
}
if(Test-Path -LiteralPath $kit){throw 'Setup left its own files'}
foreach($path in $files,$notes,"$notes\undo.json"){
    foreach($rule in (Get-Acl -LiteralPath $path).Access){
        if($rule.IdentityReference.Value -like '*\Users' -and $rule.FileSystemRights -band [Security.AccessControl.FileSystemRights]'Write'){throw "Anyone can change $path"}
    }
}
'PASS setup on a made-up output'

# Without its record the engine can't be removed, so the app must stay.
[IO.File]::Move("$notes\undo.json","$notes\aside.json")
if((Msi '/x') -eq 0 -or !(Installed)){throw 'The app went and left the engine behind'}
[IO.File]::Move("$notes\aside.json","$notes\undo.json")
'PASS a failed removal keeps the app'

# It closes the open window, removes the engine, then the app.
$open=Start-Process -FilePath $exe -PassThru
Start-Sleep -Seconds 3
if((Msi '/x') -ne 0 -or (Installed)){throw 'The full uninstall failed'}
if(!$open.WaitForExit(1000)){throw 'The window stayed open'}
Same 'Uninstalling with the engine' $before
