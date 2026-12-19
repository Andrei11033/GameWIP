# Windows Error Reporting LocalDumps integration.

function Get-GameWipWindowsCrashDumpRegistryPath
{
    return 'SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps'
}

function Get-GameWipWindowsCrashDumpRegistryKey
{
    param([Parameter(Mandatory = $true)][AllowEmptyString()][string]$RelativePath)

    $registry = [Microsoft.Win32.RegistryKey]::OpenBaseKey(
        [Microsoft.Win32.RegistryHive]::LocalMachine,
        [Microsoft.Win32.RegistryView]::Registry64
    )

    try
    {
        $path = if ([string]::IsNullOrWhiteSpace($RelativePath))
        {
            Get-GameWipWindowsCrashDumpRegistryPath
        }
        else
        {
            Join-Path (Get-GameWipWindowsCrashDumpRegistryPath) $RelativePath
        }
        return $registry.OpenSubKey($path, $false)
    }

    finally
    {
        $registry.Dispose()
    }
}

function Get-GameWipWindowsCrashDumpRegistryValues
{
    param([Parameter(Mandatory = $true)][AllowEmptyString()][string]$RelativePath)

    $key = Get-GameWipWindowsCrashDumpRegistryKey -RelativePath $RelativePath

    if ($null -eq $key)
    {
        return @{}
    }

    try
    {
        $values = @{}

        foreach ($name in $key.GetValueNames())
        {
            $values[$name] = $key.GetValue($name, $null, [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
        }

        return $values
    }

    finally
    {
        $key.Dispose()
    }
}

function Invoke-GameWipWindowsCrashDumpAdminAction
{
    param(
        [Parameter(Mandatory = $true)][ValidateSet('enable', 'disable', 'clean')][string]$Action,
        [string]$DumpDirectory = '',
        [string[]]$DumpPaths = @(),
        [switch]$PassThru
    )

    $temporaryRoot = Get-GameWipTemporaryRoot
    $requestPath = Join-Path $temporaryRoot ("crash-dump-$Action-{0}.json" -f [guid]::NewGuid().ToString('N'))
    $resultPath = [IO.Path]::ChangeExtension($requestPath, '.result.json')
    $request = [pscustomobject]@{
        Action = $Action
        DumpDirectory = $DumpDirectory
        StatePath = Get-GameWipCrashDumpStatePath
        ResultPath = $resultPath
        ExecutableNames = @(Get-GameWipCrashDumpExecutableNames)
        DumpPaths = @($DumpPaths)
    }
    Write-GameWipTextAtomic -Path $requestPath -Content (($request | ConvertTo-Json -Depth 6) + "`n")
    $powerShellPath = (Get-Process -Id $PID).Path
    $adminScript = Join-Path $ScriptsRoot 'platform/windows/CrashDumpsAdmin.ps1'
    $arguments = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $adminScript, '-RequestPath', $requestPath)
    $argumentLine = @($arguments | ForEach-Object { ConvertTo-GameWipNativeArgument $_ }) -join ' '

    try
    {
        $process = Start-Process `
            -FilePath $powerShellPath `
            -ArgumentList $argumentLine `
            -Verb RunAs `
            -WindowStyle Hidden `
            -Wait `
            -PassThru
    }

    catch
    {
        throw "The Windows crash-dump machine action requires administrator approval. The elevated operation did not complete: $($_.Exception.Message)"
    }

    try
    {
        $result = if (Test-Path -LiteralPath $resultPath -PathType Leaf)
        {
            Read-GameWipUtf8Text -Path $resultPath | ConvertFrom-Json
        }
        else
        {
            $null
        }

        if ($process.ExitCode -ne 0 -or $null -eq $result -or -not [bool]$result.Succeeded)
        {
            $detail = if ($null -ne $result -and -not [string]::IsNullOrWhiteSpace([string]$result.Error))
            {
                [string]$result.Error
            }
            else
            {
                'The elevated helper did not return a successful result.'
            }
            throw "Windows crash-dump $Action failed: $detail"
        }

        if ($result.Messages)
        {
            foreach ($message in $result.Messages)
            {
                Write-Host "  $message"
            }
        }

        if ($PassThru)
        {
            return $result
        }
    }

    finally
    {
        Remove-Item -LiteralPath $requestPath, $resultPath -Force -ProgressAction SilentlyContinue -ErrorAction SilentlyContinue
    }
}

function Enable-GameWipWindowsCrashDumps
{
    param([Parameter(Mandatory = $true)][string]$DumpDirectory)
    Invoke-GameWipWindowsCrashDumpAdminAction -Action enable -DumpDirectory $DumpDirectory
}

function Disable-GameWipWindowsCrashDumps
{
    Invoke-GameWipWindowsCrashDumpAdminAction -Action disable
}

function Show-GameWipWindowsCrashDumpStatus
{
    $state = Get-GameWipCrashDumpState
    $globalValues = Get-GameWipWindowsCrashDumpRegistryValues -RelativePath ''
    $status = if ([bool]$state.enabled)
    {
        'enabled by helper'
    }
    else
    {
        'disabled by helper'
    }
    Write-GameWipSection 'Windows project crash dumps'
    Write-Host "Per-executable project policy: $status"

    if ($globalValues.Count -gt 0)
    {
        Write-GameWipHost 'Global Windows LocalDumps settings are present:' -ForegroundColor Yellow

        foreach ($name in @('DumpFolder', 'DumpType', 'DumpCount'))
        {
            if ($globalValues.ContainsKey($name))
            {
                Write-Host "  $name = $($globalValues[$name])"
            }
        }

        Write-GameWipHost 'Global settings can still capture project crashes after the helper disables its per-executable overrides.' -ForegroundColor Yellow
    }
    else
    {
        Write-Host 'No global LocalDumps policy was found.'
    }

    foreach ($executableName in (Get-GameWipCrashDumpExecutableNames))
    {
        $values = Get-GameWipWindowsCrashDumpRegistryValues -RelativePath $executableName
        if ($values.Count -eq 0)
        {
            continue
        }

        Write-Host "  $executableName per-executable values:"
        foreach ($name in @('DumpFolder', 'DumpType', 'DumpCount'))
        {
            if ($values.ContainsKey($name))
            {
                Write-Host "    $name = $($values[$name])"
            }
        }
    }

    Write-Host "Helper-owned dump folder: $(Get-GameWipCrashDumpDirectory)"
    $debugger = Find-GameWipWindowsCrashDumpDebugger
    if ($null -eq $debugger)
    {
        Write-GameWipHost 'Automated analysis needs CDB or WinDbg from Windows Debugging Tools.' -ForegroundColor Yellow
    }
    else
    {
        Write-Host "Automated analysis debugger: $($debugger.Source)"
    }
    Write-Host 'Windows Error Reporting LocalDumps requires administrator approval and identifies applications by executable basename.'
}

function Get-GameWipWindowsCrashDumps
{
    $knownNames = @(Get-GameWipCrashDumpExecutableNames)
    $directories = [System.Collections.Generic.List[object]]::new()
    $knownDirectories = @{}
    $ownedDirectory = Get-GameWipCrashDumpDirectory
    $addDirectory = {
        param([string]$Path, [string]$Ownership)

        if ([string]::IsNullOrWhiteSpace($Path))
        {
            return
        }

        $expandedPath = [Environment]::ExpandEnvironmentVariables($Path)
        $fullPath = [IO.Path]::GetFullPath($expandedPath)
        $knownDirectories[$fullPath] = $Ownership
    }

    foreach ($executableName in $knownNames)
    {
        $values = Get-GameWipWindowsCrashDumpRegistryValues -RelativePath $executableName

        if ($values.ContainsKey('DumpFolder'))
        {
            & $addDirectory ([string]$values.DumpFolder) "$executableName LocalDumps"
        }
    }

    $globalValues = Get-GameWipWindowsCrashDumpRegistryValues -RelativePath ''
    $hasGlobalDirectory = $false

    if ($globalValues.ContainsKey('DumpFolder'))
    {
        $globalDirectory = [string]$globalValues.DumpFolder
        if (-not [string]::IsNullOrWhiteSpace($globalDirectory))
        {
            & $addDirectory $globalDirectory 'Global Windows LocalDumps'
            $hasGlobalDirectory = $true
        }
    }

    if (-not $hasGlobalDirectory)
    {
        $profileRegistry = [Microsoft.Win32.RegistryKey]::OpenBaseKey(
            [Microsoft.Win32.RegistryHive]::LocalMachine,
            [Microsoft.Win32.RegistryView]::Registry64
        )

        try
        {
            $profileList = $profileRegistry.OpenSubKey('SOFTWARE\Microsoft\Windows NT\CurrentVersion\ProfileList', $false)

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
                        # Windows service profiles can be protected from the current user.
                        if (-not (
                                Test-Path `
                                    -LiteralPath $profilePath `
                                    -PathType Container `
                                    -ErrorAction SilentlyContinue
                            ))
                        {
                            continue
                        }

                        $profileName = Split-Path -Path $profilePath -Leaf
                        $defaultDirectory = Join-Path $profilePath 'AppData/Local/CrashDumps'
                        & $addDirectory $defaultDirectory "Windows LocalDumps default ($profileName)"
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
            $profileRegistry.Dispose()
        }

        if (-not [string]::IsNullOrWhiteSpace([string]$env:LOCALAPPDATA))
        {
            & $addDirectory (Join-Path $env:LOCALAPPDATA 'CrashDumps') 'Current user Windows LocalDumps default'
        }
    }

    & $addDirectory $ownedDirectory 'helper-owned'

    foreach ($entry in $knownDirectories.GetEnumerator())
    {
        $directories.Add([pscustomobject]@{ Path = [string]$entry.Key; Ownership = [string]$entry.Value }) | Out-Null
    }

    $namePattern = '^(?:{0})\.\d+(?:-\d{{8}}T\d{{6}}(?:\d{{3}})?Z(?:-[0-9a-f]{{32}})?)?\.dmp$' -f (($knownNames | ForEach-Object { [regex]::Escape($_) }) -join '|')

    $dumps = [System.Collections.Generic.List[object]]::new()

    foreach ($directory in $directories)
    {
        if (-not (Test-Path -LiteralPath $directory.Path -PathType Container -ErrorAction SilentlyContinue))
        {
            continue
        }

        foreach ($file in (Get-ChildItem -LiteralPath $directory.Path -File -Filter '*.dmp' -ErrorAction SilentlyContinue))
        {
            if ($file.Name -match $namePattern)
            {
                $dumps.Add([pscustomobject]@{
                        Path = $file.FullName
                        Name = $file.Name
                        Modified = $file.LastWriteTime
                        SizeBytes = $file.Length
                        Ownership = $directory.Ownership
                    }) | Out-Null
            }
        }
    }

    return @($dumps | Sort-Object Modified -Descending)
}

function Find-GameWipWindowsCrashDumpDebugger
{
    $debugger = Get-Command -Name 'cdb.exe' -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($null -ne $debugger)
    {
        return $debugger
    }

    $debuggerRoots = @(
        (Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10/Debuggers')
        (Join-Path $env:ProgramFiles 'Windows Kits/10/Debuggers')
    ) | Where-Object { -not [string]::IsNullOrWhiteSpace([string]$_) } | Select-Object -Unique

    foreach ($root in $debuggerRoots)
    {
        foreach ($architecture in @('x64', 'arm64', 'x86'))
        {
            $path = Join-Path (Join-Path $root $architecture) 'cdb.exe'
            if (Test-Path -LiteralPath $path -PathType Leaf)
            {
                return [pscustomobject]@{ Name = 'cdb.exe'; Source = $path }
            }
        }
    }

    foreach ($name in @('windbg.exe', 'windbgx.exe'))
    {
        $debugger = Get-Command -Name $name -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($null -ne $debugger)
        {
            return $debugger
        }
    }

    foreach ($root in $debuggerRoots)
    {
        foreach ($architecture in @('x64', 'arm64', 'x86'))
        {
            foreach ($name in @('windbg.exe', 'windbgx.exe'))
            {
                $path = Join-Path (Join-Path $root $architecture) $name
                if (Test-Path -LiteralPath $path -PathType Leaf)
                {
                    return [pscustomobject]@{ Name = $name; Source = $path }
                }
            }
        }
    }

    return $null
}

function Invoke-GameWipWindowsCrashDumpAnalysis
{
    param([Parameter(Mandatory = $true)]$Dump)

    $path = [IO.Path]::GetFullPath([string]$Dump.Path)
    if (-not (Test-Path -LiteralPath $path -PathType Leaf) -or [IO.Path]::GetExtension($path) -ine '.dmp')
    {
        throw "Windows crash dump '$path' is missing or is not a .dmp file."
    }

    $debugger = Find-GameWipWindowsCrashDumpDebugger

    if ($null -eq $debugger)
    {
        throw 'Automatic dump analysis requires CDB or WinDbg from Windows Debugging Tools. Install the Windows SDK Debugging Tools component, then retry.'
    }

    $operationRun = if ($null -ne $Script:OperationContext)
    {
        $Script:OperationContext.Run
    }
    else
    {
        $null
    }
    $reportDirectory = if ($null -ne $operationRun -and -not [string]::IsNullOrWhiteSpace([string]$operationRun.Logs))
    {
        [string]$operationRun.Logs
    }
    else
    {
        Get-GameWipTemporaryRoot
    }
    New-Item -ItemType Directory -Force -Path $reportDirectory | Out-Null
    $reportPath = Join-Path $reportDirectory ('crash-dump-analysis-{0}-{1}.log' -f [DateTime]::UtcNow.ToString('yyyyMMddTHHmmssfffZ'), [guid]::NewGuid().ToString('N'))
    $symbolCache = Resolve-GameWipStoragePath -RelativePath 'cache/crash-dump-symbols'
    New-Item -ItemType Directory -Force -Path $symbolCache | Out-Null

    $symbolDirectories = @(Get-GameWipCrashDumpBuildExecutables | ForEach-Object { Split-Path -Path $_ -Parent } | Select-Object -Unique)
    $symbolPathParts = [System.Collections.Generic.List[string]]::new()
    $symbolPathParts.Add("srv*$symbolCache*https://msdl.microsoft.com/download/symbols")
    foreach ($directory in $symbolDirectories)
    {
        $symbolPathParts.Add([string]$directory)
    }

    $commands = '.reload /f; !analyze -v; .exr -1; .ecxr; kb; ~* kb; q'
    $arguments = @(
        '-y', ($symbolPathParts -join ';'),
        '-z', $path,
        '-logo', $reportPath,
        '-c', $commands
    )
    $debuggerFailure = $null

    try
    {
        $result = Invoke-GameWipNative `
            -Name 'crash-dump-analysis' `
            -FilePath $debugger.Source `
            -Arguments $arguments `
            -TimeoutSeconds 180 `
            -OutputMode LogOnly
    }

    catch [System.OperationCanceledException]
    {
        throw
    }

    catch
    {
        $debuggerFailure = $_.Exception.Message
    }

    if (-not (Test-Path -LiteralPath $reportPath -PathType Leaf))
    {
        if (-not [string]::IsNullOrWhiteSpace($debuggerFailure))
        {
            throw "The debugger did not produce an analysis report. $debuggerFailure"
        }

        throw 'The debugger completed without creating an analysis report.'
    }

    $reportLines = @(Get-Content -LiteralPath $reportPath -Encoding Default -ErrorAction Stop)
    Write-GameWipSection 'Automated Windows crash-dump analysis'
    Write-Host "Dump: $path"
    Write-Host "Debugger: $($debugger.Name)"
    Write-Host 'Symbol lookup may use Microsoft public symbols; downloaded symbols are cached under GameWIP storage.'

    $summaryPatterns = '^\s*(PROCESS_NAME|FAULTING_MODULE|MODULE_NAME|IMAGE_NAME|SYMBOL_NAME|EXCEPTION_CODE|EXCEPTION_ADDRESS|FAILURE_BUCKET_ID|FAILURE_ID_HASH|FAULTING_IP):|^\s*Probably caused by\s*:'
    $summaryLines = @($reportLines | Where-Object { $_ -match $summaryPatterns } | Select-Object -First 20)
    if ($summaryLines.Count -gt 0)
    {
        Write-Host 'Findings:'
        $summaryLines | ForEach-Object { Write-Host "  $_" }
    }

    $stackStart = -1
    for ($index = 0; $index -lt $reportLines.Count; $index++)
    {
        if ($reportLines[$index] -match '^\s*STACK_TEXT:\s*$')
        {
            $stackStart = $index
            break
        }
    }

    if ($stackStart -ge 0)
    {
        Write-Host 'Crash stack:'
        $stackCount = 0
        for ($index = $stackStart + 1; $index -lt $reportLines.Count -and $stackCount -lt 20; $index++)
        {
            $line = [string]$reportLines[$index]
            if ([string]::IsNullOrWhiteSpace($line))
            {
                if ($stackCount -gt 0)
                {
                    break
                }
                continue
            }

            Write-Host "  $line"
            $stackCount++
        }
    }

    if ($summaryLines.Count -eq 0 -and $stackStart -lt 0)
    {
        Write-Host 'The debugger did not produce its usual exception summary; the full report is available below.'
        $reportLines | Select-Object -First 24 | ForEach-Object { Write-Host "  $_" }
    }

    Write-Host "Full debugger report: $reportPath"
    Write-Host 'Unresolved symbols or missing executable PDBs can limit function names in the stack.'

    if (-not [string]::IsNullOrWhiteSpace($debuggerFailure))
    {
        Write-GameWipHost "The debugger reported an error after writing the report: $debuggerFailure" -ForegroundColor Yellow
    }
    elseif ($result.ExitCode -ne 0)
    {
        Write-GameWipHost "The debugger exited with code $($result.ExitCode); review the full report." -ForegroundColor Yellow
    }
}

function Clear-GameWipWindowsCrashDumpsOutsideOwnedFolder
{
    param([Parameter(Mandatory = $true)][string]$OwnedDirectory)

    $dumps = @(Get-GameWipWindowsCrashDumps | Where-Object {
            -not (Test-GameWipPathWithinRoot -Path ([string]$_.Path) -Root $OwnedDirectory)
        })

    if ($dumps.Count -eq 0)
    {
        return 0
    }

    $result = Invoke-GameWipWindowsCrashDumpAdminAction `
        -Action clean `
        -DumpPaths @($dumps | ForEach-Object { [string]$_.Path }) `
        -PassThru
    return [int]$result.DumpCount
}

function Export-GameWipWindowsCrashDump
{
    param([Parameter(Mandatory = $true)]$Dump)

    $source = [IO.Path]::GetFullPath([string]$Dump.Path)
    if (-not (Test-Path -LiteralPath $source -PathType Leaf) -or [IO.Path]::GetExtension($source) -ine '.dmp')
    {
        throw "Windows crash dump '$source' is missing or is not a .dmp file."
    }

    $ownedDirectory = Initialize-GameWipCrashDumpDirectory
    if (Test-GameWipPathWithinRoot -Path $source -Root $ownedDirectory)
    {
        Write-Host "Dump is already in the helper-owned folder: $source"
        return
    }

    $destination = Join-Path $ownedDirectory ([IO.Path]::GetFileName($source))
    if (Test-Path -LiteralPath $destination)
    {
        $destination = New-GameWipCrashDumpExportPath `
            -Directory $ownedDirectory `
            -FileName ([IO.Path]::GetFileName($source))
    }

    Copy-Item -LiteralPath $source -Destination $destination
    Write-GameWipSemanticText -Object "Copied dump into the helper-owned folder: $destination" -Semantic Success
}
