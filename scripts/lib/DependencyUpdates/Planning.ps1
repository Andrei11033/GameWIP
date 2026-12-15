# Resolve stable release tags for pinned Git dependencies.

Set-StrictMode -Version Latest

function Get-GameWipSourceDependencyCatalog
{
    $lock = Get-GameWipDependencyLock
    $entries = foreach ($entry in $lock.dependencies.GetEnumerator())
    {
        if (
            $entry.Value -is [System.Collections.IDictionary] `
                -and $entry.Value.Contains('repository') `
                -and $entry.Value.Contains('commit')
        )
        {
            [pscustomobject]@{
                Id = [string]$entry.Key
                Repository = [string]$entry.Value.repository
                Commit = [string]$entry.Value.commit
            }
        }
    }

    return @($entries | Sort-Object Id)
}

function Resolve-GameWipDependencyUpdateSelection
{
    param([string[]]$DependencyId)

    $available = @(Get-GameWipSourceDependencyCatalog)

    if ($available.Count -eq 0)
    {
        throw 'No Git source dependencies are declared in scripts/config/dependencies.json.'
    }

    $selectors = @(
        $DependencyId |
            ForEach-Object { ([string]$_ -split '[,;]') } |
            Where-Object { -not [string]::IsNullOrWhiteSpace($_) } |
            ForEach-Object { $_.Trim() }
    )

    if ($selectors.Count -eq 0 -or $selectors -contains 'all')
    {
        return $available
    }

    $selected = [System.Collections.Generic.List[object]]::new()
    $selectedIds = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)

    foreach ($selector in $selectors)
    {
        $dependencyMatches = @(
            $available |
                Where-Object {
                    [string]::Equals($_.Id, $selector, [StringComparison]::OrdinalIgnoreCase)
                }
        )

        if ($dependencyMatches.Count -ne 1)
        {
            $choices = @($available | ForEach-Object { $_.Id }) -join ', '
            throw "Unknown source dependency '$selector'. Choose one of: $choices, all."
        }

        if ($selectedIds.Add([string]$dependencyMatches[0].Id))
        {
            $selected.Add($dependencyMatches[0])
        }
    }

    return @($selected)
}

function Get-GameWipDependencyStableTags
{
    param([Parameter(Mandatory = $true)][string]$Repository)

    $result = Invoke-GameWipProcess `
        -FilePath 'git' `
        -Arguments @('ls-remote', '--tags', $Repository) `
        -OutputMode LogOnly `
        -TimeoutSeconds 60

    if ($result.Cancelled)
    {
        throw [System.OperationCanceledException]::new('Dependency tag query was cancelled.')
    }

    if ($result.TimedOut)
    {
        return [pscustomobject]@{
            State = 'unavailable'
            Tags = @()
            Reason = 'query timed out after 60 seconds'
        }
    }

    if ($result.ExitCode -ne 0)
    {
        return [pscustomobject]@{
            State = 'unavailable'
            Tags = @()
            Reason = (($result.Stderr + $result.Stdout) -join ' ').Trim()
        }
    }

    $tags = @{}

    foreach ($line in @($result.Stdout))
    {
        $match = [regex]::Match(
            [string]$line,
            '^([0-9a-fA-F]{40})\s+refs/tags/([^\s]+)$'
        )

        if (-not $match.Success)
        {
            continue
        }

        $tag = $match.Groups[2].Value
        $peeled = $tag.EndsWith('^{}', [StringComparison]::Ordinal)

        if ($peeled)
        {
            $tag = $tag.Substring(0, $tag.Length - 3)
        }

        $versionMatch = [regex]::Match($tag, '^[vV]?(\d+\.\d+\.\d+)$')

        if (-not $versionMatch.Success)
        {
            continue
        }

        $version = [version]$versionMatch.Groups[1].Value

        if (-not $tags.ContainsKey($tag))
        {
            $tags[$tag] = [pscustomobject]@{
                Tag = $tag
                Version = $version
                Commit = $match.Groups[1].Value.ToLowerInvariant()
            }
        }
        elseif ($peeled)
        {
            $tags[$tag].Commit = $match.Groups[1].Value.ToLowerInvariant()
        }
    }

    if ($tags.Count -eq 0)
    {
        return [pscustomobject]@{
            State = 'unavailable'
            Tags = @()
            Reason = 'repository has no stable three-part release tags'
        }
    }

    return [pscustomobject]@{
        State = 'resolved'
        Tags = @($tags.Values)
        Reason = ''
    }
}

