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

    Context "skipped test cases (audit #669 TD-127)" {
        BeforeAll {
            $script:SkippingSuite = @{ Name = "SkippingSuite"; FilePath = $script:pwsh; Arguments = @(
                "-NoProfile", "-Command",
                "[Console]::Out.WriteLine('InnerSuite skipped: the machine lacks a thing'); [Console]::Out.WriteLine('InnerSuite passed (3 checks, 1 skipped)')") }
            $script:OldSummary = $env:GITHUB_STEP_SUMMARY
        }
        AfterEach {
            $env:GITHUB_STEP_SUMMARY = $script:OldSummary
        }

        It "lists a skipped case in the job summary and passes when no expectation is given" {
            $env:GITHUB_STEP_SUMMARY = Join-Path $TestDrive "summary-listed.md"
            { Invoke-TestSuites -Suites @($script:SkippingSuite) -TimeoutSeconds 30 } | Should -Not -Throw
            Get-Content -LiteralPath $env:GITHUB_STEP_SUMMARY -Raw | Should -Match 'InnerSuite: the machine lacks a thing'
        }

        It "counts every case when several skip for the same reason" {
            $env:GITHUB_STEP_SUMMARY = Join-Path $TestDrive "summary-repeated.md"
            $repeating = @{ Name = "RepeatingSuite"; FilePath = $script:pwsh; Arguments = @(
                "-NoProfile", "-Command",
                "1..3 | ForEach-Object { [Console]::Out.WriteLine('InnerSuite skipped: the machine lacks a thing') }; [Console]::Out.WriteLine('InnerSuite passed (3 checks, 3 skipped)')") }
            { Invoke-TestSuites -Suites @($repeating) -TimeoutSeconds 30 } | Should -Not -Throw
            $text = Get-Content -LiteralPath $env:GITHUB_STEP_SUMMARY -Raw
            $text | Should -Match 'Skipped test cases \(3\)'
            $text | Should -Match 'InnerSuite: the machine lacks a thing \(3 cases\)'
        }

        It "fails when a case skips that the expectation does not name" {
            $env:GITHUB_STEP_SUMMARY = Join-Path $TestDrive "summary-unexpected.md"
            $expectation = Join-Path $TestDrive "none-expected.psd1"
            Set-Content -LiteralPath $expectation -Value "@{ Expected = @(); AllowedPatterns = @() }"
            { Invoke-TestSuites -Suites @($script:SkippingSuite) -TimeoutSeconds 30 -ExpectedSkipsPath $expectation } |
                Should -Throw "*a test skipped itself*InnerSuite: the machine lacks a thing*"
            Get-Content -LiteralPath $env:GITHUB_STEP_SUMMARY -Raw | Should -Match 'not expected:\*\* InnerSuite'
        }

        It "passes when the expectation names the case or a pattern allows it" -ForEach @(
            @{ Content = "@{ Expected = @('InnerSuite: the machine lacks a thing'); AllowedPatterns = @() }" }
            @{ Content = "@{ Expected = @(); AllowedPatterns = @('lacks a thing') }" }
        ) {
            $env:GITHUB_STEP_SUMMARY = $null
            $expectation = Join-Path $TestDrive "expected.psd1"
            Set-Content -LiteralPath $expectation -Value $Content
            { Invoke-TestSuites -Suites @($script:SkippingSuite) -TimeoutSeconds 30 -ExpectedSkipsPath $expectation } | Should -Not -Throw
        }

        It "reports an expected skip that did not happen without failing" {
            $env:GITHUB_STEP_SUMMARY = Join-Path $TestDrive "summary-absent.md"
            $expectation = Join-Path $TestDrive "more-expected.psd1"
            Set-Content -LiteralPath $expectation -Value "@{ Expected = @('InnerSuite: the machine lacks a thing', 'OtherSuite: runs now'); AllowedPatterns = @() }"
            { Invoke-TestSuites -Suites @($script:SkippingSuite) -TimeoutSeconds 30 -ExpectedSkipsPath $expectation } | Should -Not -Throw
            Get-Content -LiteralPath $env:GITHUB_STEP_SUMMARY -Raw | Should -Match '(?s)Expected to skip, but no skip was recorded.*OtherSuite: runs now'
        }

        It "names only cases the real suites can print in the repository's expectation" {
            $expectation = Import-PowerShellDataFile -LiteralPath (Join-Path $PSScriptRoot "..\..\expected-test-skips.psd1")
            $sources = (Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot "..\..\..\Tests") -Recurse -File -Filter "*.cpp" |
                ForEach-Object { Get-Content -LiteralPath $_.FullName -Raw }) -join "`n"
            foreach ($case in $expectation.Expected) {
                $reason = $case.Substring($case.IndexOf(': ') + 2)
                $sources.Contains($reason) | Should -BeTrue -Because "no test source prints '$reason'"
            }
        }
    }
}
