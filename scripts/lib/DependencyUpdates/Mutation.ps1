# Stage exact commit changes in the dependency lock.

Set-StrictMode -Version Latest

function Get-GameWipDependencyLockMutationPlan
{
    param([Parameter(Mandatory = $true)][array]$Plan)

    $updates = @($Plan | Where-Object HasUpdate)
    $lockPath = Resolve-GameWipRepositoryPath -Path 'scripts/config/dependencies.json'
    $originalText = Read-GameWipUtf8Text -Path $lockPath
    $lock = Get-GameWipDependencyLock
    $stagedText = $originalText
    $descriptions = [System.Collections.Generic.List[string]]::new()

    foreach ($item in $updates)
    {
        $dependency = $lock.dependencies[[string]$item.Id]

        if ([string]$dependency.commit -ne [string]$item.CurrentCommit)
        {
            throw "Dependency '$($item.Id)' changed after its update plan was created."
        }

        $pattern = '(?s)("' + [regex]::Escape([string]$item.Id) + '"\s*:\s*\{[^{}]*?"commit"\s*:\s*")([0-9a-f]{40})(")'
        $commitMatches = [regex]::Matches($stagedText, $pattern)

        if ($commitMatches.Count -ne 1 -or $commitMatches[0].Groups[2].Value -ne [string]$item.CurrentCommit)
        {
            throw "Could not safely locate the exact '$($item.Id)' commit in scripts/config/dependencies.json."
        }

        $match = $commitMatches[0]
        $replacement = $match.Groups[1].Value + [string]$item.LatestCommit + $match.Groups[3].Value
        $prefix = $stagedText.Substring(0, $match.Index)
        $suffix = $stagedText.Substring($match.Index + $match.Length)
        $stagedText = $prefix + $replacement + $suffix
        $descriptions.Add(
            'scripts/config/dependencies.json: {0}.commit {1} -> {2} ({3})' -f @(
                $item.Id,
                $item.CurrentCommit,
                $item.LatestCommit,
                $item.LatestTag
            )
        ) | Out-Null
    }

    if ($updates.Count -ne 0)
    {
        try
        {
            $stagedLock = ConvertTo-GameWipHashtable -Value ($stagedText | ConvertFrom-Json)
        }

        catch
        {
            throw "The staged dependency lock is invalid JSON: $($_.Exception.Message)"
        }

        foreach ($item in $updates)
        {
            if ([string]$stagedLock.dependencies[[string]$item.Id].commit -ne [string]$item.LatestCommit)
            {
                throw "The staged dependency lock did not retain the planned '$($item.Id)' commit."
            }
        }
    }

    $files = @{}

    if ($updates.Count -ne 0)
    {
        $files[$lockPath] = $stagedText
    }

    return [pscustomobject]@{
        Files = $files
        UpdatedIds = @($updates | ForEach-Object { [string]$_.Id })
        Descriptions = @($descriptions)
    }
}
