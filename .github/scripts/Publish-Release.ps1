[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Repository,
    [Parameter(Mandatory)] [string] $Tag,
    [Parameter(Mandatory)] [string] $PackVersion,
    [string] $ManifestPath = (Join-Path $PSScriptRoot "..\simd-variants.psd1"),
    [string[]] $AssetNames,
    [AllowEmptyString()] [string] $ReleaseNotes,
    [switch] $PassThru
)

$ErrorActionPreference = "Stop"
Import-Module (Join-Path $PSScriptRoot "ReleaseAssets.psm1") -Force

$release = $null
$everyAsset = @($AssetNames)
if (-not $PSBoundParameters.ContainsKey("AssetNames")) {
    $releaseJson = gh release view $Tag --repo $Repository --json assets,body,isPrerelease,isDraft 2>&1
    if ($LASTEXITCODE -eq 0) {
        $release = $releaseJson | ConvertFrom-Json
        # GitHub keeps the entry of an upload that broke off, in the state
        # "starter": the name is there and the file is not.
        $everyAsset = @($release.assets.name)
        $AssetNames = @($release.assets | Where-Object state -eq "uploaded" | ForEach-Object name)
        $ReleaseNotes = [string]$release.body
        $releaseExists = $true
    }
    else {
        $message = ($releaseJson -join "`n").Trim()
        if ($message -cne 'release not found') {
            throw "gh release view $Tag failed ($LASTEXITCODE): $message"
        }
        $global:LASTEXITCODE = 0
        $AssetNames = @()
        $ReleaseNotes = ""
        $releaseExists = $false
    }
}
else {
    $releaseExists = $AssetNames.Count -gt 0 -or -not [string]::IsNullOrWhiteSpace($ReleaseNotes)
}

$manifest = Import-PowerShellDataFile $ManifestPath
$missingChannels = @()
foreach ($channel in @($manifest.Variants.Channel)) {
    $setup = Get-SetupAssetName -Channel $channel
    $feed = Get-FeedAssetName -Channel $channel
    if ($AssetNames -notcontains $setup -or $AssetNames -notcontains $feed) {
        $missingChannels += $channel
    }
}

# What a broken upload left of a missing channel. vpk uploads a channel whole
# and GitHub refuses a name the release already has, so these go first.
$staleAssets = @(foreach ($channel in $missingChannels) {
    $everyAsset | Where-Object { $_ -and (Test-ChannelAssetName -Channel $channel -Name $_) }
})

$sourceName = Get-SourceZipAssetName -PackVersion $PackVersion
$needsSource = $AssetNames -notcontains $sourceName
$needsInstaller = $AssetNames -notcontains (Get-UniversalSetupAssetName)
$releaseShapeChanged = $missingChannels.Count -gt 0 -or $needsSource -or $needsInstaller
$needsChecksums = $releaseShapeChanged -or $AssetNames -notcontains (Get-ChecksumsAssetName)
$needsNotes = $releaseShapeChanged -or [string]::IsNullOrWhiteSpace($ReleaseNotes)
$ready = -not $needsChecksums -and -not $needsNotes

$plan = [pscustomobject]@{
    ReleaseExists  = $releaseExists
    Ready          = $ready
    Complete       = $ready -and -not ($release.isPrerelease -or $release.isDraft)
    IsPrerelease   = [bool]$release.isPrerelease
    IsDraft        = [bool]$release.isDraft
    MissingChannels = @($missingChannels)
    StaleAssets    = $staleAssets
    NeedsSource    = $needsSource
    NeedsInstaller = $needsInstaller
    NeedsChecksums = $needsChecksums
    NeedsNotes     = $needsNotes
}

Write-Host "Release $Tag plan: complete=$($plan.Complete), missing channels=$($missingChannels -join ',')"
if ($env:GITHUB_OUTPUT) {
    "release_exists=$($plan.ReleaseExists.ToString().ToLowerInvariant())" >> $env:GITHUB_OUTPUT
    "complete=$($plan.Complete.ToString().ToLowerInvariant())" >> $env:GITHUB_OUTPUT
    "missing_channels=$($missingChannels -join ',')" >> $env:GITHUB_OUTPUT
    "needs_source=$($plan.NeedsSource.ToString().ToLowerInvariant())" >> $env:GITHUB_OUTPUT
    "needs_installer=$($plan.NeedsInstaller.ToString().ToLowerInvariant())" >> $env:GITHUB_OUTPUT
    "needs_checksums=$($plan.NeedsChecksums.ToString().ToLowerInvariant())" >> $env:GITHUB_OUTPUT
    "needs_notes=$($plan.NeedsNotes.ToString().ToLowerInvariant())" >> $env:GITHUB_OUTPUT
}

if ($PassThru) {
    $plan
}
