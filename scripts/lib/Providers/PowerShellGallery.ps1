# PowerShell Gallery provider support.

# ------------------------------------------------------------
# Gallery discovery and installation
# ------------------------------------------------------------

function Get-GameWipPowerShellGalleryVersions
{
    param([Parameter(Mandatory = $true)][string]$Package)

    # PowerShellGet depends on the host's PackageManagement installation, which
    # may be unavailable even when the gallery itself is reachable. The v2 feed
    # exposes the same version metadata without requiring that provider.
    $uri = "https://www.powershellgallery.com/api/v2/FindPackagesById()?id='$Package'"
    $response = Invoke-GameWipHttpRead -Uri $uri -Headers @{ Accept = 'application/atom+xml' }

    if ($response.State -ne 'resolved')
    {
        throw "PowerShell Gallery metadata request failed: $($response.Reason)"
    }

    $feed = [xml]$response.Value.Content
    return @(
        $feed.SelectNodes("//*[local-name()='entry']") |
            ForEach-Object { [string]$_.SelectSingleNode(".//*[local-name()='Version']").InnerText } |
            Where-Object { -not [string]::IsNullOrWhiteSpace($_) } |
            Sort-Object { [version]$_ } -Descending -Unique
    )
}

function Get-GameWipPowerShellGalleryToolLatestVersion
{
    param([hashtable]$Tool)

    try
    {
        return [string](@(Get-GameWipPowerShellGalleryVersions -Package $Tool.provider.package) | Select-Object -First 1)
    }

    catch
    {
        if ($_.Exception -is [System.OperationCanceledException] -and (Test-GameWipCancellationRequested))
        {
            throw
        }

        return $null
    }
}

function Install-GameWipPowerShellGalleryTool
{
    param([hashtable]$Tool, [AllowNull()][string]$Version)

    if (-not $Version)
    {
        throw "PowerShell Gallery tool '$($Tool.id)' requires a version."
    }

    $root = Join-Path ((Get-GameWipManagedToolRoot)) 'powershell'
    $destination = Join-Path $root "$($Tool.provider.package)\$Version"
    $manifestName = "$($Tool.provider.package).psd1"

    if ((Test-Path -LiteralPath $destination -PathType Container) -and
        (Test-Path -LiteralPath (Join-Path $destination $manifestName) -PathType Leaf))
    {
        return
    }

    $archive = Join-Path $Script:OperationContext.Temp "$($Tool.provider.package).$Version.nupkg"
    $download = Invoke-GameWipDownload -Uri "https://www.powershellgallery.com/api/v2/package/$($Tool.provider.package)/$Version" -OutFile $archive -Label "$($Tool.provider.package) $Version"

    if ($download.State -ne 'resolved')
    {
        throw "PowerShell Gallery download failed: $($download.Reason)"
    }

    $destinationParent = Split-Path -Parent $destination
    $staging = Join-Path $Script:OperationContext.Temp ('.{0}.{1}.{2}.incoming' -f $Tool.provider.package, $Version, [guid]::NewGuid().ToString('N'))
    $incoming = $null
    $destinationParentCreated = $false

    try
    {
        New-Item -ItemType Directory -Path $staging | Out-Null
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        [IO.Compression.ZipFile]::ExtractToDirectory($archive, $staging)

        if (-not (Test-Path -LiteralPath (Join-Path $staging $manifestName) -PathType Leaf))
        {
            throw "PowerShell Gallery package '$($Tool.provider.package) $Version' did not contain the expected module manifest '$manifestName'."
        }

        Initialize-GameWipManagedToolRoot

        if (-not (Test-Path -LiteralPath $destinationParent -PathType Container))
        {
            Set-GameWipMutationStarted
            New-Item -ItemType Directory -Path $destinationParent | Out-Null
            $destinationParentCreated = $true
        }
        $incoming = Join-Path $destinationParent ('.{0}.{1}.incoming' -f $Version, [guid]::NewGuid().ToString('N'))
        Copy-Item -LiteralPath $staging -Destination $incoming -Recurse

        if (-not (Test-Path -LiteralPath (Join-Path $incoming $manifestName) -PathType Leaf))
        {
            throw "Staged PowerShell module '$($Tool.provider.package) $Version' failed same-volume verification."
        }

        Invoke-GameWipDirectoryReplacement -Incoming $incoming -Destination $destination -OwnedRoot $destinationParent -Validate {
            if (-not (Test-Path -LiteralPath (Join-Path $destination $manifestName) -PathType Leaf))
            {
                throw "Installed PowerShell module '$($Tool.provider.package) $Version' failed post-swap verification."
            }
        }
        Add-GameWipOperationChange -Message "Installed PowerShell module $($Tool.provider.package) $Version."
    }

    finally
    {
        # Remove staging and empty parents after replacement or rollback.
        if (-not [string]::IsNullOrWhiteSpace([string]$staging) -and (Test-Path -LiteralPath $staging))
        {
            Invoke-GameWipOwnedTreeRemoval -Path $staging -OwnedRoot $Script:OperationContext.Temp -SuppressMutationTracking
        }

        if ($null -ne $incoming -and (Test-Path -LiteralPath $incoming))
        {
            Invoke-GameWipOwnedTreeRemoval -Path $incoming -OwnedRoot $destinationParent -SuppressMutationTracking
        }

        if ($destinationParentCreated -and (Test-Path -LiteralPath $destinationParent) -and @(Get-ChildItem -LiteralPath $destinationParent -Force).Count -eq 0)
        {
            Remove-Item -LiteralPath $destinationParent -Force -ProgressAction SilentlyContinue -ErrorAction SilentlyContinue
        }
    }
}
