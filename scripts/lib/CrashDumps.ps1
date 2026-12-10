# Project crash-dump storage and platform dispatch.

Set-StrictMode -Version Latest

function Get-GameWipCrashDumpPlatform
{
    if (Test-GameWipWindowsHost)
    {
        return 'windows'
    }

    if ([Runtime.InteropServices.RuntimeInformation]::IsOSPlatform([Runtime.InteropServices.OSPlatform]::Linux))
    {
        return 'linux'
    }

    throw 'Project crash-dump management is supported on Windows and Linux only.'
}

function Get-GameWipCrashDumpStatePath
{
    $platform = Get-GameWipCrashDumpPlatform
    return Join-Path (Get-GameWipStorageAreaPath -Area state) "crash-dumps-$platform.json"
}

function Get-GameWipCrashDumpDirectory
{
    $platform = Get-GameWipCrashDumpPlatform
    return Resolve-GameWipStoragePath -RelativePath "crashdumps/$platform"
}

function Get-GameWipCrashDumpState
{
    $path = Get-GameWipCrashDumpStatePath

    if (-not (Test-Path -LiteralPath $path -PathType Leaf))
    {
        return [pscustomobject]@{
            schemaVersion = 1
            platform = Get-GameWipCrashDumpPlatform
            enabled = $false
        }
    }

    try
    {
        $state = Read-GameWipUtf8Text -Path $path | ConvertFrom-Json
    }

    catch
    {
        throw "Crash-dump state '$path' is invalid: $($_.Exception.Message)"
    }

    if ($state.schemaVersion -ne 1 -or $state.platform -ne (Get-GameWipCrashDumpPlatform))
    {
        throw "Crash-dump state '$path' has an unsupported format or platform."
    }

    return $state
}

function Set-GameWipCrashDumpState
{
    param([Parameter(Mandatory = $true)]$State)

    $State.schemaVersion = 1
    $State.platform = Get-GameWipCrashDumpPlatform
    Write-GameWipTextAtomic `
        -Path (Get-GameWipCrashDumpStatePath) `
        -Content (($State | ConvertTo-Json -Depth 12) + "`n")
}

