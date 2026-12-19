# Drives the test window the way a screen reader would, through Windows UI Automation.
param([Parameter(Mandatory)][string]$Test)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes
function Assert([bool]$ok,[string]$what){if(!$ok){throw "FAIL $what"}}
$Test=(Resolve-Path $Test).Path
$run=Start-Process $Test -ArgumentList 'stay',"`"$(Split-Path $Test -Parent)`"" -PassThru -WindowStyle Hidden
try {
    $A=[Windows.Automation.AutomationElement]
    $window=$null
    $limit=[Diagnostics.Stopwatch]::StartNew()
    $mine=[Windows.Automation.AndCondition]::new(
        [Windows.Automation.PropertyCondition]::new($A::ProcessIdProperty,$run.Id),
        [Windows.Automation.PropertyCondition]::new($A::ClassNameProperty,'PhaseEQNative'))
    while(!$window -and $limit.Elapsed.TotalSeconds -lt 15){$window=$A::RootElement.FindFirst('Children',$mine);if(!$window){Start-Sleep -Milliseconds 50}}
    Assert ($null -ne $window) 'the window appears'
    function Find([string]$name){
        $e=$window.FindFirst('Descendants',[Windows.Automation.PropertyCondition]::new($A::NameProperty,$name))
        Assert ($null -ne $e) "finds $name"
        $e
    }
    function Until([scriptblock]$true_,[string]$what){
        $t=[Diagnostics.Stopwatch]::StartNew()
        while(!(& $true_)){Assert ($t.Elapsed.TotalSeconds -lt 5) $what;Start-Sleep -Milliseconds 20}
    }
    $value=[Windows.Automation.ValuePattern]::Pattern
    $toggle=[Windows.Automation.TogglePattern]::Pattern
    $range=[Windows.Automation.RangeValuePattern]::Pattern

    Assert ((Find 'Device').GetCurrentPattern($value).Current.Value -eq 'Headphones (WH-1000XM3)') 'the device is read out'
    Assert ((Find 'Sound').GetCurrentPattern($value).Current.Value -eq 'Electronic') 'the sound is read out'
    $graph=Find 'Sound curve'
    $dots=$graph.FindAll('Children',[Windows.Automation.Condition]::TrueCondition)
    Assert ($dots.Count -eq 4 -and $dots[0].Current.Name -eq 'Dot 1 of 4, 60 Hz') 'every dot has a name'
    Assert ($dots[0].GetCurrentPattern($range).Current.Value -eq 4) 'and a loudness'
    $dots[0].GetCurrentPattern($range).SetValue(6)
    Assert ($dots[0].GetCurrentPattern($range).Current.Value -eq 6) 'which can be changed'
    Assert ((Find 'Loudness').GetCurrentPattern($value).Current.Value -eq '+6.0 dB') 'the number follows'
    (Find 'Pitch').GetCurrentPattern($value).SetValue('80')
    Assert ((Find 'Dot 1 of 4, 80 Hz') -ne $null) 'typing a pitch renames the dot'
    $refused=$false
    try{(Find 'Pitch').GetCurrentPattern($value).SetValue('5')}catch{$refused=$true}
    Assert $refused 'an impossible pitch is refused'
    $power=Find 'EQ'
    Assert ($power.GetCurrentPattern($toggle).Current.ToggleState -eq 'On') 'EQ reads as on'
    $power.GetCurrentPattern($toggle).Toggle()
    Until {$power.GetCurrentPattern($toggle).Current.ToggleState -eq 'Off'} 'EQ turns off'
    (Find 'Version B').GetCurrentPattern($toggle).Toggle()
    Until {(Find 'Version B').GetCurrentPattern($toggle).Current.ToggleState -eq 'On'} 'B is chosen'
    Assert ((Find 'Version A').GetCurrentPattern($toggle).Current.ToggleState -eq 'Off') 'and A is not'
    $box=$dots[0].Current.BoundingRectangle
    $outer=$window.Current.BoundingRectangle
    Assert ($box.Width -gt 0 -and $outer.Contains($box)) 'dots are where they look'
    $unnamed=@($window.FindAll('Descendants',[Windows.Automation.Condition]::TrueCondition)|Where-Object{!$_.Current.Name})
    Assert ($unnamed.Count -eq 0) 'nothing is nameless'
    'PASS a screen reader can read and change everything on the main window'
} finally {
    if(!$run.HasExited){$null=$run.CloseMainWindow();if(!$run.WaitForExit(4000)){Stop-Process -Id $run.Id}}
}
