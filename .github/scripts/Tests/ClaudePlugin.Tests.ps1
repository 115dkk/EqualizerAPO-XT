# Pester 5 tests for the Claude plug-in in ConfigCheck\claude-plugin (issue #642).
#
# claude.ai and Claude Code copy that folder out of the repository as it is.
# Nothing builds or completes it on the way, so what would break it there is
# checked here: the marketplace entry, the manifest, the hooks and the program.

BeforeAll {
    $script:Repo = (Resolve-Path (Join-Path $PSScriptRoot "..\..\..")).ProviderPath
    $script:Plugin = Join-Path $Repo "ConfigCheck\claude-plugin"
    $script:Program = Join-Path $Plugin "programs\eqapo-xt.exe"
    function Read-Json([string] $Path) { Get-Content -Raw -LiteralPath $Path | ConvertFrom-Json -AsHashtable }

    # Starts the plug-in's program with a text on standard input.
    function Invoke-Launcher([string[]] $Arguments) {
        $start = [System.Diagnostics.ProcessStartInfo]::new($Program)
        foreach ($argument in $Arguments) { $start.ArgumentList.Add($argument) }
        $start.RedirectStandardInput = $start.RedirectStandardOutput = $start.RedirectStandardError = $true
        $process = [System.Diagnostics.Process]::Start($start)
        $process.StandardInput.Write("{}")
        $process.StandardInput.Close()
        $output = $process.StandardOutput.ReadToEndAsync()
        $problem = $process.StandardError.ReadToEndAsync()
        if (-not $process.WaitForExit(30000)) { $process.Kill($true); throw "eqapo-xt.exe did not end" }
        [pscustomobject]@{ ExitCode = $process.ExitCode; Output = $output.Result; Problem = $problem.Result }
    }
}

Describe "Claude plug-in" {
    It "is the one entry of the marketplace, by a path claude.ai accepts" {
        # claude.ai takes github, url and git-subdir sources and paths that start
        # with ./ (claude.com/docs/plugins/org-sync). The command source of 2.119.0
        # failed its validation.
        $marketplace = Read-Json (Join-Path $Repo ".claude-plugin\marketplace.json")
        $marketplace.plugins.Count | Should -Be 1
        $marketplace.plugins[0].source | Should -BeOfType [string]
        $marketplace.plugins[0].source | Should -BeLike "./*"
        (Resolve-Path (Join-Path $Repo $marketplace.plugins[0].source)).ProviderPath | Should -Be $Plugin
        $marketplace.plugins[0].name | Should -Be (Read-Json (Join-Path $Plugin ".claude-plugin\plugin.json")).name
    }

    It "has the version of the program, which Bump-Version.ps1 raises with it" {
        . (Join-Path $PSScriptRoot "..\Get-VersionPart.ps1")
        $lines = Get-Content (Join-Path $Repo "version.h")
        $version = @("MAJOR", "MINOR", "REVISION") | ForEach-Object { Get-VersionPart $_ $lines }
        (Read-Json (Join-Path $Plugin ".claude-plugin\plugin.json")).version | Should -Be ($version -join ".")
    }

    It "has no bin folder at its top, which claude.ai rejects" {
        Join-Path $Plugin "bin" | Should -Not -Exist
    }

    It "starts its own program from every hook" {
        $events = (Read-Json (Join-Path $Plugin "hooks\hooks.json")).hooks
        $events.Keys | Sort-Object | Should -Be @("PostToolUse", "PostToolUseFailure", "PreToolUse")
        $handlers = @($events.Values | ForEach-Object { $_ } | ForEach-Object { $_.hooks })
        $handlers.Count | Should -Be 5
        foreach ($handler in $handlers) {
            # With args Claude Code starts the program itself, without a shell.
            # On Windows that finds the .exe, elsewhere the script beside it.
            $handler.command | Should -Be '${CLAUDE_PLUGIN_ROOT}/programs/eqapo-xt'
            $handler.args | Should -Be @("hook")
        }
    }

    It "keeps the script that other systems start runnable" {
        $entry = git -C $Repo ls-files --stage -- "ConfigCheck/claude-plugin/programs/eqapo-xt"
        $entry | Should -Match "^100755 "
        $script = [System.IO.File]::ReadAllText((Join-Path $Plugin "programs\eqapo-xt"))
        $script | Should -Not -Match "`r"
        $script | Should -BeLike "#!/bin/sh`n*"
    }

    It "ships the program built from the current source" {
        $build = Join-Path $PSScriptRoot "..\Build-PluginLauncher.ps1"
        $recorded = Get-Content (Join-Path $Repo "ConfigCheck\PluginLauncher\built-from.txt") -Raw | ConvertFrom-StringData
        & $build -WorkspaceRoot $Repo -HashOnly | Should -Be $recorded.Source
        (Get-FileHash $Program -Algorithm SHA256).Hash | Should -Be $recorded.Program
        $recorded.Compiler | Should -Match '^\d+\.\d+\.\d+\.\d+$'
        if ($IsWindows) {
            $version = & pwsh -NoProfile -File $build -CompilerVersionOnly | Select-Object -Last 1
            $LASTEXITCODE | Should -Be 0
            $version | Should -Match '^\d+\.\d+\.\d+\.\d+$'
            if ($version -eq $recorded.Compiler) {
                & pwsh -NoProfile -File $build -WorkspaceRoot $Repo -OutputRoot $TestDrive
                $LASTEXITCODE | Should -Be 0
                $rebuilt = Join-Path $TestDrive "ConfigCheck\claude-plugin\programs\eqapo-xt.exe"
                (Get-FileHash $rebuilt -Algorithm SHA256).Hash | Should -Be $recorded.Program
            }
        }
    }

    It "does nothing on a computer without the equalizer" -Skip:(-not $IsWindows -or (Test-Path "HKLM:\SOFTWARE\EqualizerAPO")) {
        $hook = Invoke-Launcher @("hook")
        $hook.ExitCode | Should -Be 0
        $hook.Output | Should -BeNullOrEmpty
        $hook.Problem | Should -BeNullOrEmpty
        $check = Invoke-Launcher @("check")
        $check.ExitCode | Should -Be 3
        $check.Problem | Should -Match "not installed"
    }
}
