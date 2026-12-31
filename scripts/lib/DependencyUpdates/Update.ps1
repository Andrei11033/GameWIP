# Apply reviewed source dependency pin updates.

Set-StrictMode -Version Latest

function Invoke-GameWipDependencyUpdate
{
    param([string[]]$DependencyId, [switch]$PreviewOnly)

    $plan = @(Get-GameWipDependencyUpdatePlan -DependencyId $DependencyId)
    $preview = $PreviewOnly -or ($null -ne $Script:OperationContext -and $Script:OperationContext.Preview)
    $sectionTitle = if ($preview)
    {
        'Source dependency update plan (preview)'
    }
    else
    {
        'Source dependency update plan'
    }
    Write-GameWipSection $sectionTitle
    Show-GameWipDependencyUpdatePlan -Plan $plan

    $unavailable = @($plan | Where-Object State -eq 'unavailable')

    if ($unavailable.Count -ne 0)
    {
        throw 'The dependency update plan is incomplete. Restore network access and rerun the update.'
    }

    $mutationPlan = Get-GameWipDependencyLockMutationPlan -Plan $plan

    if ($mutationPlan.Descriptions.Count -eq 0)
    {
        Write-Host 'No selected dependency pins need updating.'
        return
    }

    Write-Host '  Tracked mutations:'

    foreach ($description in $mutationPlan.Descriptions)
    {
        Write-Host "    - $description"
    }

    if ($preview)
    {
        return
    }

    Assert-GameWipCleanTrackedTree
    $operationPlan = @($mutationPlan.Descriptions) + @(
        'Fetch the selected exact commits into the shared dependency cache.',
        'Verify the prepared source trees against the updated lock.'
    )

    Invoke-GameWipMutation `
        -Summary 'Advance selected source dependency pins.' `
        -Risk tracked `
        -Plan $operationPlan `
        -Body {
        $lockPath = Resolve-GameWipRepositoryPath -Path 'scripts/config/dependencies.json'
        $originalText = Read-GameWipUtf8Text -Path $lockPath
        $updatedText = [string]$mutationPlan.Files[$lockPath]

        try
        {
            Write-GameWipTextAtomic -Path $lockPath -Content $updatedText
            Add-GameWipOperationChange -Message 'Updated source dependency pins in scripts/config/dependencies.json.'
            Invoke-GameWipDependencyPreparation | Out-Null
        }

        catch
        {
            Restore-GameWipTrackedText -Originals @{ $lockPath = $originalText } -Paths @($lockPath) -OriginalError $_
            throw
        }
    } |
        Out-Null
}
