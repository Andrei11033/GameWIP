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
        [Parameter(Mandatory = $true)][ValidateSet('enable', 'disable')][string]$Action,
        [string]$DumpDirectory = ''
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
        throw "Windows crash-dump configuration requires administrator approval. The elevated operation did not complete: $($_.Exception.Message)"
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
            throw "Windows crash-dump configuration failed: $detail"
        }

        if ($result.Messages)
        {
            foreach ($message in $result.Messages)
            {
                Write-Host "  $message"
            }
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

    if (-not $hasGlobalDirectory -and -not [string]::IsNullOrWhiteSpace([string]$env:LOCALAPPDATA))
    {
        & $addDirectory (Join-Path $env:LOCALAPPDATA 'CrashDumps') 'Windows LocalDumps default'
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
        if (-not (Test-Path -LiteralPath $directory.Path -PathType Container))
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

function Open-GameWipWindowsCrashDump
{
    param([Parameter(Mandatory = $true)]$Dump)

    $path = [IO.Path]::GetFullPath([string]$Dump.Path)
    if (-not (Test-Path -LiteralPath $path -PathType Leaf) -or [IO.Path]::GetExtension($path) -ine '.dmp')
    {
        throw "Windows crash dump '$path' is missing or is not a .dmp file."
    }

    $debugger = @('windbgx.exe', 'windbg.exe') |
        ForEach-Object { Get-Command -Name $_ -CommandType Application -ErrorAction SilentlyContinue } |
        Select-Object -First 1

    if ($null -ne $debugger)
    {
        $argumentLine = ConvertTo-GameWipNativeArgument $path
        Start-Process -FilePath $debugger.Source -ArgumentList $argumentLine | Out-Null
        Write-Host "Opened '$path' with $($debugger.Name)."
    }
    else
    {
        Start-Process -FilePath $path | Out-Null
        Write-Host "Opened '$path' with the associated Windows application."
    }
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
