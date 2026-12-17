Set-StrictMode -Version Latest

function Invoke-TestExecutable {
    <#
    .SYNOPSIS
        Runs one test executable with a deadline while streaming its output.

    .DESCRIPTION
        Start-Process redirects output to files, so this function polls those
        files and writes each new line to the CI log while the child is alive.
        The last stdout line is retained for the timeout diagnostic; the test
        harness flushes its case announcement before entering each case.
    #>
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)] [string] $Name,
        [Parameter(Mandatory)] [string] $FilePath,
        [string[]] $Arguments = @(),
        [Parameter(Mandatory)] [ValidateRange(0.1, 86400.0)] [double] $TimeoutSeconds,
        [string] $WorkingDirectory,
        # Receives "<suite>: <reason>" for every "<suite> skipped: <reason>"
        # line the test harness prints (audit #669 TD-127).
        [System.Collections.Generic.List[string]] $SkippedCases
    )

    $stdoutPath = [System.IO.Path]::GetTempFileName()
    $stderrPath = [System.IO.Path]::GetTempFileName()
    $stdoutCount = 0
    $stderrCount = 0
    $lastStdoutLine = $null
    $lastStderrLine = $null

    function Write-NewLines {
        param(
            [Parameter(Mandatory)] [string] $Path,
            [Parameter(Mandatory)] [ref] $LineCount,
            [Parameter(Mandatory)] [ref] $LastLine
        )

        $lines = @(Get-Content -LiteralPath $Path -ErrorAction SilentlyContinue)
        for ($i = $LineCount.Value; $i -lt $lines.Count; $i++) {
            $line = "$($lines[$i])"
            Write-Host $line
            if (-not [string]::IsNullOrWhiteSpace($line)) { $LastLine.Value = $line }
            if ($null -ne $SkippedCases -and $Path -eq $stdoutPath -and $line -match '^(\S+) skipped: (.+)$') {
                $SkippedCases.Add("$($Matches[1]): $($Matches[2].Trim())")
            }
        }
        $LineCount.Value = $lines.Count
    }

    $quotedArguments = @($Arguments | ForEach-Object {
        if ($_ -match '[\s"]') { '"' + ($_ -replace '"', '\"') + '"' } else { $_ }
    })
    $startArguments = @{
        FilePath = $FilePath
        ArgumentList = $quotedArguments
        PassThru = $true
        NoNewWindow = $true
        RedirectStandardOutput = $stdoutPath
        RedirectStandardError = $stderrPath
    }
    if ($WorkingDirectory) { $startArguments.WorkingDirectory = $WorkingDirectory }

    try {
        $process = Start-Process @startArguments
        $stopwatch = [System.Diagnostics.Stopwatch]::StartNew()
        while (-not $process.HasExited -and $stopwatch.Elapsed.TotalSeconds -lt $TimeoutSeconds) {
            Write-NewLines -Path $stdoutPath -LineCount ([ref] $stdoutCount) -LastLine ([ref] $lastStdoutLine)
            Write-NewLines -Path $stderrPath -LineCount ([ref] $stderrCount) -LastLine ([ref] $lastStderrLine)
            Start-Sleep -Milliseconds 100
        }

        $timedOut = -not $process.HasExited
        if ($timedOut) {
            try { $process.Kill($true) } catch { Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue }
        }
        $process.WaitForExit()
        Write-NewLines -Path $stdoutPath -LineCount ([ref] $stdoutCount) -LastLine ([ref] $lastStdoutLine)
        Write-NewLines -Path $stderrPath -LineCount ([ref] $stderrCount) -LastLine ([ref] $lastStderrLine)

        if ($timedOut) {
            $lastLine = if ($lastStdoutLine) { $lastStdoutLine } elseif ($lastStderrLine) { $lastStderrLine } else { "<no output>" }
            throw "$Name exceeded its $TimeoutSeconds-second deadline. Last output: $lastLine"
        }
        if ($process.ExitCode -ne 0) { throw "$Name exited with code $($process.ExitCode)" }
    } finally {
        Remove-Item -LiteralPath $stdoutPath, $stderrPath -Force -ErrorAction SilentlyContinue
    }
}

