<#
.SYNOPSIS
    Checks the built EQ APO XT Benchmark offscreen: it renders its review
    pictures, and it measures a known configuration and reports what that
    configuration does.

.DESCRIPTION
    Two runs of build-BenchmarkApp-<Platform>\release\BenchmarkApp.exe on the
    offscreen platform plugin.

    shots    --shots renders every canned scene in five skins and two
             finishes, once in English (shots) and once in Korean (shots-ko).
             The pictures are the review material of a design change and the
             pictures of the wiki's Benchmark pages (publish-wiki.yml); the
             count is checked so a scene cannot drop out unseen.

    measure  --probe measures "Preamp: -6 dB" for real on a stand-in device
             (the runner has no audio device), then saves the record and the
             impulse response. The record's peak output must be the sweep 6 dB
             down, and the impulse response must hold that gain. A build
             whose link dropped the filter factories measures every
             configuration as an empty one: the peak would be 0 dB.

    How long a buffer took is not judged. A shared runner is no audio
    machine, and the verdict of the run is whatever it was.

    The plan phase is pure: -PlanOnly answers which runs, arguments and
    expectations the gate has, for Pester.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $WorkspaceRoot,
    [string] $Platform = "x64",
    # Where deps\ and Qt\ live; a git worktree has none of its own.
    [string] $DepsRoot,
    [string] $OutputDirectory,
    [switch] $PlanOnly
)

$ErrorActionPreference = "Stop"
if (-not $DepsRoot) { $DepsRoot = $WorkspaceRoot }
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $WorkspaceRoot "benchmark-app-gate" }

$buildDir = Join-Path $WorkspaceRoot "build-BenchmarkApp-$Platform\release"
$exe = Join-Path $buildDir "BenchmarkApp.exe"
$shotsDir = Join-Path $OutputDirectory "shots"
$koreanShotsDir = Join-Path $OutputDirectory "shots-ko"
$measureDir = Join-Path $OutputDirectory "measure"
$configPath = Join-Path $measureDir "minus-six.txt"
$skins = 5
$finishes = 2
# BenchFixtures::names() plus the unfolded conditions, per skin and finish,
# and the scenes once more in the Legacy editor look.
$scenes = 19
$plan = [pscustomobject]@{
    Executable        = $exe
    ShotArguments     = @("--shots", $shotsDir, "--lang", "en")
    KoreanShotArguments = @("--shots", $koreanShotsDir, "--lang", "ko")
    ExpectedShots     = $skins * $finishes * ($scenes + 1) + $scenes
    MeasureArguments  = @("--probe", $measureDir, "--config", $configPath, "--stand-in-device", "--seconds", "10")
    Configuration     = "Preamp: -6 dB"
    ExpectedPeakDb    = -6.02
    PeakToleranceDb   = 0.2
    ExpectedBuffers   = 1000
    TimeoutSeconds    = @{ Shots = 300; Measure = 180 }
}
if ($PlanOnly) { return $plan }

