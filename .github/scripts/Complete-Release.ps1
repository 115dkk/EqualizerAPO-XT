# Makes the finished draft of a release public. Until this runs nobody sees the
# release: not the updater, not the auto-detect installer, not the release page.
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Repository,
    [Parameter(Mandatory)] [string] $Tag,
    [Parameter(Mandatory)] [version] $PackVersion
)

$ErrorActionPreference = "Stop"
$plan = & (Join-Path $PSScriptRoot "Publish-Release.ps1") -Repository $Repository -Tag $Tag `
    -PackVersion $PackVersion -PassThru
if (-not $plan.Ready) { throw "Release $Tag is not ready: files or notes are missing." }

# A failed job can be run again after a newer version has shipped. The installer
# downloads from "latest", so it must not move back to the older version.
$latest = gh release view --repo $Repository --json tagName --jq .tagName
if ($LASTEXITCODE -ne 0) { throw "The latest release of $Repository could not be read" }
$isNewest = $PackVersion -ge [version]$latest.TrimStart("v")

gh release edit $Tag --repo $Repository --draft=false --prerelease=false "--latest=$($isNewest.ToString().ToLowerInvariant())"
if ($LASTEXITCODE -ne 0) { throw "Release $Tag could not be published" }
