param([string]$GameDir = 'C:\Program Files (x86)\Steam\steamapps\common\DoorKickers2')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'PluginFiles.ps1')
Assert-GameClosed
$exe = Join-Path $GameDir 'DoorKickers2.exe'
if ((Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash -notin $SupportedSha256) {
    throw 'Unsupported DoorKickers2.exe. This plugin requires the audited Steam 1.14 build.'
}
$source = Join-Path $PSScriptRoot 'mod'
foreach ($entry in $PluginFiles) {
    $file = Join-Path $source $entry
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing package file $file" }
}
$target = Get-PluginDestination
$marker = Join-Path $target '.operator-camera-owner'
if (Test-Path -LiteralPath $target) {
    Assert-OwnedDestination $target
    Assert-PluginPaths $target
} else {
    New-Item -Path $target -ItemType Directory | Out-Null
    Set-Content -LiteralPath $marker -Value $OwnerId -Encoding ASCII
}
$native = Join-Path $target 'native'
if (-not (Test-Path -LiteralPath $native)) { New-Item -Path $native -ItemType Directory | Out-Null }
foreach ($entry in $PluginFiles) {
    $destination = Join-Path $target $entry
    if ($entry -eq 'native\OperatorCamera.ini' -and (Test-Path -LiteralPath $destination)) { continue }
    Copy-Item -LiteralPath (Join-Path $source $entry) -Destination $destination -Force
}
$manifest = Join-Path $target 'mod.xml'
$xml = New-Object System.Xml.XmlDocument
$xml.Load($manifest)
$xml.DocumentElement.SetAttribute('title', 'DK2FPSOperator (Local Test)')
$xml.Save($manifest)
Write-Host "Installed DK2FPSOperator to $target"
Write-Host 'In Mods, disable Operator Camera and DK2FPSOperator, then enable DK2FPSOperator (Local Test).'
Write-Host 'Fully quit and relaunch through Steam.'
if (-not ((Test-Path -LiteralPath (Join-Path $GameDir 'dk2ml.dll')) -and
          (Test-Path -LiteralPath (Join-Path $GameDir 'dbghelp.dll')))) {
    Write-Warning 'DK2 Modloader is a separate prerequisite. See README.md for setup.'
}
