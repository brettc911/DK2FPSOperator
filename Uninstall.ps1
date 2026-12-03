$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'PluginFiles.ps1')
Assert-GameClosed
$target = Get-PluginDestination
if (-not (Test-Path -LiteralPath $target)) {
    Write-Host 'Operator Camera is already absent.'
    return
}
Assert-OwnedDestination $target
Assert-PluginPaths $target
foreach ($entry in $PluginFiles) {
    $file = Join-Path $target $entry
    if (Test-Path -LiteralPath $file -PathType Leaf) { Remove-Item -LiteralPath $file }
}
Remove-Item -LiteralPath (Join-Path $target '.operator-camera-owner')
foreach ($folder in (Join-Path $target 'native'), $target) {
    if ((Test-Path -LiteralPath $folder -PathType Container) -and
        -not (Get-ChildItem -LiteralPath $folder -Force | Select-Object -First 1)) {
        [IO.Directory]::Delete($folder)
    }
}
Write-Host 'Removed Operator Camera plugin files.'
