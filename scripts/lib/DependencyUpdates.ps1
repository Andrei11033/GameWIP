# Source dependency update workflow modules.

Set-StrictMode -Version Latest

foreach ($dependencyUpdateModule in @(
        'DependencyUpdates/Planning.ps1',
        'DependencyUpdates/Mutation.ps1',
        'DependencyUpdates/Update.ps1'
    ))
{
    . (Join-Path $PSScriptRoot $dependencyUpdateModule)
}
