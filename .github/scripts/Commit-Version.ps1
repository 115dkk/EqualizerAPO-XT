$ErrorActionPreference = "Stop"
. "$PSScriptRoot/Get-VersionPart.ps1"
$baseVersion = "$(Get-VersionPart MAJOR).$(Get-VersionPart MINOR).$(Get-VersionPart REVISION)"

git diff --quiet -- version.h
if ($LASTEXITCODE -eq 1) {
    git config user.name "github-actions[bot]"
    if ($LASTEXITCODE -ne 0) { throw "git config user.name failed" }
    git config user.email "41898282+github-actions[bot]@users.noreply.github.com"
    if ($LASTEXITCODE -ne 0) { throw "git config user.email failed" }
    & "$PSScriptRoot/Update-Changelog.ps1" -Version $baseVersion -Date ([DateTime]::UtcNow.ToString('yyyy-MM-dd'))
    git add version.h CHANGELOG.md CHANGELOG.ko.md ConfigCheck/claude-plugin/.claude-plugin/plugin.json
    if ($LASTEXITCODE -ne 0) { throw "git add of the version bump failed" }
    # The deploy key would otherwise trigger a second workflow for the bump.
    git commit -m "chore(version): bump version [skip ci]"
    if ($LASTEXITCODE -ne 0) { throw "git commit of the version bump failed" }
    git push
    if ($LASTEXITCODE -ne 0) { throw "git push of the version bump failed" }
    "bumped=true" >> $env:GITHUB_OUTPUT
} elseif ($LASTEXITCODE -eq 0) {
    "bumped=false" >> $env:GITHUB_OUTPUT
    Write-Host "::notice::No version bump for this push, so no new release is possible. Skipping the build matrix; use workflow_dispatch to build it anyway."
} else {
    throw "git diff of version.h failed"
}

$sha = git rev-parse HEAD
if ($LASTEXITCODE -ne 0) { throw "git rev-parse HEAD failed" }
Write-Host "Bumped HEAD: $sha"
Write-Host "Base version: $baseVersion"
"sha=$sha" >> $env:GITHUB_OUTPUT
"base_version=$baseVersion" >> $env:GITHUB_OUTPUT