function Test-GameWipCrashDumpOwnershipMarker
{
    param([Parameter(Mandatory = $true)][string]$Directory)

    $markerPath = Join-Path $Directory '.gamewip-owned.json'
    $attributes = Get-GameWipFileSystemAttributes -Path $markerPath

    if ($null -eq $attributes)
    {
        return $false
    }

    if (($attributes -band [IO.FileAttributes]::Directory) -ne 0 -or
        ($attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0)
    {
        throw "Crash-dump ownership marker '$markerPath' is not a regular file."
    }

    try
    {
        $marker = Read-GameWipUtf8Text -Path $markerPath | ConvertFrom-Json
    }

    catch
    {
        throw "Crash-dump ownership marker '$markerPath' is invalid: $($_.Exception.Message)"
    }

    if ($null -eq $marker -or $marker.schemaVersion -ne 1 -or $marker.kind -ne 'project-crash-dumps' -or
        $marker.platform -ne (Get-GameWipCrashDumpPlatform))
    {
        throw "Crash-dump directory '$Directory' is marked for a different resource or platform."
    }

    return $true
}

function Get-GameWipCrashDumpExecutableNames
{
    # Keep these names aligned with actual executable targets in game/CMakeLists.txt
    # and game/validation/**/CMakeLists.txt. WER identifies images by basename.
    return @(
        'GameWIP.exe'
        'GameWIPTests.exe'
        'GameWIPBenchmarks.exe'
        'GameWIPInstalledConsumer.exe'
        'GameWIPIsolatedConsumer.exe'
        'first-app.exe'
        'first_app.exe'
    )
}

function Initialize-GameWipCrashDumpDirectory
{
    $directory = Get-GameWipCrashDumpDirectory
    $directoryAttributes = Get-GameWipFileSystemAttributes -Path $directory
    $isOwned = $false

    if ($null -ne $directoryAttributes)
    {
        if (($directoryAttributes -band [IO.FileAttributes]::Directory) -eq 0 -or
            ($directoryAttributes -band [IO.FileAttributes]::ReparsePoint) -ne 0)
        {
            throw "Crash-dump storage path '$directory' is not a regular directory."
        }

        $isOwned = Test-GameWipCrashDumpOwnershipMarker -Directory $directory
        if (-not $isOwned -and @(Get-ChildItem -LiteralPath $directory -Force -ErrorAction Stop).Count -ne 0)
        {
            throw "Refusing to claim non-empty unmarked crash-dump directory '$directory'."
        }
    }
    else
    {
        New-Item -ItemType Directory -Force -Path $directory | Out-Null
    }

    if (-not $isOwned)
    {
        $content = @{
            schemaVersion = 1
            kind = 'project-crash-dumps'
            platform = Get-GameWipCrashDumpPlatform
        } | ConvertTo-Json -Depth 4
        Write-GameWipTextAtomic -Path (Join-Path $directory '.gamewip-owned.json') -Content ($content + "`n")
    }

    return $directory
}

function New-GameWipCrashDumpExportPath
{
    param(
        [Parameter(Mandatory = $true)][string]$Directory,
        [Parameter(Mandatory = $true)][string]$FileName
    )

    $baseName = [IO.Path]::GetFileNameWithoutExtension($FileName)
    $extension = [IO.Path]::GetExtension($FileName)
    $timestamp = [DateTime]::UtcNow.ToString('yyyyMMddTHHmmssfffZ')
    $suffix = [guid]::NewGuid().ToString('N')
    return Join-Path $Directory "$baseName-$timestamp-$suffix$extension"
}

function Get-GameWipCrashDumpBuildExecutables
{
    $target = Get-GameWipSelectedBuildTarget
    $suffix = if ($target.platform -eq 'windows')
    {
        '.exe'
    }
    else
    {
        ''
    }
    $names = if ($target.platform -eq 'windows')
    {
        @('GameWIP', 'GameWIPTests', 'GameWIPBenchmarks', 'GameWIPInstalledConsumer', 'GameWIPIsolatedConsumer', 'first-app', 'first_app')
    }
    else
    {
        @('GameWIP', 'GameWIPTests', 'GameWIPBenchmarks', 'GameWIPInstalledConsumer', 'GameWIPIsolatedConsumer')
    }
    $presets = @($PresetData.buildPresets | ForEach-Object { [string]$_.configurePreset } | Select-Object -Unique)
    $executables = [System.Collections.Generic.List[string]]::new()

    foreach ($preset in $presets)
    {
        $buildDirectory = Get-GameWipBuildDirectory -PresetName $preset -Target $target

        foreach ($name in $names)
        {
            $path = Join-Path $buildDirectory ($name + $suffix)

            if (Test-Path -LiteralPath $path -PathType Leaf)
            {
                $executables.Add([IO.Path]::GetFullPath($path)) | Out-Null
            }
        }
    }

    return @($executables | Select-Object -Unique)
}

function Enable-GameWipCrashDumps
{
    $directory = Initialize-GameWipCrashDumpDirectory

    if (Test-GameWipWindowsHost)
    {
        Enable-GameWipWindowsCrashDumps -DumpDirectory $directory
        return
    }

    $state = Get-GameWipCrashDumpState
    $state.enabled = $true
    $state.enabledAt = [DateTime]::UtcNow.ToString('O')
    Set-GameWipCrashDumpState -State $state
    Write-GameWipSemanticText -Object 'Project executable core dumps are enabled for processes started by this helper.' -Semantic Success
    Write-Host "  Exported dumps will be stored in: $directory"
    Write-Host '  systemd-coredump, the process hard core limit, and system policy still determine whether a core is retained.'
}

function Disable-GameWipCrashDumps
{
    if (Test-GameWipWindowsHost)
    {
        Disable-GameWipWindowsCrashDumps
        return
    }

    $state = Get-GameWipCrashDumpState
    $state.enabled = $false
    $state.disabledAt = [DateTime]::UtcNow.ToString('O')
    Set-GameWipCrashDumpState -State $state
    Write-GameWipSemanticText -Object 'Project executable core-limit opt-in is disabled.' -Semantic Success
    Write-Host '  This does not remove core files or change the systemd-coredump service or kernel policy.'
}

function Show-GameWipCrashDumpStatus
{
    if (Test-GameWipWindowsHost)
    {
        Show-GameWipWindowsCrashDumpStatus
        return
    }

    Show-GameWipLinuxCrashDumpStatus
}

function Show-GameWipCrashDumpList
{
    if (Test-GameWipWindowsHost)
    {
        return @(Get-GameWipWindowsCrashDumps)
    }

    Show-GameWipLinuxCrashDumps
    return @()
}

function Invoke-GameWipCrashDumpAnalysis
{
    param([Parameter(Mandatory = $true)]$Dump)

    if (Test-GameWipWindowsHost)
    {
        Invoke-GameWipWindowsCrashDumpAnalysis -Dump $Dump
        return
    }

    Invoke-GameWipLinuxCrashDumpAnalysis -ProcessId ([int]$Dump.ProcessId)
}

function Read-GameWipCrashDumpProcessId
{
    while ($true)
    {
        $choiceResult = Read-GameWipConsoleLine -Prompt 'Core dump process ID:' -AllowEscape

        if ($choiceResult.Status -eq 'Cancelled')
        {
            return $null
        }

        $value = ([string]$choiceResult.Value).Trim()
        $processId = 0

        if ([int]::TryParse($value, [ref]$processId) -and $processId -gt 0)
        {
            return $processId
        }

        Write-GameWipHost 'Enter a positive process ID or press Esc to cancel.' -ForegroundColor Yellow
    }
}

function Export-GameWipCrashDump
{
    param([Parameter(Mandatory = $true)][int]$ProcessId)

    if (Test-GameWipWindowsHost)
    {
        throw 'Windows Error Reporting already writes project dumps to the helper-owned dump directory. Use Analyze a dump to process one or Export a dump to copy it.'
    }

    Export-GameWipLinuxCrashDump -ProcessId $ProcessId
}

function Clear-GameWipCrashDumps
{
    $directory = Get-GameWipCrashDumpDirectory
    $storageRoot = Get-GameWipStorageRoot
    $directoryAttributes = Get-GameWipFileSystemAttributes -Path $directory
    $hasOwnedDirectory = $null -ne $directoryAttributes

    if ($hasOwnedDirectory -and
        (($directoryAttributes -band [IO.FileAttributes]::Directory) -eq 0 -or
            ($directoryAttributes -band [IO.FileAttributes]::ReparsePoint) -ne 0))
    {
        throw "Refusing to clean crash-dump storage path '$directory' because it is not a regular directory."
    }

    if ($hasOwnedDirectory -and -not (Test-GameWipCrashDumpOwnershipMarker -Directory $directory))
    {
        throw "Refusing to clean unmarked crash-dump directory '$directory'."
    }

    $machineDumpCount = 0
    if (Test-GameWipWindowsHost)
    {
        $machineDumpCount = Clear-GameWipWindowsCrashDumpsOutsideOwnedFolder -OwnedDirectory $directory
    }

    $ownedEntryCount = 0
    if ($hasOwnedDirectory)
    {
        # Preserve the marked destination because Windows LocalDumps may still
        # write there, and later exports rely on its ownership marker.
        foreach ($entry in @(Get-ChildItem -LiteralPath $directory -Force -ErrorAction Stop))
        {
            if ($entry.Name -eq '.gamewip-owned.json')
            {
                continue
            }

            Invoke-GameWipOwnedTreeRemoval -Path $entry.FullName -OwnedRoot $storageRoot
            $ownedEntryCount++
        }
    }

    if ($machineDumpCount -eq 0 -and $ownedEntryCount -eq 0)
    {
        Write-Host 'There are no helper-owned exported crash dumps to clean.'
        if (-not (Test-GameWipWindowsHost))
        {
            Write-Host 'Systemd-managed core dumps remain on the machine; coredumpctl does not provide safe per-executable deletion.'
        }
        return
    }

    if (Test-GameWipWindowsHost)
    {
        Write-GameWipSemanticText `
            -Object "Removed $machineDumpCount GameWIP dump(s) from Windows LocalDumps folders and cleared $ownedEntryCount helper-owned item(s)." `
            -Semantic Success
    }
    else
    {
        Write-GameWipSemanticText `
            -Object "Cleared $ownedEntryCount item(s) from the helper-owned crash-dump folder '$directory'." `
            -Semantic Success
    }

    if (-not (Test-GameWipWindowsHost))
    {
        Write-Host 'Systemd-managed core dumps remain on the machine; coredumpctl does not provide safe per-executable deletion.'
    }
}