function Get-GameWipDependencyUpdatePlan
{
    param([string[]]$DependencyId)

    $selected = @(Resolve-GameWipDependencyUpdateSelection -DependencyId $DependencyId)
    $plan = [System.Collections.Generic.List[object]]::new()

    Write-Host "Checking $($selected.Count) pinned source dependency(s) for stable releases..."

    for ($index = 0; $index -lt $selected.Count; ++$index)
    {
        $dependency = $selected[$index]
        Assert-GameWipNotCancelled
        Write-GameWipStatusLine `
            -Status "$($index + 1)/$($selected.Count)" `
            -Text $dependency.Id `
            -Semantic Accent `
            -Indent 2

        $query = Get-GameWipDependencyStableTags -Repository $dependency.Repository
        $currentTag = $null
        $latestTag = $null

        if ($query.State -eq 'resolved')
        {
            foreach ($tag in $query.Tags)
            {
                if (
                    $tag.Commit -eq $dependency.Commit `
                        -and ($null -eq $currentTag -or $tag.Version -gt $currentTag.Version)
                )
                {
                    $currentTag = $tag
                }

                if ($null -eq $latestTag -or $tag.Version -gt $latestTag.Version)
                {
                    $latestTag = $tag
                }
            }
        }

        $state = if ($query.State -ne 'resolved')
        {
            'unavailable'
        }
        elseif ($null -eq $currentTag)
        {
            'untagged pin'
        }
        elseif (
            $latestTag.Version -gt $currentTag.Version `
                -or (
                    $latestTag.Version -eq $currentTag.Version `
                        -and $latestTag.Commit -ne $dependency.Commit
                )
        )
        {
            'update available'
        }
        elseif ($latestTag.Version -lt $currentTag.Version)
        {
            'pinned ahead'
        }
        else
        {
            'current'
        }

        $currentVersion = if ($null -ne $currentTag)
        {
            [string]$currentTag.Version
        }
        else
        {
            'unknown'
        }
        $latestTagName = if ($null -ne $latestTag)
        {
            [string]$latestTag.Tag
        }
        else
        {
            ''
        }
        $latestVersion = if ($null -ne $latestTag)
        {
            [string]$latestTag.Version
        }
        else
        {
            ''
        }
        $latestCommit = if ($null -ne $latestTag)
        {
            [string]$latestTag.Commit
        }
        else
        {
            ''
        }

        $planEntry = [pscustomobject]@{
            Id = $dependency.Id
            Repository = $dependency.Repository
            CurrentCommit = $dependency.Commit
            CurrentVersion = $currentVersion
            LatestTag = $latestTagName
            LatestVersion = $latestVersion
            LatestCommit = $latestCommit
            State = $state
            HasUpdate = ($state -eq 'update available')
            Reason = [string]$query.Reason
        }
        $plan.Add($planEntry) | Out-Null
    }

    return @($plan)
}

function Show-GameWipDependencyUpdatePlan
{
    param([Parameter(Mandatory = $true)][array]$Plan)

    $widths = @(16, 12, 12, 13, 18)
    Write-GameWipTableHeader -Headers @('Dependency', 'Pinned', 'Latest', 'Pinned commit', 'State') -Widths $widths

    foreach ($item in $Plan)
    {
        $semantic = switch ([string]$item.State)
        {
            'current'
            {
                'Success'
            }
            'update available'
            {
                'Warning'
            }
            'pinned ahead'
            {
                'Accent'
            }
            default
            {
                'Muted'
            }
        }
        Write-GameWipTableRow `
            -Values @(
            $item.Id,
            $item.CurrentVersion,
            $item.LatestVersion,
            $item.CurrentCommit.Substring(0, 12),
            $item.State
        ) `
            -Widths $widths `
            -Semantics @('', '', '', '', $semantic)

        if ($item.HasUpdate)
        {
            Write-Host "    $($item.LatestTag): $($item.LatestCommit)"
        }
        elseif ($item.State -eq 'unavailable' -and -not [string]::IsNullOrWhiteSpace([string]$item.Reason))
        {
            Write-Host "    $($item.Reason)"
        }
    }

    $updateCount = @($Plan | Where-Object HasUpdate).Count
    Write-Host ''
    Write-Host "Summary: $updateCount update(s) available."
}
