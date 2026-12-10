# Linux process limits and systemd-coredump integration for project executables.

function Resolve-GameWipLinuxCrashDumpLaunch
{
    param(
        [Parameter(Mandatory = $true)]$Launch,
        [Parameter(Mandatory = $true)][string]$FilePath,
        [string[]]$Arguments = @(),
        [string]$WorkingDirectory = $RepositoryRoot
    )

    $state = Get-GameWipCrashDumpState

    if (-not [bool]$state.enabled)
    {
        return $Launch
    }

    $projectExecutables = Get-GameWipCrashDumpExecutableNames | ForEach-Object { [IO.Path]::GetFileNameWithoutExtension($_) }
    $fullPath = [IO.Path]::GetFullPath($FilePath, $WorkingDirectory)
    $buildRoot = [IO.Path]::GetFullPath((Join-Path $RepositoryRoot 'build'))

    if ([IO.Path]::GetFileNameWithoutExtension($fullPath) -notin $projectExecutables -or
        -not (Test-GameWipPathWithinRoot -Path $fullPath -Root $buildRoot))
    {
        return $Launch
    }

    $bash = Get-Command -Name bash -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1

    if ($null -eq $bash)
    {
        return $Launch
    }

    # Raise only the child's soft limit. If host policy keeps the hard limit low,
    # continue launching normally and let systemd-coredump apply its own policy.
    $wrapperArguments = @(
        '-c'
        'ulimit -Sc unlimited 2>/dev/null || true; exec "$@"'
        'gamewip-crash-dump'
        $Launch.FilePath
    ) + @($Arguments)
    $argumentLine = @($wrapperArguments | ForEach-Object { ConvertTo-GameWipNativeArgument $_ }) -join ' '

    return [pscustomobject]@{
        FilePath = $bash.Source
        ArgumentLine = $argumentLine
    }
}

function Get-GameWipLinuxCrashDumpExecutablePaths
{
    $executables = Get-GameWipCrashDumpBuildExecutables
    return @($executables | Where-Object { Test-GameWipPathWithinRoot -Path $_ -Root (Join-Path $RepositoryRoot 'build') })
}

function Show-GameWipLinuxCrashDumpStatus
{
    $state = Get-GameWipCrashDumpState
    $status = if ([bool]$state.enabled)
    {
        'enabled'
    }
    else
    {
        'disabled'
    }
    Write-GameWipSection 'Linux project crash dumps'
    Write-Host "Helper-launched project process core-limit opt-in: $status"
    Write-Host "Project-owned exported dumps: $(Get-GameWipCrashDumpDirectory)"

    if ($null -eq (Get-Command -Name coredumpctl -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1))
    {
        Write-GameWipHost 'coredumpctl is unavailable; this host cannot list, inspect, debug, or export systemd-managed dumps through the helper.' -ForegroundColor Yellow
    }
    else
    {
        Write-Host 'coredumpctl is available.'
    }

    Write-Host 'The helper raises the soft RLIMIT_CORE limit for launched project executables when allowed.'
    Write-Host 'It does not change the hard limit, kernel core_pattern, systemd service policy, or journal retention.'
    Write-Host 'Systemd-managed core dumps are listed and exported but are never deleted by helper cleanup.'
}

