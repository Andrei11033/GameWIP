# Setup entry point. Reusable behavior lives under setup/lib/.

# ------------------------------------------------------------
# Command-line contract and bootstrap
# ------------------------------------------------------------

[CmdletBinding()]
param(
    [Parameter(Position = 0)][string]$Action = 'menu',
    [string]$Branch,
    [switch]$NonInteractive,
    [switch]$Yes,
    [switch]$SkipDocs,
    [switch]$Preview,
    [switch]$Json,
    [switch]$Quiet,
    [switch]$NoColor,
    [ValidateSet('Summary', 'Stream', 'LogOnly')][string]$OutputMode = 'Stream'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

if ($Quiet)
{
    $OutputMode = 'LogOnly'
}

$RepositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
. (Join-Path $PSScriptRoot '../lib/Bootstrap.ps1') -RepositoryRoot $RepositoryRoot
. (Join-Path $PSScriptRoot 'lib/Orchestration.ps1')

# ------------------------------------------------------------
# Early command validation and common exits
# ------------------------------------------------------------

if ($Action -in @('--help', '-h', '-?'))
{
    $Action = 'help'
}
$resolvedAction = Resolve-GameWipSetupActionName -Name $Action

if ($null -eq $resolvedAction)
{
    $declaredAction = @($SetupActionConfig.Actions | Where-Object { [string]$_.Id -ieq $Action } | Select-Object -First 1)

    if ($declaredAction.Count -eq 1 -and $declaredAction[0].ContainsKey('Platforms'))
    {
        $supportedPlatforms = @($declaredAction[0].Platforms | ForEach-Object {
                if ([string]$_ -eq 'windows')
                {
                    'Windows'
                }
                elseif ([string]$_ -eq 'linux')
                {
                    'Linux'
                }
                else
                {
                    [string]$_
                }
            })
        $platformList = $supportedPlatforms -join ' or '

        Write-GameWipHost "Setup action '$Action' is supported on $platformList only." -ForegroundColor Red
        Write-Host "Run the setup helper on $platformList to use this action."
        exit 2
    }

    Write-GameWipHost "Unknown setup action '$Action'." -ForegroundColor Red

    if (Test-GameWipWindowsHost)
    {
        Write-Host 'Run .\setup.bat list to see available actions.'
    }
    else
    {
        Write-Host 'Run bash ./setup.sh list to see available actions.'
    }
    exit 2
}
$Action = $resolvedAction

if ($Action -notin @('help', 'list', 'menu'))
{
    Assert-GameWipSetupActionOptions -Action $Action -BoundParameters $PSBoundParameters
}

if ($Action -eq 'help')
{
    Show-GameWipSetupHelp
    exit 0
}

if ($Action -eq 'list')
{
    Show-GameWipSetupActionCatalog
    exit 0
}

if ($Action -eq 'menu')
{
    if ($NonInteractive)
    {
        Write-GameWipHost 'The setup menu cannot run with -NonInteractive. Choose an explicit setup action.' -ForegroundColor Red
        exit 2
    }
    Show-GameWipSetupMenu
    exit 0
}

try
{
    $result = Invoke-GameWipSetupOperation -SelectedAction $Action

    if ($Json)
    {
        $result | ConvertTo-Json -Depth 12 | Write-Output
    }

    if ($result.Status -eq 'cancelled')
    {
        exit 130
    }

    if ($result.Status -ne 'passed')
    {
        exit 1
    }
    exit 0
}

catch
{
    Write-Error $_
    exit 1
}
