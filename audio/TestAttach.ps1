# Rehearses Attach.ps1 on a made-up output under HKCU and a temporary folder.
# Never reads or changes a real output. Cleans up only the keys and files it made.
param([string]$Engine)
$ErrorActionPreference='Stop'
if(!$Engine){$Engine="$PSScriptRoot\..\bin\audio\trial\PhaseAudio.dll"}
Set-StrictMode -Version Latest
$name="PhaseAttachTest-$PID"
$root="Software\$name"
$temp=Join-Path ([IO.Path]::GetTempPath()) $name
$id='{11111111-2222-3333-4444-555555555555}'
$maker='{697DA8EE-64F9-4096-BEBC-7C1C42CC2876}'
$set='{d04e05a6-594b-4fb6-a80d-01af5eed7d1d}'
$phase='{D1407EA2-6804-4A65-99A5-47ED1B2488BC}'
$hkcu=[Microsoft.Win32.Registry]::CurrentUser
$fx="$root\Render\$id\FxProperties"
function Put([string]$Path,[string]$Name,$Value,[string]$Kind='String'){
    $k=$hkcu.CreateSubKey($Path)
    try{$k.SetValue($Name,$Value,[Microsoft.Win32.RegistryValueKind]$Kind)}finally{$k.Dispose()}
}
function Value([string]$Path,[string]$Name){
    $k=$hkcu.OpenSubKey($Path);if(!$k){return $null}
    try{$k.GetValue($Name)}finally{$k.Dispose()}
}
function Dump([string]$Path=$root){
    $k=$hkcu.OpenSubKey($Path)
    try{
        "[$Path]"
        foreach($n in ($k.GetValueNames() | Sort-Object)){
            $v=$k.GetValue($n);if($v -is [byte[]]){$v=[BitConverter]::ToString($v)}
            "$n|$($k.GetValueKind($n))|$($v -join ';')"
        }
        foreach($n in ($k.GetSubKeyNames() | Sort-Object)){Dump "$Path\$n"}
    }finally{$k.Dispose()}
}
function Clear-Keys([string]$Path){
    # Leaf first, confined to this run's own test key.
    if($Path -ne $root -and !$Path.StartsWith("$root\")){throw 'Outside the test key'}
    $k=$hkcu.OpenSubKey($Path);if(!$k){return}
    try{$subs=$k.GetSubKeyNames()}finally{$k.Dispose()}
    foreach($n in $subs){Clear-Keys "$Path\$n"}
    $hkcu.DeleteSubKey($Path)
}
function Run([string]$Stage,[hashtable]$More=@{}){
    & "$PSScriptRoot\Attach.ps1" -Stage $Stage -Endpoint $id -Engine $Engine -TestRoot $root -TestFolder $temp @More
}
function Refuses([string]$Like,[scriptblock]$Do){
    try{$null=& $Do}catch{
        if($_.Exception.Message -notlike $Like){throw "Wrong refusal: $($_.Exception.Message)"}
        return
    }
    throw "Accepted: $Like"
}
function Same([string]$What){
    $diff=@(Compare-Object $original @(Dump))
    if($diff){throw "$What left a difference: $($diff | ForEach-Object {$_.SideIndicator+$_.InputObject})"}
    if(Test-Path -LiteralPath "$temp\engine"){throw "$What left engine files"}
    if(Test-Path -LiteralPath "$temp\records\undo.json"){throw "$What left its undo record"}
}
try{
    # Shaped like the laptop's speakers: APO in both slots, Dolby between them.
    Put "$root\Render\$id" 'DeviceState' 1 'DWord'
    Put "$root\Render\$id\Properties" '{a45c254e-df1c-4efd-8020-67d146a850e0},2' 'Test speakers'
    Put $fx "$set,5" '{EACD2258-FCAC-4FF4-B36D-419E924A6D79}'
    Put $fx "$set,6" '{0EBD8606-17BB-4AE7-AD76-E86F99A425E9}'
    Put $fx "$set,7" '{EC1CC9CE-FAED-4822-828A-82A81A6F018F}'
    Put $fx "$maker,100" 'SWD\DRIVERENUM\TEST'
    Put $fx '{d3993a3f-99c2-4402-b5ec-a92a0367664b},5' ([string[]]@('{C18E2F7E-933D-4965-B7D1-1EEF228D2AF3}','{4780004E-7133-41D8-8C74-660DADD2C0EE}')) 'MultiString'
    Put "$fx\{45da5c30-2837-4ac4-b1e2-50acc3865974}\User" 'vendor,1' ([byte[]](1,2,3)) 'Binary'
    Put "$root\Child APOs\$id" "$set,5" '{0EBD8605-17BB-4AE7-AD76-E86F99A425E9}'
    Put "$root\Child APOs\$id" "$set,7" $maker
    Put "$root\Classes\CLSID" 'keep' 'me'
    Put "$root\Classes\AudioEngine\AudioProcessingObjects" 'keep' 'me'
    # Another output must never change.
    Put "$root\Render\{99999999-2222-3333-4444-555555555555}\FxProperties" "$set,5" '{EACD2258-FCAC-4FF4-B36D-419E924A6D79}'
    $original=@(Dump)

    $null=Run Plan;Same 'Plan'
    Refuses 'No undo record*' {Run Undo}

    $null=Run Attach
    if((Value $fx "$set,5") -ne $phase -or (Value $fx "$set,7") -ne $maker){throw 'Wrong slots after attach'}
    if((Value $fx "$set,6") -ne '{0EBD8606-17BB-4AE7-AD76-E86F99A425E9}'){throw 'The middle effect changed'}
    if((Value "$root\Classes\CLSID\$phase\InprocServer32" '') -ne "$temp\engine\PhaseAudio.dll"){throw 'Wrong engine path'}
    Refuses '*Run Undo first*' {Run Attach}
    # The editor and Windows will have stored settings by the time of an undo.
    Put "$fx\$phase\User" "$phase,2" ([byte[]](1..24)) 'Binary'
    Put "$fx\$phase\Volatile" 'x' 1 'DWord'
    $null=Run Undo;Same 'Attach then undo'
    'PASS attach, then undo, restores every value, key and file'

    foreach($step in 'record','keys','files','class','last','stream'){
        Refuses '*failed and was undone*' {Run Attach @{FailAt=$step}}
        Same "Failure after $step"
        # A crash or power cut gets no rollback. A later undo must still work.
        Refuses 'Injected*' {Run Attach @{FailAt=$step;NoRollback=$true}}
        $null=Run Undo;Same "Crash after $step"
    }
    'PASS failure or crash after each of 6 steps recovers completely'

    # Windows can keep the engine file open until audio restarts.
    $null=Run Attach
    $hold=[IO.File]::Open("$temp\engine\PhaseAudio.dll",'Open','Read','Read')
    try{Refuses '*still holds the engine file*' {Run Undo}}finally{$hold.Dispose()}
    if((Value $fx "$set,5") -ne '{EACD2258-FCAC-4FF4-B36D-419E924A6D79}'){throw 'Sound was not restored first'}
    $null=Run Undo;Same 'Undo after the file was in use'
    'PASS original effects return first, even while the engine file is in use'

    # Someone runs APO's own tool while attached. Keep their choice and say so.
    $null=Run Attach
    Put $fx "$set,7" '{AAAAAAAA-2222-3333-4444-555555555555}'
    if("$(Run Undo)" -notmatch 'NOTE newer settings.*AAAAAAAA.*PASS'){throw 'Kept a newer choice silently'}
    if((Value $fx "$set,7") -ne '{AAAAAAAA-2222-3333-4444-555555555555}'){throw 'Overwrote a newer choice'}
    Put $fx "$set,7" '{EC1CC9CE-FAED-4822-828A-82A81A6F018F}'
    Same 'Undo after another tool'
    # A driver update resets both slots to the maker's. Undo must still finish,
    # and must not put half of Equalizer APO back.
    $null=Run Attach
    Put $fx "$set,5" '{0EBD8605-17BB-4AE7-AD76-E86F99A425E9}'
    if("$(Run Undo)" -notmatch 'NOTE newer settings.*PASS' -or (Value $fx "$set,7") -ne $maker){throw 'Undo fought a driver update'}
    Put $fx "$set,5" '{EACD2258-FCAC-4FF4-B36D-419E924A6D79}'
    Put $fx "$set,7" '{EC1CC9CE-FAED-4822-828A-82A81A6F018F}'
    Same 'Undo after a driver update'
    'PASS newer changes by another tool or driver are kept and reported'

    # The copy beside the engine can undo by itself, and removes itself.
    $null=Run Attach
    $null=& "$temp\engine\Attach.ps1" -Stage Undo -TestRoot $root -TestFolder $temp
    Same 'Undo from the copy beside the engine'
    'PASS undo works without this folder or the app'

    # Listen.ps1 hands the output back whichever way a session ends.
    $fake=@{Engine=$Engine;TestRoot=$root;TestFolder=$temp}
    function Session([string]$Expect,[int]$Owner,[double]$Minutes,[switch]$Done,[switch]$Keep,$Fixture=$fake){
        $s="$temp\session"
        foreach($f in "$s.log","$s.done"){if(Test-Path -LiteralPath $f){[IO.File]::Delete($f)}}
        if($Done){[IO.File]::WriteAllText("$s.done",$(if($Keep){'keep'}else{''}))}
        & "$PSScriptRoot\Listen.ps1" -Hold -Endpoint $id -Owner $Owner -Session $s -Minutes $Minutes -Test $Fixture
        $log=[IO.File]::ReadAllText("$s.log")
        if($log -notmatch $Expect -or $log -notmatch '(?m)^END'){throw "Wrong session log: $log"}
        if($Keep){
            if((Value $fx "$set,5") -ne $phase){throw 'Did not stay attached'}
            $null=Run Undo
        }
        Same "Session: $Expect"
    }
    Session '(?s)READY.*Phase stays on' $PID 5 -Done -Keep
    Session '(?s)READY.*Undoing: finished.*PASS' $PID 5 -Done
    $gone=Start-Process cmd.exe -ArgumentList '/c exit' -WindowStyle Hidden -PassThru;$gone.WaitForExit()
    Session '(?s)READY.*Undoing: the other script stopped.*PASS' $gone.Id 5
    Session '(?s)READY.*Undoing: time ran out.*PASS' $PID 0.02
    Session 'FAILED Attach failed and was undone' $PID 5 -Fixture ($fake+@{FailAt='class'})
    'PASS a session stays on only when told to, and restores when closed, abandoned, timed out or failed'

    # Unsafe starting points change nothing.
    function Unsafe([string]$Like,[string]$Path,[string]$Name,$Bad,[string]$Kind='String'){
        $k=$hkcu.OpenSubKey($Path,$true)
        $had=$k.GetValueNames() -contains $Name;$old=$k.GetValue($Name)
        $k.SetValue($Name,$Bad,[Microsoft.Win32.RegistryValueKind]$Kind)
        $before=@(Dump)
        Refuses $Like {Run Attach}
        if(Compare-Object $before @(Dump)){throw "Refusal changed settings: $Like"}
        if($had){$k.SetValue($Name,$old,[Microsoft.Win32.RegistryValueKind]$Kind)}else{$k.DeleteValue($Name)}
        $k.Dispose();Same "Refusal $Like"
    }
    Unsafe '*not active*' "$root\Render\$id" 'DeviceState' 8 'DWord'
    Unsafe '*not in both expected slots*' $fx "$set,5" '{0EBD8605-17BB-4AE7-AD76-E86F99A425E9}'
    Unsafe '*did not record*' "$root\Child APOs\$id" "$set,7" '!VALUE'
    Unsafe '*no longer registered*' "$root\Child APOs\$id" "$set,7" '{BBBBBBBB-2222-3333-4444-555555555555}'
    Unsafe '*several effects per slot*' $fx "$set,13" ([string[]]@('{0EBD8605-17BB-4AE7-AD76-E86F99A425E9}')) 'MultiString'
    Unsafe '*enhancements are off*' $fx '{1da5d803-d492-4edd-8c23-e0c0ffee7f0e},5' 1 'DWord'
    'PASS 6 unsafe starting points are refused without a change'
}finally{
    Clear-Keys $root
    foreach($f in 'engine\PhaseAudio.dll','engine\PhaseAudio.dll.log','engine\PhaseAudio.dll.now','engine\Attach.ps1','records\undo.json','records\last-undo.json','records\engine.log','session.log','session.done'){
        if(Test-Path -LiteralPath "$temp\$f"){[IO.File]::Delete("$temp\$f")}
    }
    foreach($d in "$temp\engine","$temp\records",$temp){if(Test-Path -LiteralPath $d){[IO.Directory]::Delete($d,$false)}}
}
