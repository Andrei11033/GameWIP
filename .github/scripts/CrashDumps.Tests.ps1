# Regression checks for project crash-dump helper policy and process launch wrapping.

[CmdletBinding()]
param()

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$repositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
. (Join-Path $repositoryRoot 'scripts\lib\Bootstrap.ps1') -RepositoryRoot $repositoryRoot
. (Join-Path $repositoryRoot 'scripts\platform\linux\CrashDumps.ps1')

$adminScript = Join-Path $repositoryRoot 'scripts\platform\windows\CrashDumpsAdmin.ps1'
$tokens = $null
$parseErrors = $null
$adminAst = [System.Management.Automation.Language.Parser]::ParseFile($adminScript, [ref]$tokens, [ref]$parseErrors)

if ($parseErrors.Count -ne 0)
{
    throw "Windows crash-dump elevation script has PowerShell parse errors: $($parseErrors -join '; ')"
}

$snapshotFunction = $adminAst.Find({
        param($node)
        $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq 'Get-RegistryValueSnapshot'
    }, $true)
. ([scriptblock]::Create($snapshotFunction.Extent.Text))
$directoryFunction = $adminAst.Find({
        param($node)
        $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq 'Resolve-RequestedDumpDirectory'
    }, $true)
. ([scriptblock]::Create($directoryFunction.Extent.Text))
$missingSnapshot = Get-RegistryValueSnapshot -Key $null -Name DumpFolder

if ([bool]$missingSnapshot.Present)
{
    throw 'Windows registry snapshot handling did not tolerate an absent executable-specific key.'
}

if ((Resolve-RequestedDumpDirectory -Action disable -DumpDirectory '') -ne '')
{
    throw 'Disabling crash dumps should not require an output directory.'
}

$enableDirectory = Join-Path ([IO.Path]::GetTempPath()) 'gamewip-crash-dump-output'
if ((Resolve-RequestedDumpDirectory -Action enable -DumpDirectory $enableDirectory) -ne [IO.Path]::GetFullPath($enableDirectory))
{
    throw 'Enabling crash dumps did not canonicalize the configured output directory.'
}

$expectedNames = @(
    'GameWIP.exe',
    'GameWIPTests.exe',
    'GameWIPBenchmarks.exe',
    'GameWIPInstalledConsumer.exe',
    'GameWIPIsolatedConsumer.exe',
    'first-app.exe',
    'first_app.exe'
)

if ((@(Get-GameWipCrashDumpExecutableNames) -join "`n") -cne ($expectedNames -join "`n"))
{
    throw 'The crash-dump executable allowlist differs from the project executable targets.'
}

$ownershipFixture = Join-Path ([IO.Path]::GetTempPath()) ('gamewip-crash-dump-ownership-test-' + [guid]::NewGuid().ToString('N'))
$ownershipDirectory = Join-Path $ownershipFixture 'windows'
$originalCrashDumpDirectoryFunction = (Get-Command Get-GameWipCrashDumpDirectory).ScriptBlock
$ownershipFixtureFullPath = [IO.Path]::GetFullPath($ownershipFixture)
$temporaryRoot = [IO.Path]::GetFullPath([IO.Path]::GetTempPath())
$temporaryPrefix = $temporaryRoot.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar

try
{
    if (-not $ownershipFixtureFullPath.StartsWith($temporaryPrefix, [StringComparison]::OrdinalIgnoreCase))
    {
        throw 'Crash-dump ownership fixture escaped the operating-system temporary directory.'
    }

    New-Item -ItemType Directory -Force -Path $ownershipDirectory | Out-Null
    $sentinelPath = Join-Path $ownershipDirectory 'user-data.txt'
    [IO.File]::WriteAllText($sentinelPath, 'preserve this file')
    function Get-GameWipCrashDumpDirectory
    {
        return $script:crashDumpOwnershipFixtureDirectory
    }
    $script:crashDumpOwnershipFixtureDirectory = $ownershipDirectory

    $refusedUnmarkedDirectory = $false
    try
    {
        $null = Initialize-GameWipCrashDumpDirectory
    }

    catch
    {
        $refusedUnmarkedDirectory = $true
    }

    if (-not $refusedUnmarkedDirectory -or -not (Test-Path -LiteralPath $sentinelPath -PathType Leaf) -or
        (Test-Path -LiteralPath (Join-Path $ownershipDirectory '.gamewip-owned.json')))
    {
        throw 'Crash-dump initialization claimed or modified a non-empty unmarked directory.'
    }

    Remove-Item -LiteralPath $sentinelPath -Force -ProgressAction SilentlyContinue
    $null = Initialize-GameWipCrashDumpDirectory
    if (-not (Test-GameWipCrashDumpOwnershipMarker -Directory $ownershipDirectory))
    {
        throw 'Crash-dump initialization did not mark its new empty directory as helper-owned.'
    }

    $markerPath = Join-Path $ownershipDirectory '.gamewip-owned.json'
    [IO.File]::WriteAllText($markerPath, '{"schemaVersion":1,"kind":"other-resource","platform":"windows"}')
    $refusedForeignMarker = $false
    try
    {
        $null = Initialize-GameWipCrashDumpDirectory
    }

    catch
    {
        $refusedForeignMarker = $true
    }

    if (-not $refusedForeignMarker)
    {
        throw 'Crash-dump initialization overwrote an ownership marker for another resource.'
    }
}

