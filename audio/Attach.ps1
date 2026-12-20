# Puts the Phase engine on Windows outputs, and back. Equalizer APO is optional.
# Where it already runs on an output, Phase takes its place. It stays there,
# across restarts, until Undo. A copy of this script sits beside the engine so
# undo never depends on the app or this folder.
# Attach starts with one output. Add then covers every other output that can take
# Phase, connected or not, with one break in the sound. Switching needs no setup.
# Setup is for the installed app. It does whichever of those is needed, updates an
# older engine and finishes an interrupted undo first.
# Plan and Status only read. The others need an elevated shell.
# Runs in Windows PowerShell 5.1 and PowerShell 7, so undo never needs an install.
param(
    [Parameter(Mandatory)][ValidateSet('Plan','Setup','Attach','Add','Undo','Status')][string]$Stage,
    [string]$Endpoint,
    [string]$Engine,
    [switch]$RestartAudio,
    # Let Windows load unsigned audio effects, for every app. Only after the person agrees.
    [switch]$AllowUnsigned,
    # After Undo, also delete the notes it keeps about itself.
    [switch]$Forget,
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
# The kinds of stream each slot serves, and the ordinary kind.
$modeSet='{d3993a3f-99c2-4402-b5ec-a92a0367664b}'
$defaultMode='{C18E2F7E-933D-4965-B7D1-1EEF228D2AF3}'
$test=[bool]$TestRoot
if($test -ne [bool]$TestFolder){throw 'A test needs both its key and its folder'}
if(!$test -and ($FailAt -or $NoRollback)){throw 'Fault injection is for tests only'}
if($test){
    $hive=[Microsoft.Win32.Registry]::CurrentUser
    $render="$TestRoot\Render";$classes="$TestRoot\Classes";$apoKeys="$TestRoot\Child APOs"
    $audio="$TestRoot\Audio"
    $folder="$TestFolder\engine";$records="$TestFolder\records"
}else{
    $hive=[Microsoft.Win32.Registry]::LocalMachine
    $render='SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Render'
    $classes='SOFTWARE\Classes';$apoKeys='SOFTWARE\EqualizerAPO\Child APOs'
    $audio='SOFTWARE\Microsoft\Windows\CurrentVersion\Audio'
    $folder="$env:ProgramFiles\Phase EQ";$records="$env:ProgramData\Phase EQ"
}
# The engine writes to these only if they already exist.
$logs="$folder\PhaseAudio.dll.log","$folder\PhaseAudio.dll.now"
$record="$records\undo.json"
# An engine on its way in, and the one it replaces. Windows may still have that loaded.
$spare="$folder\PhaseAudio.new","$folder\PhaseAudio.old"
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
function Remove-Value([string]$Path,[string]$Name){
    $rights=[Security.AccessControl.RegistryRights]'ReadKey,SetValue'
    $key=$hive.OpenSubKey($Path,[Microsoft.Win32.RegistryKeyPermissionCheck]::ReadWriteSubTree,$rights)
    if(!$key){throw "Missing key $Path"}
    try{
        $key.DeleteValue($Name,$false)
        if($key.GetValueNames() -contains $Name){throw "Windows did not remove $Name"}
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
# Windows lets anyone create files in ProgramData. Undo does as its record says, as an
# administrator, so only an administrator may have written it.
$trusted=@('S-1-5-32-544','S-1-5-18')
if($test){$trusted+=[Security.Principal.WindowsIdentity]::GetCurrent().User.Value}
function Assert-Trusted([string]$Path){
    $owner=(Get-Acl -LiteralPath $Path).GetOwner([Security.Principal.SecurityIdentifier]).Value
    if($owner -notin $trusted -or ([IO.File]::GetAttributes($Path) -band [IO.FileAttributes]::ReparsePoint)){
        throw "Another program made $Path. Nothing was changed. Delete it, then try again."
    }
}
function Protect-Records{
    [IO.Directory]::CreateDirectory($records)|Out-Null
    Assert-Trusted $records
    # Set-Acl would also write the owner and audit list. Only who may change it matters.
    $acl=New-Object Security.AccessControl.DirectorySecurity
    $acl.SetAccessRuleProtection($true,$false)
    foreach($sid in $trusted+'S-1-5-32-545'){
        $acl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new([Security.Principal.SecurityIdentifier]::new($sid),
            $(if($sid -in $trusted){'FullControl'}else{'ReadAndExecute'}),'ContainerInherit,ObjectInherit','None','Allow'))
    }
    $at=New-Object IO.DirectoryInfo $records
    if('IO.FileSystemAclExtensions' -as [type]){[IO.FileSystemAclExtensions]::SetAccessControl($at,$acl)}else{$at.SetAccessControl($acl)}
}
function Read-Record{
    if(!(Test-Path -LiteralPath $record -PathType Leaf)){throw 'No undo record. Nothing was attached by this tool.'}
    Assert-Trusted $records
    Assert-Trusted $record
    $r=[IO.File]::ReadAllText($record) | ConvertFrom-Json
    # Schemas 1 to 3 held one output. Schema 3 could also name the output Phase had
    # just left, whose keys may still need removing. Schema 4 lists every output.
    # Schema 5 adds whether Phase let Windows load unsigned effects, and the value before.
    if($r.Schema -in 1,2,3){
        $r=[pscustomobject]@{
            Schema=5;Allowed=$null;Previous=$(if($r.PSObject.Properties['Previous']){[string]$r.Previous}else{''})
            Outputs=@([pscustomobject]@{Endpoint=$r.Endpoint;Output=$r.Output;Slots=@($r.Slots);Snapshot=@($r.Snapshot)})
        }
    }elseif($r.Schema -eq 4){
        $r=[pscustomobject]@{Schema=5;Allowed=$null;Previous=[string]$r.Previous;Outputs=@($r.Outputs)}
    }elseif($r.Schema -ne 5){throw 'Unreadable undo record'}
    $r.Outputs=@($r.Outputs)
    foreach($id in @(Get-Ids $r)+@($r.Previous | Where-Object {$_})){if($id -notmatch "^$guid$"){throw 'Unreadable undo record'}}
    $r
}
function Get-Ids($Set){@($Set.Outputs | ForEach-Object {$_.Endpoint})}
function Write-Record($Value){
    # Replace the only record in one go. A power cut must never leave half of one.
    [IO.File]::WriteAllText("$record.new",($Value | ConvertTo-Json -Depth 8))
    if(Test-Path -LiteralPath $record){[IO.File]::Replace("$record.new",$record,[NullString]::Value)}
    else{[IO.File]::Move("$record.new",$record)}
}
function Put-Slot([string]$Fx,$Slot,[string]$Side){
    $value=$Slot.$Side
    if($null -eq $value){Remove-Value $Fx $Slot.Name}
    elseif($Slot.Name -like "$modeSet,*"){Set-Value $Fx $Slot.Name ([string[]]@($value)) 'MultiString'}
    else{Set-Value $Fx $Slot.Name $value}
}
function Get-Held([string]$Fx,$Slots){
    # The slots still as Phase left them, stream first. Without Phase in the stream
    # slot, something newer set this output up. A driver update can do that. Its
    # choices stay. Pairing again can remove an output altogether.
    if(!(Test-Key $Fx)){return}
    $all=@($Slots)
    $stream=$all[$all.Count-1]
    if((Read-Value $Fx $stream.Name) -notin $stream.After,$stream.Before){return}
    for($i=$all.Count-1;$i -ge 0;$i--){
        if((@(Read-Value $Fx $all[$i].Name) -join ';') -eq [string]$all[$i].After){$all[$i]}
    }
}
function Remove-PhaseKeys([string]$Id){
    $own="$render\$Id\FxProperties\$phase"
    foreach($key in "$own\User","$own\Default","$own\Volatile",$own){
        if(Test-Key $key){[PhaseTrial.Keys]::Delete(!$test,$key)}
    }
}
function Test-PhaseSlot([string]$Id){[bool](@(Get-Snapshot $Id) -match "^\{d04e05a6.*$phase")}
function Test-Calls([string]$Id){
    # A Bluetooth headset's hands-free half (111E) only carries calls.
    $p="$render\$Id\Properties"
    "$(Read-Value $p '{b3f8fa53-0004-438e-9003-51a46e139bfc},39') $(Read-Value $p '{b3f8fa53-0004-438e-9003-51a46e139bfc},2')" -match '\{0000111E-|BTHHFENUM'
}
function Test-Apo{(Test-Key "$classes\AudioEngine\AudioProcessingObjects\$apoStream") -and (Test-Key "$classes\CLSID\$apoStream")}
function Get-Original([string]$Fx,$Output,$Slot){
    # What an undo puts in a slot. Equalizer APO may have been removed since Phase took
    # its place. Its effects are then gone, and naming them could silence the maker's.
    if($Slot.Before -notin $apoStream,$apoLast -or (Test-Apo)){return $Slot.Before}
    # The maker's last effect has been back since Phase arrived.
    if($Slot.Before -eq $apoLast){return $Slot.After}
    # Its first one was recorded, except by the earliest records. Never guess.
    $maker=if($Output.PSObject.Properties['Skipped']){[string]$Output.Skipped}
    if($maker -match "^$guid$" -and ((Test-Key "$classes\AudioEngine\AudioProcessingObjects\$maker") -or
        (Read-Key $Fx {param($k) $k.GetValueNames() -contains "$maker,100"}))){return $maker}
}
function Restore-Slots($Output){
    $fx="$render\$($Output.Endpoint)\FxProperties"
    foreach($s in @(Get-Held $fx $Output.Slots)){
        Put-Slot $fx ([pscustomobject]@{Name=$s.Name;Before=(Get-Original $fx $Output $s)}) 'Before'
    }
}
function Remove-Output($Set,$Output){
    # Give one output back its own effects. The others keep playing. Not $Record:
    # names ignore case, and that would hide the path of the record.
    Restore-Slots $Output
    if(Test-PhaseSlot $Output.Endpoint){throw 'Phase is still in an effect slot'}
    Remove-PhaseKeys $Output.Endpoint
    $Set.Outputs=@($Set.Outputs | Where-Object {$_.Endpoint -ne $Output.Endpoint})
    Write-Record $Set
}
function Show-Changes($Was){
    # Nothing of Phase is left there. Report newer changes, never revert them.
    if(!(Test-Key "$render\$($Was.Endpoint)\FxProperties")){"NOTE Windows no longer has $($Was.Output)";return}
    $diff=@(Compare-Object @($Was.Snapshot) @(Get-Snapshot $Was.Endpoint))
    if(!(Test-Apo)){
        # Expected when Equalizer APO has gone. Anything else in those slots is news.
        $fx="$render\$($Was.Endpoint)\FxProperties"
        $own=@($Was.Slots | Where-Object {$_.Before -in $apoStream,$apoLast -and
            "$(Read-Value $fx $_.Name)" -eq "$(Get-Original $fx $Was $_)"} | ForEach-Object {$_.Name})
        if($own){"NOTE Equalizer APO is no longer on this PC, so $($Was.Output) has the maker's own effects."}
        $diff=@($diff | Where-Object {($_.InputObject -split '\|')[0] -notin $own})
    }
    if($diff){
        "NOTE newer settings by Windows or another tool were kept:"
        $diff | ForEach-Object {"  $($_.SideIndicator) $($_.InputObject)"}
    }
}
function Get-Plan([string]$Id,$Set){
    if($Id -notmatch "^$guid$"){throw 'Name one output by its {GUID}'}
    $fx="$render\$Id\FxProperties"
    # Active, or for Add also absent (4) or unplugged (8). Never disabled or hidden.
    if((Read-Value "$render\$Id" 'DeviceState') -notin $(if($Set){1,4,8}else{1})){throw 'That output is not active'}
    if($Set){
        if((Test-Key "$fx\$phase") -and $Id -notin @(Get-Ids $Set) -and $Id -ne $Set.Previous){throw 'Phase leftovers exist on that output. Inspect them first.'}
    }else{
        if(Test-Path -LiteralPath $record){throw 'Phase is already attached, or an undo is unfinished. Run Undo first.'}
        if((Test-Key $class) -or (Test-Key $effect) -or (Test-Key "$fx\$phase") -or (Test-Path -LiteralPath $folder)){
            throw 'Phase leftovers exist without an undo record. Inspect them first.'
        }
    }
    if(!(Test-Key $fx)){throw 'Windows has no effect settings for this output. Not supported.'}
    $names=@(Read-Key $fx {param($k) $k.GetValueNames()})
    if($names -match ([regex]::Escape($fxSet)+',(13|14|15)$')){throw 'This output chains several effects per slot. Not supported.'}
    if((Read-Value $fx '{1da5d803-d492-4edd-8c23-e0c0ffee7f0e},5')){throw 'Audio enhancements are off for this output'}
    $stream=Read-Value $fx "$fxSet,5"
    $slots=@()
    $used=@($names | Where-Object {$_ -like "$fxSet,*"} | ForEach-Object {Read-Value $fx $_})
    if($used -contains $phase){throw 'Phase is in an effect slot without an undo record. Inspect it first.'}
    if($used -contains $apoStream -or $used -contains $apoLast){
        # APO puts its second half in slot 7, or in 6 where the maker keeps 7.
        $last=@(6,7 | Where-Object {(Read-Value $fx "$fxSet,$_") -eq $apoLast})
        if($stream -ne $apoStream -or $last.Count -ne 1){
            throw 'Equalizer APO is not in both expected slots. Nothing to swap safely.'
        }
        $last="$fxSet,$($last[0])"
        # APO wraps the maker's last effect, which may protect the speaker. Put that
        # exact effect back directly. Empty the slot only if APO recorded that it
        # was empty (!VALUE). Never guess.
        $maker=Read-Value "$apoKeys\$Id" $last
        if($maker -ceq '!VALUE'){$maker=$null}
        elseif($maker -notmatch "^$guid$"){throw "Equalizer APO did not record the maker's last effect"}
        elseif(!(Test-Key "$classes\AudioEngine\AudioProcessingObjects\$maker") -and $names -notcontains "$maker,100"){
            throw "The maker's last effect is no longer registered"
        }
        $skipped=Read-Value "$apoKeys\$Id" "$fxSet,5"
        $slots+=[pscustomobject]@{Step='last';Name=$last;Before=$apoLast;After=$maker}
    }else{
        # Only the stream slot changes. The maker's later effects, which may
        # protect the speaker, stay exactly where they are.
        if($null -ne $stream -and ($stream -isnot [string] -or $stream -notmatch "^$guid$")){throw 'Unknown value in the stream effect slot'}
        # Older drivers use slots 1 and 2. Windows may ignore those once a newer slot is filled.
        $old=@(1,2 | Where-Object {$names -contains "$fxSet,$_"})
        $new=@(5,6,7 | Where-Object {$names -contains "$fxSet,$_"})
        if($old -and !$new){throw 'This output uses older effect slots. Not supported.'}
        $skipped=$stream
        # An empty slot often has no list of the streams it serves. Add the ordinary kind.
        if($names -notcontains "$modeSet,5"){
            $slots+=[pscustomobject]@{Step='modes';Name="$modeSet,5";Before=$null;After=$defaultMode}
        }
    }
    # Always last. Only then does the stream slot start using Phase.
    $slots+=[pscustomobject]@{Step='stream';Name="$fxSet,5";Before=$stream;After=$phase}
    # Missing on a PC that never had an unsigned effect. Setup must ask before changing it.
    if(!$AllowUnsigned -and !(Test-Unsigned)){throw 'This PC does not accept unsigned audio effects'}
    $dll=(Resolve-Path -LiteralPath $Engine).ProviderPath
    $bytes=[IO.File]::ReadAllBytes($dll)
    $machine=[BitConverter]::ToUInt16($bytes,4+[BitConverter]::ToInt32($bytes,60))
    # An emulated shell can report its own architecture as that of Windows.
    $native=(Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager\Environment').PROCESSOR_ARCHITECTURE
    $expected=if($native -eq 'ARM64'){0xAA64}else{0x8664}
    if($machine -ne $expected){throw "This copy of Phase EQ is for a different processor. Install the $(if($native -eq 'ARM64'){'ARM64'}else{'x64'}) one."}
    [pscustomobject]@{
        Endpoint=$Id
        Output=[string](Read-Value "$render\$Id\Properties" '{a45c254e-df1c-4efd-8020-67d146a850e0},2')
        Engine=$dll;Hash=(Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash
        Slots=$slots
        Skipped=$(if($skipped -match "^$guid$"){$skipped}else{'nothing'})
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
function Test-Unsigned{(Read-Value $audio 'DisableProtectedAudioDG') -eq 1}
function Get-Allowed{
    # What to put back later, or nothing when the PC already accepts unsigned effects.
    # PowerShell 5.1 writes a function's missing answer to JSON as {}, so say null outright.
    if(Test-Unsigned){return $null}
    $was=Read-Value $audio 'DisableProtectedAudioDG'
    [pscustomobject]@{Before=$(if($null -eq $was){$null}else{[int]$was})}
}
function Find-Unsigned{
    # Another app's effect that Windows would refuse to load without the setting.
    foreach($id in @(Read-Key "$classes\AudioEngine\AudioProcessingObjects" {param($k) $k.GetSubKeyNames()})){
        if($id -eq $phase){continue}
        $dll=[Environment]::ExpandEnvironmentVariables([string](Read-Value "$classes\CLSID\$id\InprocServer32" '')).Trim('"')
        if(!$dll){continue}
        if(![IO.Path]::IsPathRooted($dll)){$dll=[IO.Path]::Combine([Environment]::SystemDirectory,$dll)}
        if((Test-Path -LiteralPath $dll -PathType Leaf) -and (Get-AuthenticodeSignature -LiteralPath $dll).Status -ne 'Valid'){
            $name=[string](Read-Value "$classes\AudioEngine\AudioProcessingObjects\$id" 'FriendlyName')
            return $(if($name){$name}else{[IO.Path]::GetFileName($dll)})
        }
    }
}
function Reset-Unsigned($Set){
    # Only a setting Phase changed, and only while it is still as Phase left it.
    if(!$Set.Allowed -or !(Test-Unsigned)){return}
    $other=Find-Unsigned
    if($other){"NOTE Windows still accepts unsigned effects, because $other needs it.";return}
    if($null -eq $Set.Allowed.Before){Remove-Value $audio 'DisableProtectedAudioDG'}
    else{Set-Value $audio 'DisableProtectedAudioDG' ([int]$Set.Allowed.Before) 'DWord'}
}
function Undo-Attach{
    $r=Read-Record
    # Sound first, on every output. Stop using Phase before anything it needs goes away.
    foreach($o in $r.Outputs){Restore-Slots $o}
    foreach($o in $r.Outputs){if(Test-PhaseSlot $o.Endpoint){throw 'Phase is still in an effect slot. Nothing was removed.'}}
    $kept=@(Reset-Unsigned $r)
    if($RestartAudio){Restart-Audio}
    foreach($o in $r.Outputs){Remove-PhaseKeys $o.Endpoint}
    if($r.Previous){Remove-PhaseKeys $r.Previous}
    foreach($key in "$class\InprocServer32",$class,$effect){
        if(Test-Key $key){[PhaseTrial.Keys]::Delete(!$test,$key)}
    }
    if(Test-Path -LiteralPath "$folder\PhaseAudio.dll.log"){
        Copy-Item -LiteralPath "$folder\PhaseAudio.dll.log" -Destination "$records\engine.log"
    }
    # This script's own copy goes last, so an interrupted undo can be repeated.
    foreach($file in @("$folder\PhaseAudio.dll")+$spare+$logs+"$folder\Attach.ps1"){
        if(Test-Path -LiteralPath $file){
            try{[IO.File]::Delete($file)}
            catch{throw 'Your original effects are back. Windows still holds the engine file. Run Undo again with -RestartAudio.'}
        }
    }
    if(Test-Path -LiteralPath $folder){[IO.Directory]::Delete($folder,$false)}
    $changes=@($r.Outputs | ForEach-Object {Show-Changes $_})
    $names=@($r.Outputs | ForEach-Object {$_.Output}) -join ', '
    Copy-Item -LiteralPath $record -Destination "$records\last-undo.json"
    if(Test-Path -LiteralPath "$record.new"){[IO.File]::Delete("$record.new")}
    [IO.File]::Delete($record)
    if($Forget){
        foreach($file in 'last-undo.json','engine.log'){[IO.File]::Delete("$records\$file")}
        # Not if anyone else put something there.
        if(!@(Get-ChildItem -LiteralPath $records -Force)){[IO.Directory]::Delete($records,$false)}
    }
    $kept
    $changes
    if($changes){"PASS ${names}: Phase removed."}
    else{"PASS ${names}: original effects restored and Phase removed."}
}

function Test-Engine{
    (Test-Path -LiteralPath "$folder\PhaseAudio.dll" -PathType Leaf) -and (Test-Key "$class\InprocServer32") -and (Test-Key $effect)
}
function Update-Engine{
    # Windows keeps the running engine open but lets it be renamed. The next audio restart loads the new one.
    $new,$old=$spare
    $hash=(Get-FileHash -LiteralPath $Engine -Algorithm SHA256).Hash
    if((Get-FileHash -LiteralPath "$folder\PhaseAudio.dll" -Algorithm SHA256).Hash -eq $hash){return $false}
    Copy-Item -LiteralPath $Engine -Destination $new
    if((Get-FileHash -LiteralPath $new -Algorithm SHA256).Hash -ne $hash){throw 'Engine copy differs'}
    if(Test-Path -LiteralPath $old){[IO.File]::Delete($old)}
    [IO.File]::Move("$folder\PhaseAudio.dll",$old)
    try{[IO.File]::Move($new,"$folder\PhaseAudio.dll")}
    catch{[IO.File]::Move($old,"$folder\PhaseAudio.dll");throw}
    $true
}
function Start-Attach{
    $p=Get-Plan $Endpoint
    $fx="$render\$($p.Endpoint)\FxProperties"
    Protect-Records
    if(Test-Path -LiteralPath $record){Assert-Trusted $record}
    Write-Record ([pscustomobject]@{Schema=5;Allowed=Get-Allowed;Previous='';Outputs=@($p)})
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
        # Get-Plan has checked that this was agreed to.
        Step 'allow' {if(!(Test-Unsigned)){Set-Value $audio 'DisableProtectedAudioDG' 1 'DWord'}}
        foreach($s in $p.Slots){Step $s.Step {Put-Slot $fx $s 'After'}}
        Step 'restart' {if($RestartAudio -and $Stage -eq 'Attach'){Restart-Audio}}
    }catch{
        $why=$_.Exception.Message
        if($NoRollback){throw}
        try{$null=Undo-Attach}catch{throw "Attach failed: $why. Undo also needs attention: $($_.Exception.Message)"}
        throw "Attach failed and was undone: $why"
    }
    "PASS Phase is registered on $($p.Output). Registration only. Undo record: $record"
}
function Add-Outputs([bool]$Changed){
    # A named output must succeed. The rest are covered where they can be.
    $r=Read-Record
    if($Endpoint -and $Endpoint -notmatch "^$guid$"){throw 'Name one output by its {GUID}'}
    # The engine stays registered and in place. Only outputs are added.
    if(!(Test-Engine)){throw 'An undo is unfinished. Run Undo first.'}
    $Engine="$folder\PhaseAudio.dll"
    Protect-Records
    # The script beside the engine must understand the record before it is written.
    if($PSCommandPath -ne "$folder\Attach.ps1"){Copy-Item -LiteralPath $PSCommandPath -Destination "$folder\Attach.ps1"}
    if($r.Previous){
        if($r.Previous -notin @(Get-Ids $r)){Remove-PhaseKeys $r.Previous}
        $r.Previous='';Write-Record $r
    }
    if($AllowUnsigned -and !(Test-Unsigned)){
        # Something turned it off since. Keep the first value, from before Phase.
        if(!$r.Allowed){$r.Allowed=Get-Allowed;Write-Record $r}
        Set-Value $audio 'DisableProtectedAudioDG' 1 'DWord'
        $Changed=$true
    }
    $others=@(Read-Key $render {param($k) $k.GetSubKeyNames()}) | Where-Object {$_ -ne $Endpoint -and !(Test-Calls $_)}
    $added=@();$failed=''
    foreach($id in @($Endpoint | Where-Object {$_})+@($others)){
        $fx="$render\$id\FxProperties"
        $was=$r.Outputs | Where-Object {$_.Endpoint -eq $id}
        if($was -and (Read-Value $fx "$fxSet,5") -eq $phase){continue}
        $p=$null
        try{
            # A driver update took Phase off this output. Set it up again from what is there now.
            if($was){Remove-Output $r $was}
            $p=Get-Plan $id $r
            # Recorded before anything changes, so Undo covers a crash at any step.
            $r.Outputs=@($r.Outputs)+$p
            Step 'record' {Write-Record $r}
            Step 'keys' {
                [PhaseTrial.Keys]::Create(!$test,"$fx\$phase")
                [PhaseTrial.Keys]::Create(!$test,"$fx\$phase\User")
            }
            foreach($s in $p.Slots){Step $s.Step {Put-Slot $fx $s 'After'}}
            $added+=$p.Output
        }catch{
            $why=$_.Exception.Message
            # A pretend crash stops everything. An output that can't take Phase never does.
            if($NoRollback -and $why -like 'Injected*'){throw}
            if($p){
                try{Remove-Output $r $p}
                catch{throw "Adding $($p.Output) failed: $why. Going back also needs attention: $($_.Exception.Message)"}
            }
            if($id -eq $Endpoint){$failed=$why}
            "SKIPPED $(Read-Value "$render\$id\Properties" '{a45c254e-df1c-4efd-8020-67d146a850e0},2') ${id}: $why"
        }
    }
    if(($added -or $Changed) -and $RestartAudio){Restart-Audio}
    if($failed){throw "That output was not added and is unchanged: $failed"}
    "PASS Phase added to $($added.Count) outputs: $($added -join ', '). On $($r.Outputs.Count) in all. Registration only. Undo record: $record"
}

if(!$test -and $Stage -in 'Setup','Attach','Add','Undo'){
    $me=[Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
    if(!$me.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'Run this from an elevated shell'}
}
switch($Stage){
    'Plan'{
        $r=if(Test-Path -LiteralPath $record){Read-Record}
        if($r -and !(Test-PhaseSlot $Endpoint)){
            $Engine="$folder\PhaseAudio.dll"
            $p=Get-Plan $Endpoint $r
            "Joins: $(@($r.Outputs | ForEach-Object {$_.Output}) -join ', ')"
        }else{$p=Get-Plan $Endpoint}
        "Output: $($p.Output) $($p.Endpoint)"
        foreach($s in $p.Slots){"  $($s.Name): $(if($null -eq $s.Before){'empty'}else{$s.Before}) -> $(if($null -eq $s.After){'empty'}else{$s.After})"}
        "Maker's stream effect not running while Phase is attached: $($p.Skipped)"
        "Engine: $($p.Engine) ($($p.Hash.Substring(0,12)))"
        'PASS ready. Nothing was changed.'
    }
    'Attach'{Start-Attach}
    'Add'{Add-Outputs $false}
    'Setup'{
        $changed=$false;$fresh=$false
        if(Test-Path -LiteralPath $record){
            if(Test-Engine){$changed=Update-Engine}
            else{Undo-Attach}
        }
        if(!(Test-Path -LiteralPath $record)){
            Start-Attach
            $changed=$fresh=$true
        }
        try{
            # One break in the sound, after every output is ready.
            Step 'finish' {Add-Outputs $changed}
        }catch{
            $why=$_.Exception.Message
            if($NoRollback -or !$fresh){throw}
            try{$null=Undo-Attach}catch{throw "Setup failed: $why. Undo also needs attention: $($_.Exception.Message)"}
            throw "Setup failed and was undone: $why"
        }
        # Undo removes it if Windows has not let go yet.
        if(Test-Path -LiteralPath $spare[1]){try{[IO.File]::Delete($spare[1])}catch{}}
    }
    'Undo'{Undo-Attach}
    'Status'{
        if(Test-Path -LiteralPath $record){"Attached, or undo unfinished: $record"}else{'Not attached'}
        $log=if(Test-Path -LiteralPath "$folder\PhaseAudio.dll.log"){"$folder\PhaseAudio.dll.log"}else{"$records\engine.log"}
        if(Test-Path -LiteralPath $log){"Engine log ${log}:";Get-Content -LiteralPath $log -Tail 40}
    }
}
