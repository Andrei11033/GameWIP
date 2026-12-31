# Shared dependency-cache operations used by the project helper and setup utility.

Set-StrictMode -Version Latest

# ------------------------------------------------------------
# Cache location and lock metadata
# ------------------------------------------------------------

function Get-GameWipDependencyCacheRoot
{
    $cacheRoot = Get-GameWipStorageAreaPath -Area cache
    return [IO.Path]::GetFullPath((Join-Path $cacheRoot 'dependencies'))
}

function Get-GameWipDependencyLock
{
    $lockPath = Resolve-GameWipRepositoryPath -Path 'scripts/config/dependencies.json'
    $lock = Read-GameWipJsonConfig `
        -Path $lockPath `
        -Name 'dependency lock' `
        -SchemaPath (Join-Path $ScriptsRoot 'schemas/dependencies.schema.json')
    Assert-GameWipDependencyLock -Lock $lock
    return $lock
}

function Assert-GameWipDependencyLock
{
    param([Parameter(Mandatory = $true)][hashtable]$Lock)

    $dependencies = $Lock['dependencies']
    if ($dependencies -isnot [System.Collections.IDictionary] -or $dependencies.Count -eq 0)
    {
        throw 'Dependency lock must contain at least one dependency.'
    }

    foreach ($item in $dependencies.GetEnumerator())
    {
        $id = [string]$item.Key
        $dependency = $item.Value
        if ($id -notmatch '^[A-Za-z0-9_-]+$' -or $dependency -isnot [System.Collections.IDictionary])
        {
            throw "Dependency '$id' has invalid metadata."
        }

        $cacheName = $dependency['cacheDirectory']
        if ($cacheName -isnot [string] -or $cacheName -notmatch '^[A-Za-z0-9._-]+$' -or $cacheName -in @('.', '..'))
        {
            throw "Dependency '$id' has an invalid cache directory."
        }

        if ($dependency.Contains('url'))
        {
            $url = $dependency['url']
            $hash = $dependency['sha512']
            $archive = $dependency['archiveFile']
            $validation = $dependency['validationFile']
            if ($dependency.Contains('repository') -or $dependency.Contains('commit') -or
                $url -isnot [string] -or [string]::IsNullOrWhiteSpace($url) -or
                $hash -isnot [string] -or $hash -notmatch '^[A-Fa-f0-9]{128}$' -or
                $archive -isnot [string] -or $archive -notmatch '^[A-Za-z0-9._-]+$' -or $archive -in @('.', '..') -or
                $validation -isnot [string] -or $validation -notmatch '^[A-Za-z0-9._-]+(/[A-Za-z0-9._-]+)*$' -or
                $validation -match '\.\.|(^|/)\.(/|$)')
            {
                throw "Dependency '$id' has invalid archive metadata."
            }
        }
        else
        {
            $repository = $dependency['repository']
            $commit = $dependency['commit']
            if ($repository -isnot [string] -or [string]::IsNullOrWhiteSpace($repository) -or
                $commit -isnot [string] -or $commit -notmatch '^[A-Fa-f0-9]{40}$' -or
                $dependency.Contains('sha512') -or $dependency.Contains('archiveFile') -or $dependency.Contains('validationFile'))
            {
                throw "Dependency '$id' has invalid Git metadata."
            }
        }
    }
}

function Get-GameWipDependencyCommit
{
    param([Parameter(Mandatory = $true)][string]$SourcePath)

    $gitCommand = Get-Command git -CommandType Application -ErrorAction Stop |
        Select-Object -First 1

    # A nested directory must not inherit the parent repository's HEAD.
    $prefix = & $gitCommand.Source -C $SourcePath rev-parse --show-prefix 2>$null

    if ($LASTEXITCODE -ne 0 -or -not [string]::IsNullOrWhiteSpace([string]($prefix | Select-Object -First 1)))
    {
        return ''
    }

    $commit = & $gitCommand.Source `
        -C $SourcePath `
        rev-parse HEAD `
        2>$null

    if ($LASTEXITCODE -ne 0)
    {
        return ''
    }

    return ([string]($commit | Select-Object -First 1)).Trim()
}

# ------------------------------------------------------------
# Cache verification
# ------------------------------------------------------------

