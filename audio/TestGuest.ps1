# Offline fixtures only. Do not run Guest.ps1 or enumerate the host.
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot\GuestChecks.ps1"
$keys=@{}
foreach($line in Get-Content "$PSScriptRoot\PhaseLab.inx"){
    if($line -match '^(\w+)="(\{[^"]+)"$'){$keys[$Matches[1]]=$Matches[2]}
}
$slot=@{Name=$keys.ModeEffect;Kind=1;Data=$keys.Class}
$context=@{Key=$keys.Class;Values=@()}
$modes=@{Name=$keys.Modes;Kind=7;Data=@($keys.MediaMode,$keys.DefaultMode)}
$registered=@($slot,$context,$modes)
$disabled=@{Name='{1da5d803-d492-4edd-8c23-e0c0ffee7f0e},5';Kind=4;Data=1}
$composite=@{Name=$keys.ModeEffect.Replace(',6',',20');Kind=7;Data=@('other',$keys.Class)}
function New-PhaseSample([switch]$Attached) {
    $speaker=[pscustomobject]@{
        Endpoint='speaker';TestSpeaker=$true;State='Active';Settings='original'
        Registration=Get-PhaseRegistration @()
    }
    $other=[pscustomobject]@{
        Endpoint='spare';TestSpeaker=$false;State='Disabled';Settings='other'
        Registration=Get-PhaseRegistration @(@{Name=$keys.ModeEffect;Kind=1;Data='other'})
    }
    $state=[pscustomobject]@{
        Schema=2;Build='sample';BaseId='sample';TargetCount=1;Healthy=$true
        Component=@();Extension=@();Outputs=@($speaker,$other)
        Drivers=@([pscustomobject]@{Name='oem1.inf';Hash='base'})
    }
    if($Attached){
        $speaker.Registration=Get-PhaseRegistration $registered
        $speaker.Settings='phase'
        $state.Component=@('oem2.inf');$state.Extension=@('oem3.inf')
        $state.Drivers+=@([pscustomobject]@{Name='oem2.inf';Hash='component'},[pscustomobject]@{Name='oem3.inf';Hash='extension'})
    }
    $state
}
$original=Test-PhaseStage Before (New-PhaseSample)
# A baseline must also work after a guest restart and CLIXML round trip.
$original=[Management.Automation.PSSerializer]::Deserialize([Management.Automation.PSSerializer]::Serialize($original,8))
Test-PhaseStage Attached (New-PhaseSample -Attached) $original
Test-PhaseStage Removed (New-PhaseSample) $original
try{
    $null=Test-PhaseStage Attached (New-PhaseSample -Attached) (New-PhaseSample -Attached)
    throw 'An already attached speaker passed as a clean baseline'
}catch{if($_.Exception.Message -notlike 'Speaker is not clear*'){throw}}
function Assert-PhaseRejection($Stage,[scriptblock]$Change,$Reason) {
    $snapshot=New-PhaseSample -Attached:($Stage -eq 'Attached')
    & $Change $snapshot
    try { $null=Test-PhaseStage $Stage $snapshot $original }
    catch { if($_.Exception.Message -like "$Reason*"){return};throw }
    throw "Failed to reject $Reason"
}
Assert-PhaseRejection Before {param($s) $s.TargetCount=0} 'Require exactly'
Assert-PhaseRejection Before {param($s) $s.Outputs[1].TestSpeaker=$true} 'Cannot uniquely'
Assert-PhaseRejection Before {param($s) $s.Outputs[0].Registration=$s.Outputs[1].Registration} 'Speaker is not clear. Other effects'
Assert-PhaseRejection Before {param($s) $s.Outputs[0].Registration=Get-PhaseRegistration @($disabled)} 'Speaker is not clear. Enhancements blocked'
Assert-PhaseRejection Attached {param($s) $s.Outputs[0].Registration=Get-PhaseRegistration @($context)} 'Phase is not ready. Phase conflict'
Assert-PhaseRejection Attached {param($s) $s.Outputs[0].Registration=Get-PhaseRegistration ($registered+$disabled)} 'Phase is not ready. Phase enhancements blocked'
Assert-PhaseRejection Attached {param($s) $s.Outputs[0].Registration=Get-PhaseRegistration ($registered+$composite)} 'Phase is not ready. Phase conflict'
Assert-PhaseRejection Attached {param($s) $s.Outputs[1].Registration=Get-PhaseRegistration @($composite)} 'Phase is present'
foreach($badModes in @(),@{Kind=1;Data=$keys.DefaultMode},@{Kind=7;Data=@($keys.DefaultMode,$keys.DefaultMode)}){
    $bad=@($slot,$context)
    if($badModes){$bad+=@{Name=$keys.Modes;Kind=$badModes.Kind;Data=$badModes.Data}}
    Assert-PhaseRejection Attached {param($s) $s.Outputs[0].Registration=Get-PhaseRegistration $bad} 'Phase is not ready. Phase mode mismatch'
}
'PASS rejection of occupied, disabled, conflicting and incomplete effect registrations'
Assert-PhaseRejection Attached {param($s) $s.Component=@()} 'Require both'
Assert-PhaseRejection Attached {param($s) $s.Build='different'} 'Different speaker'
Assert-PhaseRejection Removed {param($s) $s.Outputs[1].Settings='changed'} 'Unexpected output'
Assert-PhaseRejection Removed {param($s) $s.Outputs[0].Settings='changed'} 'Unexpected output'
Assert-PhaseRejection Removed {param($s) $s.Drivers[0].Hash='changed'} 'Published driver'
Assert-PhaseRejection Removed {param($s) $s.Extension=@('oem3.inf')} 'Phase package remains'
$target=New-PhaseSample -Attached
$suffix='{afecd5de-67f2-4868-9331-41bca9862bcd}'
$id="{0.0.0.00000000}.$suffix"
$target.Outputs[0] | Add-Member TrialId $id
$original.Outputs[0].Endpoint=$target.Outputs[0].Endpoint=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($suffix)))
if((Get-PhaseTrialId $target $original) -ne $id){throw 'Trial selected wrong endpoint'}
foreach($bad in '', 'default',$id.Replace('afec','0000'),$id.Replace('0.0.0','0.0.1')){
    $target.Outputs[0].TrialId=$bad
    try{$null=Get-PhaseTrialId $target $original}
    catch{if($_.Exception.Message -match '^(Require an explicit|Trial ID differs)'){continue};throw}
    throw "Trial accepted unexpected endpoint $bad"
}
'PASS exact trial target and rejection of missing, default, unrelated and capture devices'
'PASS offline rejection cases'
