Describe "TestExecution" {
    BeforeAll {
        Import-Module (Join-Path $PSScriptRoot "..\TestExecution.psm1") -Force
        $script:pwsh = (Get-Process -Id $PID).Path
    }

    It "kills a hung child and names its last output line" {
        # The deadline has to outlast the child's own start-up: a pwsh that
        # takes more than a second to print its first line on a busy runner
        # would be killed before it said anything (seen locally under a
        # parallel build, audit #467 TD-29).
        {
            Invoke-TestExecutable -Name "HangingSuite" -FilePath $script:pwsh -Arguments @(
                "-NoProfile", "-Command",
                "[Console]::Out.WriteLine('SyntheticSuite::hangs'); [Console]::Out.Flush(); Start-Sleep -Seconds 30"
            ) -TimeoutSeconds 6
        } | Should -Throw "*SyntheticSuite::hangs*"
    }

    It "fails when a child exits non-zero" {
        {
            Invoke-TestExecutable -Name "FailingSuite" -FilePath $script:pwsh -Arguments @(
                "-NoProfile", "-Command", "exit 7"
            ) -TimeoutSeconds 10
        } | Should -Throw "*FailingSuite exited with code 7*"
    }

    It "runs every suite and reports all the failures once, at the end" {
        # TECH_DEBT_AUDIT TD-86: the build script threw at the first failing
        # suite, so a failure in EditorLogicTests kept the other three from
        # running and a run showed one failure where there might be several.
        $marker = Join-Path $TestDrive "second-suite-ran.txt"
        $suites = @(
            @{ Name = "FirstSuite"; FilePath = $script:pwsh; Arguments = @("-NoProfile", "-Command", "exit 3") },
            @{ Name = "SecondSuite"; FilePath = $script:pwsh; Arguments = @(
                "-NoProfile", "-Command", "Set-Content -LiteralPath '$marker' -Value ran") },
            @{ Name = "ThirdSuite"; FilePath = $script:pwsh; Arguments = @("-NoProfile", "-Command", "exit 5") }
        )
        $message = $null
        try { Invoke-TestSuites -Suites $suites -TimeoutSeconds 30 } catch { $message = $_.Exception.Message }

        $marker | Should -Exist
        $message | Should -BeLike "2 of 3 test suites failed*"
        $message | Should -BeLike "*FirstSuite exited with code 3*"
        $message | Should -BeLike "*ThirdSuite exited with code 5*"
        $message | Should -Not -BeLike "*SecondSuite*"
    }

    It "counts a missing executable as that suite's failure and goes on" {
        $marker = Join-Path $TestDrive "suite-after-missing-ran.txt"
        $missing = Join-Path $TestDrive "NoSuchSuite.exe"
        $suites = @(
            @{ Name = "MissingSuite"; FilePath = $missing },
            @{ Name = "PresentSuite"; FilePath = $script:pwsh; Arguments = @(
                "-NoProfile", "-Command", "Set-Content -LiteralPath '$marker' -Value ran") }
        )
        { Invoke-TestSuites -Suites $suites -TimeoutSeconds 30 } |
            Should -Throw "1 of 2 test suites failed*Test executable not found*NoSuchSuite.exe*"
        $marker | Should -Exist
    }

    It "returns without an error when every suite passes" {
        $suites = @(
            @{ Name = "QuietSuite"; FilePath = $script:pwsh; Arguments = @("-NoProfile", "-Command", "exit 0") }
        )
        { Invoke-TestSuites -Suites $suites -TimeoutSeconds 30 } | Should -Not -Throw
    }
}
