# Puts the Phase engine in Equalizer APO's place on one named output, and back.
# It stays there, across restarts, until Undo. A copy of this script sits beside
# the engine so undo never depends on the app or this folder.
# Plan and Status only read. Attach and Undo need an elevated shell.
# Runs in Windows PowerShell 5.1 and PowerShell 7, so undo never needs an install.
param(
    [Parameter(Mandatory)][ValidateSet('Plan','Attach','Undo','Status')][string]$Stage,
    [string]$Endpoint,
    [string]$Engine,
    [switch]$RestartAudio,
    # A key under HKCU and a folder that stand in for Windows. See TestAttach.ps1.
    [string]$TestRoot,[string]$TestFolder,[string]$FailAt,[switch]$NoRollback
)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
# PowerShell 5.1 has no script folder yet while it reads parameter defaults.
if(!$Engine){$Engine="$PSScriptRoot\..\bin\audio\trial\PhaseAudio.dll"}
$guid='\{[0-9a-fA-F]{8}(-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12}\}'
$phase='{D1407EA2-6804-4A65-99A5-47ED1B2488BC}'
$apoStream='{EACD2258-FCAC-4FF4-B36D-419E924A6D79}'
$apoLast='{EC1CC9CE-FAED-4822-828A-82A81A6F018F}'
$fxSet='{d04e05a6-594b-4fb6-a80d-01af5eed7d1d}'
$test=[bool]$TestRoot
if($test -ne [bool]$TestFolder){throw 'A test needs both its key and its folder'}
if(!$test -and ($FailAt -or $NoRollback)){throw 'Fault injection is for tests only'}
if($test){
    $hive=[Microsoft.Win32.Registry]::CurrentUser
    $render="$TestRoot\Render";$classes="$TestRoot\Classes";$apoKeys="$TestRoot\Child APOs"
    $folder="$TestFolder\engine";$records="$TestFolder\records"
}else{
    $hive=[Microsoft.Win32.Registry]::LocalMachine
    $render='SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Render'
    $classes='SOFTWARE\Classes';$apoKeys='SOFTWARE\EqualizerAPO\Child APOs'
    $folder="$env:ProgramFiles\Phase EQ";$records="$env:ProgramData\Phase EQ"
}
# The engine writes to these only if they already exist.
$logs="$folder\PhaseAudio.dll.log","$folder\PhaseAudio.dll.now"
$record="$records\undo.json"
$class="$classes\CLSID\$phase"
$effect="$classes\AudioEngine\AudioProcessingObjects\$phase"

