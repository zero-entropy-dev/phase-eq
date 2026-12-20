# Makes the installer from the program Check.ps1 built and tested. Installs nothing.
# One file for one person: no administrator, until the app asks to set up the engine.
param([switch]$X64)
$ErrorActionPreference='Stop'
$arch=if($X64){'x64'}else{'arm64'}
$top=Split-Path $PSScriptRoot -Parent
$tested="$top\bin\native$(if($X64){'-x64'})\PhaseEQ.Native.exe"
$dir="$top\bin\installer\$arch"
$out="$top\bin\installer\PhaseEQ-$arch.msi"
if(!(Test-Path -LiteralPath $tested -PathType Leaf)){throw "Run native/Check.ps1$(if($X64){' -X64'}) first"}
$bytes=[IO.File]::ReadAllBytes($tested)
$machine=[BitConverter]::ToUInt16($bytes,4+[BitConverter]::ToInt32($bytes,60))
if($machine -ne $(if($X64){0x8664}else{0xAA64})){throw "That program is not for $arch"}
# The last number is the build. Windows Installer ignores it for the product but replaces
# an older program only with a higher one, so native/version.h rises for every package.
$about=(Get-Item -LiteralPath $tested).VersionInfo
$fileVersion=$about.FileVersion
if($fileVersion -notmatch '^(\d+\.\d+\.\d+)\.\d+$' -or $about.FileVersionRaw -ne [version]$fileVersion){throw 'The program has no clear version. Check native/version.h'}
$version=$Matches[1]
# Never change these two, or updates would install beside the old version.
$upgrade='{DD090625-D859-4BF2-8343-FF1D0B52201B}'
$component=if($X64){'{F830D5F9-F0FC-437C-A7F7-CCB9C679C55A}'}else{'{E09504CD-38E4-46E7-BF5F-2C772075242E}'}

[void][IO.Directory]::CreateDirectory($dir)
Copy-Item -LiteralPath $tested -Destination "$dir\PhaseEQ.exe" -Force
$ddf="$dir\PhaseEQ.ddf"
[IO.File]::WriteAllLines($ddf,@('.OPTION EXPLICIT','.Set CabinetNameTemplate=PhaseEQ.cab','.Set DiskDirectoryTemplate=.','.Set MaxDiskSize=0',
    '.Set InfFileName=PhaseEQ.inf','.Set RptFileName=PhaseEQ.rpt','.Set Cabinet=on','.Set Compress=on','.Set CompressionType=LZX','.Set CompressionMemory=21',
    'PhaseEQ.exe Player'))
Push-Location $dir
try{& "$env:windir\System32\makecab.exe" /F $ddf | Out-Null;if($LASTEXITCODE){throw 'makecab failed'}}finally{Pop-Location}

$installer=New-Object -ComObject WindowsInstaller.Installer
function Invoke-Msi($On,[string]$Method,[object[]]$With=@()){$On.GetType().InvokeMember($Method,'InvokeMethod',$null,$On,$With)}
function Set-Msi($On,[string]$Name,$Index,$Value){[void]$On.GetType().InvokeMember($Name,'SetProperty',$null,$On,[object[]]@($Index,$Value))}
function Get-Msi($On,[string]$Name,[object[]]$With=@()){$On.GetType().InvokeMember($Name,'GetProperty',$null,$On,$With)}
$database=Invoke-Msi $installer 'OpenDatabase' @($out,3)
# [ ] stand in for the backticks Windows Installer puts around names. Values go in separately.
function Invoke-Sql([string]$Query,[object[]]$Values=@()){
    $row=$null
    if($Values){
        $row=Invoke-Msi $installer 'CreateRecord' @($Values.Count)
        for($i=0;$i -lt $Values.Count;++$i){
            $v=$Values[$i]
            if($v -is [IO.FileInfo]){[void](Invoke-Msi $row 'SetStream' @(($i+1),$v.FullName))}
            elseif($v -is [int]){Set-Msi $row 'IntegerData' ($i+1) $v}
            elseif($null -ne $v){Set-Msi $row 'StringData' ($i+1) $v}
        }
    }
    try{
        $view=Invoke-Msi $database 'OpenView' @($Query.Replace('[','`').Replace(']','`'))
        [void](Invoke-Msi $view 'Execute' @($row))
        [void](Invoke-Msi $view 'Close')
    }catch{throw "Installer query failed: $Query $_"}
}
function Add-Table([string]$Name,[string]$Columns,[string]$Key){Invoke-Sql "CREATE TABLE [$Name] ($Columns PRIMARY KEY $Key)"}
function Add-Row([string]$Table,[Collections.Specialized.OrderedDictionary]$Row){
    $names=@($Row.Keys | ForEach-Object {"[$_]"}) -join ','
    Invoke-Sql "INSERT INTO [$Table] ($names) VALUES ($(@($Row.Keys | ForEach-Object {'?'}) -join ','))" @($Row.Values)
}

