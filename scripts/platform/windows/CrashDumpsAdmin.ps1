[CmdletBinding()]
param([Parameter(Mandatory = $true)][string]$RequestPath)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$registryPath = 'SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps'
$managedValues = @('DumpFolder', 'DumpType', 'DumpCount')
$expectedValues = @{
    DumpFolder = $null
    DumpType = 2
    DumpCount = 10
}
$request = $null
$processExitCode = 0
$result = [ordered]@{
    Succeeded = $false
    Error = ''
    Messages = @()
    DumpCount = 0
}

function Write-CrashDumpAdminJson
{
    param([Parameter(Mandatory = $true)][string]$Path, [Parameter(Mandatory = $true)]$Value)

    $directory = Split-Path -Parent $Path
    New-Item -ItemType Directory -Force -Path $directory | Out-Null
    $temporaryPath = Join-Path $directory ('.crash-dump-state.' + [guid]::NewGuid().ToString('N') + '.tmp')
    $content = ($Value | ConvertTo-Json -Depth 12) + "`n"

    try
    {
        [IO.File]::WriteAllText($temporaryPath, $content, [Text.UTF8Encoding]::new($false))

        if (Test-Path -LiteralPath $Path -PathType Leaf)
        {
            [IO.File]::Move($temporaryPath, $Path, $true)
        }
        else
        {
            [IO.File]::Move($temporaryPath, $Path)
        }
    }

    finally
    {
        Remove-Item -LiteralPath $temporaryPath -Force -ProgressAction SilentlyContinue -ErrorAction SilentlyContinue
    }
}

function Resolve-RequestedDumpDirectory
{
    param(
        [Parameter(Mandatory = $true)][ValidateSet('enable', 'disable', 'clean')][string]$Action,
        [AllowEmptyString()][string]$DumpDirectory = ''
    )

    if ($Action -ne 'enable')
    {
        return ''
    }

    if ([string]::IsNullOrWhiteSpace($DumpDirectory))
    {
        throw 'Enabling crash dumps requires a helper-owned dump directory.'
    }

    return [IO.Path]::GetFullPath($DumpDirectory)
}

function Get-CanonicalCrashDumpDirectory
{
    param([Parameter(Mandatory = $true)][string]$Path)

    return [IO.Path]::TrimEndingDirectorySeparator([IO.Path]::GetFullPath($Path))
}