function Invoke-TestSuites {
    <#
    .SYNOPSIS
        Runs every suite, each under the same deadline, and fails once at
        the end with all the failures.

    .DESCRIPTION
        A caller that threw at the first failing suite hid the suites after
        it: one failure in the first suite and nothing was known about the
        other three (TECH_DEBT_AUDIT TD-86). A suite is a hashtable with
        Name and FilePath and, optionally, Arguments. An executable that is
        not there is that suite's failure and does not stop the others.

        A test that skips itself still passes, so a test that starts to
        skip on every run would go unnoticed (audit #669 TD-127). The skipped
        cases are listed after the suites and in the job summary. With
        -ExpectedSkipsPath, a skip that the file does not name fails the
        run; one it names that did not happen is only reported, because a
        test that runs again is no defect.
    #>
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)] [hashtable[]] $Suites,
        [Parameter(Mandatory)] [ValidateRange(0.1, 86400.0)] [double] $TimeoutSeconds,
        # A .psd1 with Expected (exact "<suite>: <reason>" strings) and
        # AllowedPatterns (regular expressions over the same string).
        [string] $ExpectedSkipsPath
    )

    $failures = @()
    $skipped = [System.Collections.Generic.List[string]]::new()
    foreach ($suite in $Suites) {
        try {
            if (-not (Test-Path -LiteralPath $suite.FilePath)) {
                throw "$($suite.Name): Test executable not found: $($suite.FilePath)"
            }
            $arguments = if ($suite.ContainsKey("Arguments")) { @($suite.Arguments) } else { @() }
            Invoke-TestExecutable -Name $suite.Name -FilePath $suite.FilePath -Arguments $arguments `
                -TimeoutSeconds $TimeoutSeconds -SkippedCases $skipped
        } catch {
            $failures += $_.Exception.Message
            Write-Host "FAILED: $($_.Exception.Message)"
        }
    }
    $skippedCases = @($skipped | Sort-Object -Unique)
    $unexpected = @()
    $absent = @()
    if ($ExpectedSkipsPath) {
        $expectation = Import-PowerShellDataFile -LiteralPath $ExpectedSkipsPath
        $expected = @($expectation.Expected)
        $patterns = @($expectation.AllowedPatterns)
        $unexpected = @($skippedCases | Where-Object {
            $case = $_
            $expected -cnotcontains $case -and -not ($patterns | Where-Object { $case -match $_ })
        })
        $absent = @($expected | Where-Object { $skippedCases -cnotcontains $_ })
    }
    $summary = @()
    if ($skippedCases.Count -gt 0) {
        # Several cases of one suite can skip for the same reason and print the
        # same line. The heading counts the cases, as the suites' own totals
        # do; a reason is listed once with how many cases gave it.
        $times = @{}
        foreach ($case in $skipped) { $times[$case] = 1 + [int]$times[$case] }
        $summary += "### Skipped test cases ($($skipped.Count))"
        $summary += ""
        $summary += $skippedCases | ForEach-Object {
            $line = if ($unexpected -ccontains $_) { "- **not expected:** $_" } else { "- $_" }
            if ($times[$_] -gt 1) { "$line ($($times[$_]) cases)" } else { $line }
        }
    }
    if ($absent.Count -gt 0) {
        # Not "ran": a suite that was missing or ended early records no skip either.
        $summary += ""
        $summary += "### Expected to skip, but no skip was recorded ($($absent.Count))"
        $summary += ""
        $summary += $absent | ForEach-Object { "- $_" }
    }
    if ($summary.Count -gt 0) {
        $summary | ForEach-Object { Write-Host $_ }
        if ($env:GITHUB_STEP_SUMMARY) { Add-Content -LiteralPath $env:GITHUB_STEP_SUMMARY -Value (@($summary) + "") }
    }
    foreach ($case in $unexpected) {
        $failures += "a test skipped itself that $ExpectedSkipsPath does not name ($case)"
    }
    if ($failures.Count -gt 0) {
        throw "$($failures.Count) of $($Suites.Count) test suites failed: $($failures -join '; ')"
    }
}

Export-ModuleMember -Function Invoke-TestExecutable, Invoke-TestSuites