$summary=Get-Msi $database 'SummaryInformation' @(12)
foreach($p in @(1,1252),@(2,'Installation Database'),@(3,'Phase EQ'),@(4,'Phase'),@(7,"$(if($X64){'x64'}else{'Arm64'});1033"),
    @(9,[guid]::NewGuid().ToString('B').ToUpperInvariant()),@(14,500),@(15,10)){Set-Msi $summary 'Property' $p[0] $p[1]} # 10: compressed, for one person
[void](Invoke-Msi $summary 'Persist')

Add-Table 'Property' '[Property] CHAR(72) NOT NULL, [Value] CHAR(0) NOT NULL LOCALIZABLE' '[Property]'
$properties=[ordered]@{ProductCode=[guid]::NewGuid().ToString('B').ToUpperInvariant();UpgradeCode=$upgrade;ProductName='Phase EQ';Manufacturer='Phase'
    ProductVersion=$version;ProductLanguage='1033';ARPPRODUCTICON='PhaseEQ.exe';ARPNOMODIFY='1';ARPNOREPAIR='1';INSTALLLEVEL='1'
    ARPURLINFOABOUT='https://github.com/zero-entropy-dev/phase-eq';SecureCustomProperties='PREVIOUSPHASE'}
foreach($name in $properties.Keys){Add-Row 'Property' ([ordered]@{Property=$name;Value=$properties[$name]})}
Add-Table 'Upgrade' '[UpgradeCode] CHAR(38) NOT NULL, [VersionMin] CHAR(20), [VersionMax] CHAR(20), [Language] CHAR(255), [Attributes] LONG NOT NULL, [Remove] CHAR(255), [ActionProperty] CHAR(72) NOT NULL' '[UpgradeCode],[VersionMin],[VersionMax],[Language],[Attributes]'
Add-Row 'Upgrade' ([ordered]@{UpgradeCode=$upgrade;VersionMax=$version;Attributes=513;ActionProperty='PREVIOUSPHASE'})

Add-Table 'Directory' '[Directory] CHAR(72) NOT NULL, [Directory_Parent] CHAR(72), [DefaultDir] CHAR(255) NOT NULL LOCALIZABLE' '[Directory]'
foreach($d in @('TARGETDIR',$null,'SourceDir'),@('LocalAppDataFolder','TARGETDIR','.'),@('UserPrograms','LocalAppDataFolder','Programs'),
    @('PlayerDir','UserPrograms','PhaseEQ'),@('ProgramMenuFolder','TARGETDIR','.'),@('DesktopFolder','TARGETDIR','.')){
    Add-Row 'Directory' ([ordered]@{Directory=$d[0];Directory_Parent=$d[1];DefaultDir=$d[2]})
}
Add-Table 'Component' '[Component] CHAR(72) NOT NULL, [ComponentId] CHAR(38), [Directory_] CHAR(72) NOT NULL, [Attributes] SHORT NOT NULL, [Condition] CHAR(255), [KeyPath] CHAR(72)' '[Component]'
Add-Row 'Component' ([ordered]@{Component='Program';ComponentId=$component;Directory_='PlayerDir';Attributes=256;KeyPath='Player'})
Add-Table 'Feature' '[Feature] CHAR(38) NOT NULL, [Feature_Parent] CHAR(38), [Title] CHAR(64) LOCALIZABLE, [Description] CHAR(255) LOCALIZABLE, [Display] SHORT, [Level] SHORT NOT NULL, [Directory_] CHAR(72), [Attributes] SHORT NOT NULL' '[Feature]'
Add-Row 'Feature' ([ordered]@{Feature='Main';Title='Phase EQ';Display=1;Level=1;Directory_='PlayerDir';Attributes=0})
Add-Table 'FeatureComponents' '[Feature_] CHAR(38) NOT NULL, [Component_] CHAR(72) NOT NULL' '[Feature_],[Component_]'
Add-Row 'FeatureComponents' ([ordered]@{Feature_='Main';Component_='Program'})
Add-Table 'File' '[File] CHAR(72) NOT NULL, [Component_] CHAR(72) NOT NULL, [FileName] CHAR(255) NOT NULL LOCALIZABLE, [FileSize] LONG NOT NULL, [Version] CHAR(72), [Language] CHAR(20), [Attributes] SHORT, [Sequence] SHORT NOT NULL' '[File]'
Add-Row 'File' ([ordered]@{File='Player';Component_='Program';FileName='PhaseEQ.exe';FileSize=[int]$bytes.Length;Version=$fileVersion;Attributes=16384;Sequence=1})
Add-Table 'Media' '[DiskId] SHORT NOT NULL, [LastSequence] LONG NOT NULL, [DiskPrompt] CHAR(64) LOCALIZABLE, [Cabinet] CHAR(255), [VolumeLabel] CHAR(32), [Source] CHAR(72)' '[DiskId]'
Add-Row 'Media' ([ordered]@{DiskId=1;LastSequence=1;Cabinet='#PhaseEQ.cab'})
Add-Row '_Streams' ([ordered]@{Name='PhaseEQ.cab';Data=Get-Item -LiteralPath "$dir\PhaseEQ.cab"})
Add-Table 'Icon' '[Name] CHAR(72) NOT NULL, [Data] OBJECT NOT NULL' '[Name]'
Add-Row 'Icon' ([ordered]@{Name='PhaseEQ.exe';Data=Get-Item -LiteralPath "$top\Equaliser\PhaseEQ.ico"})
Add-Table 'Shortcut' '[Shortcut] CHAR(72) NOT NULL, [Directory_] CHAR(72) NOT NULL, [Name] CHAR(128) NOT NULL LOCALIZABLE, [Component_] CHAR(72) NOT NULL, [Target] CHAR(72) NOT NULL, [Arguments] CHAR(255), [Description] CHAR(255) LOCALIZABLE, [Hotkey] SHORT, [Icon_] CHAR(72), [IconIndex] SHORT, [ShowCmd] SHORT, [WkDir] CHAR(72)' '[Shortcut]'
foreach($place in 'ProgramMenuFolder','DesktopFolder'){
    Add-Row 'Shortcut' ([ordered]@{Shortcut=$place;Directory_=$place;Name='Phase EQ';Component_='Program';Target='[#Player]';Description='Phase EQ';Icon_='PhaseEQ.exe';IconIndex=0;ShowCmd=1;WkDir='PlayerDir'})
}

