# Rehearses Attach.ps1 on a made-up output under HKCU and a temporary folder.
# Never reads or changes a real output. Cleans up only the keys and files it made.
param([string]$Engine)
$ErrorActionPreference='Stop'
if(!$Engine){$Engine="$PSScriptRoot\..\bin\audio\trial\PhaseAudio.dll"}
# Windows looks for a registered relative path in System32, so a pretend effect needs the whole one.
$Engine=(Resolve-Path -LiteralPath $Engine).ProviderPath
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
    Put "$root\Audio" 'DisableProtectedAudioDG' 1 'DWord'
    function Register-Apo{
        foreach($c in '{EACD2258-FCAC-4FF4-B36D-419E924A6D79}','{EC1CC9CE-FAED-4822-828A-82A81A6F018F}'){
            Put "$root\Classes\CLSID\$c" '' 'EqualizerAPO'
            Put "$root\Classes\AudioEngine\AudioProcessingObjects\$c" 'FriendlyName' 'EqualizerAPO'
        }
    }
    function Unregister-Apo{
        foreach($c in '{EACD2258-FCAC-4FF4-B36D-419E924A6D79}','{EC1CC9CE-FAED-4822-828A-82A81A6F018F}'){
            Clear-Keys "$root\Classes\CLSID\$c";Clear-Keys "$root\Classes\AudioEngine\AudioProcessingObjects\$c"
        }
    }
    Register-Apo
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
    Unsafe '*did not record*' "$root\Child APOs\$id" "$set,7" '!KEY'
    Unsafe '*no longer registered*' "$root\Child APOs\$id" "$set,7" '{BBBBBBBB-2222-3333-4444-555555555555}'
    Unsafe '*several effects per slot*' $fx "$set,13" ([string[]]@('{0EBD8605-17BB-4AE7-AD76-E86F99A425E9}')) 'MultiString'
    Unsafe '*enhancements are off*' $fx '{1da5d803-d492-4edd-8c23-e0c0ffee7f0e},5' 1 'DWord'
    Unsafe '*does not accept unsigned*' "$root\Audio" 'DisableProtectedAudioDG' 0 'DWord'
    'PASS 7 unsafe starting points are refused without a change'

    # An attachment made by the previous script must still come off.
    $null=Run Attach
    $file="$temp\records\undo.json"
    function Set-OldRecord([int]$Schema,[string]$Previous=''){
        $o=([IO.File]::ReadAllText($file) | ConvertFrom-Json).Outputs[0]
        $old=[pscustomobject]@{Schema=$Schema;Endpoint=$o.Endpoint;Output=$o.Output;Slots=@($o.Slots);Snapshot=@($o.Snapshot)}
        if($Schema -eq 1){$old.Slots=@($old.Slots | Select-Object Name,Before,After)}
        if($Schema -eq 3){$old | Add-Member Previous $Previous}
        [IO.File]::WriteAllText($file,($old | ConvertTo-Json -Depth 5))
    }
    Set-OldRecord 1
    $null=Run Undo;Same 'Undo of an older record'
    'PASS an older undo record still restores the output'

    function Drop([string]$Path,[string]$Name){
        $k=$hkcu.OpenSubKey($Path,$true)
        try{$k.DeleteValue($Name,$false)}finally{$k.Dispose()}
    }
    # Equalizer APO is uninstalled while Phase stays. Its uninstaller takes its records,
    # its registration and the Windows setting, but can't see an output Phase holds.
    function Remove-ApoFirst([string]$What,$Stream,$Middle,$Last){
        $before=@{}
        foreach($n in 5,6,7){$before[$n]=Value $fx "$set,$n"}
        $k=$hkcu.OpenSubKey("$root\Child APOs\$id")
        $child=@{}
        try{foreach($n in $k.GetValueNames()){$child[$n]=$k.GetValue($n)}}finally{$k.Dispose()}
        foreach($case in @('plain','allowed again','engine in use')+@(if($Stream){'earliest record','driver update'})){
            $null=Run Attach
            $want=$Stream;$note='NOTE Equalizer APO is no longer on this PC.*PASS'
            # The earliest records don't say what the maker had there, so the slot is emptied.
            if($case -eq 'earliest record'){Set-OldRecord 2;$want=$null}
            Clear-Keys "$root\Child APOs\$id";Unregister-Apo;Drop "$root\Audio" 'DisableProtectedAudioDG'
            if($case -eq 'allowed again'){
                # What the app does once the person agrees. Undo takes the setting away again.
                $null=Run Setup @{AllowUnsigned=$true}
                if((Value "$root\Audio" 'DisableProtectedAudioDG') -ne 1){throw "${What}: the Windows setting did not come back"}
            }elseif($case -eq 'driver update'){
                # A new driver takes the slot back. Setting up again must not revive the missing effects.
                Put $fx "$set,5" $Stream
                $null=Run Setup @{AllowUnsigned=$true};$note='PASS'
                if((Value $fx "$set,5") -ne $phase -or (Value $fx "$set,7") -ne $Last){throw "${What}: setup after a driver update went wrong"}
            }elseif($case -eq 'engine in use'){
                $hold=[IO.File]::Open("$temp\engine\PhaseAudio.dll",'Open','Read','Read')
                try{Refuses '*still holds the engine file*' {Run Undo}}finally{$hold.Dispose()}
            }
            $said="$(& "$temp\engine\Attach.ps1" -Stage Undo -TestRoot $root -TestFolder $temp)"
            $now=@(5,6,7 | ForEach-Object {Value $fx "$set,$_"}) -join '|'
            if($now -ne (@($want,$Middle,$Last) -join '|')){throw "$What, ${case}: wrong effects after both left: $now"}
            if($said -notmatch $note -or $said -match 'newer settings'){throw "$What, ${case}: $said"}
            if($null -ne (Value "$root\Audio" 'DisableProtectedAudioDG')){throw "$What, ${case}: the Windows setting stayed"}
            foreach($n in 5,6,7){if($null -eq $before[$n]){Drop $fx "$set,$n"}else{Put $fx "$set,$n" $before[$n]}}
            foreach($n in $child.Keys){Put "$root\Child APOs\$id" $n $child[$n]}
            Register-Apo;Put "$root\Audio" 'DisableProtectedAudioDG' 1 'DWord'
            Same "$What, $case"
        }
    }
    $first='{0EBD8605-17BB-4AE7-AD76-E86F99A425E9}'
    # Only an effect that still exists goes back.
    Remove-ApoFirst 'Maker effect gone' $null (Value $fx "$set,6") $maker
    Put $fx "$first,100" 'SWD\DRIVERENUM\TEST'
    $original=@(Dump)
    Remove-ApoFirst 'Speakers' $first (Value $fx "$set,6") $maker
    Drop $fx "$first,100"
    $original=@(Dump)
    'PASS removing Equalizer APO first leaves the maker effects, not missing ones'

    # More outputs: headphones without Equalizer APO, an unplugged speaker with it,
    # a hands-free half and one with its enhancements off.
    $apo='{EACD2258-FCAC-4FF4-B36D-419E924A6D79}'
    $id2='{22222222-2222-3333-4444-555555555555}';$id3='{33333333-2222-3333-4444-555555555555}'
    $id4='{44444444-2222-3333-4444-555555555555}';$id5='{55555555-2222-3333-4444-555555555555}'
    $fx2="$root\Render\$id2\FxProperties";$fx3="$root\Render\$id3\FxProperties"
    $fx4="$root\Render\$id4\FxProperties";$fx5="$root\Render\$id5\FxProperties"
    foreach($o in @($id2,1,'Test headphones'),@($id3,8,'Test unplugged'),@($id4,1,'Test calls'),@($id5,1,'Test refused')){
        Put "$root\Render\$($o[0])" 'DeviceState' $o[1] 'DWord'
        Put "$root\Render\$($o[0])\Properties" '{a45c254e-df1c-4efd-8020-67d146a850e0},2' $o[2]
        Put "$root\Render\$($o[0])\FxProperties" "$set,7" $maker
    }
    Put $fx3 "$set,5" $apo
    Put $fx3 "$set,7" '{EC1CC9CE-FAED-4822-828A-82A81A6F018F}'
    Put "$root\Child APOs\$id3" "$set,7" '!VALUE'
    Put "$root\Render\$id4\Properties" '{b3f8fa53-0004-438e-9003-51a46e139bfc},39' '{1}.BTHENUM\{0000111E-0000-1000-8000-00805F9B34FB}_TEST'
    Put $fx5 '{1da5d803-d492-4edd-8c23-e0c0ffee7f0e},5' 1 'DWord'
    $original=@(Dump)
    function Add-All([string]$Named='',[hashtable]$More=@{},[string]$Script="$PSScriptRoot\Attach.ps1"){
        & $Script -Stage Add -Endpoint $Named -TestRoot $root -TestFolder $temp @More
    }
    function Unchanged([string]$What,$Was){
        $diff=@(Compare-Object $Was @(Dump))
        if($diff){throw "$What changed: $($diff | ForEach-Object {$_.SideIndicator+$_.InputObject})"}
    }
    function Held{@(([IO.File]::ReadAllText($file) | ConvertFrom-Json).Outputs | ForEach-Object {$_.Endpoint}) -join ','}
    Refuses 'No undo record*' {Add-All $id2}
    $null=Run Attach
    Put "$fx\$phase\User" "$phase,2" ([byte[]](1..24)) 'Binary'
    $attached=@(Dump)
    if("$(& "$PSScriptRoot\Attach.ps1" -Stage Plan -Endpoint $id2 -TestRoot $root -TestFolder $temp)" -notmatch 'Joins: Test speakers.*PASS ready'){throw 'No plan to add an output'}
    Unchanged 'Plan' $attached
    # The app runs the copy beside the engine.
    $said="$(Add-All $id2 @{} "$temp\engine\Attach.ps1")"
    if($said -notmatch 'SKIPPED Test refused.*enhancements are off' -or $said -notmatch 'PASS Phase added to 2 outputs' -or (Held) -ne "$id,$id2,$id3"){throw "Wrong outputs added: $said"}
    if((Value $fx2 "$set,5") -ne $phase -or (Value $fx2 "$set,7") -ne $maker){throw 'Phase did not join the headphones'}
    if((Value $fx3 "$set,5") -ne $phase -or $null -ne (Value $fx3 "$set,7")){throw 'Phase did not join the unplugged speaker'}
    if($null -ne (Value $fx4 "$set,5") -or $null -ne (Value $fx5 "$set,5")){throw 'Phase joined calls or a refused output'}
    if(@(Value "$fx\$phase\User" "$phase,2").Count -ne 24 -or (Value $fx "$set,5") -ne $phase){throw 'The first output lost its curve'}
    $all=@(Dump)
    if("$(Add-All)" -notmatch 'added to 0 outputs.*On 3 in all'){throw 'Added an output twice'}
    Unchanged 'A second add' $all
    Put "$fx2\$phase\User" "$phase,2" ([byte[]](1..24)) 'Binary'
    $null=& "$temp\engine\Attach.ps1" -Stage Undo -TestRoot $root -TestFolder $temp
    Same 'Add, then undo'
    # A refused output says so, and the others are still set up.
    $null=Run Attach
    Refuses '*was not added and is unchanged*enhancements are off*' {Add-All $id5}
    if((Held) -ne "$id,$id2,$id3"){throw 'One refusal blocked the other outputs'}
    $null=Run Undo;Same 'Undo after a refused output'
    'PASS one setup covers connected and unplugged outputs, and one undo restores them all'

    # One output at a time here. Another without the failing step would still succeed.
    Put "$root\Render\$id3" 'DeviceState' 2 'DWord'
    $original=@(Dump)
    foreach($step in 'record','keys','modes','stream'){
        $null=Run Attach
        Put "$fx\$phase\User" "$phase,2" ([byte[]](1..24)) 'Binary'
        $attached=@(Dump)
        Refuses '*was not added and is unchanged: Injected*' {Add-All $id2 @{FailAt=$step}}
        Unchanged "Failed add after $step" $attached
        if((Held) -ne $id){throw "Wrong record after a failed add at $step"}
        Refuses 'Injected*' {Add-All $id2 @{FailAt=$step;NoRollback=$true}}
        $null=Run Undo;Same "Crash in an add after $step"
        # Setting up again after a crash finishes the job.
        $null=Run Attach
        Refuses 'Injected*' {Add-All $id2 @{FailAt=$step;NoRollback=$true}}
        $null=Add-All $id2
        if((Held) -ne "$id,$id2" -or (Value $fx2 "$set,5") -ne $phase){throw "Add did not recover after $step"}
        $null=Run Undo;Same "Recovery after $step"
    }
    Put "$root\Render\$id3" 'DeviceState' 8 'DWord'
    $original=@(Dump)
    'PASS a failed add changes nothing, and a crash after each of 4 steps can be undone or finished'

    # A driver update takes Phase off one output. Adding again respects its new effect.
    $dolby='{0EBD8605-17BB-4AE7-AD76-E86F99A425E9}'
    $null=Run Attach;$null=Add-All
    Put $fx2 "$set,5" $dolby
    $null=Add-All $id2
    if((Value $fx2 "$set,5") -ne $phase){throw 'Phase did not return after a driver update'}
    $null=Run Undo
    if((Value $fx2 "$set,5") -ne $dolby){throw 'Undo lost the new driver effect'}
    # The list of ordinary streams stays with the newer driver's effect.
    Drop $fx2 "$set,5";Drop $fx2 '{d3993a3f-99c2-4402-b5ec-a92a0367664b},5'
    Same 'Driver update on one of several outputs'
    # An attachment from the one-output script, cut short while leaving headphones.
    $null=Run Attach
    Set-OldRecord 3 $id2
    Put "$fx2\$phase\User" "$phase,2" ([byte[]](1..24)) 'Binary'
    $null=Add-All $id2
    if((Held) -ne "$id,$id2,$id3" -or $null -ne (Value "$fx2\$phase\User" "$phase,2")){throw 'The one-output record was not taken over'}
    $null=Run Undo;Same 'Undo after taking over an older record'
    $null=Run Attach
    Set-OldRecord 3 $id2
    Put "$fx2\$phase\User" "$phase,2" ([byte[]](1..24)) 'Binary'
    $null=Run Undo;Same 'Undo of an older unfinished move'
    # Pairing again deletes an output. Undo must still restore the rest.
    $null=Run Attach;$null=Add-All
    Clear-Keys "$root\Render\$id3"
    if("$(Run Undo)" -notmatch 'NOTE Windows no longer has Test unplugged.*PASS'){throw 'A missing output was not reported'}
    if((Value $fx "$set,5") -ne $apo -or $null -ne (Value $fx2 "$set,5") -or (Test-Path -LiteralPath $file)){throw 'A missing output stopped the undo'}
    foreach($o in $id2,$id4,$id5){Clear-Keys "$root\Render\$o"}
    Clear-Keys "$root\Child APOs\$id3"
    'PASS driver updates, older records and missing outputs are handled'

    # Shaped like Bluetooth headphones: APO filled a last slot that was empty.
    $apoLast='{EC1CC9CE-FAED-4822-828A-82A81A6F018F}'
    $middle=Value $fx "$set,6"
    Put $fx "$set,6" '{13AB3EBD-137E-4903-9D89-60BE8277FD17}'
    Put "$root\Child APOs\$id" "$set,5" '{C9453E73-8C5C-4463-9984-AF8BAB2F5447}'
    Put "$root\Child APOs\$id" "$set,7" '!VALUE'
    $original=@(Dump)
    if("$(Run Plan)" -notmatch "$apoLast -> empty"){throw 'Plan hid the emptied slot'}
    $null=Run Attach
    if((Value $fx "$set,5") -ne $phase -or $null -ne (Value $fx "$set,7")){throw 'Equalizer APO is still on the headphones'}
    if((Value $fx "$set,6") -ne '{13AB3EBD-137E-4903-9D89-60BE8277FD17}'){throw 'The middle effect changed'}
    $null=& "$temp\engine\Attach.ps1" -Stage Undo -TestRoot $root -TestFolder $temp
    Same 'Headphones attach then undo'
    foreach($step in 'record','keys','files','class','last','stream'){
        Refuses '*failed and was undone*' {Run Attach @{FailAt=$step}}
        Same "Headphones failure after $step"
        Refuses 'Injected*' {Run Attach @{FailAt=$step;NoRollback=$true}}
        $null=Run Undo;Same "Headphones crash after $step"
    }
    $null=Run Attach
    Put $fx "$set,7" '{AAAAAAAA-2222-3333-4444-555555555555}'
    if("$(Run Undo)" -notmatch 'NOTE newer settings.*AAAAAAAA.*PASS' -or (Value $fx "$set,7") -notlike '{AAAAAAAA*'){throw 'Overwrote a newer headphone effect'}
    Put $fx "$set,7" $apoLast
    Same 'Headphones undo after another tool'
    Remove-ApoFirst 'Headphones' $null '{13AB3EBD-137E-4903-9D89-60BE8277FD17}' $null
    Put $fx "$set,6" $middle
    'PASS an empty last slot is emptied for Phase, then Equalizer APO is restored'

    # Bluetooth through the laptop's own audio chip: APO in slots 5 and 6, the maker in 7.
    $chip='{7B51F67F-7354-481D-8D44-DE3E3818839A}'
    Put $fx "$set,6" $apoLast
    Put $fx "$set,7" $maker
    Put $fx "$chip,100" 'SWD\DRIVERENUM\TEST'
    Put "$root\Child APOs\$id" "$set,5" '!VALUE'
    Put "$root\Child APOs\$id" "$set,6" $chip
    Put "$root\Child APOs\$id" "$set,7" $maker
    $original=@(Dump)
    $null=Run Attach
    if((Value $fx "$set,5") -ne $phase -or (Value $fx "$set,6") -ne $chip -or (Value $fx "$set,7") -ne $maker){throw 'Wrong slots on the chip headphones'}
    $null=& "$temp\engine\Attach.ps1" -Stage Undo -TestRoot $root -TestFolder $temp
    Same 'Chip headphones attach then undo'
    foreach($step in 'record','keys','files','class','last','stream'){
        Refuses '*failed and was undone*' {Run Attach @{FailAt=$step}}
        Same "Chip headphones failure after $step"
        Refuses 'Injected*' {Run Attach @{FailAt=$step;NoRollback=$true}}
        $null=Run Undo;Same "Chip headphones crash after $step"
    }
    Remove-ApoFirst 'Chip headphones' $null $chip $maker
    Unsafe '*not in both expected slots*' $fx "$set,7" $apoLast
    Unsafe '*did not record*' "$root\Child APOs\$id" "$set,6" '!KEY'
    Drop $fx "$chip,100"
    Put $fx "$set,6" $middle
    'PASS Equalizer APO in the middle slot is swapped for the maker effect, then restored'

    # The same output on a PC that never had Equalizer APO.
    $modes='{d3993a3f-99c2-4402-b5ec-a92a0367664b},5'
    $default='{C18E2F7E-933D-4965-B7D1-1EEF228D2AF3}'
    $dolby='{0EBD8605-17BB-4AE7-AD76-E86F99A425E9}'
    Clear-Keys "$root\Child APOs";Unregister-Apo
    Drop "$root\Render\{99999999-2222-3333-4444-555555555555}\FxProperties" "$set,5"
    Put $fx "$set,7" $maker
    function Rehearse([string]$What,[string[]]$Steps,[string]$ModesAfter){
        $null=Run Plan;Same "$What plan"
        $later="$(Value $fx "$set,6")|$(Value $fx "$set,7")"
        $null=Run Attach
        if((Value $fx "$set,5") -ne $phase){throw "${What}: Phase is not in the stream slot"}
        if("$(Value $fx "$set,6")|$(Value $fx "$set,7")" -ne $later){throw "${What}: a later effect changed"}
        if((@(Value $fx $modes) -join ';') -ne $ModesAfter){throw "${What}: wrong stream kinds"}
        Put "$fx\$phase\User" "$phase,2" ([byte[]](1..24)) 'Binary'
        $null=& "$temp\engine\Attach.ps1" -Stage Undo -TestRoot $root -TestFolder $temp
        Same "$What attach then undo"
        foreach($step in $Steps){
            Refuses '*failed and was undone*' {Run Attach @{FailAt=$step}}
            Same "$What failure after $step"
            Refuses 'Injected*' {Run Attach @{FailAt=$step;NoRollback=$true}}
            $null=Run Undo;Same "$What crash after $step"
        }
    }
    $steps='record','keys','files','class'
    Put $fx "$set,5" $dolby
    $original=@(Dump)
    Rehearse 'Maker effect' ($steps+'stream') "$default;{4780004E-7133-41D8-8C74-660DADD2C0EE}"
    Drop $fx "$set,5";Drop $fx $modes
    $original=@(Dump)
    Rehearse 'Empty slot' ($steps+'modes','stream') $default

    # What the installed app runs, on a PC that never had an unsigned effect.
    $setting='DisableProtectedAudioDG'
    Put "$root\Render\$id2" 'DeviceState' 8 'DWord'
    Put "$root\Render\$id2\Properties" '{a45c254e-df1c-4efd-8020-67d146a850e0},2' 'Test headphones'
    Put $fx2 "$set,7" $maker
    # Anyone may have made the folder first, and left it open to everyone.
    [IO.Directory]::CreateDirectory("$temp\records")|Out-Null
    $null=& "$env:windir\System32\icacls.exe" "$temp\records" /grant '*S-1-1-0:(OI)(CI)F'
    if($LASTEXITCODE){throw 'Could not open the test folder'}
    $null=Run Setup @{AllowUnsigned=$true}
    $me=[Security.Principal.WindowsIdentity]::GetCurrent().User.Value
    foreach($path in "$temp\records","$temp\records\undo.json"){
        foreach($rule in (Get-Acl -LiteralPath $path).GetAccessRules($true,$true,[Security.Principal.SecurityIdentifier])){
            if($rule.IdentityReference.Value -notin 'S-1-5-32-544','S-1-5-18',$me -and $rule.FileSystemRights -ne 'ReadAndExecute, Synchronize'){
                throw "Others can change ${path}: $($rule.IdentityReference) $($rule.FileSystemRights)"
            }
        }
    }
    $null=Run Undo @{Forget=$true}
    'PASS only administrators can change the undo record'
    foreach($before in $null,0,1){
        $label="Setting $(if($null -eq $before){'missing'}else{$before})"
        Drop "$root\Audio" $setting
        if($null -ne $before){Put "$root\Audio" $setting $before 'DWord'}
        $original=@(Dump)
        if($before -ne 1){
            Refuses '*does not accept unsigned*' {Run Setup};Same "$label without consent"
            Refuses '*does not accept unsigned*' {Run Plan};Same "$label plan"
        }
        $null=Run Plan @{AllowUnsigned=$true};Same "$label plan with consent"
        $null=Run Setup @{AllowUnsigned=$true}
        if((Value "$root\Audio" $setting) -ne 1 -or (Held) -ne "$id,$id2"){throw "${label}: setup is incomplete"}
        $all=@(Dump)
        $null=Run Setup;Unchanged "${label}: a second setup" $all
        $null=& "$temp\engine\Attach.ps1" -Stage Undo -Forget -TestRoot $root -TestFolder $temp
        Same "$label then undo"
        if(Test-Path -LiteralPath "$temp\records"){throw "${label}: undo left its own notes"}
    }
    Drop "$root\Audio" $setting
    $original=@(Dump)
    foreach($step in 'record','keys','files','class','allow','modes','stream','restart','finish'){
        Refuses '*failed and was undone*' {Run Setup @{AllowUnsigned=$true;FailAt=$step}}
        Same "Setup failure after $step"
        Refuses 'Injected*' {Run Setup @{AllowUnsigned=$true;FailAt=$step;NoRollback=$true}}
        $null=Run Undo;Same "Setup crash after $step"
        Refuses 'Injected*' {Run Setup @{AllowUnsigned=$true;FailAt=$step;NoRollback=$true}}
        $null=Run Setup @{AllowUnsigned=$true}
        if((Held) -ne "$id,$id2" -or (Value $fx "$set,5") -ne $phase -or (Value "$root\Audio" $setting) -ne 1){throw "Setup did not recover after $step"}
        $null=Run Undo;Same "Setup recovery after $step"
    }
    'PASS setup asks before allowing unsigned effects, recovers from 9 failures and puts the setting back'

    # Another unsigned effect arrives while Phase is there. A signed one doesn't count.
    $other='{CCCCCCCC-2222-3333-4444-555555555555}'
    function Register([string]$Dll){
        Put "$root\Classes\AudioEngine\AudioProcessingObjects\$other" 'FriendlyName' 'Test effect'
        Put "$root\Classes\CLSID\$other\InprocServer32" '' $Dll
    }
    function Unregister{Clear-Keys "$root\Classes\AudioEngine\AudioProcessingObjects\$other";Clear-Keys "$root\Classes\CLSID\$other"}
    $null=Run Setup @{AllowUnsigned=$true}
    Register "$env:windir\System32\kernel32.dll"
    if("$(Run Undo)" -match 'still accepts'){throw 'A signed effect kept the setting on'}
    Unregister;Same 'Undo beside a signed effect'
    $null=Run Setup @{AllowUnsigned=$true}
    Register $Engine
    if("$(Run Undo)" -notmatch 'still accepts unsigned effects, because Test effect needs it' -or (Value "$root\Audio" $setting) -ne 1){throw 'Undo broke another effect'}
    Unregister;Drop "$root\Audio" $setting;Same 'Undo beside an unsigned effect'
    # Turned off by something else since. A newer choice stays, and undo still knows the first value.
    $null=Run Setup @{AllowUnsigned=$true}
    Put "$root\Audio" $setting 0 'DWord'
    $null=Run Setup @{AllowUnsigned=$true}
    if((Value "$root\Audio" $setting) -ne 1){throw 'Setup did not turn the setting on again'}
    $null=Run Undo;Same 'Undo after the setting was turned off and on'
    $null=Run Setup @{AllowUnsigned=$true}
    Put "$root\Audio" $setting 0 'DWord'
    $null=Run Undo
    if((Value "$root\Audio" $setting) -ne 0){throw 'Undo replaced a newer setting'}
    Drop "$root\Audio" $setting;Same 'Undo after a newer setting'
    'PASS undo keeps the setting for another unsigned effect, and never overrides a newer choice'

    # A newer engine replaces one that Windows still has open.
    $newer="$temp\newer.dll"
    $null=Run Setup @{AllowUnsigned=$true}
    Put "$fx\$phase\User" "$phase,2" ([byte[]](1..24)) 'Binary'
    [IO.File]::WriteAllBytes($newer,[byte[]]([IO.File]::ReadAllBytes($Engine)+[byte[]](1,2,3)))
    $want=(Get-FileHash -LiteralPath $newer).Hash
    $all=@(Dump)
    $hold=[IO.File]::Open("$temp\engine\PhaseAudio.dll",'Open','Read','Read,Delete')
    try{$null=& "$PSScriptRoot\Attach.ps1" -Stage Setup -Endpoint $id -Engine $newer -TestRoot $root -TestFolder $temp}finally{$hold.Dispose()}
    if((Get-FileHash -LiteralPath "$temp\engine\PhaseAudio.dll").Hash -ne $want){throw 'The engine was not updated'}
    Unchanged 'An engine update' $all
    $null=Run Undo;Same 'Undo after an engine update'
    # Power went out between the two renames.
    $null=Run Setup @{AllowUnsigned=$true}
    [IO.File]::Move("$temp\engine\PhaseAudio.dll","$temp\engine\PhaseAudio.old")
    $null=Run Setup @{AllowUnsigned=$true}
    if(!(Test-Path -LiteralPath "$temp\engine\PhaseAudio.dll") -or (Held) -ne "$id,$id2"){throw 'Setup did not repair a missing engine'}
    $null=Run Undo;Same 'Undo after a repaired engine'
    'PASS an engine update keeps every sound, and a missing engine is repaired'
    Clear-Keys "$root\Render\$id2"
    Put "$root\Audio" $setting 1 'DWord'
    $original=@(Dump)
    # A driver that arrives while attached keeps its own choices.
    $null=Run Attach
    Put $fx "$set,5" $dolby
    Put $fx $modes ([string[]]@($default,'{4780004E-7133-41D8-8C74-660DADD2C0EE}')) 'MultiString'
    if("$(Run Undo)" -notmatch 'NOTE newer settings.*PASS' -or (Value $fx "$set,5") -ne $dolby -or @(Value $fx $modes).Count -ne 2){throw 'Undo fought a new driver'}
    Drop $fx "$set,5";Drop $fx $modes
    Same 'Undo after a new driver'
    Unsafe '*not in both expected slots*' $fx "$set,7" '{EC1CC9CE-FAED-4822-828A-82A81A6F018F}'
    Unsafe '*not in both expected slots*' $fx "$set,6" '{EC1CC9CE-FAED-4822-828A-82A81A6F018F}'
    Unsafe '*without an undo record*' $fx "$set,5" $phase
    Unsafe '*Unknown value*' $fx "$set,5" 'nonsense'
    # Never had an unsigned effect: the setting is missing, not zero.
    Drop "$root\Audio" 'DisableProtectedAudioDG'
    $original=@(Dump)
    Refuses '*does not accept unsigned*' {Run Attach};Same 'Refusal on an untouched PC'
    Put "$root\Audio" 'DisableProtectedAudioDG' 1 'DWord'
    # No effects at all, then only the older slots, then no settings key.
    Drop $fx "$set,6";Drop $fx "$set,7";Drop $fx "$maker,100"
    Clear-Keys "$fx\{45da5c30-2837-4ac4-b1e2-50acc3865974}"
    $original=@(Dump)
    Rehearse 'No effects' ($steps+'modes','stream') $default
    Unsafe '*older effect slots*' $fx "$set,2" $maker
    Clear-Keys $fx
    $original=@(Dump)
    Refuses '*no effect settings*' {Run Attach};Same 'Refusal without settings'
    'PASS works without Equalizer APO on a used, empty or bare output, and 7 unsafe ones are refused'
}finally{
    Clear-Keys $root
    foreach($f in 'newer.dll','engine\PhaseAudio.new','engine\PhaseAudio.old','engine\PhaseAudio.dll','engine\PhaseAudio.dll.log','engine\PhaseAudio.dll.now','engine\Attach.ps1','records\undo.json','records\last-undo.json','records\engine.log','session.log','session.done'){
        if(Test-Path -LiteralPath "$temp\$f"){[IO.File]::Delete("$temp\$f")}
    }
    foreach($d in "$temp\engine","$temp\records",$temp){if(Test-Path -LiteralPath $d){[IO.Directory]::Delete($d,$false)}}
}