function Get-GameWipDependencyCacheStatus
{
    # Load the lock and cache manifest used to validate every dependency.
    $lock = Get-GameWipDependencyLock
    $cacheRoot = Get-GameWipDependencyCacheRoot
    $manifestPath = Join-Path $cacheRoot 'cache-manifest.json'
    $manifest = $null

    if (Test-Path -LiteralPath $manifestPath -PathType Leaf)
    {
        $manifest = Read-GameWipJsonConfig `
            -Path $manifestPath `
            -Name 'dependency cache manifest'
    }

    $manifestDependencies = if ($null -ne $manifest -and $manifest.Contains('dependencies'))
    {
        $manifest.dependencies
    }
    else
    {
        @{}
    }

    # Check each cached archive or source checkout against the lock.
    $results = foreach ($entry in $lock.dependencies.GetEnumerator())
    {
        $dependencyId = [string]$entry.Key
        $dependency = $entry.Value
        $cacheDirectory = [string]$dependency.cacheDirectory
        $manifestEntry = if (
            $manifestDependencies -is [System.Collections.IDictionary] `
                -and $manifestDependencies.Contains($dependencyId)
        )
        {
            $manifestDependencies[$dependencyId]
        }
        else
        {
            $null
        }

        if ($dependency.Contains('url'))
        {
            # Verify the pinned package archive and extracted source.
            $archivePath = Join-Path $cacheRoot "archives\$([string]$dependency.archiveFile)"
            $sourcePath = Join-Path $cacheRoot "fetchcontent\$cacheDirectory-src"
            $validationPath = Join-Path $sourcePath ([string]$dependency.validationFile)
            $sourcePresent = Test-Path -LiteralPath $validationPath -PathType Leaf
            $actualSha512 = if (Test-Path -LiteralPath $archivePath -PathType Leaf)
            {
                Get-GameWipFileSha512 -Path $archivePath
            }
            else
            {
                ''
            }

            $manifestMatches = (
                $null -ne $manifestEntry `
                    -and [string]$manifestEntry.url -eq [string]$dependency.url `
                    -and [string]$manifestEntry.sha512 -eq [string]$dependency.sha512 `
                    -and [string]$manifestEntry.archiveFile -eq "archives/$([string]$dependency.archiveFile)"
            )
            $hashMatches = [string]::Equals(
                $actualSha512,
                [string]$dependency.sha512,
                [StringComparison]::OrdinalIgnoreCase
            )

            [PSCustomObject]@{
                Id = $dependencyId
                Url = [string]$dependency.url
                ExpectedSha512 = [string]$dependency.sha512
                ActualSha512 = $actualSha512
                ArchivePath = $archivePath
                SourcePath = $sourcePath
                SourcePresent = $sourcePresent
                ManifestMatches = $manifestMatches
                ContentMatches = $hashMatches
                Ready = ($sourcePresent -and $manifestMatches -and $hashMatches)
            }
            continue
        }

        # Verify the pinned source checkout.
        $sourcePath = Join-Path `
            $cacheRoot `
            "fetchcontent\$cacheDirectory-src"

        $sourcePresent = Test-Path `
            -LiteralPath $sourcePath `
            -PathType Container

        $actualCommit = if ($sourcePresent)
        {
            Get-GameWipDependencyCommit -SourcePath $sourcePath
        }
        else
        {
            ''
        }

        $commitMatches = [string]::Equals(
            $actualCommit,
            [string]$dependency.commit,
            [StringComparison]::OrdinalIgnoreCase
        )

        $manifestMatches = (
            $null -ne $manifestEntry `
                -and [string]$manifestEntry.repository -eq [string]$dependency.repository `
                -and [string]$manifestEntry.commit -eq [string]$dependency.commit
        )

        [PSCustomObject]@{
            Id = $dependencyId
            Repository = [string]$dependency.repository
            ExpectedCommit = [string]$dependency.commit
            ActualCommit = $actualCommit
            SourcePath = $sourcePath
            SourcePresent = $sourcePresent
            ManifestMatches = $manifestMatches
            ContentMatches = $commitMatches
            ExpectedSha512 = ''
            Ready = (
                $sourcePresent `
                    -and $manifestMatches `
                    -and $commitMatches
            )
        }
    }

    return @($results)
}

# ------------------------------------------------------------
# Cache status reporting
# ------------------------------------------------------------

