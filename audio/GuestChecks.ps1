# Pure comparison logic. No device, file or registry access.
function Get-PhaseRegistration($Properties){
    # Match the PhaseLab extension, including the types of the two mode keys.
    $clsid='{d1407ea2-6804-4a65-99a5-47ed1b2488bc}'
    $slots=0
    $phase=$context=$mode=$modes=$blocked=$false
    foreach($p in $Properties){
        if($p['Key'] -eq $clsid){$context=$true}
        $name=$p['Name']
        if($name -match '^\{d04e05a6-594b-4fb6-a80d-01af5eed7d1d\},([12]|[5-9]|1[0-9]|20)$'){
            ++$slots
            if($p.Data -contains $clsid){
                $phase=$true
                if($Matches[1] -eq '6' -and $p.Kind -eq [Microsoft.Win32.RegistryValueKind]::String){$mode=$true}
            }
        }elseif($name -eq '{d3993a3f-99c2-4402-b5ec-a92a0367664b},6'){
            $modes=$p.Kind -eq [Microsoft.Win32.RegistryValueKind]::MultiString -and
                $p.Data.Count -eq 2 -and $p.Data -contains '{c18e2f7e-933d-4965-b7d1-1eef228d2af3}' -and
                $p.Data -contains '{4780004e-7133-41d8-8c74-660dadd2c0ee}'
        }elseif($name -eq '{1da5d803-d492-4edd-8c23-e0c0ffee7f0e},5'){
            $blocked=$p.Kind -ne [Microsoft.Win32.RegistryValueKind]::DWord -or $p.Data -ne 0
        }
    }
    if($phase -or $context){
        if(!$context -or !$mode -or $slots -ne 1){return 'Phase conflict'}
        if(!$modes){return 'Phase mode mismatch'}
        if($blocked){return 'Phase enhancements blocked'}
        return 'Phase registered'
    }
    if($slots){return 'Other effects'}
    if($blocked){return 'Enhancements blocked'}
    'Clear'
}

function Get-PhaseTrialId($Current,$Baseline){
    $null=Test-PhaseStage Attached $Current $Baseline
    $target=@($Current.Outputs | Where-Object TestSpeaker)[0]
    $id=$target.TrialId
    if($id -notmatch '^\{0\.0\.0\.00000000\}\.\{[a-f0-9]{8}(-[a-f0-9]{4}){3}-[a-f0-9]{12}\}$'){
        throw 'Require an explicit render endpoint ID'
    }
    $suffix=$id.Split('.')[-1]
    $digest=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($suffix)))
    if($digest -ne $target.Endpoint){throw 'Trial ID differs from checked speaker'}
    $id
}
function Test-PhaseStage {
    param([ValidateSet('Before','Attached','Removed')][string]$Stage,$Current,$Baseline)
    if($Current.TargetCount -ne 1 -or !$Current.Healthy){throw 'Require exactly one healthy componentized SYSVAD base'}
    $targets=@($Current.Outputs | Where-Object TestSpeaker)
    if($targets.Count -ne 1 -or $targets[0].State -ne 'Active'){throw 'Cannot uniquely identify the active SYSVAD speaker'}
    $speaker=$targets[0]
    $other=@($Current.Outputs | Where-Object { !$_.TestSpeaker })
    if($other | Where-Object { $_.Registration -like 'Phase *' }){throw 'Phase is present on an unexpected output'}
    if($Stage -ne 'Attached'){
        if($speaker.Registration -ne 'Clear'){throw "Speaker is not clear. $($speaker.Registration)"}
        if($Current.Component -or $Current.Extension){throw 'Phase package remains staged'}
    }
    if($Stage -eq 'Before'){return $Current}
    if(!$Baseline -or $Baseline.Schema -ne 2){throw 'Require a fresh Before snapshot'}
    $null=Test-PhaseStage Before $Baseline
    $original=@($Baseline.Outputs | Where-Object TestSpeaker)
    if($original.Count -ne 1 -or $original[0].Endpoint -ne $speaker.Endpoint -or
       $Baseline.BaseId -ne $Current.BaseId -or $Baseline.Build -ne $Current.Build){
        throw 'Different speaker, base device or package build'
    }
    $expected=@($Baseline.Outputs)
    $actual=@($Current.Outputs)
    $drivers=@($Current.Drivers)
    if($Stage -eq 'Attached'){
        if($speaker.Registration -ne 'Phase registered'){throw "Phase is not ready. $($speaker.Registration)"}
        if(@($Current.Component).Count -ne 1 -or @($Current.Extension).Count -ne 1){throw 'Require both exact published driver packages'}
        $expected=@($expected | Where-Object { !$_.TestSpeaker })
        $actual=$other
        $drivers=@($drivers | Where-Object { $_.Name -notin @($Current.Component[0],$Current.Extension[0]) })
    }
    if($expected.Count -ne $actual.Count -or ($expected.Count -and
       (Compare-Object $expected $actual -Property Endpoint,Settings,State))){throw 'Unexpected output or effect settings change'}
    if(!$Baseline.Drivers -or !$drivers -or (Compare-Object @($Baseline.Drivers) $drivers -Property Name,Hash)){
        throw 'Published driver inventory differs from the expected state'
    }
    if($Stage -eq 'Attached'){
        "PASS registration only. Extension $($Current.Extension[0]), component $($Current.Component[0])."
    }else{'PASS render settings and published INF inventory restored.'}
}
