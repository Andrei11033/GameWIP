# HID Usage Tables status, reproducibility checks, and intentional regeneration.

# ------------------------------------------------------------
# HID Usage Tables commands
# ------------------------------------------------------------

Set-StrictMode -Version Latest

function Invoke-GameWipHidUsageAction
{
    param(
        [Parameter(Mandatory = $true)][ValidateSet('status', 'verify', 'regenerate')][string]$Name,
        [switch]$Offline
    )

    $scriptPath = Join-Path $RepositoryRoot 'foundation/hid/tools/usage_tables.py'
    if (-not (Test-Path -LiteralPath $scriptPath -PathType Leaf))
    {
        throw "HID Usage Tables workflow is missing: $scriptPath"
    }

    $python = Resolve-GameWipPython
    $arguments = @($scriptPath, $Name)
    if ($Offline -and $Name -ne 'status')
    {
        $arguments += '--offline'
    }

    Invoke-GameWipNative `
        -Name "hid-usage-$Name" `
        -FilePath $python.Path `
        -Arguments $arguments `
        -UseWorkspaceTemp
}
