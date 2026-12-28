# Says whether a pull request changes documents only, so the workflows can leave
# out the builds that nothing in it can affect. Writes docs_only to the step
# outputs and returns it.
#
# On a pull request the checkout is GitHub's merge commit, whose first parent is
# the base branch, so HEAD^1..HEAD is exactly what the pull request changes
# (check out with fetch-depth: 2). Every other event answers false: a push to
# main may cut a release, and a release is built and tested in full.
#
# A document is Markdown in the root or in .github, an issue template, or
# anything under docs/ and Wiki/. Markdown elsewhere is left out on purpose:
# android/runtime ships some of it, and a file beside code may be a test's
# input. The jobs that do read documents (prepare-matrix's lints and Pester) run
# on every pull request, whatever this says.
#
# The configuration reference is the exception among the documents: the suite
# checks every example in it with the engine (ConfigCheckerTests), so a change to
# it is tested like code.
[CmdletBinding()]
param(
  [Parameter(Mandatory)][string]$EventName,
  [string]$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..' '..')).Path
)

$ErrorActionPreference = 'Stop'

function Test-DocumentPath {
  param([Parameter(Mandatory)][string]$Path)
  if ($Path -ceq 'Wiki/github-wiki/Configuration-reference.md') { return $false }
  return $Path -cmatch '^(docs|Wiki|\.github/ISSUE_TEMPLATE)/' -or $Path -cmatch '^(\.github/)?[^/]+\.md$'
}

$docsOnly = $false
if ($EventName -eq 'pull_request') {
  # --no-renames lists a moved file under both names, so code moved into docs/
  # still counts as code. -z keeps names git would otherwise quote.
  $listed = & git -C $RepoRoot diff --name-only --no-renames -z 'HEAD^1' HEAD
  if ($LASTEXITCODE -ne 0) { throw "git diff against the base branch failed; is fetch-depth at least 2?" }
  $files = @(($listed -join "`n") -split "`0" | Where-Object { $_ })
  $other = @($files | Where-Object { -not (Test-DocumentPath $_) })
  $docsOnly = $files.Count -gt 0 -and $other.Count -eq 0
  Write-Host "$($files.Count) changed file(s), $($other.Count) of them not documents."
}

$answer = $docsOnly.ToString().ToLowerInvariant()
Write-Host "docs_only=$answer"
if ($env:GITHUB_OUTPUT) { "docs_only=$answer" >> $env:GITHUB_OUTPUT }
if ($docsOnly) {
  Write-Host "::notice::This pull request changes documents only, so the builds and the tests that need them are skipped."
}
$docsOnly