finally
{
    Set-Item -Path function:Get-GameWipCrashDumpDirectory -Value $originalCrashDumpDirectoryFunction
    Remove-Variable crashDumpOwnershipFixtureDirectory -Scope Script -ErrorAction SilentlyContinue

    if (Test-Path -LiteralPath $ownershipFixture -PathType Container)
    {
        Remove-Item -LiteralPath $ownershipFixture -Recurse -Force -ProgressAction SilentlyContinue
    }
}

if ([Runtime.InteropServices.RuntimeInformation]::IsOSPlatform([Runtime.InteropServices.OSPlatform]::Linux))
{
    $bash = Get-Command -Name bash -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($null -eq $bash)
    {
        throw 'Linux crash-dump tests require the Bash launcher used by gamewip.sh.'
    }

    $stateFunction = (Get-Item Function:\Get-GameWipCrashDumpState).ScriptBlock
    $nativeFunction = (Get-Item Function:\Invoke-GameWipNative).ScriptBlock
    $executablePathsFunction = (Get-Item Function:\Get-GameWipLinuxCrashDumpExecutablePaths).ScriptBlock
    $dumpDirectoryFunction = (Get-Item Function:\Get-GameWipCrashDumpDirectory).ScriptBlock
    $initializeDumpDirectoryFunction = (Get-Item Function:\Initialize-GameWipCrashDumpDirectory).ScriptBlock
    $originalPath = $env:PATH
    $linuxFixture = Join-Path ([IO.Path]::GetTempPath()) ('gamewip-linux-crash-dump-test-' + [guid]::NewGuid().ToString('N'))
    $linuxFixtureToolDirectory = Join-Path $linuxFixture 'bin'
    $script:linuxFixtureExecutable = Join-Path $linuxFixture 'build/GameWIP'
    $script:linuxReportedExecutable = $script:linuxFixtureExecutable
    $script:linuxFixtureDumpDirectory = Join-Path $linuxFixture 'crashdumps/linux'
    $script:linuxNativeCalls = [System.Collections.Generic.List[object]]::new()

    function Get-GameWipCrashDumpState
    {
        return [pscustomobject]@{ enabled = $true }
    }

    try
    {
        New-Item -ItemType Directory -Force -Path $linuxFixtureToolDirectory, $script:linuxFixtureDumpDirectory | Out-Null
        $fakeCoredumpctl = Join-Path $linuxFixtureToolDirectory 'coredumpctl'
        [IO.File]::WriteAllText($fakeCoredumpctl, "#!/bin/sh`nexit 0`n")
        [IO.File]::SetUnixFileMode(
            $fakeCoredumpctl,
            [IO.UnixFileMode]::UserRead -bor [IO.UnixFileMode]::UserWrite -bor [IO.UnixFileMode]::UserExecute -bor
            [IO.UnixFileMode]::GroupRead -bor [IO.UnixFileMode]::GroupExecute -bor
            [IO.UnixFileMode]::OtherRead -bor [IO.UnixFileMode]::OtherExecute
        )
        $env:PATH = $linuxFixtureToolDirectory + [IO.Path]::PathSeparator + $originalPath

        function Get-GameWipLinuxCrashDumpExecutablePaths
        {
            return @($script:linuxFixtureExecutable)
        }

        function Get-GameWipCrashDumpDirectory
        {
            return $script:linuxFixtureDumpDirectory
        }

        function Initialize-GameWipCrashDumpDirectory
        {
            return $script:linuxFixtureDumpDirectory
        }

        function Invoke-GameWipNative
        {
            param(
                [string]$Name,
                [string]$FilePath,
                [string[]]$Arguments,
                [string]$OutputMode,
                [int[]]$AllowedExitCodes,
                [switch]$InheritConsole
            )

            $script:linuxNativeCalls.Add([pscustomobject]@{ Name = $Name; Arguments = @($Arguments) })

            if ($Name -eq 'crash-dumps-export')
            {
                $outputArgument = @($Arguments | Where-Object { $_ -like '--output=*' }) | Select-Object -First 1
                if ($null -eq $outputArgument)
                {
                    throw 'Linux crash-dump export did not specify an output file.'
                }

                [IO.File]::WriteAllText(([string]$outputArgument).Substring(9), 'test core')
            }

            $stdout = if ($Name -eq 'crash-dumps-list')
            {
                @('test core entry')
            }
            elseif ($Name -eq 'crash-dumps-info')
            {
                @("    Executable: $script:linuxReportedExecutable", 'Signal: 11 (SEGV)')
            }
            else
            {
                @()
            }

            return [pscustomobject]@{ Stdout = $stdout; ExitCode = 0 }
        }

        $buildExecutable = Join-Path $repositoryRoot 'build/linux-amd64/dev/GameWIP'
        $originalLaunch = [pscustomobject]@{ FilePath = $buildExecutable; ArgumentLine = '--inputDebug' }
        $wrapped = Resolve-GameWipLinuxCrashDumpLaunch `
            -Launch $originalLaunch `
            -FilePath $buildExecutable `
            -Arguments @('--inputDebug') `
            -WorkingDirectory $repositoryRoot

        if ($wrapped.FilePath -ne $bash.Source -or
            $wrapped.ArgumentLine -notmatch 'ulimit -Sc unlimited' -or
            $wrapped.ArgumentLine -notmatch 'GameWIP' -or
            $wrapped.ArgumentLine -notmatch 'inputDebug')
        {
            throw 'Enabled Linux crash-dump policy did not wrap the selected project executable with its soft core limit.'
        }

        $otherExecutable = Join-Path $repositoryRoot 'build/linux-amd64/dev/OtherApplication'
        $otherLaunch = [pscustomobject]@{ FilePath = $otherExecutable; ArgumentLine = '' }
        $unchangedOther = Resolve-GameWipLinuxCrashDumpLaunch `
            -Launch $otherLaunch `
            -FilePath $otherExecutable `
            -WorkingDirectory $repositoryRoot

        if ($unchangedOther.FilePath -ne $otherLaunch.FilePath)
        {
            throw 'Linux crash-dump policy wrapped an executable that is not in the project allowlist.'
        }

        $externalExecutable = Join-Path ([IO.Path]::GetTempPath()) 'GameWIP'
        $externalLaunch = [pscustomobject]@{ FilePath = $externalExecutable; ArgumentLine = '' }
        $unchangedExternal = Resolve-GameWipLinuxCrashDumpLaunch `
            -Launch $externalLaunch `
            -FilePath $externalExecutable `
            -WorkingDirectory ([IO.Path]::GetTempPath())

        if ($unchangedExternal.FilePath -ne $externalLaunch.FilePath)
        {
            throw 'Linux crash-dump policy wrapped a project-named executable outside the repository build tree.'
        }

        Show-GameWipLinuxCrashDumps
        if ($script:linuxNativeCalls.Count -ne 1 -or
            $script:linuxNativeCalls[0].Name -ne 'crash-dumps-list' -or
            $script:linuxNativeCalls[0].Arguments -notcontains "EXE=$script:linuxFixtureExecutable")
        {
            throw 'Linux crash-dump listing did not query the selected project executable.'
        }

        $dumpInfo = Get-GameWipLinuxCrashDumpInfo -ProcessId 4242
        if ($dumpInfo.Executable -ne [IO.Path]::GetFullPath($script:linuxFixtureExecutable))
        {
            throw 'Linux crash-dump inspection did not validate and return the project executable.'
        }

        $script:linuxReportedExecutable = Join-Path $linuxFixture 'build/OtherApplication'
        $refusedForeignDump = $false
        try
        {
            $null = Get-GameWipLinuxCrashDumpInfo -ProcessId 4343
        }

        catch
        {
            $refusedForeignDump = $true
        }

        if (-not $refusedForeignDump)
        {
            throw 'Linux crash-dump inspection accepted a PID belonging to another executable.'
        }

        $script:linuxReportedExecutable = $script:linuxFixtureExecutable
        $debugOutput = @(Invoke-GameWipLinuxCrashDumpDebug -ProcessId 4242)
        $debugCall = $script:linuxNativeCalls | Where-Object Name -eq 'crash-dumps-debug' | Select-Object -Last 1
        if ($debugOutput.Count -ne 0 -or $null -eq $debugCall -or $debugCall.Arguments -notcontains '4242')
        {
            throw 'Linux View dump emitted unexpected pipeline output or missed coredumpctl debug for the selected PID.'
        }

        $firstLinuxExportOutput = @(Export-GameWipLinuxCrashDump -ProcessId 4242)
        $secondLinuxExportOutput = @(Export-GameWipLinuxCrashDump -ProcessId 4242)
        $exportCalls = @($script:linuxNativeCalls | Where-Object Name -eq 'crash-dumps-export')
        $exportPaths = @($exportCalls | ForEach-Object {
                [string](@($_.Arguments | Where-Object { $_ -like '--output=*' })[0]).Substring(9)
            })
        if ($firstLinuxExportOutput.Count -ne 0 -or $secondLinuxExportOutput.Count -ne 0 -or
            $exportPaths.Count -ne 2 -or $exportPaths[0] -eq $exportPaths[1] -or
            @($exportPaths | Where-Object { -not (Test-Path -LiteralPath $_ -PathType Leaf) }).Count -ne 0)
        {
            throw 'Linux crash-dump export did not write distinct files in the helper-owned folder.'
        }
    }

    finally
    {
        $env:PATH = $originalPath
        Set-Item -Path Function:\Get-GameWipCrashDumpState -Value $stateFunction
        Set-Item -Path Function:\Invoke-GameWipNative -Value $nativeFunction
        Set-Item -Path Function:\Get-GameWipLinuxCrashDumpExecutablePaths -Value $executablePathsFunction
        Set-Item -Path Function:\Get-GameWipCrashDumpDirectory -Value $dumpDirectoryFunction
        Set-Item -Path Function:\Initialize-GameWipCrashDumpDirectory -Value $initializeDumpDirectoryFunction
        Remove-Variable linuxFixtureExecutable, linuxReportedExecutable, linuxFixtureDumpDirectory, linuxNativeCalls -Scope Script -ErrorAction SilentlyContinue

        if (Test-Path -LiteralPath $linuxFixture -PathType Container)
        {
            Remove-Item -LiteralPath $linuxFixture -Recurse -Force -ProgressAction SilentlyContinue
        }
    }
}

