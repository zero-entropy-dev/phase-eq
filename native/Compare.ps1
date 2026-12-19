# Swaps files between the native editor and a built C# editor, and compares every byte
# each would send to Windows. Uses its own folder, never your saved sounds.
param([Parameter(Mandatory)][string]$Editor,[Parameter(Mandatory)][string]$Check)
$ErrorActionPreference='Stop'
$folder="$(Split-Path (Resolve-Path $Check).Path -Parent)\trade-data"
& $Check $folder give
if($LASTEXITCODE){throw 'The native half failed'}
$types=[Reflection.Assembly]::LoadFrom((Resolve-Path $Editor).Path)
$any=[Reflection.BindingFlags]'Public,NonPublic,Instance,Static'
$library=$types.GetType('Phase.EqLibrary')
$encode=$types.GetType('Phase.NativeProfile').GetMethod('Encode',$any)
function Get-Hex($sound){[Convert]::ToHexString([byte[]]$encode.Invoke($null,@(,$sound)))}
function Invoke-Library($on,$name,$with){$library.GetMethod($name,$any).Invoke($on,$with)}
$ours=$library.GetConstructors($any)[0].Invoke([object[]]@([string]$folder,[string]"$folder\Outputs\Preview"))
$sounds=Invoke-Library $ours 'Read' @()
$session=Invoke-Library $ours 'Restore' @()
if($sounds.Count -ne 200){throw "Read $($sounds.Count) sounds"}
if($session.Name -cne "Caf$([char]0xe9) $([char]::ConvertFromUtf32(0x1F3A7))" -or !$session.IsB -or !$session.Bypassed){throw 'The session changed'}
$seen=@{}
foreach($name in $sounds.Keys){$seen[$name]=Get-Hex $sounds[$name]}
$seen['Session']=Get-Hex $session.Current
$seen['Kept']=Get-Hex $session.Saved
$seen['Other']=Get-Hex $session.Other.Current
$lines=[IO.File]::ReadAllLines((Join-Path $folder 'from-native.txt'))
if($lines.Count -ne 203){throw 'Missing lines'}
foreach($line in $lines){
    $name,$hex=$line -split ' ',2
    if($seen[$name] -cne $hex){throw "$name differs`n$hex`n$($seen[$name])"}
}
# Now the C# editor writes everything again and the native one reads it.
$null=Invoke-Library $ours 'Save' @('Extra',$session.Saved,$null)
$null=Invoke-Library $ours 'Remember' @(,$session)
$seen['Extra']=Get-Hex $session.Saved
[IO.File]::WriteAllLines((Join-Path $folder 'from-managed.txt'),[string[]]@($seen.Keys|ForEach-Object{"$_ $($seen[$_])"}))
& $Check $folder back
if($LASTEXITCODE){throw 'The native editor read something different'}
