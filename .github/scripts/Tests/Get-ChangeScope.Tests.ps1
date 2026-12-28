BeforeAll {
    $script:tool = Join-Path $PSScriptRoot '..' 'Get-ChangeScope.ps1'
    $script:previousOutput = $env:GITHUB_OUTPUT
    $env:GITHUB_OUTPUT = $null

    function Invoke-Git {
        & git -C $script:repo -c user.name=test -c user.email=test@example.invalid -c commit.gpgsign=false @args | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "git $args failed" }
    }

    function Add-File([string]$Path) {
        $full = Join-Path $script:repo $Path
        New-Item -ItemType Directory -Force (Split-Path $full) | Out-Null
        [System.IO.File]::WriteAllText($full, [guid]::NewGuid().ToString())
    }

    # A base commit, a branch with the change, and the merge commit GitHub
    # checks out for a pull request.
    function Get-Scope([scriptblock]$Change, [string]$EventName = 'pull_request') {
        $script:repo = Join-Path $TestDrive ([guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory $script:repo | Out-Null
        Invoke-Git init -q -b main
        Add-File 'engine/Engine.cpp'
        Add-File 'README.md'
        Invoke-Git add -A
        Invoke-Git commit -q -m base
        Invoke-Git checkout -q -b change
        & $Change
        Invoke-Git add -A
        Invoke-Git commit -q --allow-empty -m change
        Invoke-Git checkout -q main
        # The base moves on; what it brings is not part of the pull request.
        Add-File 'Later.cpp'
        Invoke-Git add -A
        Invoke-Git commit -q -m later
        Invoke-Git merge -q --no-ff -m merge change
        & $script:tool -EventName $EventName -RepoRoot $script:repo 6>$null
    }
}

AfterAll { $env:GITHUB_OUTPUT = $script:previousOutput }

Describe "Get-ChangeScope" {
    It "calls <_> a document" -ForEach @(
        'README.md', 'CONTRIBUTING.ko.md', '.github/pull_request_template.md',
        '.github/ISSUE_TEMPLATE/config.yml', 'docs/skins/rack.md', 'docs/img/shot.png',
        'Wiki/github-wiki/Effects.md', 'docs/한글 이름.md') {
        $path = $_
        Get-Scope { Add-File $path } | Should -BeTrue
    }

    It "does not call <_> a document" -ForEach @(
        'engine/Engine.cpp', 'version.h', '.github/workflows/build.yml', '.github/scripts/README.md',
        'android/runtime/licenses/README.md', 'Setup/config/config.txt', 'Editor/docs/Page.cpp',
        'Wiki/github-wiki/Configuration-reference.md') {
        $path = $_
        Get-Scope { Add-File $path } | Should -BeFalse
    }

    It "builds when one file among documents is not one" {
        Get-Scope { Add-File 'README.md'; Add-File 'engine/Engine.cpp' } | Should -BeFalse
    }

    It "builds when code is moved into docs" {
        Get-Scope { New-Item -ItemType Directory (Join-Path $script:repo 'docs') | Out-Null; Invoke-Git mv engine/Engine.cpp docs/Engine.cpp } |
            Should -BeFalse
    }

    It "builds when nothing changed" {
        Get-Scope { } | Should -BeFalse
    }

    It "builds on <_>" -ForEach @('push', 'workflow_dispatch') {
        Get-Scope { Add-File 'README.md' } $_ | Should -BeFalse
    }

    # The ruleset on main requires checks by name. A skipped matrix job reports
    # its bare job name, so docs-only-checks reports the legs' names instead.
    It "stands in for the names of the required matrix legs" {
        $root = Join-Path $PSScriptRoot '..' '..' '..'
        $manifest = Import-PowerShellDataFile (Join-Path $root '.github' 'simd-variants.psd1')
        $primary = @($manifest.Variants | Where-Object { $_.Primary })[0].Name
        $workflow = Get-Content -Raw (Join-Path $root '.github' 'workflows' 'build.yml')
        $workflow | Should -Match ([regex]::Escape("- build ($primary)"))
        foreach ($leg in 'release', 'asan') {
            $workflow | Should -Match ([regex]::Escape("- panel-input-gate ($leg)"))
        }
    }
}