if (Test-GameWipWindowsHost)
{
    $fixtureRoot = Join-Path ([IO.Path]::GetTempPath()) ('gamewip-crash-dump-test-' + [guid]::NewGuid().ToString('N'))
    $perApplicationDirectory = Join-Path $fixtureRoot 'per-application'
    $globalDirectory = Join-Path $fixtureRoot 'global'
    $localAppData = Join-Path $fixtureRoot 'local-app-data'
    $defaultDirectory = Join-Path $localAppData 'CrashDumps'
    $script:crashDumpFixtureOwnedDirectory = Join-Path $fixtureRoot 'owned'
    $script:crashDumpFixtureRegistry = @{
        'GameWIP.exe' = @{ DumpFolder = $perApplicationDirectory }
        '' = @{ DumpFolder = $globalDirectory }
    }
    $originalLocalAppData = $env:LOCALAPPDATA
    $originalDumpDirectoryFunction = (Get-Command Get-GameWipCrashDumpDirectory).ScriptBlock
    $originalRegistryValuesFunction = (Get-Command Get-GameWipWindowsCrashDumpRegistryValues).ScriptBlock
    $fixtureFullPath = [IO.Path]::GetFullPath($fixtureRoot)
    $temporaryRoot = [IO.Path]::GetFullPath([IO.Path]::GetTempPath())
    $temporaryPrefix = $temporaryRoot.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar

    try
    {
        if (-not $fixtureFullPath.StartsWith($temporaryPrefix, [StringComparison]::OrdinalIgnoreCase))
        {
            throw 'Crash-dump test fixture escaped the operating-system temporary directory.'
        }

        foreach ($directory in @($script:crashDumpFixtureOwnedDirectory, $perApplicationDirectory, $globalDirectory, $defaultDirectory))
        {
            New-Item -ItemType Directory -Force -Path $directory | Out-Null
        }

        foreach ($fixture in @(
                @{ Directory = $script:crashDumpFixtureOwnedDirectory; Name = 'GameWIP.exe.100.dmp' },
                @{ Directory = $perApplicationDirectory; Name = 'GameWIPTests.exe.101.dmp' },
                @{ Directory = $globalDirectory; Name = 'GameWIPBenchmarks.exe.102.dmp' },
                @{ Directory = $globalDirectory; Name = 'GameWIP.exe.not-a-pid.dmp' },
                @{ Directory = $defaultDirectory; Name = 'first-app.exe.103.dmp' }
            ))
        {
            [IO.File]::WriteAllText((Join-Path $fixture.Directory $fixture.Name), 'test dump')
        }

        $env:LOCALAPPDATA = $localAppData
        function Get-GameWipCrashDumpDirectory
        {
            return $script:crashDumpFixtureOwnedDirectory
        }

        function Get-GameWipWindowsCrashDumpRegistryValues
        {
            param([string]$RelativePath)

            if ($script:crashDumpFixtureRegistry.ContainsKey($RelativePath))
            {
                return $script:crashDumpFixtureRegistry[$RelativePath]
            }

            return @{}
        }

        $configuredDumps = @(Get-GameWipWindowsCrashDumps)
        if ($configuredDumps.Count -ne 3 -or
            @($configuredDumps | Where-Object Name -eq 'GameWIP.exe.100.dmp').Count -ne 1 -or
            @($configuredDumps | Where-Object Ownership -eq 'Global Windows LocalDumps').Count -ne 1 -or
            @($configuredDumps | Where-Object Ownership -eq 'GameWIP.exe LocalDumps').Count -ne 1)
        {
            throw 'Windows crash-dump listing missed a configured folder or accepted an unrelated file.'
        }

        $script:crashDumpFixtureRegistry[''] = @{}
        $defaultDumps = @(Get-GameWipWindowsCrashDumps)
        if (@($defaultDumps | Where-Object Name -eq 'first-app.exe.103.dmp').Count -ne 1)
        {
            throw 'Windows crash-dump listing did not include the standard LocalDumps folder when no global folder was configured.'
        }

        $script:crashDumpFixtureOwnedDirectory = Join-Path $fixtureRoot 'exported'
        $sourceDump = Join-Path $perApplicationDirectory 'GameWIPTests.exe.101.dmp'
        $selectedDump = [pscustomobject]@{ Path = $sourceDump }
        Export-GameWipWindowsCrashDump -Dump $selectedDump
        Export-GameWipWindowsCrashDump -Dump $selectedDump
        $exportedDumps = @(Get-ChildItem -LiteralPath $script:crashDumpFixtureOwnedDirectory -Filter '*.dmp' -File)
        if ($exportedDumps.Count -ne 2 -or
            @($exportedDumps | ForEach-Object { [IO.File]::ReadAllText($_.FullName) } | Where-Object { $_ -ne 'test dump' }).Count -ne 0)
        {
            throw 'Windows crash-dump export did not create distinct, intact copies.'
        }

        $listedExports = @(Get-GameWipWindowsCrashDumps | Where-Object {
                $_.Ownership -eq 'helper-owned' -and (Test-GameWipPathWithinRoot -Path $_.Path -Root $script:crashDumpFixtureOwnedDirectory)
            })
        if ($listedExports.Count -ne 2)
        {
            throw 'Windows crash-dump listing did not include collision-safe helper exports.'
        }

        $originalStartProcessFunction = Get-Item Function:\Start-Process -ErrorAction SilentlyContinue
        $script:crashDumpOpenedCommand = $null
        function Start-Process
        {
            param([string]$FilePath, [string]$ArgumentList)
            $script:crashDumpOpenedCommand = "$FilePath $ArgumentList"
        }

        try
        {
            Open-GameWipWindowsCrashDump -Dump $selectedDump
            if ($script:crashDumpOpenedCommand -notlike "*$sourceDump*")
            {
                throw 'Windows View dump did not open the selected dump file.'
            }
        }

        finally
        {
            Remove-Item Function:\Start-Process -ErrorAction SilentlyContinue -ProgressAction SilentlyContinue
            if ($null -ne $originalStartProcessFunction)
            {
                Set-Item Function:\Start-Process -Value $originalStartProcessFunction.ScriptBlock
            }
            Remove-Variable crashDumpOpenedCommand -Scope Script -ErrorAction SilentlyContinue
        }
    }

    finally
    {
        $env:LOCALAPPDATA = $originalLocalAppData
        Set-Item -Path function:Get-GameWipCrashDumpDirectory -Value $originalDumpDirectoryFunction
        Set-Item -Path function:Get-GameWipWindowsCrashDumpRegistryValues -Value $originalRegistryValuesFunction

        if (Test-Path -LiteralPath $fixtureRoot -PathType Container)
        {
            Remove-Item -LiteralPath $fixtureRoot -Recurse -Force -ProgressAction SilentlyContinue
        }

        Remove-Variable crashDumpFixtureOwnedDirectory, crashDumpFixtureRegistry -Scope Script -ErrorAction SilentlyContinue
    }
}