function Test-GameWipDependencyCache
{
    param([switch]$ThrowOnFailure)

    $cacheRoot = Get-GameWipDependencyCacheRoot
    $statuses = @(Get-GameWipDependencyCacheStatus)
    $invalid = @($statuses | Where-Object { -not $_.Ready })

    if ($invalid.Count -ne 0)
    {
        $details = @(
            $invalid | ForEach-Object {
                $reasons = @()

                if (-not $_.SourcePresent)
                {
                    $reasons += "source missing: $($_.SourcePath)"
                }

                if (-not $_.ManifestMatches)
                {
                    $reasons += 'cache manifest does not match dependencies.json'
                }

                if (-not $_.ContentMatches -and $_.ExpectedSha512)
                {
                    $reasons += "archive SHA-512 mismatch; expected $($_.ExpectedSha512), found $($_.ActualSha512)"
                }
                elseif (-not $_.ContentMatches)
                {
                    $reasons += "source commit mismatch; expected $($_.ExpectedCommit), found $($_.ActualCommit)"
                }

                "  $($_.Id): $($reasons -join '; ')"
            }
        )

        $message = "GameWIP dependency cache is not ready:`n$($details -join "`n")"

        if ($ThrowOnFailure)
        {
            throw $message
        }

        Write-Host $message -ForegroundColor Yellow
        return $false
    }

    Write-GameWipSemanticText `
        -Object 'GameWIP dependency cache is ready:' `
        -Semantic Success `
        -NoNewline

    Write-Host ' ' -NoNewline

    Write-GameWipSemanticText `
        -Object $cacheRoot `
        -Semantic Muted
    return $true
}

# ------------------------------------------------------------
# Dependency preparation
# ------------------------------------------------------------

function Invoke-GameWipDependencyPreparation
{
    $cacheRoot = Get-GameWipDependencyCacheRoot
    $prepareScript = Resolve-GameWipRepositoryPath `
        -Path 'cmake/PrepareGameWIPDependencies.cmake'

    New-Item -ItemType Directory -Path $cacheRoot -Force | Out-Null
    # The lock uses an exclusive file handle; leftovers from crashed processes
    # are harmless because the next process can reopen it.
    $lockPath = Join-Path $cacheRoot '.prepare.lock'
    $lockStream = $null
    $lockDeadline = [DateTime]::UtcNow.AddMinutes(10)

    try
    {
        while ($null -eq $lockStream -and [DateTime]::UtcNow -lt $lockDeadline)
        {
            try
            {
                $lockStream = [IO.File]::Open(
                    $lockPath,
                    [IO.FileMode]::OpenOrCreate,
                    [IO.FileAccess]::ReadWrite,
                    [IO.FileShare]::None
                )
            }

            catch [IO.IOException]
            {
                Start-Sleep -Milliseconds 250
            }
        }

        if ($null -eq $lockStream)
        {
            throw (New-GameWipDiagnosticException `
                    -Code 'dependency-cache-lock-timeout' `
                    -Summary 'Timed out waiting for the dependency cache preparation lock.' `
                    -Details "Another dependency preparation process may still be active: $lockPath" `
                    -SuggestedActions @(
                    'Wait for the other dependency preparation operation to finish, then retry.',
                    'Inspect the retained helper run log if the lock remains unavailable.'
                ))
        }

        $arguments = @(
            "-DGAMEWIP_DEPENDENCY_CACHE_DIR=$cacheRoot"
            '-P'
            $prepareScript
        )

        Invoke-GameWipNative `
            -Name 'dependencies-prepare' `
            -FilePath 'cmake' `
            -Arguments $arguments `
            -PathPrefix (Get-GameWipToolchainPathPrefix) |
            Out-Null

        Test-GameWipDependencyCache -ThrowOnFailure
    }

    finally
    {
        if ($null -ne $lockStream)
        {
            $lockStream.Dispose()
        }
    }
}

function Get-GameWipDependencyPreparationPlan
{
    return @(
        'Read the pinned dependency lock file.',
        'Fetch or reuse pinned source and package dependencies in the shared local cache.',
        'Verify the resulting cache manifest.'
    )
}

function Invoke-GameWipDependencyPreparationOperation
{
    Invoke-GameWipMutation `
        -Summary 'Prepare the shared GameWIP dependency cache.' `
        -Risk local `
        -Plan (Get-GameWipDependencyPreparationPlan) `
        -Body {
        Invoke-GameWipDependencyPreparation | Out-Null
    } |
        Out-Null
}
