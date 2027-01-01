param(
    [Parameter(Mandatory)] [string] $Repository,
    [Parameter(Mandatory)] [string] $Tag,
    [Parameter(Mandatory)] [string] $ReleaseSha,
    [Parameter(Mandatory)] [string] $WorkspaceRoot
)
$ErrorActionPreference = "Stop"
Import-Module "$PSScriptRoot/ReleaseAssets.psm1"
$assetName = Get-UniversalSetupAssetName

# Reusing unchanged bytes preserves SmartScreen reputation. gh names the asset
# after the local file, so isolate the copy in a directory, not with a prefix.
$reuseDir = Join-Path $WorkspaceRoot "reused-installer"
New-Item -ItemType Directory -Force -Path $reuseDir | Out-Null
$setupExe = Join-Path $reuseDir $assetName
$decision = & "$PSScriptRoot/Get-PreviousInstallerAsset.ps1" -Repository $Repository -Tag $Tag `
    -ReleaseSha $ReleaseSha -AssetName $assetName -OutputPath $setupExe
Write-Host ("Installer reuse decision: reuse={0} previous='{1}' ({2})" -f `
    $decision.Reuse, $decision.PreviousTag, $decision.Reason)
if (-not $decision.Reuse) {
    Import-Module "$PSScriptRoot/BuildModel.psm1" -Force
    $installerPlan = & "$PSScriptRoot/Build-Solution.ps1" -WorkspaceRoot $WorkspaceRoot -Platform x64 -PlanOnly
    $installerParams = Get-EapoMsBuildArguments -Platform Win32 -Configuration Release `
        -PlatformToolset $installerPlan.PlatformToolset -ToolArchitecture $installerPlan.ToolArchitecture -Dependencies None
    Invoke-EapoMsBuild -Project $installerPlan.InstallerProject -Arguments $installerParams
    $setupExe = Join-Path $WorkspaceRoot "Installer\Release" $assetName
}
if (-not (Test-Path $setupExe)) { throw "Auto-detect installer was not produced at $setupExe" }
if ((Split-Path $setupExe -Leaf) -ne $assetName) {
    throw "Installer file '$setupExe' must be named '$assetName'; gh release upload names the asset after the local file"
}
gh release upload $Tag $setupExe --clobber --repo $Repository
if ($LASTEXITCODE -ne 0) { throw "Installer upload failed ($LASTEXITCODE)" }