$exportFixture = Join-Path ([IO.Path]::GetTempPath()) ('gamewip-crash-dump-export-test-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $exportFixture | Out-Null
$firstExportPath = New-GameWipCrashDumpExportPath -Directory $exportFixture -FileName 'GameWIP-123.core'
$secondExportPath = New-GameWipCrashDumpExportPath -Directory $exportFixture -FileName 'GameWIP-123.core'
if ($firstExportPath -eq $secondExportPath)
{
    throw 'Crash-dump export paths are not unique.'
}
Remove-Item -LiteralPath $exportFixture -Recurse -Force -ProgressAction SilentlyContinue

$cleanupRoot = Join-Path ([IO.Path]::GetTempPath()) ('gamewip-crash-dump-clean-test-' + [guid]::NewGuid().ToString('N'))
$cleanupDirectory = Join-Path $cleanupRoot 'crashdumps/linux'
$outsideOwnedDirectory = Join-Path $cleanupRoot 'systemd-managed'
$script:crashDumpCleanupRoot = $cleanupRoot
$script:crashDumpCleanupDirectory = $cleanupDirectory
$originalPlatformFunction = (Get-Command Get-GameWipCrashDumpPlatform).ScriptBlock
$originalCrashDumpDirectoryFunction = (Get-Command Get-GameWipCrashDumpDirectory).ScriptBlock
$originalStorageRootFunction = (Get-Command Get-GameWipStorageRoot).ScriptBlock
$originalWindowsHostFunction = (Get-Command Test-GameWipWindowsHost).ScriptBlock

try
{
    function Get-GameWipCrashDumpPlatform
    {
        return 'linux'
    }

    function Get-GameWipCrashDumpDirectory
    {
        return $script:crashDumpCleanupDirectory
    }

    function Get-GameWipStorageRoot
    {
        return $script:crashDumpCleanupRoot
    }

    function Test-GameWipWindowsHost
    {
        return $false
    }

    New-Item -ItemType Directory -Force -Path $outsideOwnedDirectory | Out-Null
    $ownedDirectory = Initialize-GameWipCrashDumpDirectory
    $ownedDumpPath = Join-Path $ownedDirectory 'GameWIP-123.core'
    $externalDumpPath = Join-Path $outsideOwnedDirectory 'unmanaged.core'
    [IO.File]::WriteAllText($ownedDumpPath, 'owned dump')
    [IO.File]::WriteAllText($externalDumpPath, 'leave untouched')

    Clear-GameWipCrashDumps

    if (-not (Test-Path -LiteralPath $externalDumpPath -PathType Leaf))
    {
        throw 'Crash-dump cleanup removed a file outside the helper-owned directory.'
    }

    if (-not (Test-Path -LiteralPath $ownedDirectory -PathType Container) -or
        -not (Test-GameWipCrashDumpOwnershipMarker -Directory $ownedDirectory) -or
        (Test-Path -LiteralPath $ownedDumpPath -PathType Leaf))
    {
        throw 'Crash-dump cleanup did not remove owned dumps while preserving the marked destination.'
    }
}

finally
{
    Set-Item -Path function:Get-GameWipCrashDumpPlatform -Value $originalPlatformFunction
    Set-Item -Path function:Get-GameWipCrashDumpDirectory -Value $originalCrashDumpDirectoryFunction
    Set-Item -Path function:Get-GameWipStorageRoot -Value $originalStorageRootFunction
    Set-Item -Path function:Test-GameWipWindowsHost -Value $originalWindowsHostFunction
    Remove-Variable crashDumpCleanupRoot, crashDumpCleanupDirectory -Scope Script -ErrorAction SilentlyContinue

    if (Test-Path -LiteralPath $cleanupRoot -PathType Container)
    {
        Remove-Item -LiteralPath $cleanupRoot -Recurse -Force -ProgressAction SilentlyContinue
    }
}

Write-Host 'Project crash-dump helper regression tests passed.'