# Windows lets administrators change these settings but not add keys to them.
# Restore semantics add and remove only our own keys without touching permissions.
if(!('PhaseTrial.Keys' -as [type])){
    Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
namespace PhaseTrial {
public static class Keys {
    [StructLayout(LayoutKind.Sequential,Pack=4)] struct Privilege { public int Count; public long Luid; public int Attributes; }
    [DllImport("advapi32",CharSet=CharSet.Unicode)] static extern int RegCreateKeyExW(IntPtr root,string path,int reserved,string cls,int options,int access,IntPtr security,out IntPtr key,out int disposition);
    [DllImport("advapi32",CharSet=CharSet.Unicode)] static extern int RegOpenKeyExW(IntPtr root,string path,int options,int access,out IntPtr key);
    [DllImport("advapi32")] static extern int RegCloseKey(IntPtr key);
    [DllImport("ntdll")] static extern int NtDeleteKey(IntPtr key);
    [DllImport("ntdll")] static extern int RtlNtStatusToDosError(int status);
    [DllImport("advapi32",SetLastError=true)] static extern bool OpenProcessToken(IntPtr process,int access,out IntPtr token);
    [DllImport("advapi32",SetLastError=true,CharSet=CharSet.Unicode)] static extern bool LookupPrivilegeValueW(string system,string name,out long luid);
    [DllImport("advapi32",SetLastError=true)] static extern bool AdjustTokenPrivileges(IntPtr token,bool none,ref Privilege state,int size,IntPtr old,IntPtr used);
    [DllImport("kernel32")] static extern IntPtr GetCurrentProcess();
    [DllImport("kernel32")] static extern bool CloseHandle(IntPtr handle);
    const int All=0xF003F, Restore=4;
    static IntPtr Root(bool machine){return new IntPtr(unchecked((int)(machine?0x80000002:0x80000001)));}
    static void Check(int error){if(error!=0)throw new Win32Exception(error);}
    static void Enable(string name){
        IntPtr token;
        if(!OpenProcessToken(GetCurrentProcess(),0x28,out token))throw new Win32Exception();
        try{
            Privilege p=new Privilege();p.Count=1;p.Attributes=2;
            if(!LookupPrivilegeValueW(null,name,out p.Luid) || !AdjustTokenPrivileges(token,false,ref p,0,IntPtr.Zero,IntPtr.Zero))throw new Win32Exception();
            Check(Marshal.GetLastWin32Error());
        }finally{CloseHandle(token);}
    }
    static int Options(bool machine){
        if(!machine)return 0;
        Enable("SeRestorePrivilege");Enable("SeBackupPrivilege");
        return Restore;
    }
    public static void Create(bool machine,string path){
        IntPtr key;int made;
        Check(RegCreateKeyExW(Root(machine),path,0,null,Options(machine),All,IntPtr.Zero,out key,out made));
        RegCloseKey(key);
        if(made!=1)throw new InvalidOperationException("Key already existed: "+path);
    }
    // One key at a time. Windows refuses when it still has subkeys.
    public static void Delete(bool machine,string path){
        IntPtr key;
        Check(RegOpenKeyExW(Root(machine),path,Options(machine),All,out key));
        try{int status=NtDeleteKey(key);if(status!=0)throw new Win32Exception(RtlNtStatusToDosError(status));}
        finally{RegCloseKey(key);}
    }
}}
'@
}
function Read-Key([string]$Path,[scriptblock]$Use){
    $key=$hive.OpenSubKey($Path)
    if(!$key){return $null}
    try{& $Use $key}finally{$key.Dispose()}
}
function Test-Key([string]$Path){[bool](Read-Key $Path {param($k) $true})}
function Read-Value([string]$Path,[string]$Name){Read-Key $Path {param($k) $k.GetValue($Name)}}
function Set-Value([string]$Path,[string]$Name,$Value,[string]$Kind='String'){
    $rights=[Security.AccessControl.RegistryRights]'ReadKey,SetValue'
    $key=$hive.OpenSubKey($Path,[Microsoft.Win32.RegistryKeyPermissionCheck]::ReadWriteSubTree,$rights)
    if(!$key){throw "Missing key $Path"}
    try{
        $key.SetValue($Name,$Value,[Microsoft.Win32.RegistryValueKind]$Kind)
        if([string]$key.GetValue($Name) -cne [string]$Value){throw "Windows did not keep $Name"}
        $key.Flush()
    }finally{$key.Dispose()}
}
function Get-Snapshot([string]$Id){
    # Effect slots and key names. Vendor apps may rewrite their own stored values.
    @(Read-Key "$render\$Id\FxProperties" {
        param($k)
        foreach($n in ($k.GetValueNames() | Sort-Object)){
            $v=$k.GetValue($n,$null,[Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
            if($v -is [byte[]]){$v=[BitConverter]::ToString($v)}
            "$n|$($k.GetValueKind($n))|$($v -join ';')"
        }
        foreach($n in ($k.GetSubKeyNames() | Sort-Object)){"key $n"}
    })
}
function Get-Plan([string]$Id){
    if($Id -notmatch "^$guid$"){throw 'Name one output by its {GUID}'}
    $fx="$render\$Id\FxProperties"
    if((Read-Value "$render\$Id" 'DeviceState') -ne 1){throw 'That output is not active'}
    if(Test-Path -LiteralPath $record){throw 'Phase is already attached, or an undo is unfinished. Run Undo first.'}
    if((Test-Key $class) -or (Test-Key $effect) -or (Test-Key "$fx\$phase") -or (Test-Path -LiteralPath $folder)){
        throw 'Phase leftovers exist without an undo record. Inspect them first.'
    }
    $names=@(Read-Key $fx {param($k) $k.GetValueNames()})
    if($names -match ([regex]::Escape($fxSet)+',(13|14|15)$')){throw 'This output chains several effects per slot. Not supported.'}
    if((Read-Value $fx '{1da5d803-d492-4edd-8c23-e0c0ffee7f0e},5')){throw 'Audio enhancements are off for this output'}
    if((Read-Value $fx "$fxSet,5") -ne $apoStream -or (Read-Value $fx "$fxSet,7") -ne $apoLast){
        throw 'Equalizer APO is not in both expected slots. Nothing to swap safely.'
    }
    # APO wraps the maker's last effect, which may protect the speaker. Put that
    # exact effect back directly. Never leave its slot empty or guess it.
    $maker=Read-Value "$apoKeys\$Id" "$fxSet,7"
    if($maker -notmatch "^$guid$"){throw "Equalizer APO did not record the maker's last effect"}
    if(!(Test-Key "$classes\AudioEngine\AudioProcessingObjects\$maker") -and $names -notcontains "$maker,100"){
        throw "The maker's last effect is no longer registered"
    }
    $skipped=Read-Value "$apoKeys\$Id" "$fxSet,5"
    if(!$test -and (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Audio').DisableProtectedAudioDG -ne 1){
        throw 'This PC does not accept unsigned audio effects'
    }
    $dll=(Resolve-Path -LiteralPath $Engine).ProviderPath
    $bytes=[IO.File]::ReadAllBytes($dll)
    $machine=[BitConverter]::ToUInt16($bytes,4+[BitConverter]::ToInt32($bytes,60))
    # An emulated shell can report its own architecture as that of Windows.
    $native=(Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager\Environment').PROCESSOR_ARCHITECTURE
    $expected=if($native -eq 'ARM64'){0xAA64}else{0x8664}
    if($machine -ne $expected){throw 'The engine is for a different processor'}
    [pscustomobject]@{
        Schema=1;Endpoint=$Id
        Output=[string](Read-Value "$render\$Id\Properties" '{a45c254e-df1c-4efd-8020-67d146a850e0},2')
        Engine=$dll;Hash=(Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash
        # Last slot first. Only then does the stream slot start using Phase.
        Slots=@(
            [pscustomobject]@{Name="$fxSet,7";Before=[string](Read-Value $fx "$fxSet,7");After=$maker},
            [pscustomobject]@{Name="$fxSet,5";Before=[string](Read-Value $fx "$fxSet,5");After=$phase})
        Skipped=[string]$skipped
        Snapshot=@(Get-Snapshot $Id)
    }
}
function Step([string]$Name,[scriptblock]$Do){
    & $Do
    if($FailAt -eq $Name){throw "Injected failure after $Name"}
}
function Restart-Audio{
    if($test){return}
    # Stop what depends on the endpoint service too, then always start both.
    try{Stop-Service AudioEndpointBuilder -Force -Confirm:$false}
    finally{Start-Service AudioEndpointBuilder;Start-Service Audiosrv}
}
function Undo-Attach{
    if(!(Test-Path -LiteralPath $record -PathType Leaf)){throw 'No undo record. Nothing was attached by this tool.'}
    $r=[IO.File]::ReadAllText($record) | ConvertFrom-Json
    if($r.Schema -ne 1 -or $r.Endpoint -notmatch "^$guid$"){throw 'Unreadable undo record'}
    $fx="$render\$($r.Endpoint)\FxProperties"
    # Sound first. Stop using Phase before anything it needs goes away.
    # Without Phase in the stream slot, something newer set this output up. A
    # driver update can do that. Its choices stay.
    $stream=$r.Slots[1]
    if((Read-Value $fx $stream.Name) -in $stream.After,$stream.Before){
        for($i=$r.Slots.Count-1;$i -ge 0;$i--){
            $s=$r.Slots[$i]
            if((Read-Value $fx $s.Name) -eq $s.After){Set-Value $fx $s.Name $s.Before}
        }
    }
    if(@(Get-Snapshot $r.Endpoint) -match "^\{d04e05a6.*$phase"){throw 'Phase is still in an effect slot. Nothing was removed.'}
    if($RestartAudio){Restart-Audio}
    foreach($key in "$fx\$phase\User","$fx\$phase\Default","$fx\$phase\Volatile","$fx\$phase",
            "$class\InprocServer32",$class,$effect){
        if(Test-Key $key){[PhaseTrial.Keys]::Delete(!$test,$key)}
    }
    if(Test-Path -LiteralPath "$folder\PhaseAudio.dll.log"){
        Copy-Item -LiteralPath "$folder\PhaseAudio.dll.log" -Destination "$records\engine.log"
    }
    # This script's own copy goes last, so an interrupted undo can be repeated.
    foreach($file in @("$folder\PhaseAudio.dll")+$logs+"$folder\Attach.ps1"){
        if(Test-Path -LiteralPath $file){
            try{[IO.File]::Delete($file)}
            catch{throw 'Your original effects are back. Windows still holds the engine file. Run Undo again with -RestartAudio.'}
        }
    }
    if(Test-Path -LiteralPath $folder){[IO.Directory]::Delete($folder,$false)}
    $diff=@(Compare-Object @($r.Snapshot) @(Get-Snapshot $r.Endpoint))
    Copy-Item -LiteralPath $record -Destination "$records\last-undo.json"
    [IO.File]::Delete($record)
    if($diff){
        # Nothing of Phase is left to undo. Report newer changes, never revert them.
        "NOTE newer settings by Windows or another tool were kept:"
        $diff | ForEach-Object {"  $($_.SideIndicator) $($_.InputObject)"}
        "PASS $($r.Output): Phase removed."
    }else{"PASS $($r.Output): original effects restored and Phase removed."}
}

if(!$test -and $Stage -in 'Attach','Undo'){
    $me=[Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
    if(!$me.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'Run this from an elevated shell'}
}
switch($Stage){
    'Plan'{
        $p=Get-Plan $Endpoint
        "Output: $($p.Output) $($p.Endpoint)"
        foreach($s in $p.Slots){"  $($s.Name): $($s.Before) -> $($s.After)"}
        "Not running while Phase is attached, as Equalizer APO normally hosts it: $($p.Skipped)"
        "Engine: $($p.Engine) ($($p.Hash.Substring(0,12)))"
        'PASS ready. Nothing was changed.'
    }
    'Attach'{
        $p=Get-Plan $Endpoint
        $fx="$render\$($p.Endpoint)\FxProperties"
        [IO.Directory]::CreateDirectory($records)|Out-Null
        [IO.File]::WriteAllText($record,($p | ConvertTo-Json -Depth 5))
        try{
            Step 'record' {}
            Step 'keys' {
                # First use of restore semantics, while the sound is still untouched.
                [PhaseTrial.Keys]::Create(!$test,"$fx\$phase")
                [PhaseTrial.Keys]::Create(!$test,"$fx\$phase\User")
            }
            Step 'files' {
                [IO.Directory]::CreateDirectory($folder)|Out-Null
                Copy-Item -LiteralPath $p.Engine -Destination "$folder\PhaseAudio.dll"
                if((Get-FileHash -LiteralPath "$folder\PhaseAudio.dll" -Algorithm SHA256).Hash -ne $p.Hash){throw 'Engine copy differs'}
                if($PSCommandPath -ne "$folder\Attach.ps1"){Copy-Item -LiteralPath $PSCommandPath -Destination "$folder\Attach.ps1"}
                foreach($log in $logs){
                    [IO.File]::WriteAllText($log,'')
                    $acl=Get-Acl -LiteralPath $log
                    foreach($sid in 'S-1-5-19',([Security.Principal.NTAccount]'NT SERVICE\Audiosrv').Translate([Security.Principal.SecurityIdentifier]).Value){
                        $acl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new([Security.Principal.SecurityIdentifier]::new($sid),'Modify','Allow'))
                    }
                    Set-Acl -LiteralPath $log -AclObject $acl
                }
            }
            Step 'class' {
                [PhaseTrial.Keys]::Create(!$test,$class)
                [PhaseTrial.Keys]::Create(!$test,"$class\InprocServer32")
                Set-Value $class '' 'Phase Parametric EQ'
                Set-Value "$class\InprocServer32" '' "$folder\PhaseAudio.dll"
                Set-Value "$class\InprocServer32" 'ThreadingModel' 'Both'
                [PhaseTrial.Keys]::Create(!$test,$effect)
                foreach($v in @(
                    @('FriendlyName','Phase Parametric EQ','String'),@('Copyright','Phase','String'),
                    @('MajorVersion',0,'DWord'),@('MinorVersion',1,'DWord'),@('Flags',15,'DWord'),
                    @('MinInputConnections',1,'DWord'),@('MaxInputConnections',1,'DWord'),
                    @('MinOutputConnections',1,'DWord'),@('MaxOutputConnections',1,'DWord'),
                    @('MaxInstances',-1,'DWord'),@('NumAPOInterfaces',1,'DWord'),
                    @('APOInterface0','{FD7F2B29-24D0-4B5C-B177-592C39F9CA10}','String'))){
                    Set-Value $effect $v[0] $v[1] $v[2]
                }
            }
            Step 'last' {Set-Value $fx $p.Slots[0].Name $p.Slots[0].After}
            Step 'stream' {Set-Value $fx $p.Slots[1].Name $p.Slots[1].After}
            if($RestartAudio){Restart-Audio}
        }catch{
            $why=$_.Exception.Message
            if($NoRollback){throw}
            try{$undone=Undo-Attach}catch{throw "Attach failed: $why. Undo also needs attention: $($_.Exception.Message)"}
            throw "Attach failed and was undone: $why"
        }
        "PASS Phase replaces Equalizer APO on $($p.Output). Registration only. Undo record: $record"
    }
    'Undo'{Undo-Attach}
    'Status'{
        if(Test-Path -LiteralPath $record){"Attached, or undo unfinished: $record"}else{'Not attached'}
        $log=if(Test-Path -LiteralPath "$folder\PhaseAudio.dll.log"){"$folder\PhaseAudio.dll.log"}else{"$records\engine.log"}
        if(Test-Path -LiteralPath $log){"Engine log ${log}:";Get-Content -LiteralPath $log -Tail 40}
    }
}
