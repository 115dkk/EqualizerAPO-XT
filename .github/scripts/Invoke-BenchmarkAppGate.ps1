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

    mcp      --mcp serves the same measurement to AI agents over stdin and
             stdout (Model Context Protocol). A client's exchange is played
             over real pipes: discovery, the tool list and one measurement
             of the same configuration in the current protocol revision
             (its peak must again be 6 dB down, in the text and in the
             structured result), then the handshake of the previous
             revision. Every line the server writes must be a JSON-RPC
             message answering the request waited for, nothing may follow
             the last answer, and the server must end by itself when its
             input closes, all within one deadline.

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
    McpArguments      = @("--mcp")
    McpTools          = @("list_devices", "measure", "save_impulse_response")
    McpSeconds        = 2
    McpExpectedBuffers = 200
    TimeoutSeconds    = @{ Shots = 300; Measure = 180; Mcp = 60 }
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

# A reader that allows writes but not deletion prevents the final rename.
# A failed record save must be reported and leave the old document intact.
$lockedDir = Join-Path $measureDir "locked"
New-Item -ItemType Directory -Path $lockedDir | Out-Null
$lockedRecord = Join-Path $lockedDir "probe_record.json"
Set-Content -LiteralPath $lockedRecord -Value '{"old":true}' -NoNewline -Encoding utf8NoBOM
$reader = [System.IO.File]::Open($lockedRecord, 'Open', 'Read', 'ReadWrite')
try {
    $lockedArguments = $plan.MeasureArguments.Clone()
    $lockedArguments[1] = $lockedDir
    $exitCode = Invoke-BenchmarkApp "locked-record" $lockedArguments $plan.TimeoutSeconds.Measure
} finally {
    $reader.Dispose()
}
if ($exitCode -ne 0 -or -not (Select-String -LiteralPath (Join-Path $OutputDirectory "locked-record.log") `
        -SimpleMatch "BenchmarkApp probe: record not saved" -Quiet)) {
    $failures += "measure: the probe did not report the failed record commit"
}
if ((Get-Content -LiteralPath $lockedRecord -Raw) -cne '{"old":true}') {
    $failures += "measure: the failed record commit changed the old document"
}

# What registers the server with a client: --mcp-config must print a block a
# client can read, naming this very executable, and --mcp-command the Claude
# Code command for it.
$registration = (& $exe --mcp-config | Out-String)
try {
    $entry = ($registration | ConvertFrom-Json).mcpServers."eqapo-benchmark"
    if ($entry.command -ne $exe -or ($entry.args -join " ") -cne "--mcp") {
        $failures += "mcp: --mcp-config registers '$($entry.command) $($entry.args -join " ")'"
    }
} catch {
    $failures += "mcp: --mcp-config did not print JSON: $registration"
}
$registrationCommand = (& $exe --mcp-command | Out-String).Trim()
if ($registrationCommand -cne "claude mcp add eqapo-benchmark -- `"$exe`" --mcp") {
    $failures += "mcp: --mcp-command printed '$registrationCommand'"
}

# The MCP exchange. Requests go down the server's stdin one JSON line each.
# One deadline covers every write, every read, the drain after the input
# closes and the exit. Every line the server writes must be a JSON-RPC
# message; an answer must carry the id of the request waited for, as a
# number; nothing may follow the last answer.
$mcpLog = Join-Path $OutputDirectory "mcp.log"
$startInfo = [System.Diagnostics.ProcessStartInfo]::new($exe)
$startInfo.ArgumentList.Add("--mcp")
$startInfo.WorkingDirectory = $buildDir
$startInfo.UseShellExecute = $false
$startInfo.RedirectStandardInput = $true
$startInfo.RedirectStandardOutput = $true
$startInfo.RedirectStandardError = $true
$startInfo.StandardOutputEncoding = [System.Text.UTF8Encoding]::new($false)
$server = [System.Diagnostics.Process]::Start($startInfo)
$serverErrors = $server.StandardError.ReadToEndAsync()
$transcript = [System.Collections.Generic.List[string]]::new()
$deadline = [DateTime]::UtcNow.AddSeconds($plan.TimeoutSeconds.Mcp)
$utf8 = [System.Text.UTF8Encoding]::new($false)

function Get-McpTimeLeft([string] $what) {
    $left = [int] ($deadline - [DateTime]::UtcNow).TotalMilliseconds
    if ($left -le 0) { throw "out of time before $what" }
    return $left
}

function Send-Mcp([hashtable] $message) {
    $line = $message | ConvertTo-Json -Depth 12 -Compress
    $transcript.Add("> $line")
    $bytes = $utf8.GetBytes($line + "`n")
    $stream = $server.StandardInput.BaseStream
    $written = $stream.WriteAsync($bytes, 0, $bytes.Length)
    if (-not $written.Wait((Get-McpTimeLeft "a request could be written"))) { throw "the server stopped reading its input" }
    if (-not $stream.FlushAsync().Wait((Get-McpTimeLeft "a request could be flushed"))) { throw "the server stopped reading its input" }
}

# The next line of the server's output as a message; $null at the end of
# the output.
function Read-McpMessage([string] $what) {
    $pending = $server.StandardOutput.ReadLineAsync()
    if (-not $pending.Wait((Get-McpTimeLeft $what))) { throw "no line from the server in time ($what)" }
    $line = $pending.Result
    if ($null -eq $line) { return $null }
    $transcript.Add("< $line")
    try { $message = $line | ConvertFrom-Json -AsHashtable -Depth 32 } catch { throw "the server wrote a line that is not JSON: $line" }
    if ($message -isnot [System.Collections.IDictionary] -or $message["jsonrpc"] -cne "2.0") {
        throw "the server wrote a line that is not a JSON-RPC message: $line"
    }
    return $message
}

# The answer to request $id. Notifications may come first; an answer to
# anything else is a fault.
function Receive-Mcp([int] $id) {
    while ($true) {
        $message = Read-McpMessage "the answer to request $id"
        if ($null -eq $message) { throw "the server closed its output before answering request $id" }
        if ($message.ContainsKey("method")) { continue }
        $answered = $message["id"]
        if (($answered -isnot [int] -and $answered -isnot [long]) -or $answered -ne $id) {
            throw "expected the answer to request $id, got one to '$answered'"
        }
        if ($message.ContainsKey("error")) { throw "request $id failed: $($message["error"]["message"])" }
        return $message["result"]
    }
}

try {
    $modern = @{
        "io.modelcontextprotocol/protocolVersion"    = "2026-07-28"
        "io.modelcontextprotocol/clientCapabilities" = @{}
    }
    # The current protocol revision: no handshake, every request names its version.
    Send-Mcp @{ jsonrpc = "2.0"; id = 1; method = "server/discover"; params = @{ _meta = $modern } }
    if ((Receive-Mcp 1)["supportedVersions"] -notcontains "2026-07-28") {
        $failures += "mcp: server/discover does not offer protocol 2026-07-28"
    }
    Send-Mcp @{ jsonrpc = "2.0"; id = 2; method = "tools/list"; params = @{ _meta = $modern } }
    $tools = (Receive-Mcp 2)["tools"]
    $names = @($tools | ForEach-Object { $_["name"] })
    foreach ($tool in $tools) {
        $name = $tool["name"]
        $listing = $name -ceq "list_devices"
        $hints = $tool["annotations"]
        $expectedHints = @{ readOnlyHint = $listing; destructiveHint = ($name -ceq "measure");
            idempotentHint = $listing; openWorldHint = (-not $listing) }
        foreach ($key in $expectedHints.Keys) {
            if ($null -eq $hints -or $hints[$key] -isnot [bool] -or $hints[$key] -ne $expectedHints[$key]) {
                $failures += "mcp: $name must declare $key=$($expectedHints[$key])"
            }
        }
        if (-not $listing -and ($tool["description"] -notmatch 'VSTPlugin.*load.*plug-in' -or
                $tool["description"] -notmatch 'Include.*read.*file')) {
            $failures += "mcp: $name does not describe loading plug-ins and reading included files"
        }
    }
    if (($names -join ",") -cne ($plan.McpTools -join ",")) {
        $failures += "mcp: the tools are '$($names -join ",")', expected '$($plan.McpTools -join ",")'"
    }
    Send-Mcp @{ jsonrpc = "2.0"; id = 3; method = "tools/call"; params = @{ _meta = $modern; name = "measure"; arguments = @{
                config = $configPath; seconds = $plan.McpSeconds
                format = @{ sampleRate = 48000; channels = 2; bufferFrames = 480 } } } }
    $measured = Receive-Mcp 3
    if ($measured["isError"]) {
        $failures += "mcp: measure failed: $($measured["content"][0]["text"])"
    } else {
        # The text is the record itself, the document Save record writes;
        # the structured copy must say the same.
        $mcpRecord = $measured["content"][0]["text"] | ConvertFrom-Json
        $structured = $measured["structuredContent"]
        $measureTool = $tools | Where-Object { $_["name"] -ceq "measure" }
        $schema = ConvertTo-Json -InputObject $measureTool["outputSchema"] -Depth 32 -Compress
        $document = ConvertTo-Json -InputObject $structured -Depth 32 -Compress
        if (-not (Test-Json -Json $document -Schema $schema -ErrorAction SilentlyContinue -ErrorVariable schemaErrors)) {
            $failures += "mcp: measure structuredContent violates its outputSchema: $schemaErrors"
        }
        $mcpPeak = $mcpRecord.output.peakDb
        if ($mcpRecord.buffers.count -ne $plan.McpExpectedBuffers) {
            $failures += "mcp: $($mcpRecord.buffers.count) buffers measured, expected $($plan.McpExpectedBuffers)"
        }
        if ($null -eq $mcpPeak -or [math]::Abs($mcpPeak - $plan.ExpectedPeakDb) -gt $plan.PeakToleranceDb) {
            $failures += "mcp: the peak output is $mcpPeak dB, expected $($plan.ExpectedPeakDb) dB"
        }
        if ($null -eq $structured -or $structured["buffers"]["count"] -ne $mcpRecord.buffers.count `
                -or $structured["output"]["peakDb"] -ne $mcpPeak -or $structured["measuredAt"] -cne $mcpRecord.measuredAt) {
            $failures += "mcp: the structured result does not match the record in the text"
        }
        Write-Host ("MCP measured {0} buffers, peak {1:N2} dB" -f $mcpRecord.buffers.count, $mcpPeak)
    }

    # Different gains make a replacement observable even within one WAV timestamp tick.
    $requested = Join-Path $measureDir "answer.wav"
    $secondConfig = Join-Path $measureDir "minus-three.txt"
    Set-Content -LiteralPath $secondConfig -Value "Preamp: -3 dB" -Encoding utf8NoBOM
    $occupied = Join-Path $measureDir "answer (2).txt"
    Set-Content -LiteralPath $occupied -Value "keep" -NoNewline -Encoding utf8NoBOM
    foreach ($save in @(
            @{ Id = 6; Config = $configPath; Wav = "answer.wav"; Lines = "answer.txt" },
            @{ Id = 7; Config = $secondConfig; Wav = "answer (2).wav"; Lines = "answer (2) (2).txt" })) {
        Send-Mcp @{ jsonrpc = "2.0"; id = $save.Id; method = "tools/call"; params = @{ _meta = $modern;
                name = "save_impulse_response"; arguments = @{ config = $save.Config; wavPath = $requested; maxSeconds = 1
                    format = @{ sampleRate = 48000; channels = 2; bufferFrames = 480 } } } }
        $reply = Receive-Mcp $save.Id
        if ($reply["isError"]) { throw "saving failed: $($reply['content'][0]['text'])" }
        $saved = $reply["structuredContent"]
        $wav = Join-Path $measureDir $save.Wav
        $lines = Join-Path $measureDir $save.Lines
        if ($saved["wavPath"] -ne $wav -or -not (Test-Path -LiteralPath $wav -PathType Leaf)) {
            $failures += "mcp: expected a new WAV at $wav, got $($saved['wavPath'])"
        }
        if ($saved["includePath"] -ne $lines -or $saved["includeFile"] -cne $save.Lines -or
                $saved["includeLine"] -cne "Include: $($save.Lines)" -or
                -not (Test-Path -LiteralPath $lines -PathType Leaf) -or
                -not (Get-Content -LiteralPath $lines -Raw).Contains($save.Wav)) {
            $failures += "mcp: expected a companion naming $($save.Wav) at $lines, got $($saved['includeFile'])"
        }
        if ($save.Id -eq 6) { $originalHash = (Get-FileHash -LiteralPath $requested).Hash }
    }
    if ((Get-FileHash -LiteralPath $requested).Hash -ne $originalHash -or (Get-Content -LiteralPath $occupied -Raw) -cne "keep") {
        $failures += "mcp: saving twice replaced an existing file"
    }

    # The handshake of the previous revision, for clients that still open with it.
    Send-Mcp @{ jsonrpc = "2.0"; id = 4; method = "initialize"; params = @{
            protocolVersion = "2025-11-25"; capabilities = @{}; clientInfo = @{ name = "benchmark-gate"; version = "1" } } }
    $initialized = Receive-Mcp 4
    if ($initialized["protocolVersion"] -cne "2025-11-25" -or $initialized["serverInfo"]["name"] -cne "eqapo-xt-benchmark") {
        $failures += "mcp: initialize answered $($initialized | ConvertTo-Json -Depth 6 -Compress)"
    }
    Send-Mcp @{ jsonrpc = "2.0"; method = "notifications/initialized" }
    Send-Mcp @{ jsonrpc = "2.0"; id = 5; method = "tools/list" }
    $legacyNames = @((Receive-Mcp 5)["tools"] | ForEach-Object { $_["name"] })
    if (($legacyNames -join ",") -cne ($plan.McpTools -join ",")) {
        $failures += "mcp: after initialize the tools are '$($legacyNames -join ",")'"
    }

    # Nothing may follow the last answer, and the server ends by itself.
    $server.StandardInput.Close()
    $extra = Read-McpMessage "the end of the server's output"
    if ($null -ne $extra) { $failures += "mcp: the server wrote after its last answer" }
    if (-not $server.WaitForExit((Get-McpTimeLeft "the server ended"))) {
        $failures += "mcp: the server did not end after its input closed"
    } elseif ($server.ExitCode -ne 0) {
        $failures += "mcp: the server exited with $($server.ExitCode)"
    }
} catch {
    $failures += "mcp: $($_.Exception.Message)"
} finally {
    if (-not $server.HasExited) {
        $server.Kill()
        $server.WaitForExit(5000) | Out-Null
    }
    Set-Content -LiteralPath $mcpLog -Value $transcript -Encoding utf8NoBOM
    if ($serverErrors.Wait(5000) -and $serverErrors.Result) { Write-Host $serverErrors.Result }
}

# Closing stdin during a blocked configuration load must end the server.
# Wait for the staged DLL to be mapped, not just the initial progress message:
# the latter can arrive before the worker even starts.
$fixture = Join-Path $WorkspaceRoot "Tests\TestVst2Plugin\$Platform\Release\TestVst2Plugin.dll"
$slowPlugin = Join-Path $measureDir "TestVst2Plugin.SlowLoad30000.dll"
$slowConfig = Join-Path $measureDir "slow-load.txt"
Copy-Item -LiteralPath $fixture -Destination $slowPlugin
Set-Content -LiteralPath $slowConfig -Value "VSTPlugin: Library `"$slowPlugin`"" -Encoding utf8NoBOM
$server = [System.Diagnostics.Process]::Start($startInfo)
$serverErrors = $server.StandardError.ReadToEndAsync()
$deadline = [DateTime]::UtcNow.AddSeconds(20)
try {
    Send-Mcp @{ jsonrpc = "2.0"; id = 8; method = "tools/call"; params = @{ _meta = $modern; name = "measure";
            arguments = @{ config = $slowConfig; seconds = 2; format = @{ sampleRate = 48000; channels = 2; bufferFrames = 480 } } } }
    do {
        if ($server.HasExited -or [DateTime]::UtcNow -ge $deadline) { throw "the slow load fixture did not start" }
        Start-Sleep -Milliseconds 50
        $server.Refresh()
    } until ($server.Modules.FileName -contains $slowPlugin)
    $clock = [System.Diagnostics.Stopwatch]::StartNew()
    $server.StandardInput.Close()
    if (-not $server.WaitForExit(20000)) {
        throw "the server still runs 20 seconds after stdin closed during a slow plug-in load"
    }
    $elapsed = $clock.ElapsedMilliseconds
    Write-Host "MCP shutdown during plug-in load: exit $($server.ExitCode) after $elapsed ms"
    if ($server.ExitCode -eq 0 -or $elapsed -gt 10000) {
        throw "expected a failed shutdown within 5 seconds plus margin"
    }
} catch {
    $failures += "mcp: $($_.Exception.Message)"
} finally {
    if (-not $server.HasExited) {
        $server.Kill()
        $server.WaitForExit(20000) | Out-Null
    }
    if ($serverErrors.Wait(20000) -and $serverErrors.Result) { Write-Host $serverErrors.Result }
    Remove-Item -LiteralPath $slowPlugin
}

if ($failures.Count -gt 0) {
    foreach ($failure in $failures) { Write-Host "::error::BenchmarkApp gate: $failure" }
    throw "BenchmarkApp gate failed: $($failures.Count) check(s)"
}
Write-Host "BenchmarkApp gate passed: $shotCount pictures, two measured runs, one MCP exchange and a blocked-load shutdown."