if (-not (Test-Path -LiteralPath $exe)) { throw "BenchmarkApp.exe was not built: $exe" }
foreach ($directory in @($shotsDir, $koreanShotsDir, $measureDir)) {
    if (Test-Path -LiteralPath $directory) { Remove-Item -LiteralPath $directory -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $directory | Out-Null
}

# The headless preamble of Invoke-EditorOffscreenTest.ps1: windeployqt
# deploys only qwindows beside the executable, so the offscreen plugin comes
# from the full Qt install.
if (-not $env:FFTW_LIB -and (Test-Path (Join-Path $DepsRoot "deps"))) {
    & (Join-Path $PSScriptRoot "Initialize-DepsEnvironment.ps1") -DepsPath (Join-Path $DepsRoot "deps") | Out-Null
}
if (-not $env:QT_ROOT) {
    Import-Module (Join-Path $PSScriptRoot "Provisioning.psm1") -Force
    $manifest = Import-PowerShellDataFile -Path (Join-Path $PSScriptRoot "..\simd-variants.psd1")
    $variant = Resolve-BuildVariant -Manifest $manifest -Platform $Platform -Simd ""
    $env:QT_ROOT = Join-Path $DepsRoot "Qt\$($manifest.Shared.QtVersion)\$($variant.QtArchDir)"
}
$env:PATH = "$env:FFTW_LIB;$env:LIBSNDFILE_LIB;$env:QT_ROOT\bin;$env:PATH"
$env:QT_QPA_PLATFORM_PLUGIN_PATH = "$env:QT_ROOT\plugins\platforms"
$env:QT_QPA_PLATFORM = "offscreen"
$env:QT_FORCE_STDERR_LOGGING = "1"

function Invoke-BenchmarkApp([string] $name, [string[]] $arguments, [int] $timeoutSeconds) {
    $log = Join-Path $OutputDirectory "$name.log"
    $quoted = $arguments | ForEach-Object { if ($_ -match '\s') { "`"$_`"" } else { $_ } }
    $process = Start-Process -FilePath $exe -ArgumentList $quoted -WorkingDirectory $buildDir -PassThru -NoNewWindow `
        -RedirectStandardError $log
    if (-not $process.WaitForExit($timeoutSeconds * 1000)) {
        $process.Kill()
        throw "BenchmarkApp $name did not end within $timeoutSeconds seconds"
    }
    if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log | Write-Host }
    return $process.ExitCode
}

$failures = @()

$shotCount = 0
foreach ($run in @(
        @{ Name = "shots"; Arguments = $plan.ShotArguments; Directory = $shotsDir },
        @{ Name = "shots-ko"; Arguments = $plan.KoreanShotArguments; Directory = $koreanShotsDir })) {
    $exitCode = Invoke-BenchmarkApp $run.Name $run.Arguments $plan.TimeoutSeconds.Shots
    if ($exitCode -ne 0) { $failures += "$($run.Name): BenchmarkApp exited with $exitCode" }
    $count = @(Get-ChildItem -LiteralPath $run.Directory -Filter *.png -ErrorAction SilentlyContinue).Count
    if ($count -ne $plan.ExpectedShots) {
        $failures += "$($run.Name): $count pictures, expected $($plan.ExpectedShots)"
    }
    $shotCount += $count
}

Set-Content -LiteralPath $configPath -Value $plan.Configuration -Encoding utf8NoBOM
$exitCode = Invoke-BenchmarkApp "measure" $plan.MeasureArguments $plan.TimeoutSeconds.Measure
if ($exitCode -ne 0) { $failures += "measure: BenchmarkApp exited with $exitCode" }

$recordPath = Join-Path $measureDir "probe_record.json"
if (-not (Test-Path -LiteralPath $recordPath)) {
    $failures += "measure: no record was saved"
} else {
    $record = Get-Content -LiteralPath $recordPath -Raw | ConvertFrom-Json
    if ($record.buffers.count -ne $plan.ExpectedBuffers) {
        $failures += "measure: $($record.buffers.count) buffers measured, expected $($plan.ExpectedBuffers)"
    }
    $peak = $record.output.peakDb
    if ($null -eq $peak -or [math]::Abs($peak - $plan.ExpectedPeakDb) -gt $plan.PeakToleranceDb) {
        $failures += "measure: the peak output is $peak dB, expected $($plan.ExpectedPeakDb) dB: the configuration was not applied"
    }
    Write-Host ("Measured {0} buffers: mean {1:N3} ms, slowest {2:N3} ms, peak {3:N2} dB" -f `
        $record.buffers.count, $record.buffers.meanMs, $record.buffers.slowestMs, $peak)
}

$responsePath = Join-Path $measureDir "probe-response.wav"
$linesPath = Join-Path $measureDir "probe-response.txt"
if (-not (Test-Path -LiteralPath $responsePath) -or -not (Test-Path -LiteralPath $linesPath)) {
    $failures += "measure: the impulse response and its configuration were not saved"
} else {
    $lines = (Get-Content -LiteralPath $linesPath -Raw).Trim()
    if (($lines -replace "\r?\n", "|") -ne "Channel: L R|Convolution: probe-response.wav") {
        $failures += "measure: the saved configuration reads '$lines'"
    }
    # 32-bit float WAV: the first sample after the data chunk's header is the
    # left channel's answer to the impulse, the preamp's gain.
    $bytes = [System.IO.File]::ReadAllBytes($responsePath)
    $dataAt = -1
    for ($i = 12; $i -lt $bytes.Length - 8; $i++) {
        if ($bytes[$i] -eq 0x64 -and $bytes[$i + 1] -eq 0x61 -and $bytes[$i + 2] -eq 0x74 -and $bytes[$i + 3] -eq 0x61) {
            $dataAt = $i + 8
            break
        }
    }
    if ($dataAt -lt 0 -or $dataAt + 4 -gt $bytes.Length) {
        $failures += "measure: the impulse response has no samples"
    } else {
        $first = [System.BitConverter]::ToSingle($bytes, $dataAt)
        $expected = [math]::Pow(10, -6 / 20)
        if ([math]::Abs($first - $expected) -gt 0.001) {
            $failures += "measure: the impulse response starts with $first, expected $expected"
        }
    }
}

if ($failures.Count -gt 0) {
    foreach ($failure in $failures) { Write-Host "::error::BenchmarkApp gate: $failure" }
    throw "BenchmarkApp gate failed: $($failures.Count) check(s)"
}
Write-Host "BenchmarkApp gate passed: $shotCount pictures, one measured run."