# Removal first puts the original sound back, which asks. If the engine is still there
# afterwards, the app stays too: without it nobody could remove the engine.
Add-Table 'CustomAction' '[Action] CHAR(72) NOT NULL, [Type] SHORT NOT NULL, [Source] CHAR(72), [Target] CHAR(255)' '[Action]'
Add-Row 'CustomAction' ([ordered]@{Action='RestoreSound';Type=82;Source='Player';Target='--remove [UILevel]'})  # Run it, wait, carry on.
Add-Row 'CustomAction' ([ordered]@{Action='KeepApp';Type=19;Target='Phase EQ was not removed, because your original sound is not back yet. Uninstall it again and choose Remove, then Yes.'})
Add-Row 'CustomAction' ([ordered]@{Action='OpenApp';Type=210;Source='Player';Target='--welcome'})                # Run it and don't wait.
Add-Table 'AppSearch' '[Property] CHAR(72) NOT NULL, [Signature_] CHAR(72) NOT NULL' '[Property],[Signature_]'
Add-Row 'AppSearch' ([ordered]@{Property='PHASEENGINE';Signature_='Engine'})
Add-Table 'RegLocator' '[Signature_] CHAR(72) NOT NULL, [Root] SHORT NOT NULL, [Key] CHAR(255) NOT NULL, [Name] CHAR(255), [Type] SHORT' '[Signature_]'
Add-Row 'RegLocator' ([ordered]@{Signature_='Engine';Root=2;Key='SOFTWARE\Classes\CLSID\{D1407EA2-6804-4A65-99A5-47ED1B2488BC}\InprocServer32';Type=18})
Add-Table 'Signature' '[Signature] CHAR(72) NOT NULL, [FileName] CHAR(255) NOT NULL, [MinVersion] CHAR(20), [MaxVersion] CHAR(20), [MinSize] LONG, [MaxSize] LONG, [MinDate] LONG, [MaxDate] LONG, [Languages] CHAR(255)' '[Signature]'
Add-Table 'InstallExecuteSequence' '[Action] CHAR(72) NOT NULL, [Condition] CHAR(255), [Sequence] SHORT' '[Action]'
$removing='REMOVE AND NOT UPGRADINGPRODUCTCODE'
$conditions=@{RestoreSound=$removing;AppSearch=$removing;KeepApp="PHASEENGINE AND $removing";OpenApp='NOT Installed AND UILevel>2'}
$sequence=0
# Before InstallValidate, so the app has closed by the time Windows looks for files in use.
foreach($action in 'FindRelatedProducts','CostInitialize','FileCost','CostFinalize','MigrateFeatureStates','RestoreSound','AppSearch','KeepApp','InstallValidate',
    'InstallInitialize','RemoveExistingProducts','ProcessComponents','UnpublishFeatures','RemoveShortcuts','RemoveFiles','InstallFiles','CreateShortcuts',
    'RegisterUser','RegisterProduct','PublishFeatures','PublishProduct','InstallFinalize','OpenApp'){
    $sequence+=100
    Add-Row 'InstallExecuteSequence' ([ordered]@{Action=$action;Condition=$conditions[$action];Sequence=$sequence})
}
[void](Invoke-Msi $database 'Commit')
foreach($held in $summary,$database){[void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($held)}
# The queries hold the file open too, until they are collected.
[GC]::Collect();[GC]::WaitForPendingFinalizers()

# Open it as Windows would, installing nothing, and ask what each kind of run would do.
[void]$installer.GetType().InvokeMember('UILevel','SetProperty',$null,$installer,[object[]]@(2))
$session=Invoke-Msi $installer 'OpenPackage' @($out,1)
function Test-Run([string]$What,[hashtable]$State,[string[]]$Expected){
    foreach($name in 'Installed','REMOVE','UPGRADINGPRODUCTCODE','PHASEENGINE','UILevel'){Set-Msi $session 'Property' $name ([string]$State[$name])}
    $runs=@('RestoreSound','KeepApp','OpenApp' | Where-Object {(Invoke-Msi $session 'EvaluateCondition' @($conditions[$_])) -eq 1})
    if(($runs -join ',') -ne ($Expected -join ',')){throw "$What would run '$runs', not '$Expected'"}
}
Test-Run 'A first install' @{UILevel='3'} 'OpenApp'
Test-Run 'A silent install' @{UILevel='2'} @()
Test-Run 'A repair' @{UILevel='3';Installed='1'} @()
Test-Run 'An uninstall' @{UILevel='3';Installed='1';REMOVE='ALL'} 'RestoreSound'
Test-Run 'A declined uninstall' @{UILevel='3';Installed='1';REMOVE='ALL';PHASEENGINE='C:\x'} 'RestoreSound','KeepApp'
Test-Run 'The old version during an update' @{UILevel='2';Installed='1';REMOVE='ALL';UPGRADINGPRODUCTCODE='{x}';PHASEENGINE='C:\x'} @()
# An installed Phase EQ must be found and replaced, not left beside the new one. Reads this PC for real.
$old=@(Get-Msi $installer 'RelatedProducts' @($upgrade))
if($old){
    $had=Get-Msi $installer 'ProductInfo' @($old[0],'VersionString')
    Set-Msi $session 'Property' 'Installed' ''
    if([version]$had -le [version]$version){
        if((Invoke-Msi $session 'DoAction' @('FindRelatedProducts')) -ne 1 -or (Get-Msi $session 'Property' @('PREVIOUSPHASE')) -ne $old[0]){throw "Installed $had would not be replaced"}
        "PASS it replaces the installed $had"
    }else{Write-Warning "Version $had is installed here, which is newer than this package."}
}
# The search for the engine reads this PC for real.
Set-Msi $session 'Property' 'PHASEENGINE' ''
if((Invoke-Msi $session 'DoAction' @('AppSearch')) -ne 1){throw 'The search for the engine failed'}
$key=[Microsoft.Win32.Registry]::LocalMachine.OpenSubKey('SOFTWARE\Classes\CLSID\{D1407EA2-6804-4A65-99A5-47ED1B2488BC}\InprocServer32')
$engine=if($key){[string]$key.GetValue('');$key.Dispose()}else{''}
if((Get-Msi $session 'Property' @('PHASEENGINE')) -ne $engine){throw 'The uninstaller does not see the engine correctly'}
if((Invoke-Msi $session 'DoAction' @('KeepApp')) -ne 3){throw 'A declined uninstall would carry on'}
[void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($session)

# What comes out must be what was tested.
& "$env:windir\System32\expand.exe" "$dir\PhaseEQ.cab" "$dir\Unpacked.exe" | Out-Null
if((Get-FileHash -LiteralPath "$dir\Unpacked.exe").Hash -ne (Get-FileHash -LiteralPath $tested).Hash){throw 'The packed program differs from the tested one'}
"PASS PhaseEQ-$arch.msi $fileVersion, $((Get-Item -LiteralPath $out).Length) bytes. Nothing was installed."
