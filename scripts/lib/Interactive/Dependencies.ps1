# Dependency cache and source-version menus.

function Show-GameWipDependencyMenu
{
    while ($true)
    {
        $choice = Read-GameWipConfiguredMenuItem -MenuId dependencies

        if ($choice.Status -eq 'Cancelled')
        {
            return
        }

        switch ([string]$choice.Value)
        {
            'deps-check'
            {
                Invoke-GameWipInteractiveOperation `
                    -Label 'deps-check' `
                    -Body {
                    Test-GameWipDependencyCache -ThrowOnFailure | Out-Null
                } |
                    Out-Null
            }

            'deps-prepare'
            {
                Invoke-GameWipInteractiveOperation `
                    -Label 'deps-prepare' `
                    -Body {
                    Invoke-GameWipDependencyPreparationOperation
                } |
                    Out-Null
            }

            'menu-dependency-updates'
            {
                Show-GameWipDependencyUpdatesMenu
            }
        }
    }
}

function Show-GameWipDependencyUpdatesMenu
{
    while ($true)
    {
        $choice = Read-GameWipConfiguredMenuItem -MenuId dependency-updates

        if ($choice.Status -eq 'Cancelled')
        {
            return
        }

        switch ([string]$choice.Value)
        {
            'deps-check-updates'
            {
                Invoke-GameWipInteractiveOperation `
                    -Label 'deps-check-updates' `
                    -Body {
                    Write-GameWipSection 'Upstream source dependency versions'
                    Show-GameWipDependencyUpdatePlan -Plan @(Get-GameWipDependencyUpdatePlan -DependencyId @('all'))
                } |
                    Out-Null
            }

            'deps-update-selected'
            {
                $dependencyId = Read-GameWipNamedChoice `
                    -Prompt 'Source dependency to update' `
                    -Choices @(Get-GameWipSourceDependencyCatalog | ForEach-Object { $_.Id })

                if ($null -ne $dependencyId)
                {
                    Invoke-GameWipInteractiveOperation `
                        -Label "deps-update-$dependencyId" `
                        -Body {
                        Invoke-GameWipDependencyUpdate -DependencyId @($dependencyId)
                    } |
                        Out-Null
                }
            }

            'deps-update-all'
            {
                Invoke-GameWipInteractiveOperation `
                    -Label 'deps-update-all' `
                    -Body {
                    Invoke-GameWipDependencyUpdate -DependencyId @('all')
                } |
                    Out-Null
            }
        }
    }
}