function Show-GameWipLinuxCrashDumps
{
    $coredumpctl = Get-Command -Name coredumpctl -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1

    if ($null -eq $coredumpctl)
    {
        Write-GameWipHost 'coredumpctl is unavailable on this host.' -ForegroundColor Yellow
        return
    }

    $paths = @(Get-GameWipLinuxCrashDumpExecutablePaths)

    if ($paths.Count -eq 0)
    {
        Write-Host 'No project executable paths are present in the selected build tree.'
        return
    }

    Write-GameWipSection 'Systemd-managed project core dumps'
    Write-Host 'Use the PID in a row to inspect, debug, or export that dump.'
    $found = $false

    foreach ($path in $paths)
    {
        $result = Invoke-GameWipNative `
            -Name 'crash-dumps-list' `
            -FilePath $coredumpctl.Source `
            -Arguments @('--no-pager', '--no-legend', 'list', "EXE=$path") `
            -AllowedExitCodes @(0, 1) `
            -OutputMode LogOnly

        $rows = @($result.Stdout | Where-Object { -not [string]::IsNullOrWhiteSpace([string]$_) })

        foreach ($row in $rows)
        {
            $found = $true
            Write-Host $row
        }
    }

    if (-not $found)
    {
        Write-Host 'No systemd-managed core dumps were found for the project executable paths.'
    }
}

function Get-GameWipLinuxCrashDumpInfo
{
    param([Parameter(Mandatory = $true)][int]$ProcessId)

    $coredumpctl = Get-Command -Name coredumpctl -CommandType Application -ErrorAction Stop | Select-Object -First 1
    $result = Invoke-GameWipNative `
        -Name 'crash-dump-metadata' `
        -FilePath $coredumpctl.Source `
        -Arguments @('--no-pager', 'info', [string]$ProcessId) `
        -OutputMode LogOnly
    $lines = @($result.Stdout)
    $executableLine = $lines | Where-Object { [string]$_ -match '^\s*Executable:\s*' } | Select-Object -First 1

    if ($null -eq $executableLine -or [string]$executableLine -notmatch '^\s*Executable:\s*(?<path>.+?)\s*$')
    {
        throw "coredumpctl did not report an executable for process $ProcessId."
    }

    $executablePath = [IO.Path]::GetFullPath($Matches.path.Trim())
    $projectPaths = @(Get-GameWipLinuxCrashDumpExecutablePaths)

    if ($projectPaths -notcontains $executablePath)
    {
        throw "Core dump process $ProcessId belongs to '$executablePath', not a recognized GameWIP build executable."
    }

    return [pscustomobject]@{
        ProcessId = $ProcessId
        Executable = $executablePath
        Lines = $lines
    }
}

function Invoke-GameWipLinuxCrashDumpAnalysis
{
    param([Parameter(Mandatory = $true)][int]$ProcessId)

    $info = Get-GameWipLinuxCrashDumpInfo -ProcessId $ProcessId
    $coredumpctl = Get-Command -Name coredumpctl -CommandType Application -ErrorAction Stop | Select-Object -First 1
    Write-GameWipSection "Automated Linux crash-dump analysis for process $ProcessId"
    $info.Lines | ForEach-Object { Write-Host $_ }
    Write-Host 'Running the configured debugger in batch mode to print every thread stack.'

    $debuggerArguments = '-batch -ex "set pagination off" -ex "thread apply all bt full" -ex "quit"'

    try
    {
        $null = Invoke-GameWipNative `
            -Name 'crash-dump-analysis' `
            -FilePath $coredumpctl.Source `
            -Arguments @('--no-pager', "--debugger-arguments=$debuggerArguments", 'debug', [string]$ProcessId) `
            -OutputMode Stream
    }

    catch [System.OperationCanceledException]
    {
        throw
    }

    catch
    {
        Write-GameWipHost 'This coredumpctl version or debugger does not support batch analysis; opening its interactive debugger instead.' -ForegroundColor Yellow
        $null = Invoke-GameWipNative `
            -Name 'crash-dump-debug' `
            -FilePath $coredumpctl.Source `
            -Arguments @('debug', [string]$ProcessId) `
            -InheritConsole
    }
}

function Export-GameWipLinuxCrashDump
{
    param([Parameter(Mandatory = $true)][int]$ProcessId)

    $info = Get-GameWipLinuxCrashDumpInfo -ProcessId $ProcessId
    $directory = Initialize-GameWipCrashDumpDirectory
    $executableName = [IO.Path]::GetFileNameWithoutExtension($info.Executable)
    $destination = New-GameWipCrashDumpExportPath `
        -Directory $directory `
        -FileName "$executableName-$ProcessId.core"
    $coredumpctl = Get-Command -Name coredumpctl -CommandType Application -ErrorAction Stop | Select-Object -First 1
    $null = Invoke-GameWipNative `
        -Name 'crash-dumps-export' `
        -FilePath $coredumpctl.Source `
        -Arguments @('dump', [string]$ProcessId, "--output=$destination") `
        -OutputMode Stream
    Write-GameWipSemanticText -Object "Exported core dump to '$destination'." -Semantic Success
}
