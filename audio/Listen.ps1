# Put the native engine on one named output and measure it through the editor.
# Asks for administrator approval once. By default it then opens a listening
# window and the original effects come back when that closes, if this script
# dies, or when the time runs out. With -Keep Phase stays on, but only after the
# measurement passes. Anything else still restores.
param(
    [Parameter(Mandatory)][string]$Endpoint,
    [ValidateRange(0.01,60)][double]$Minutes=15,
    [switch]$MeasureOnly,
    [switch]$Keep,
    # Internal: the elevated half, and the stand-in for Windows used by tests.
    [switch]$Hold,[string]$Engine,[int]$Owner,[string]$Session,[hashtable]$Test=@{}
)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$attach="$PSScriptRoot\Attach.ps1"

if($Hold){
    function Say([string]$Text){[IO.File]::AppendAllText("$Session.log","$Text`r`n")}
    $restart=if($Test.Count){@{}}else{@{RestartAudio=$true}}
    $source=if($Engine){@{Engine=$Engine}}else{@{}}
    $watch=[Diagnostics.Stopwatch]::StartNew()
    try{
        & $attach -Stage Attach -Endpoint $Endpoint @source @Test @restart | ForEach-Object {Say $_}
    }catch{Say "FAILED $($_.Exception.Message)";Say 'END';return}
    Say 'READY'
    $why='time ran out'
    while($watch.Elapsed.TotalMinutes -lt $Minutes){
        if(Test-Path -LiteralPath "$Session.done"){
            # The writer may still have the file open. Read it on the next pass.
            try{$word=[IO.File]::ReadAllText("$Session.done")}catch{Start-Sleep -Milliseconds 50;continue}
            if($word -eq 'keep'){Say 'Phase stays on';Say 'END';return}
            $why='finished';break
        }
        if(!(Get-Process -Id $Owner -ErrorAction SilentlyContinue)){$why='the other script stopped';break}
        Start-Sleep -Milliseconds 250
    }
    Say "Undoing: $why"
    foreach($try in 1..3){
        try{& $attach -Stage Undo @Test @restart | ForEach-Object {Say $_};break}
        catch{Say "Undo attempt ${try}: $($_.Exception.Message)";Start-Sleep 2}
    }
    Say 'END'
    return
}

$editor="$PSScriptRoot\..\bin\audio\editor\PhaseEQ.dll"
$dotnet="$env:ProgramFiles\dotnet\dotnet.exe"
# The logging build is for short trials. Its log grows with every edit.
$Engine=[IO.Path]::GetFullPath("$PSScriptRoot\..\bin\audio\$(if(!$Keep){'trial\'})PhaseAudio.dll")
foreach($f in $editor,$dotnet,$Engine){if(!(Test-Path -LiteralPath $f -PathType Leaf)){throw "Missing $f. Run audio/Check.ps1 first."}}
if(Get-Process PhaseEQ -ErrorAction SilentlyContinue){throw 'Close Phase EQ first'}
& $attach -Stage Plan -Endpoint $Endpoint -Engine $Engine | Select-Object -First 1
$Session=Join-Path ([IO.Path]::GetTempPath()) "phase-listen-$PID"
$id="{0.0.0.00000000}.$Endpoint"
function Wait-Line([string]$Pattern,[int]$Seconds){
    $end=[datetime]::UtcNow.AddSeconds($Seconds)
    do{
        $text=if(Test-Path -LiteralPath "$Session.log"){[IO.File]::ReadAllText("$Session.log")}else{''}
        if($text -match $Pattern){return $text}
        Start-Sleep -Milliseconds 250
    }while([datetime]::UtcNow -lt $end)
    $text
}
$shell="$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe"
$line="-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" -Hold -Endpoint `"$Endpoint`" -Engine `"$Engine`" -Minutes $($Minutes.ToString([Globalization.CultureInfo]::InvariantCulture)) -Owner $PID -Session `"$Session`""
Start-Process $shell -Verb RunAs -WindowStyle Hidden -ArgumentList $line
$word=''
try{
    if((Wait-Line '(?m)^(READY|END)' 60) -notmatch '(?m)^READY'){throw 'Phase was not attached. See the messages below.'}
    Start-Sleep 2
    # Drive the window's own A/B and power controls against a recorded tone.
    & $dotnet $editor --speaker-render $id 7100
    if($LASTEXITCODE){throw 'The measured check failed, so the original effects are coming back.'}
    'PASS Phase EQ window controls changed the sound as requested'
    if($Keep){$word='keep'}
    elseif(!$MeasureOnly){
        & $dotnet $editor --speaker-editor $id
        if($LASTEXITCODE){Write-Warning 'The editor lost the output or could not open it.'}
    }
}finally{
    [IO.File]::WriteAllText("$Session.done",$word)
    $log=Wait-Line '(?m)^END' 60
    $log
    if($log -match '(?m)^END'){foreach($f in "$Session.done","$Session.log"){[IO.File]::Delete($f)}}
    else{Write-Warning 'The other half has not reported back. Check audio/Attach.ps1 -Stage Status.'}
}
