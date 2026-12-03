$SupportedSha256 = @('4B453C079E52102FD4598DE86855B374D290059BD30B82A8E7F73168DF518E40', '9847F612B2CCD97F98A0D8DCDDFDBAE53E23BC24AD6531DB8C5E56B8B0A93B90')
$OwnerId = 'DK2OperatorCamera:9bf2cba5-7fbe-4ec6-b57a-4dd160288212'
$PluginFiles = 'mod.xml', 'native\DK2OperatorCamera.dll', 'native\OperatorCamera.ini'

function Assert-GameClosed {
    if (Get-Process DoorKickers2 -ErrorAction SilentlyContinue) { throw 'Close Door Kickers 2 first.' }
}

function Assert-OrdinaryPath([string]$Path, [bool]$Directory) {
    $item = Get-Item -LiteralPath $Path -Force -ErrorAction SilentlyContinue
    if ($item -and (($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
                    ($item.PSIsContainer -ne $Directory))) {
        throw "Unexpected file type at $Path"
    }
}

function Get-PluginDestination {
    if (-not $env:LOCALAPPDATA) { throw 'LOCALAPPDATA is not set.' }
    $base = $env:LOCALAPPDATA
    foreach ($component in 'KillHouseGames', 'DoorKickers2', 'mods') {
        $base = Join-Path $base $component
        Assert-OrdinaryPath $base $true
    }
    $target = Join-Path $base 'DK2FPSOperator-LocalTest'
    Assert-OrdinaryPath $target $true
    $target
}

function Assert-OwnedDestination([string]$Target) {
    $marker = Join-Path $Target '.operator-camera-owner'
    Assert-OrdinaryPath $marker $false
    if (-not (Test-Path -LiteralPath $marker -PathType Leaf) -or
        (Get-Content -LiteralPath $marker -Raw).Trim() -ne $OwnerId) {
        throw "Refusing to change an unowned folder at $Target"
    }
}

function Assert-PluginPaths([string]$Target) {
    Assert-OrdinaryPath (Join-Path $Target 'native') $true
    foreach ($entry in $PluginFiles) {
        Assert-OrdinaryPath (Join-Path $Target $entry) $false
    }
}
