# Pester 5 tests that hold the changelog's version sections to the release tags.
#
# audit #669 TD-78: the version-bump job writes a version's section and pushes
# it before the build and the gates run. When a release then fails, the
# section stays and no tag follows, and the header's list of versions that
# were never released has to be corrected by hand. Nothing noticed when that
# was forgotten. The newest section is exempt: between the bump and the end
# of its release it has no tag yet.
#
# A local source archive can lack a remote. CI must verify the tags.

BeforeAll {
    $script:Root = (Resolve-Path (Join-Path $PSScriptRoot '..' '..' '..')).Path
    function Get-ChangelogFacts {
        param([string]$Name)
        $text = Get-Content -LiteralPath (Join-Path $script:Root $Name) -Raw
        $sections = @([regex]::Matches($text, '(?m)^## v(\d+\.\d+\.\d+)\b') | ForEach-Object { $_.Groups[1].Value })
        # The header names the skipped numbers in one parenthesis; a two-part
        # number there (1.7) stands for a whole minor that has no section.
        $header = $text.Substring(0, $text.IndexOf('## Unreleased'))
        $never = @([regex]::Matches($header, '(?<![\d.v])(\d+\.\d+\.\d+)(?![\d.])') | ForEach-Object { $_.Groups[1].Value })
        return [pscustomobject]@{ Sections = $sections; NeverReleased = $never }
    }
    $script:Tags = $null
    $listed = @(& git -C $script:Root ls-remote --tags origin 'v*' 2>$null)
    if ($LASTEXITCODE -eq 0 -and $listed.Count -gt 0) {
        # Tags up to v1.10.1 carry a -main.<run> suffix.
        $script:Tags = @($listed | ForEach-Object {
                if ($_ -match 'refs/tags/v(\d+\.\d+\.\d+)(?:-main\.\d+)?(?:\^\{\})?$') { $Matches[1] }
            } | Sort-Object -Unique)
    }
    if ($env:GITHUB_ACTIONS -eq 'true' -and -not $script:Tags) {
        throw "git ls-remote returned no release tags; cannot verify changelog sections."
    }
}

Describe "changelog sections and release tags" {
    It "<_> has a tag for every section but the newest, or names the version as never released" -ForEach @('CHANGELOG.md', 'CHANGELOG.ko.md') {
        if ($null -eq $script:Tags) { Set-ItResult -Skipped -Because 'the remote tags could not be read'; return }
        $facts = Get-ChangelogFacts $_
        $facts.Sections.Count | Should -BeGreaterThan 50
        $untagged = @($facts.Sections | Select-Object -Skip 1 | Where-Object {
                $script:Tags -notcontains $_ -and $facts.NeverReleased -notcontains $_
            })
        $untagged -join ', ' | Should -BeNullOrEmpty -Because 'a section without a tag is a release that failed: add the version to the header''s list of versions that were never released'
    }

    It "<_> lists no released version as never released" -ForEach @('CHANGELOG.md', 'CHANGELOG.ko.md') {
        if ($null -eq $script:Tags) { Set-ItResult -Skipped -Because 'the remote tags could not be read'; return }
        $facts = Get-ChangelogFacts $_
        @($facts.NeverReleased | Where-Object { $script:Tags -contains $_ }) -join ', ' | Should -BeNullOrEmpty
    }

    It "the two language versions carry the same sections" {
        $english = Get-ChangelogFacts 'CHANGELOG.md'
        $korean = Get-ChangelogFacts 'CHANGELOG.ko.md'
        ($korean.Sections -join ' ') | Should -Be ($english.Sections -join ' ')
    }
}
