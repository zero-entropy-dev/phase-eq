# Gathers the files for a release and checks them. Publishes only with -Publish, which GitHub
# does when a version tag is pushed. Every other push rehearses it.
param([Parameter(Mandatory)][string]$From,[Parameter(Mandatory)][string]$To,[string]$Tag,[switch]$Publish)
$ErrorActionPreference='Stop'
$top=Split-Path $PSScriptRoot -Parent
if((Get-Content -LiteralPath "$top/native/version.h" -Raw) -notmatch '#define PHASE_VERSION "(\d+\.\d+\.\d+)"'){throw 'native/version.h has no clear version'}
$version=$Matches[1]
if($Tag -and $Tag -ne $version){throw "The tag is $Tag, but native/version.h says $version"}
if($Publish -and !$Tag){throw 'Publishing needs a tag'}

$notes="$PSScriptRoot/release-notes.md"
$text=Get-Content -LiteralPath $notes -Raw
$readme=Get-Content -LiteralPath "$top/README.md" -Raw
[void](New-Item -ItemType Directory -Force $To)
$files=foreach($arch in 'x64','arm64'){
    $name="PhaseEQ-$version-$arch.msi"
    # Both pages link straight to the file. Push the tag first and main once it is published, or
    # the README's links lead nowhere meanwhile.
    $link="](https://github.com/zero-entropy-dev/phase-eq/releases/download/$version/$name)"
    if(!$text.Contains($link)){throw "release-notes.md doesn't link to $name. Update it for $version"}
    if(!$readme.Contains($link)){throw "README.md doesn't link to $name. Update it for $version"}
    Copy-Item -LiteralPath "$From/PhaseEQ-$arch.msi" -Destination "$To/$name"
    "$To/$name"
}
$sums=foreach($file in $files){"$((Get-FileHash -LiteralPath $file).Hash.ToLower())  $(Split-Path $file -Leaf)"}
[IO.File]::WriteAllText("$((Resolve-Path -LiteralPath $To).Path)/SHA256SUMS.txt",($sums -join "`n")+"`n")
Copy-Item -LiteralPath "$top/LICENSE" -Destination "$To/LICENSE.txt"
$files+="$To/LICENSE.txt","$To/SHA256SUMS.txt"
$sums
if(!$Publish){"PASS $version is ready to release. Nothing was published.";return}

# Before 1.0 it is a beta, which GitHub calls a pre-release.
$beta=[version]$version -lt [version]'1.0.0'
$options=@('--verify-tag','--title',"Phase EQ $version$(if($beta){' beta'})",'--notes-file',$notes)
if($beta){$options+='--prerelease'}
gh release create $Tag @files @options
if($LASTEXITCODE){throw 'GitHub did not publish the release'}
"PASS published $version"
