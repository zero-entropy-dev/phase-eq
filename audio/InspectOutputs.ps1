# Read-only. Keep property values local and compare their digests, including
# value type and multi-string ordering. Never treat an unreadable key as empty.
param([object[]]$Baseline,[string]$TestParent)
$ErrorActionPreference='Stop'
. "$PSScriptRoot\GuestChecks.ps1"
function Get-PhaseDigest([string]$Text){
    $sha=[Security.Cryptography.SHA256]::Create()
    try{
        $digest=$sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($Text))
        [BitConverter]::ToString($digest).Replace('-','')
    }finally{$sha.Dispose()}
}
if((Get-PhaseDigest 'abc') -cne 'BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD'){
    throw 'Output inspection SHA-256 self-check failed.'
}
function Read-PhaseProperties([Microsoft.Win32.RegistryKey]$Key){
    foreach($name in ($Key.GetValueNames() | Sort-Object)){
        $value=$Key.GetValue($name,$null,[Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
        [ordered]@{Name=$name;Kind=[int]$Key.GetValueKind($name);Data=$value}
    }
    foreach($sub in ($Key.GetSubKeyNames() | Sort-Object)){
        $child=$Key.OpenSubKey($sub)
        if(!$child){throw 'Audio settings changed during inspection. Retry with devices stable.'}
        try{[ordered]@{Key=$sub;Values=@(Read-PhaseProperties $child)}}finally{$child.Dispose()}
    }
}
$root='HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Render'
if($TestParent){$present=@(Get-PnpDevice -Class AudioEndpoint -PresentOnly)}
$items=foreach($dev in Get-ChildItem -LiteralPath $root){
    $props=$dev.OpenSubKey('Properties')
    $fx=$dev.OpenSubKey('FxProperties')
    try{
        $status=switch([int]$dev.GetValue('DeviceState') -band 15){
            1 {'Active'} 2 {'Disabled'} 4 {'Absent'} 8 {'Unplugged'} default {'Unknown'}
        }
        $name=$props.GetValue('{a45c254e-df1c-4efd-8020-67d146a850e0},2')
        $adapter=$props.GetValue('{b3f8fa53-0004-438e-9003-51a46e139bfc},6')
        $properties=@(if($fx){Read-PhaseProperties $fx})
        $settings=if($fx){ConvertTo-Json -InputObject $properties -Depth 64 -Compress}else{'missing'}
        $testSpeaker=$false
        $trialId=$null
        if($TestParent -and $status -eq 'Active' -and $props.GetValue('{1da5d803-d492-4edd-8c23-e0c0ffee7f0e},0') -eq 1){
            $matching=@($present | Where-Object { $_.InstanceId.EndsWith($dev.PSChildName,[StringComparison]::OrdinalIgnoreCase) })
            if($matching.Count -eq 1){
                $parent=Get-PnpDeviceProperty -InstanceId $matching[0].InstanceId -KeyName DEVPKEY_Device_Parent
                $testSpeaker=$parent.Data -eq $TestParent
                if($testSpeaker){
                    $id=$matching[0].InstanceId -replace '^SWD\\MMDEVAPI\\',''
                    $trialId=$id -replace '\{[^{}]+\}$',$dev.PSChildName
                }
            }
        }
        [pscustomobject]@{
            TestSpeaker=$testSpeaker
            TrialId=$trialId
            Registration=(Get-PhaseRegistration $properties)
            Output="$name · $adapter"
            State=$status
            Endpoint=Get-PhaseDigest $dev.PSChildName
            Settings=Get-PhaseDigest $settings
        }
    }finally{
        if($props){$props.Dispose()}
        if($fx){$fx.Dispose()}
        $dev.Dispose()
    }
}
if(!$items){throw 'No Windows render endpoints were readable'}
if($PSBoundParameters.ContainsKey('Baseline')){
    if(!$Baseline){throw 'Empty baseline'}
    $diff=Compare-Object -ReferenceObject $Baseline -DifferenceObject @($items) -Property Endpoint,Settings,State
    if($diff){throw 'Output inventory, state or effect settings changed. Inspect the difference before proceeding.'}
    "PASS same outputs, states and effect settings ($(@($items).Count) endpoints)"
}else{$items}