function Get-AllowedCrashDumpDirectories
{
    param([Parameter(Mandatory = $true)][string[]]$ExecutableNames)

    $directories = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::OrdinalIgnoreCase)
    $globalDumpFolder = ''
    $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey(
        [Microsoft.Win32.RegistryHive]::LocalMachine,
        [Microsoft.Win32.RegistryView]::Registry64
    )

    try
    {
        $localDumps = $base.OpenSubKey($registryPath, $false)
        if ($null -ne $localDumps)
        {
            try
            {
                $globalDumpFolder = [string]$localDumps.GetValue(
                    'DumpFolder',
                    '',
                    [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames
                )
                if (-not [string]::IsNullOrWhiteSpace($globalDumpFolder))
                {
                    $expanded = [Environment]::ExpandEnvironmentVariables($globalDumpFolder)
                    $directories.Add((Get-CanonicalCrashDumpDirectory -Path $expanded)) | Out-Null
                }

                foreach ($executableName in $ExecutableNames)
                {
                    $imageKey = $localDumps.OpenSubKey($executableName, $false)
                    if ($null -eq $imageKey)
                    {
                        continue
                    }

                    try
                    {
                        $dumpFolder = [string]$imageKey.GetValue(
                            'DumpFolder',
                            '',
                            [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames
                        )
                        if (-not [string]::IsNullOrWhiteSpace($dumpFolder))
                        {
                            $expanded = [Environment]::ExpandEnvironmentVariables($dumpFolder)
                            $directories.Add((Get-CanonicalCrashDumpDirectory -Path $expanded)) | Out-Null
                        }
                    }

                    finally
                    {
                        $imageKey.Dispose()
                    }
                }
            }

            finally
            {
                $localDumps.Dispose()
            }
        }
    }

    finally
    {
        $base.Dispose()
    }

    if ([string]::IsNullOrWhiteSpace([string]$globalDumpFolder))
    {
        $profiles = [Microsoft.Win32.RegistryKey]::OpenBaseKey(
            [Microsoft.Win32.RegistryHive]::LocalMachine,
            [Microsoft.Win32.RegistryView]::Registry64
        )

        try
        {
            $profileList = $profiles.OpenSubKey('SOFTWARE\Microsoft\Windows NT\CurrentVersion\ProfileList', $false)
            if ($null -ne $profileList)
            {
                try
                {
                    foreach ($profileId in $profileList.GetSubKeyNames())
                    {
                        $profileKey = $profileList.OpenSubKey($profileId, $false)
                        if ($null -eq $profileKey)
                        {
                            continue
                        }

                        try
                        {
                            $profilePath = [string]$profileKey.GetValue(
                                'ProfileImagePath',
                                '',
                                [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames
                            )
                        }

                        finally
                        {
                            $profileKey.Dispose()
                        }

                        if ([string]::IsNullOrWhiteSpace($profilePath))
                        {
                            continue
                        }

                        $profilePath = [Environment]::ExpandEnvironmentVariables($profilePath)
                        if (Test-Path -LiteralPath $profilePath -PathType Container)
                        {
                            $directories.Add((Get-CanonicalCrashDumpDirectory -Path (Join-Path $profilePath 'AppData/Local/CrashDumps'))) | Out-Null
                        }
                    }
                }

                finally
                {
                    $profileList.Dispose()
                }
            }
        }

        finally
        {
            $profiles.Dispose()
        }
    }

    if (-not [string]::IsNullOrWhiteSpace([string]$env:LOCALAPPDATA))
    {
        $directories.Add((Get-CanonicalCrashDumpDirectory -Path (Join-Path $env:LOCALAPPDATA 'CrashDumps'))) | Out-Null
    }

    return @($directories)
}

function Get-LocalDumpKey
{
    param([Parameter(Mandatory = $true)][string]$ExecutableName, [switch]$Create)

    $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey(
        [Microsoft.Win32.RegistryHive]::LocalMachine,
        [Microsoft.Win32.RegistryView]::Registry64
    )

    try
    {
        $relativePath = Join-Path $registryPath $ExecutableName
        if ($Create)
        {
            return $base.CreateSubKey($relativePath, $true)
        }

        return $base.OpenSubKey($relativePath, $true)
    }

    finally
    {
        $base.Dispose()
    }
}

function Get-RegistryValueSnapshot
{
    param([Parameter(Mandatory = $true)][AllowNull()]$Key, [Parameter(Mandatory = $true)][string]$Name)

    if ($null -eq $Key -or $Key.GetValueNames() -notcontains $Name)
    {
        return [ordered]@{ Present = $false }
    }

    $kind = $Key.GetValueKind($Name)
    $value = $Key.GetValue($Name, $null, [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
    return [ordered]@{
        Present = $true
        Kind = [string]$kind
        Value = $value
    }
}

function Get-ExpectedRegistryValue
{
    param([Parameter(Mandatory = $true)][string]$Name, [Parameter(Mandatory = $true)][string]$DumpDirectory)

    if ($Name -eq 'DumpFolder')
    {
        return [ordered]@{ Present = $true; Kind = 'String'; Value = $DumpDirectory }
    }

    return [ordered]@{ Present = $true; Kind = 'DWord'; Value = [int]$expectedValues[$Name] }
}

function Test-RegistryValueEqual
{
    param($Left, $Right)

    if ([bool]$Left.Present -ne [bool]$Right.Present)
    {
        return $false
    }

    if (-not [bool]$Left.Present)
    {
        return $true
    }

    if ([string]$Left.Kind -ne [string]$Right.Kind)
    {
        return $false
    }

    if ([string]$Left.Kind -eq 'String')
    {
        return [string]::Equals([string]$Left.Value, [string]$Right.Value, [StringComparison]::OrdinalIgnoreCase)
    }

    return [string]$Left.Value -eq [string]$Right.Value
}

function Set-RegistryValueSnapshot
{
    param([Parameter(Mandatory = $true)]$Key, [Parameter(Mandatory = $true)][string]$Name, [Parameter(Mandatory = $true)]$Snapshot)

    if (-not [bool]$Snapshot.Present)
    {
        $Key.DeleteValue($Name, $false)
        return
    }

    $kind = [Microsoft.Win32.RegistryValueKind]([Enum]::Parse([Microsoft.Win32.RegistryValueKind], [string]$Snapshot.Kind))
    $Key.SetValue($Name, $Snapshot.Value, $kind)
}

function Restore-ManagedRegistryValues
{
    param(
        [Parameter(Mandatory = $true)]$State,
        [Parameter(Mandatory = $true)][string[]]$ExecutableNames,
        [Parameter(Mandatory = $true)][string]$DumpDirectory,
        [switch]$OnlyWhenStillManaged
    )

    $messages = [System.Collections.Generic.List[string]]::new()

    foreach ($executableName in $ExecutableNames)
    {
        $key = Get-LocalDumpKey -ExecutableName $executableName
        if ($null -eq $key)
        {
            continue
        }

        try
        {
            $original = $State.originalSettings[$executableName]
            foreach ($name in $managedValues)
            {
                $current = Get-RegistryValueSnapshot -Key $key -Name $name
                $expected = Get-ExpectedRegistryValue -Name $name -DumpDirectory $DumpDirectory

                if ($OnlyWhenStillManaged -and -not (Test-RegistryValueEqual -Left $current -Right $expected))
                {
                    $messages.Add("Preserved externally changed $executableName $name.") | Out-Null
                    continue
                }

                Set-RegistryValueSnapshot -Key $key -Name $name -Snapshot $original[$name]
            }
        }

        finally
        {
            $key.Dispose()
        }
    }

    return $messages.ToArray()
}

try
{
    $repositoryRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../..'))
    $buildRoot = [IO.Path]::GetFullPath((Join-Path $repositoryRoot 'build'))
    $requestFullPath = [IO.Path]::GetFullPath($RequestPath)
    $buildRootPrefix = $buildRoot.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar

    if (-not $requestFullPath.StartsWith($buildRootPrefix, [StringComparison]::OrdinalIgnoreCase))
    {
        throw "Refusing a crash-dump request outside the repository build tree: '$requestFullPath'."
    }

    $request = [IO.File]::ReadAllText($requestFullPath, [Text.UTF8Encoding]::new($false, $true)) | ConvertFrom-Json -AsHashtable
    if ($request.Action -notin @('enable', 'disable', 'clean') -or
        [string]::IsNullOrWhiteSpace([string]$request.StatePath) -or
        [string]::IsNullOrWhiteSpace([string]$request.ResultPath) -or
        ($request.Action -eq 'enable' -and [string]::IsNullOrWhiteSpace([string]$request.DumpDirectory)) -or
        ($request.Action -eq 'clean' -and @($request.DumpPaths).Count -eq 0) -or
        @($request.ExecutableNames).Count -eq 0)
    {
        throw 'The crash-dump request is incomplete or invalid.'
    }

    $allowedNames = @('GameWIP.exe', 'GameWIPTests.exe', 'GameWIPBenchmarks.exe', 'GameWIPInstalledConsumer.exe', 'GameWIPIsolatedConsumer.exe', 'first-app.exe', 'first_app.exe')
    $requestedNames = @($request.ExecutableNames | ForEach-Object { [string]$_ })

    if (@($requestedNames | Where-Object { $allowedNames -notcontains $_ }).Count -ne 0 -or
        (($requestedNames | Sort-Object -CaseSensitive) -join "`n") -cne (($allowedNames | Sort-Object -CaseSensitive) -join "`n"))
    {
        throw 'The request contains executable names outside the project crash-dump allowlist.'
    }

    foreach ($path in @($requestFullPath, [string]$request.StatePath, [string]$request.ResultPath, [string]$request.DumpDirectory))
    {
        if ([string]::IsNullOrWhiteSpace($path))
        {
            continue
        }

        $fullPath = [IO.Path]::GetFullPath($path)
        if (-not $fullPath.StartsWith($buildRoot.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase))
        {
            throw "Refusing a crash-dump request path outside the repository build tree: '$fullPath'."
        }
    }

    $expectedValues.DumpFolder = Resolve-RequestedDumpDirectory `
        -Action ([string]$request.Action) `
        -DumpDirectory ([string]$request.DumpDirectory)
    $statePath = [string]$request.StatePath
    $names = @($request.ExecutableNames | ForEach-Object { [string]$_ })
    $existingState = if (Test-Path -LiteralPath $statePath -PathType Leaf)
    {
        [IO.File]::ReadAllText($statePath, [Text.UTF8Encoding]::new($false, $true)) | ConvertFrom-Json -AsHashtable
    }
    else
    {
        $null
    }

    if ($request.Action -eq 'enable')
    {
        if ($null -ne $existingState -and [bool]$existingState.enabled)
        {
            $state = $existingState
        }
        else
        {
            $originalSettings = @{}
            foreach ($executableName in $names)
            {
                $values = @{}
                $key = Get-LocalDumpKey -ExecutableName $executableName
                try
                {
                    foreach ($name in $managedValues)
                    {
                        $values[$name] = Get-RegistryValueSnapshot -Key $key -Name $name
                    }
                }
                finally
                {
                    if ($null -ne $key)
                    {
                        $key.Dispose()
                    }
                }
                $originalSettings[$executableName] = $values
            }

            $state = @{
                schemaVersion = 1
                platform = 'windows'
                enabled = $false
                originalSettings = $originalSettings
                executableNames = $names
                dumpDirectory = $expectedValues.DumpFolder
            }
            Write-CrashDumpAdminJson -Path $statePath -Value $state
        }

        try
        {
            foreach ($executableName in $names)
            {
                $key = Get-LocalDumpKey -ExecutableName $executableName -Create
                try
                {
                    foreach ($name in $managedValues)
                    {
                        $value = Get-ExpectedRegistryValue -Name $name -DumpDirectory $expectedValues.DumpFolder
                        Set-RegistryValueSnapshot -Key $key -Name $name -Snapshot $value
                    }
                }
                finally
                {
                    $key.Dispose()
                }
            }

            $state.enabled = $true
            $state.enabledAt = [DateTime]::UtcNow.ToString('O')
            $state.dumpDirectory = $expectedValues.DumpFolder
            Write-CrashDumpAdminJson -Path $statePath -Value $state
            $result.Messages = @("Configured $($names.Count) project executable names with full WER dumps (10 retained per image).", "Dump folder: $($expectedValues.DumpFolder)")
        }

        catch
        {
            $null = Restore-ManagedRegistryValues -State $state -ExecutableNames $names -DumpDirectory $expectedValues.DumpFolder -OnlyWhenStillManaged
            $state.enabled = $false
            $state.disabledAt = [DateTime]::UtcNow.ToString('O')
            Write-CrashDumpAdminJson -Path $statePath -Value $state
            throw "Applying WER settings failed and managed values were rolled back where unchanged. $($_.Exception.Message)"
        }
    }
    elseif ($request.Action -eq 'disable')
    {
        if ($null -eq $existingState -or -not [bool]$existingState.enabled)
        {
            $result.Messages = @('No active per-executable GameWIP WER settings were owned by this helper.')
        }
        else
        {
            $messages = Restore-ManagedRegistryValues `
                -State $existingState `
                -ExecutableNames @($existingState.executableNames) `
                -DumpDirectory ([string]$existingState.dumpDirectory) `
                -OnlyWhenStillManaged
            $existingState.enabled = $false
            $existingState.disabledAt = [DateTime]::UtcNow.ToString('O')
            Write-CrashDumpAdminJson -Path $statePath -Value $existingState
            $result.Messages = @('Restored the original per-executable values managed by this helper.') + $messages
        }
    }
    else
    {
        $allowedDirectories = @(Get-AllowedCrashDumpDirectories -ExecutableNames $names)
        $namePattern = '^(?:{0})\.\d+(?:-\d{{8}}T\d{{6}}(?:\d{{3}})?Z(?:-[0-9a-f]{{32}})?)?\.dmp$' -f (($names | ForEach-Object { [regex]::Escape($_) }) -join '|')
        $removedCount = 0

        foreach ($requestedPath in @($request.DumpPaths | ForEach-Object { [string]$_ }))
        {
            if ([string]::IsNullOrWhiteSpace($requestedPath))
            {
                throw 'The cleanup request contains an empty dump path.'
            }

            $fullPath = [IO.Path]::GetFullPath($requestedPath)
            $directory = Get-CanonicalCrashDumpDirectory -Path ([IO.Path]::GetDirectoryName($fullPath))
            if ($allowedDirectories -notcontains $directory)
            {
                throw "Refusing to delete a dump outside known Windows LocalDumps directories: '$fullPath'."
            }

            $directoryAttributes = [IO.File]::GetAttributes($directory)
            if (($directoryAttributes -band [IO.FileAttributes]::Directory) -eq 0 -or
                ($directoryAttributes -band [IO.FileAttributes]::ReparsePoint) -ne 0)
            {
                throw "Refusing to delete dumps through a non-directory or reparse-point path: '$directory'."
            }

            if ([IO.Path]::GetFileName($fullPath) -notmatch $namePattern -or [IO.Path]::GetExtension($fullPath) -ine '.dmp')
            {
                throw "Refusing to delete a file that does not match a GameWIP executable dump name: '$fullPath'."
            }

            if (-not (Test-Path -LiteralPath $fullPath -PathType Leaf))
            {
                continue
            }

            $attributes = [IO.File]::GetAttributes($fullPath)
            if (($attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0)
            {
                throw "Refusing to delete a reparse-point dump file: '$fullPath'."
            }

            Remove-Item -LiteralPath $fullPath -Force -ErrorAction Stop
            $removedCount++
        }

        $result.DumpCount = $removedCount
        $result.Messages = @("Removed $removedCount recognized GameWIP dump(s) from Windows LocalDumps directories on this machine.")
    }

    $result.Succeeded = $true
}

catch
{
    $result.Error = $_.Exception.Message
    $processExitCode = 1
}

try
{
    if ($null -ne $request -and -not [string]::IsNullOrWhiteSpace([string]$request.ResultPath))
    {
        Write-CrashDumpAdminJson -Path ([string]$request.ResultPath) -Value $result
    }
}

catch
{
    $processExitCode = 1
}

if ($processExitCode -ne 0)
{
    exit 1
}

exit 0
