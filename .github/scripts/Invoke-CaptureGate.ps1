<#
.SYNOPSIS
    The capture gate: the EQ APO must process a recording endpoint the way a
    recording application hears it.

.DESCRIPTION
    A hosted runner has no audio hardware, so the gate installs VB-CABLE, a
    signed virtual cable driver: whatever is played into its "CABLE Input"
    playback endpoint comes out of its "CABLE Output" recording endpoint. The
    built product is staged and registered through its own install hook
    (Editor.exe --veloapp-install), a config that says "Preamp: -20 dB" is
    written, and the cable's recording side is measured with
    Tests/CaptureProbe, which plays a sine into the cable and records from it
    through WASAPI shared mode - the path every recording app uses, and the
    one that makes the audio engine build the endpoint's APO chain.

    Phases, each with a verdict in the summary:

      baseline        the cable at unity before any APO (the gate's own sanity)
      apo-host        Tests/ApoHostProbe drives EqualizerAPO.dll for the
                      capture endpoint without the audio engine: the DLL's own
                      capture branch must apply the preamp
      install         DeviceSelector --install-endpoint puts the APO on the
                      recording endpoint the way the dialog's OK does and runs
                      the device test (exit 0 = the APO reported Initialize
                      from inside the audio engine)
      apo-default     the recording app hears the tone $PreampDb dB down
      apo-comms       the same for a stream tagged Communications (voice chat)
      apo-raw         a raw-mode stream, informational: raw bypasses stream
                      effects by design
      uninstall       DeviceSelector --uninstall-endpoint, then the cable is at
                      unity again and the endpoint's effect chain holds no EQ
                      CLSID
      plugin-load     a plugin that holds the loader lock for 4 s while it
                      loads (TestVst2Plugin.SlowLoad4000.dll) in the recording
                      endpoint's config; the endpoint is opened three times
                      and its pipeline torn down in between. The first open
                      must take the 4 s (the engine really loaded it), the
                      second and third must not: the engine keeps a plugin it
                      has loaded. A watcher opening the playback side
                      meanwhile records how long other streams waited
                      (evidence, not gated)
      child-chain     the APO with a child effect behind it, the way it sits
                      in front of a driver's own effect: Tests/TestChildApo
                      (a real APO, fixed gain) is made the endpoint's child in
                      the product's own record. The hosted DLL and then the
                      audio engine must deliver the preamp and the child's
                      gain together, and the audio engine's copy of the DLL
                      must log that it created the child. What this does not
                      cover: the installer reading a driver's chain out of
                      FxProperties (the cable publishes none; the unit suite
                      covers that with a fake registry)
      apo-host-asan   with -AsanApoDirectory: the same hosted rounds against
                      EqualizerAPO.dll built with AddressSanitizer (the memory
                      gate builds it). The instrumented DLL is only ever loaded
                      by the probe, never by the audio engine

    The install/measure/uninstall round runs once per install mode: first
    the mode the product picks on its own for this endpoint (a virtual
    cable publishes no effect chain, so that is the interesting one), then
    each of the three modes by name. Only the product's own choice is
    gated. The named rounds are the evidence behind that choice, measured
    on the third run: on this cable the legacy LFX slot carries the stream
    (-20 dB) and a stream-slot (SFX) registration is never loaded by the
    audio engine at all (unity, no Initialize in its log, device test
    fails). VB-CABLE is a legacy, mode-unaware driver, and the engine feeds
    those through the legacy slots; the product's LFX/GFX default for a
    device without a driver chain is what keeps such microphones working.

    Snapshots (registry, the audio engine's APO log, DeviceSelector.log, the
    probe outputs) land in -SnapshotDirectory for the job to upload.

    -PlanOnly returns the plan without touching the machine, for Pester.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $WorkspaceRoot,
    [string] $ArtifactPath,
    [string] $ProbeDirectory,
    [string] $StageRoot = "C:\EqualizerAPO-XT-capture-gate",
    [string] $SnapshotDirectory,
    # Empty means the manifest's pin (Shared.VbCable in simd-variants.psd1).
    [string] $VbCableUrl = "",
    [string] $VbCableSha256 = "",
    # Optional, for a manual run: a plugin vendor's installer (pinned by
    # SHA-256) whose Clear.dll and Clear.vst3 the plugin-load phase then
    # measures too, as evidence only. CI does not pass these; PR #416 used
    # them to measure Supertone Clear before and after the fix.
    [string] $RealPluginInstallerUrl,
    [string] $RealPluginInstallerSha256,
    [int] $SlowLoadMilliseconds = 4000,
    [double] $PreampDb = -20.0,
    [double] $ToleranceDb = 1.0,
    # Seconds to wait after an --uninstall-endpoint before measuring.
    [int] $GraphSettleSeconds = 3,
    # Exit code for "the gate could not run" (the driver download), kept apart
    # from 1 = "the product failed the gate".
    [int] $InfrastructureExitCode = 3,
    # Audit #422 T4: the measured phases to run after the shared setup
    # (driver, stage, APO host, Send receiver). A maintainer iterating on
    # one phase passes just that one instead of sitting through the four
    # install/measure/uninstall rounds first. CI runs all of them.
    [ValidateSet("rounds", "child-chain", "plugin-load", "low-latency", "asio-entry", "render-tail", "quantization")]
    [string[]] $Phases = @("rounds", "child-chain", "plugin-load", "low-latency", "asio-entry", "render-tail", "quantization"),
    # The folder the memory gate exports (Invoke-MemcheckTests.ps1
    # -ApoExportDirectory): EqualizerAPO.dll and ApoHostProbe.exe built with
    # AddressSanitizer, with the runtime and the DLL's dependencies beside
    # them. CI passes it; without it the hosted rounds run on the release
    # DLL only and the summary says the ASan rounds did not run.
    [string] $AsanApoDirectory,
    [switch] $SkipDriverInstall,
    [switch] $PlanOnly
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest
# The FxProperties vocabulary (slots, EQ CLSIDs, registry root) comes from the
# shared module rather than copies here (audit #348 F23).
Import-Module (Join-Path $PSScriptRoot "ApoEndpointHarness.psm1") -Force
Import-Module (Join-Path $PSScriptRoot "GateVerdicts.psm1") -Force

# The VB-CABLE pin is the manifest's unless a manual run names another one
# (TECH_DEBT_AUDIT TD-108).
$driverPins = (Import-PowerShellDataFile -Path (Join-Path $PSScriptRoot "..\simd-variants.psd1")).Shared
if (-not $VbCableUrl) { $VbCableUrl = $driverPins.VbCable.Url }
if (-not $VbCableSha256) { $VbCableSha256 = $driverPins.VbCable.Sha256 }

$renderConnection = "CABLE Input"
# Both sides of the cable run at this rate (maintainer decision 2026-12-04:
# the common rate, and one a user can set). The hosted runner brings CABLE
# Output up at 44100 Hz while CABLE Input runs at 48000 Hz.
$cableRate = 48000
$captureConnection = "CABLE Output"
$measurements = @(
    [pscustomobject]@{ Name = "baseline";         Category = "default";        Raw = $false; ExpectGainDb = 0.0;       ToleranceDb = 1.5;          Required = $true;  Note = "the cable at unity before any APO" }
    [pscustomobject]@{ Name = "apo-default";      Category = "default";        Raw = $false; ExpectGainDb = $PreampDb; ToleranceDb = $ToleranceDb; Required = $true;  Note = "a recording app hears the preamp" }
    [pscustomobject]@{ Name = "apo-comms";        Category = "communications"; Raw = $false; ExpectGainDb = $PreampDb; ToleranceDb = $ToleranceDb; Required = $true;  Note = "a voice-chat stream hears the preamp" }
    [pscustomobject]@{ Name = "apo-raw";          Category = "default";        Raw = $true;  ExpectGainDb = 0.0;       ToleranceDb = 1.5;          Required = $false; Note = "raw mode bypasses stream effects by design" }
    [pscustomobject]@{ Name = "after-uninstall";  Category = "default";        Raw = $false; ExpectGainDb = 0.0;       ToleranceDb = 1.5;          Required = $true;  Note = "the cable at unity after the uninstall" }
)

$installModes = @(
    [pscustomobject]@{ Name = "default"; Arguments = @();                              Required = $true }
    [pscustomobject]@{ Name = "sfx-efx"; Arguments = @("--install-mode", "sfx-efx"); Required = $false }
    [pscustomobject]@{ Name = "sfx-mfx"; Arguments = @("--install-mode", "sfx-mfx"); Required = $false }
    [pscustomobject]@{ Name = "lfx-gfx"; Arguments = @("--install-mode", "lfx-gfx"); Required = $false }
)
# The low-latency round (docs/architecture/wasapi-exclusive-study.md, section
# 3): the APO on the cable's playback endpoint, a convolution in the config (a
# unit impulse, so unity, but the one filter that notices the block length),
# and the tone stream opened through IAudioClient3 at the engine's smallest
# period, once fresh and once after a default-period stream already runs on
# the endpoint, so the engine has to switch a running graph. A convolution
# that goes silent there means the engine hands the post-mix APO blocks
# shorter than the count it locked with. Skipped, and said so, when the
# runner's cable declares no period below the default.
$lowLatencyMeasurements = @(
    [pscustomobject]@{ Name = "ll-default";         Category = "default"; Raw = $false; Period = "default"; HoldDefault = $false; ExpectGainDb = $PreampDb; ToleranceDb = $ToleranceDb; Required = $true; Note = "the convolution config at the default period" }
    [pscustomobject]@{ Name = "ll-min";             Category = "default"; Raw = $false; Period = "min";     HoldDefault = $false; ExpectGainDb = $PreampDb; ToleranceDb = 3.0;          Required = $true; Note = "a fresh small-period stream reaches the convolution" }
    [pscustomobject]@{ Name = "ll-min-switch";      Category = "default"; Raw = $false; Period = "min";     HoldDefault = $true;  ExpectGainDb = $PreampDb; ToleranceDb = 3.0;          Required = $true; Note = "the engine switches a running default-period graph to the small period" }
    [pscustomobject]@{ Name = "ll-after-uninstall"; Category = "default"; Raw = $false; Period = "";        HoldDefault = $false; ExpectGainDb = 0.0;       ToleranceDb = 1.5;          Required = $true; Note = "the cable at unity after the playback-side uninstall" }
)
# The ASIO entry round: the playback endpoint installed with its entry in
# the ASIO driver list (DeviceSelector --asio-entry), then that entry opened
# the way a DAW opens it (COM activation of the registered wrapper CLSID,
# AsioProbe as the host) while a recording app listens on the cable's far
# side. The wrapper runs a WASAPI exclusive target and the engine host; the
# preamp arriving on the far side is the whole path working. The uninstall
# must take the entry and its record away again.
$asioEntryMeasurement = [pscustomobject]@{ Name = "asio-entry"; ExpectGainDb = $PreampDb; ToleranceDb = $ToleranceDb; Required = $true; Note = "a DAW opening the endpoint's ASIO entry hears the preamp on the far side" }
# The first size is the gated one; the rest are recorded. Small first: the
# entry has to hold a small buffer, the point of exclusive mode. 64 is what
# a rhythm game asks for; below the cable's own smallest period the entry
# runs the device at that period and serves several buffers per event
# (wasapi::initialBridge), and the direct-target diagnosis prints the bridge.
$asioEntryFrames = @(256, 64, 1024, 2048)
# The same entry with 64-bit float samples (issue #528). The option is turned
# on through the product's own command (DeviceSelector --asio-float64), which
# rewrites the entry's record; the probe then activates the registered CLSID
# again and the driver must report ASIOSTFloat64LSB (20) for the channel a
# host asks about. The probe writes its tone in whatever type the driver
# reported, so the preamp arriving on the far side also says the wrapper read
# those buffers as doubles: read as any other type they would not arrive as
# a tone at that level. One buffer size, the gated one.
$asioEntryFloat64Measurement = [pscustomobject]@{ Name = "asio-entry-float64"; ExpectGainDb = $PreampDb; ToleranceDb = $ToleranceDb; Required = $true; SampleType = 20; Note = "the entry with 64-bit float samples reports ASIOSTFloat64LSB and the far side hears the preamp" }
# The Send round (docs/features/send.md): EqualizerAPO.dll hosted twice in
# one process, for the cable's playback endpoint and a second active playback
# endpoint, under a config whose Send line hands the first one's channels to
# the second. The receiving instance's output must carry the sender's tone.
# It needs that second playback endpoint, which a hosted runner may not show;
# the phase lists the runner's active playback endpoints either way and is
# skipped, saying so, without one.
$sendRound = [pscustomobject]@{ Name = "send-round"; ExpectGainDb = 0.0; ToleranceDb = 0.5; Required = $true; Note = "a Send line hands the sender's tone to the receiving instance" }
# The child round: the fixture's CLSID and gain come from its own header, the
# one place the DLL and this gate both read them (audit #467 TD-26). Read
# beside this script, like the modules above: -WorkspaceRoot is where the gate
# works, not necessarily where its sources are.
$childProtocolPath = Join-Path $PSScriptRoot "..\..\Tests\TestChildApo\TestChildApoProtocol.h"
if (-not (Test-Path -LiteralPath $childProtocolPath)) { throw "child APO fixture header not found: $childProtocolPath" }
$childProtocol = Get-Content -LiteralPath $childProtocolPath -Raw
if ($childProtocol -notmatch 'kTestChildApoClsidText\[\]\s*=\s*L"(?<clsid>\{[0-9A-Fa-f-]{36}\})"') { throw "cannot read kTestChildApoClsidText from $childProtocolPath" }
$childClsid = $Matches.clsid
if ($childProtocol -notmatch 'kTestChildApoGainDb\s*=\s*(?<gain>-?[0-9]+(\.[0-9]+)?)\s*;') { throw "cannot read kTestChildApoGainDb from $childProtocolPath" }
$childGainDb = [double]::Parse($Matches.gain, [cultureinfo]::InvariantCulture)
$childChain = [pscustomobject]@{
    Name = "child-chain"
    Clsid = $childClsid
    ChildGainDb = $childGainDb
    ExpectGainDb = $PreampDb + $childGainDb
    ToleranceDb = $ToleranceDb
    Category = "default"
    Raw = $false
    Required = $true
    Note = "the preamp and the child effect's gain arrive together"
}
$pluginLoad = [pscustomobject]@{
    Name = "plugin-load"
    SlowLoadMilliseconds = $SlowLoadMilliseconds
    RealPluginInstallerUrl = $RealPluginInstallerUrl
    RealPluginInstallerSha256 = $RealPluginInstallerSha256
    Required = $true
    Note = "a rebuilt capture pipeline reuses the plugin the engine kept loaded"
}

$renderTail = [pscustomobject]@{
    Name = "render-tail"
    ClickSpacingMs = 250
    LastClickMs = 6500
    # Zeros before the burst: an application plays for a while before it
    # stops, and the host opens its stream when the application starts.
    LeadMs = 600
    BurstMs = 50
    TailSeconds = 8.0
    LoudDb = -60.0
    # With the host the clicks go on over this stretch after the stop.
    WindowStartMs = 300
    WindowEndMs = 6000
    MinLoudWindows = 15
    Required = $true
    Note = "a reverb tail keeps playing after the only application stops"
}

# Issue #597 (a Dither command) first asks what the audio engine itself does
# when it turns the float mix into the device's PCM format: dither, round or
# truncate, which step size, and whether a sample that already sits on a PCM
# step passes unchanged. The cable is measured with no APO on either side;
# the readings are recorded, not judged. Each run sets both sides' depth and
# writes the signal in SignalBits steps. A run with RenderExclusive plays in
# WASAPI exclusive mode, so the engine's float-to-PCM conversion is skipped;
# CaptureExclusive skips the engine's PCM-to-float conversion on the
# recording side. The first run read 24-bit output in steps of 32; these
# runs show whether that comes from the engine or from the cable. (A 32-bit
# run left the cable's recording side refusing every stream afterwards.)
$quantization = [pscustomobject]@{
    Name = "quantization"
    Runs = @(
        [pscustomobject]@{ Render = 24; Capture = 24; SignalBits = 24; RenderExclusive = $false; CaptureExclusive = $false },
        [pscustomobject]@{ Render = 24; Capture = 24; SignalBits = 24; RenderExclusive = $true; CaptureExclusive = $false },
        [pscustomobject]@{ Render = 24; Capture = 24; SignalBits = 24; RenderExclusive = $false; CaptureExclusive = $true },
        [pscustomobject]@{ Render = 16; Capture = 16; SignalBits = 16; RenderExclusive = $false; CaptureExclusive = $false },
        [pscustomobject]@{ Render = 16; Capture = 16; SignalBits = 16; RenderExclusive = $true; CaptureExclusive = $false }
    )
    LeadMs = 300
    TailSeconds = 0.5
    Required = $false
    Note = "what the audio engine's float-to-PCM conversion does with the cable's output"
}

$plan = [pscustomobject]@{
    VbCableUrl = $VbCableUrl
    VbCableSha256 = $VbCableSha256
    RenderConnection = $renderConnection
    CaptureConnection = $captureConnection
    PreampDb = $PreampDb
    Measurements = $measurements
    InstallModes = $installModes
    LowLatency = $lowLatencyMeasurements
    AsioEntry = $asioEntryMeasurement
    AsioEntryFrames = $asioEntryFrames
    AsioEntryFloat64 = $asioEntryFloat64Measurement
    SendRound = $sendRound
    PluginLoad = $pluginLoad
    ChildChain = $childChain
    CableRate = $cableRate
    RenderTail = $renderTail
    Quantization = $quantization
    AsanApoDirectory = $AsanApoDirectory
    StageRoot = $StageRoot
    Phases = $Phases
}
if ($PlanOnly) { return $plan }

foreach ($required in @("ArtifactPath", "ProbeDirectory", "SnapshotDirectory")) {
    if ([string]::IsNullOrWhiteSpace((Get-Variable -Name $required -ValueOnly))) {
        throw "-$required is required unless -PlanOnly"
    }
}
New-Item -ItemType Directory -Force -Path $SnapshotDirectory | Out-Null
$captureProbe = Join-Path $ProbeDirectory "CaptureProbe.exe"
$apoHostProbe = Join-Path $ProbeDirectory "ApoHostProbe.exe"
$childApoDll = Join-Path $ProbeDirectory "TestChildApo.dll"
$requiredProbes = @($captureProbe, $apoHostProbe)
if ($Phases -contains "child-chain") { $requiredProbes += $childApoDll }
# The instrumented pair is all or nothing: a folder that lacks one of them
# would otherwise turn the ASan rounds into rounds on the release DLL.
$asanProbe = $null
$asanDll = $null
if ($AsanApoDirectory) {
    $asanProbe = Join-Path $AsanApoDirectory "ApoHostProbe.exe"
    $asanDll = Join-Path $AsanApoDirectory "EqualizerAPO.dll"
    $requiredProbes += @($asanProbe, $asanDll)
}
foreach ($exe in $requiredProbes) {
    $fileVerdict = Get-GateFileVerdict (Test-Path -LiteralPath $exe) "probe not found: $exe"
    if (-not $fileVerdict.Passed) { throw $fileVerdict.Reasons[0] }
}

$summary = [ordered]@{
    driver = $null
    endpoints = $null
    stage = $null
    apoHost = $null
    apoHostAsan = @()
    childChain = $null
    renderEndpoints = @()
    sendRound = $null
    rounds = @()
    pluginLoad = $null
    lowLatency = $null
    asioEntry = $null
    measurements = @()
    failures = @()
}

$roundRequired = $true

# The engine reads config.txt as UTF-8; a BOM-less write keeps the bytes
# the gate compares with what the APO logs. $configFile is set by the
# stage phase before any caller runs.
function Set-GateConfig([string] $text) {
    [System.IO.File]::WriteAllText($configFile, $text, (New-Object System.Text.UTF8Encoding($false)))
}

function Write-Phase([string] $title) {
    Write-Host ""
    Write-Host "== $title"
}

function Add-Failure([string] $what) {
    $summary.failures += $what
    Write-Host "::error::$what"
}


function Get-ActiveRenderEndpoints {
    $root = "Registry::HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Render"
    if (-not (Test-Path $root)) { return @() }
    $found = @()
    foreach ($key in Get-ChildItem $root -ErrorAction SilentlyContinue) {
        $state = (Get-ItemProperty -Path $key.PSPath -Name DeviceState -ErrorAction SilentlyContinue).DeviceState
        if ($null -eq $state -or [int]$state -ne 1) { continue }
        $properties = Get-ItemProperty -Path "$($key.PSPath)\Properties" -ErrorAction SilentlyContinue
        $connection = if ($properties -and $properties.PSObject.Properties["{a45c254e-df1c-4efd-8020-67d146a850e0},2"]) { $properties."{a45c254e-df1c-4efd-8020-67d146a850e0},2" } else { "" }
        $device = if ($properties -and $properties.PSObject.Properties["{b3f8fa53-0004-438e-9003-51a46e139bfc},6"]) { $properties."{b3f8fa53-0004-438e-9003-51a46e139bfc},6" } else { "" }
        $found += [pscustomobject]@{ Guid = $key.PSChildName; Connection = $connection; Device = $device }
    }
    return $found
}

# The endpoint lookup and the wait are the harness's (TECH_DEBT_AUDIT
# TD-108); this names the pair of connections this check plays through.
function Wait-CableEndpoints([int] $timeoutSeconds) {
    return Wait-EndpointPair -RenderConnection $renderConnection -CaptureConnection $captureConnection -TimeoutSeconds $timeoutSeconds
}

function Save-EndpointSnapshot([string] $endpointGuid, [string] $phase, [string] $flow = "Capture") {
    $keyPath = "HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\$flow\$endpointGuid"
    & reg export $keyPath (Join-Path $SnapshotDirectory "$phase-$($flow.ToLower())-endpoint.reg") /y | Out-Null
    & reg export "HKLM\SOFTWARE\EqualizerAPO" (Join-Path $SnapshotDirectory "$phase-equalizerapo.reg") /y 2>$null | Out-Null
    $global:LASTEXITCODE = 0
    $fx = Get-ItemProperty -Path "Registry::$keyPath\FxProperties" -ErrorAction SilentlyContinue
    if ($fx) {
        $fx | Select-Object -Property * -ExcludeProperty PS* | ConvertTo-Json -Depth 3 |
            Out-File -FilePath (Join-Path $SnapshotDirectory "$phase-fxproperties.json") -Encoding utf8
    }
}

# 16-bit mono PCM, the first sample at full scale and the rest zero: the
# identity for a convolution (-0.0003 dB), in a container libsndfile reads
# without a codec.
function Write-ImpulseWav([string] $path, [int] $rate, [int] $frames) {
    $dataBytes = $frames * 2
    $stream = [System.IO.File]::Create($path)
    try {
        $writer = New-Object System.IO.BinaryWriter($stream)
        $writer.Write([byte[]][char[]]"RIFF"); $writer.Write([int32](36 + $dataBytes)); $writer.Write([byte[]][char[]]"WAVE")
        $writer.Write([byte[]][char[]]"fmt "); $writer.Write([int32]16); $writer.Write([int16]1); $writer.Write([int16]1)
        $writer.Write([int32]$rate); $writer.Write([int32]($rate * 2)); $writer.Write([int16]2); $writer.Write([int16]16)
        $writer.Write([byte[]][char[]]"data"); $writer.Write([int32]$dataBytes)
        $writer.Write([int16]32767)
        for ($i = 1; $i -lt $frames; $i++) { $writer.Write([int16]0) }
        $writer.Flush()
    } finally {
        $stream.Dispose()
    }
}

# 16-bit mono PCM: a full-scale first sample, then a half-scale click every
# spacingMs up to lastMs. Convolved with a short burst it comes out as a burst
# per click, so a reverb tail that stops early shows as missing clicks.
function Write-ClickTrainWav([string] $path, [int] $rate, [int] $spacingMs, [int] $lastMs) {
    $frames = [int]([long]$rate * ($lastMs + 500) / 1000)
    $step = [int]([long]$rate * $spacingMs / 1000)
    $samples = New-Object int16[] $frames
    $samples[0] = 32767
    for ($at = $step; $at -le [int]([long]$rate * $lastMs / 1000); $at += $step) { $samples[$at] = 16384 }
    $dataBytes = $frames * 2
    $stream = [System.IO.File]::Create($path)
    try {
        $writer = New-Object System.IO.BinaryWriter($stream)
        $writer.Write([byte[]][char[]]"RIFF"); $writer.Write([int32](36 + $dataBytes)); $writer.Write([byte[]][char[]]"WAVE")
        $writer.Write([byte[]][char[]]"fmt "); $writer.Write([int32]16); $writer.Write([int16]1); $writer.Write([int16]1)
        $writer.Write([int32]$rate); $writer.Write([int32]($rate * 2)); $writer.Write([int16]2); $writer.Write([int16]16)
        $writer.Write([byte[]][char[]]"data"); $writer.Write([int32]$dataBytes)
        foreach ($sample in $samples) { $writer.Write($sample) }
        $writer.Flush()
    } finally {
        $stream.Dispose()
    }
}

# The sample rate of an endpoint's shared-mode format (PKEY_AudioEngine_DeviceFormat,
# a WAVEFORMATEX behind an 8-byte header), or $null. The engine refuses an impulse
# response at another rate, so a convolution for the playback side must be
# written at the playback side's rate: on the hosted runner CABLE Input runs at
# 48000 Hz while CABLE Output records at 44100 Hz.
function Get-EndpointMixRate([string] $flow, [string] $endpointGuid) {
    $props = Get-ItemProperty -Path "Registry::HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\$flow\$endpointGuid\Properties" -ErrorAction SilentlyContinue
    if (-not $props) { return $null }
    $blob = $props.PSObject.Properties["{f19f064d-082c-4e27-bc73-6882a1bb8e4c},0"]
    if (-not $blob -or $blob.Value.Length -lt 16) { return $null }
    return [int][BitConverter]::ToUInt32([byte[]]$blob.Value, 12)
}

# Makes Administrators the owner of one HKLM key and gives them full access to
# it, which is what the product does to an endpoint's key when it cannot write
# there (WindowsRegistry::takeOwnership and makeWritable, called from
# DeviceAPOInfo). A capture endpoint's Properties key refuses Administrators a
# write on the hosted runner (PR #600's first run).
function Grant-AdministratorsKeyAccess([string] $subKey) {
    if (-not ('CaptureGateTokenPrivilege' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
public static class CaptureGateTokenPrivilege {
    [StructLayout(LayoutKind.Sequential, Pack = 4)]
    private struct TokenPrivileges { public int Count; public long Luid; public int Attributes; }
    [DllImport("advapi32.dll", SetLastError = true)]
    private static extern bool OpenProcessToken(IntPtr process, int access, out IntPtr token);
    [DllImport("advapi32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern bool LookupPrivilegeValue(string system, string name, out long luid);
    [DllImport("advapi32.dll", SetLastError = true)]
    private static extern bool AdjustTokenPrivileges(IntPtr token, bool disableAll, ref TokenPrivileges state, int length, IntPtr previous, IntPtr returned);
    [DllImport("kernel32.dll")]
    private static extern IntPtr GetCurrentProcess();
    [DllImport("kernel32.dll")]
    private static extern bool CloseHandle(IntPtr handle);
    public static void Enable(string name) {
        IntPtr token;
        // TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY
        if (!OpenProcessToken(GetCurrentProcess(), 0x28, out token)) throw new Win32Exception();
        try {
            var state = new TokenPrivileges { Count = 1, Attributes = 2 };
            if (!LookupPrivilegeValue(null, name, out state.Luid)) throw new Win32Exception();
            if (!AdjustTokenPrivileges(token, false, ref state, 0, IntPtr.Zero, IntPtr.Zero)) throw new Win32Exception();
            int error = Marshal.GetLastWin32Error();
            // ERROR_NOT_ALL_ASSIGNED: the token does not hold the privilege.
            if (error == 1300) throw new Win32Exception(error, name + " is not held by this process");
        } finally {
            CloseHandle(token);
        }
    }
}
'@
    }
    [CaptureGateTokenPrivilege]::Enable("SeTakeOwnershipPrivilege")
    $administrators = [System.Security.Principal.SecurityIdentifier]::new("S-1-5-32-544")
    $readWrite = [Microsoft.Win32.RegistryKeyPermissionCheck]::ReadWriteSubTree
    $rights = [System.Security.AccessControl.RegistryRights]
    $key = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($subKey, $readWrite, $rights::TakeOwnership)
    if (-not $key) { throw "HKLM\$subKey does not exist" }
    try {
        $security = $key.GetAccessControl([System.Security.AccessControl.AccessControlSections]::None)
        $security.SetOwner($administrators)
        $key.SetAccessControl($security)
    } finally { $key.Close() }
    $key = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($subKey, $readWrite, $rights::ChangePermissions -bor $rights::ReadPermissions)
    try {
        $security = $key.GetAccessControl()
        $security.AddAccessRule([System.Security.AccessControl.RegistryAccessRule]::new($administrators, $rights::FullControl,
            [System.Security.AccessControl.InheritanceFlags]::ContainerInherit, [System.Security.AccessControl.PropagationFlags]::None,
            [System.Security.AccessControl.AccessControlType]::Allow))
        $key.SetAccessControl($security)
    } finally { $key.Close() }
}

# Sets an endpoint's shared-mode rate in PKEY_AudioEngine_DeviceFormat (the
# value the Sound control panel's default format writes) and keeps the
# channel count and sample size. True when it changed something; the audio
# service reads the value when it starts. When the write is refused, the key
# is made writable the way the product's install makes it, and the write
# repeated; $granted (a list) then records the endpoint.
function Set-EndpointMixRate([string] $flow, [string] $endpointGuid, [int] $rate, [System.Collections.ArrayList] $granted) {
    $subKey = "SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\$flow\$endpointGuid\Properties"
    $key = "Registry::HKEY_LOCAL_MACHINE\$subKey"
    $name = "{f19f064d-082c-4e27-bc73-6882a1bb8e4c},0"
    $property = (Get-ItemProperty -Path $key -ErrorAction Stop).PSObject.Properties[$name]
    if (-not $property -or $property.Value.Length -lt 24) { throw "$flow $endpointGuid has no device format" }
    [byte[]] $blob = $property.Value
    if ([BitConverter]::ToUInt32($blob, 12) -eq $rate) { return $false }
    $blockAlign = [BitConverter]::ToUInt16($blob, 20)
    [BitConverter]::GetBytes([uint32]$rate).CopyTo($blob, 12)
    [BitConverter]::GetBytes([uint32]($rate * $blockAlign)).CopyTo($blob, 16)
    try {
        Set-ItemProperty -Path $key -Name $name -Value $blob -Type Binary -ErrorAction Stop
    } catch {
        Write-Host "cable format: $flow refused the write ($($_.Exception.Message)); taking ownership of its Properties key"
        Grant-AdministratorsKeyAccess $subKey
        Set-ItemProperty -Path $key -Name $name -Value $blob -Type Binary -ErrorAction Stop
        if ($null -ne $granted) { [void]$granted.Add($flow) }
    }
    return $true
}

# The device format value's bit depth and channel count (WAVEFORMATEXTENSIBLE
# behind an 8-byte header), or $null.
function Get-EndpointFormatBits([string] $flow, [string] $endpointGuid) {
    $props = Get-ItemProperty -Path "Registry::HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\$flow\$endpointGuid\Properties" -ErrorAction SilentlyContinue
    if (-not $props) { return $null }
    $blob = $props.PSObject.Properties["{f19f064d-082c-4e27-bc73-6882a1bb8e4c},0"]
    if (-not $blob -or $blob.Value.Length -lt 24) { return $null }
    [byte[]] $bytes = $blob.Value
    return [pscustomobject]@{
        Tag = [BitConverter]::ToUInt16($bytes, 8)
        Channels = [int][BitConverter]::ToUInt16($bytes, 10)
        Rate = [int][BitConverter]::ToUInt32($bytes, 12)
        Bits = [int][BitConverter]::ToUInt16($bytes, 22)
        ValidBits = $(if ($bytes.Length -ge 28) { [int][BitConverter]::ToUInt16($bytes, 26) } else { $null })
    }
}

# Sets an endpoint's shared-mode PCM depth in the same value, keeping the rate
# and channel count. Only a WAVEFORMATEXTENSIBLE PCM format is changed, which
# is what the cable publishes. True when it changed something.
function Set-EndpointFormatBits([string] $flow, [string] $endpointGuid, [int] $bits, [System.Collections.ArrayList] $granted) {
    $subKey = "SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\$flow\$endpointGuid\Properties"
    $key = "Registry::HKEY_LOCAL_MACHINE\$subKey"
    $name = "{f19f064d-082c-4e27-bc73-6882a1bb8e4c},0"
    $property = (Get-ItemProperty -Path $key -ErrorAction Stop).PSObject.Properties[$name]
    if (-not $property -or $property.Value.Length -lt 48) { throw "$flow $endpointGuid has no extensible device format" }
    [byte[]] $blob = $property.Value
    if ([BitConverter]::ToUInt16($blob, 8) -ne 0xFFFE) { throw "$flow $endpointGuid's device format is not WAVEFORMATEXTENSIBLE" }
    $pcm = [guid]"00000001-0000-0010-8000-00aa00389b71"
    if ([guid]::new([byte[]]$blob[32..47]) -ne $pcm) { throw "$flow $endpointGuid's device format is not PCM" }
    if ([BitConverter]::ToUInt16($blob, 22) -eq $bits -and [BitConverter]::ToUInt16($blob, 26) -eq $bits) { return $false }
    $channels = [BitConverter]::ToUInt16($blob, 10)
    $rate = [BitConverter]::ToUInt32($blob, 12)
    $blockAlign = [uint16]($channels * $bits / 8)
    [BitConverter]::GetBytes([uint32]($rate * $blockAlign)).CopyTo($blob, 16)
    [BitConverter]::GetBytes($blockAlign).CopyTo($blob, 20)
    [BitConverter]::GetBytes([uint16]$bits).CopyTo($blob, 22)
    [BitConverter]::GetBytes([uint16]$bits).CopyTo($blob, 26)
    try {
        Set-ItemProperty -Path $key -Name $name -Value $blob -Type Binary -ErrorAction Stop
    } catch {
        Write-Host "cable format: $flow refused the write ($($_.Exception.Message)); taking ownership of its Properties key"
        Grant-AdministratorsKeyAccess $subKey
        Set-ItemProperty -Path $key -Name $name -Value $blob -Type Binary -ErrorAction Stop
        if ($null -ne $granted) { [void]$granted.Add($flow) }
    }
    return $true
}

# The quantization phase's signal and its reading. The signal is a marker
# (+0.5 for 10 ms, a value on every PCM grid), then four parts separated by
# zeros: a 1 kHz sine 3.3 PCM steps high, a constant of +2/3 step, one of -2/3
# step, and a repeating pattern of eight values that sit exactly on PCM steps
# (two near full scale, which show the step size the engine scales by). The
# reading takes the recorded side at the probe's capture rate, finds the
# marker, and reads each part away from its edges.
function Add-QuantizationProbeType {
    if ('QuantizationProbe' -as [type]) { return }
    Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;

public sealed class QuantizationDc {
    public double MeanSteps { get; set; }
    public double OnGrid { get; set; }
    public string Values { get; set; }
}

public sealed class QuantizationReading {
    public bool MarkerFound { get; set; }
    public int Rate { get; set; }
    public int Channels { get; set; }
    public int Bits { get; set; }
    public long MarkerFrame { get; set; }
    public double ToneSteps { get; set; }
    public double H2Db { get; set; }
    public double H3Db { get; set; }
    public double H5Db { get; set; }
    public double ResidualRmsSteps { get; set; }
    public double SineOnGrid { get; set; }
    public QuantizationDc DcPositive { get; set; }
    public QuantizationDc DcNegative { get; set; }
    public double GridExact { get; set; }
    public string[] GridObserved { get; set; }
    public long ChannelMismatches { get; set; }
    public string Note { get; set; }
}

public static class QuantizationProbe {
    public const int MarkerFrames = 480;
    public const int MarkerGapFrames = 4800;
    public const int SineFrames = 48000;
    public const int GapFrames = 2400;
    public const int DcFrames = 24000;
    public const int GridFrames = 24000;
    public const double ToneHz = 1000.0;
    public const double ToneStepsPlayed = 3.3;
    public const double DcSteps = 2.0 / 3.0;
    const int Margin = 1200;

    public static long[] GridPattern(int bits) {
        // The two large values sit at -2.7 dBFS: near full scale (the first run
        // used full scale minus 768 steps) the audio engine's limiter lowered the
        // whole pattern. At 73% of full scale a step of (2^(bits-1) - 1) instead
        // of 2^(bits-1) still moves them by a whole step.
        long full = 1L << (bits - 1);
        long large = (long)Math.Round(0.73 * full);
        return new long[] { large, -large, 12345, -1, 0, 1, 7, -7 };
    }

    static double Step(int bits) { return 1.0 / (1L << (bits - 1)); }

    // Writes interleaved float32 frames without a header; returns the frame count.
    public static int WriteSignal(string path, int rate, int channels, int bits) {
        double step = Step(bits);
        var mono = new List<float>();
        for (int i = 0; i < MarkerFrames; i++) mono.Add(0.5f);
        for (int i = 0; i < MarkerGapFrames; i++) mono.Add(0f);
        for (int i = 0; i < SineFrames; i++) mono.Add((float)(ToneStepsPlayed * step * Math.Sin(2.0 * Math.PI * ToneHz * i / rate)));
        for (int i = 0; i < GapFrames; i++) mono.Add(0f);
        for (int i = 0; i < DcFrames; i++) mono.Add((float)(DcSteps * step));
        for (int i = 0; i < GapFrames; i++) mono.Add(0f);
        for (int i = 0; i < DcFrames; i++) mono.Add((float)(-DcSteps * step));
        for (int i = 0; i < GapFrames; i++) mono.Add(0f);
        long[] pattern = GridPattern(bits);
        for (int i = 0; i < GridFrames; i++) mono.Add((float)(pattern[i % pattern.Length] * step));
        for (int i = 0; i < GapFrames; i++) mono.Add(0f);
        using (var writer = new BinaryWriter(File.Create(path))) {
            foreach (float value in mono)
                for (int c = 0; c < channels; c++) writer.Write(value);
        }
        return mono.Count;
    }

    static float[] ReadFloatWav(string path, out int rate, out int channels) {
        byte[] bytes = File.ReadAllBytes(path);
        if (bytes.Length < 12 || Encoding.ASCII.GetString(bytes, 0, 4) != "RIFF" || Encoding.ASCII.GetString(bytes, 8, 4) != "WAVE")
            throw new InvalidDataException(path + " is not a RIFF/WAVE file");
        rate = 0; channels = 0;
        int offset = 12;
        while (offset + 8 <= bytes.Length) {
            string id = Encoding.ASCII.GetString(bytes, offset, 4);
            int size = BitConverter.ToInt32(bytes, offset + 4);
            int body = offset + 8;
            if (id == "fmt ") {
                if (BitConverter.ToUInt16(bytes, body) != 3 || BitConverter.ToUInt16(bytes, body + 14) != 32)
                    throw new InvalidDataException(path + " is not 32-bit float");
                channels = BitConverter.ToUInt16(bytes, body + 2);
                rate = BitConverter.ToInt32(bytes, body + 4);
            } else if (id == "data") {
                int count = Math.Min(size, bytes.Length - body) / 4;
                var samples = new float[count];
                Buffer.BlockCopy(bytes, body, samples, 0, count * 4);
                return samples;
            }
            offset = body + size + (size & 1);
        }
        throw new InvalidDataException(path + " has no data chunk");
    }

    static bool OnGrid(double steps) { return Math.Abs(steps - Math.Round(steps)) < 1e-3; }

    static QuantizationDc ReadDc(double[] x, long start, int frames, double step) {
        var counts = new SortedDictionary<long, int>();
        double sum = 0; long onGrid = 0; int n = 0;
        for (long i = start + Margin; i < start + frames - Margin; i++, n++) {
            double v = x[i] / step;
            sum += v;
            if (OnGrid(v)) onGrid++;
            long k = (long)Math.Round(v);
            int c; counts.TryGetValue(k, out c); counts[k] = c + 1;
        }
        var top = counts.OrderByDescending(p => p.Value).Take(4).Select(p => p.Key + ":" + p.Value);
        return new QuantizationDc { MeanSteps = sum / n, OnGrid = (double)onGrid / n, Values = string.Join(" ", top) };
    }

    public static QuantizationReading Analyze(string wavPath, int bits) {
        int rate, channels;
        float[] interleaved = ReadFloatWav(wavPath, out rate, out channels);
        var reading = new QuantizationReading { Rate = rate, Channels = channels, Bits = bits };
        long frames = interleaved.Length / Math.Max(1, channels);
        var x = new double[frames];
        long mismatches = 0;
        for (long i = 0; i < frames; i++) {
            x[i] = interleaved[i * channels];
            for (int c = 1; c < channels; c++) if (interleaved[i * channels + c] != interleaved[i * channels]) mismatches++;
        }
        reading.ChannelMismatches = mismatches;
        long marker = -1;
        for (long i = 0; i < frames; i++) if (x[i] > 0.25) { marker = i; break; }
        long sineStart = marker + MarkerFrames + MarkerGapFrames;
        long dcPositiveStart = sineStart + SineFrames + GapFrames;
        long dcNegativeStart = dcPositiveStart + DcFrames + GapFrames;
        long gridStart = dcNegativeStart + DcFrames + GapFrames;
        if (marker < 0 || gridStart + GridFrames > frames) {
            reading.MarkerFound = marker >= 0;
            reading.Note = marker < 0 ? "no marker in the recording" : "the recording ends before the last part";
            return reading;
        }
        reading.MarkerFound = true;
        reading.MarkerFrame = marker;
        double step = Step(bits);

        // The sine: a whole number of cycles away from the part's edges.
        int perCycle = (int)Math.Round(rate / ToneHz);
        int length = ((SineFrames - 2 * Margin) / perCycle) * perCycle;
        long first = sineStart + Margin;
        Func<int, double[]> bin = h => {
            double c = 0, s = 0;
            for (int n = 0; n < length; n++) {
                double phase = 2.0 * Math.PI * h * ToneHz * (first + n - sineStart) / rate;
                c += x[first + n] * Math.Cos(phase);
                s += x[first + n] * Math.Sin(phase);
            }
            return new double[] { 2.0 * c / length, 2.0 * s / length };
        };
        double[] f1 = bin(1);
        double a1 = Math.Sqrt(f1[0] * f1[0] + f1[1] * f1[1]);
        Func<int, double> harmonicDb = h => {
            double[] b = bin(h);
            return 20.0 * Math.Log10(Math.Max(Math.Sqrt(b[0] * b[0] + b[1] * b[1]), 1e-30) / Math.Max(a1, 1e-30));
        };
        reading.ToneSteps = a1 / step;
        reading.H2Db = harmonicDb(2);
        reading.H3Db = harmonicDb(3);
        reading.H5Db = harmonicDb(5);
        double residual = 0; long sineOnGrid = 0;
        for (int n = 0; n < length; n++) {
            double phase = 2.0 * Math.PI * ToneHz * (first + n - sineStart) / rate;
            double r = x[first + n] - f1[0] * Math.Cos(phase) - f1[1] * Math.Sin(phase);
            residual += r * r;
            if (OnGrid(x[first + n] / step)) sineOnGrid++;
        }
        reading.ResidualRmsSteps = Math.Sqrt(residual / length) / step;
        reading.SineOnGrid = (double)sineOnGrid / length;

        reading.DcPositive = ReadDc(x, dcPositiveStart, DcFrames, step);
        reading.DcNegative = ReadDc(x, dcNegativeStart, DcFrames, step);

        long[] pattern = GridPattern(bits);
        var observed = new SortedDictionary<long, int>[pattern.Length];
        for (int p = 0; p < pattern.Length; p++) observed[p] = new SortedDictionary<long, int>();
        long exact = 0, total = 0;
        for (long i = gridStart + Margin; i < gridStart + GridFrames - Margin; i++, total++) {
            int p = (int)((i - gridStart) % pattern.Length);
            double v = x[i] / step;
            if (Math.Abs(v - pattern[p]) < 1e-3) exact++;
            long k = (long)Math.Round(v);
            int c; observed[p].TryGetValue(k, out c); observed[p][k] = c + 1;
        }
        reading.GridExact = (double)exact / total;
        reading.GridObserved = Enumerable.Range(0, pattern.Length).Select(p =>
            pattern[p] + "->" + string.Join(" ", observed[p].OrderByDescending(o => o.Value).Take(3).Select(o => o.Key + ":" + o.Value))).ToArray();
        return reading;
    }
}
'@
}

# The effect chain an endpoint's FxProperties names, as "LFX=... GFX=...".
function Get-EffectChain([string] $flow, [string] $endpointGuid) {
    return Format-ApoEffectChain -FxProperties (Get-ApoFxProperties -Flow $flow -EndpointGuid $endpointGuid)
}

function Test-EqClsidLeft([string] $flow, [string] $endpointGuid) {
    return Test-ApoEqClsid -FxProperties (Get-ApoFxProperties -Flow $flow -EndpointGuid $endpointGuid)
}

# One hosted round against the AddressSanitizer build of the DLL. A report
# from the sanitizer ends the probe with a non-zero exit and its text on
# stderr, which lands in the summary; a wrong gain fails the same way. The
# probe runs from the export folder so the runtime and the DLL's
# dependencies beside it are the ones loaded.
function Invoke-AsanHostRound([string] $label, [double] $expectGainDb) {
    if (-not $AsanApoDirectory) {
        $summary.apoHostAsan += [pscustomobject][ordered]@{ name = $label; verdict = "not run"; reason = "no -AsanApoDirectory" }
        Write-Host "${label}: not run (no -AsanApoDirectory)"
        return
    }
    $run = Invoke-ExternalProgram $asanProbe @("--dll", $asanDll,
        "--endpoint", $endpoints.Capture, "--json",
        "--expect-gain-db", $expectGainDb.ToString([cultureinfo]::InvariantCulture), "--tolerance-db", "0.5") 120 $AsanApoDirectory
    $summary.apoHostAsan += [pscustomobject][ordered]@{
        name = $label
        verdict = if ($run.ExitCode -eq 0) { "passed" } else { "failed" }
        expectGainDb = $expectGainDb
        exitCode = $run.ExitCode
        output = ($run.StdOut + $run.StdErr)
    }
    Write-Host "${label}: exit $($run.ExitCode)"
    if ($run.ExitCode -ne 0) {
        Write-Host ($run.StdOut + $run.StdErr)
        Add-Failure "${label}: EqualizerAPO.dll built with AddressSanitizer, hosted for the capture endpoint, exited with $($run.ExitCode) (a sanitizer report or a wrong gain; see the summary)"
    }
}

function Get-JsonField($json, [string] $name) {
    if ($null -eq $json) { return $null }
    $property = $json.PSObject.Properties[$name]
    if ($property) { return $property.Value } else { return $null }
}

function Copy-Logs([string] $phase) {
    $apoLog = "C:\Windows\ServiceProfiles\LocalService\AppData\Local\Temp\EqualizerAPO.log"
    if (Test-Path -LiteralPath $apoLog) {
        Copy-Item -LiteralPath $apoLog -Destination (Join-Path $SnapshotDirectory "$phase-audiodg-EqualizerAPO.log") -Force
    }
    $userLogs = Join-Path $env:LOCALAPPDATA "EqualizerAPO\logs"
    if (Test-Path -LiteralPath $userLogs) {
        foreach ($log in Get-ChildItem -LiteralPath $userLogs -File) {
            Copy-Item -LiteralPath $log.FullName -Destination (Join-Path $SnapshotDirectory "$phase-$($log.Name)") -Force
        }
    }
}

# After --uninstall-endpoint the audio engine rebuilds the endpoint's graph
# while the measurement starts. On 2026-09-18 (run 35300200485, a docs-only
# PR) ll-after-uninstall read -5.68 dB with a normal rmsDb and only the 1 kHz
# bin low: a discontinuity inside the capture window, not a gain change. The
# re-run passed at -0.01 dB. A short settle keeps that race out of a gate that
# now blocks the release.
function Wait-GraphSettle {
    Start-Sleep -Seconds $GraphSettleSeconds
}

function Get-PluginOpenRecord([string] $name, $run) {
    $json = $null
    if ($run.StdOut) {
        $line = ($run.StdOut -split "`n" | Where-Object { $_.Trim().StartsWith("{") } | Select-Object -Last 1)
        if ($line) {
            try { $json = $line | ConvertFrom-Json } catch { Write-Warning "$name returned invalid JSON: $($_.Exception.Message)" }
        }
    }
    $activateMs = Get-JsonField $json "activateMs"
    $initializeMs = Get-JsonField $json "initializeMs"
    $startMs = Get-JsonField $json "startMs"
    $openMs = if ($null -ne $activateMs -and $null -ne $initializeMs -and $null -ne $startMs) {
        [double]$activateMs + [double]$initializeMs + [double]$startMs
    } else { $null }
    return [pscustomobject][ordered]@{
        name = $name
        exitCode = $run.ExitCode
        gainDb = Get-JsonField $json "gainDb"
        activateMs = $activateMs
        initializeMs = $initializeMs
        startMs = $startMs
        firstPacketMs = Get-JsonField $json "firstPacketMs"
        openStartUnixMs = Get-JsonField $json "openStartUnixMs"
        openMs = $openMs
    }
}

function Invoke-PluginCaptureOpen([string] $name, [switch] $Communications) {
    # By connection name, as Measure-Cable does: $endpoints holds bare GUIDs,
    # and IMMDeviceEnumerator::GetDevice wants the full endpoint ID.
    $arguments = @("--capture", $captureConnection, "--render", $renderConnection,
        "--seconds", "1", "--settle", "0.5", "--json")
    if ($Communications) { $arguments += @("--category", "communications") }
    $run = Invoke-ExternalProgram $captureProbe $arguments 120
    return Get-PluginOpenRecord $name $run
}

function Get-OverlappingSlowCount($watchJson, $open) {
    if ($null -eq $watchJson -or $null -eq $open.openStartUnixMs -or $null -eq $open.openMs) { return $null }
    $start = [double]$open.openStartUnixMs
    $end = $start + [double]$open.openMs + 1000.0
    $count = 0
    foreach ($slow in @($watchJson.slow)) {
        if ($null -ne $slow -and $slow.Count -ge 2) {
            $slowStart = [double]$slow[0]
            if ($slowStart -ge $start -and $slowStart -le $end) { $count++ }
        }
    }
    return $count
}

function Invoke-PluginLoadMeasurement([string] $label) {
    # The opens of a real plugin can take tens of seconds each, so the watcher
    # gets a generous ceiling and is stopped through a file after the third open.
    $watchSeconds = 600
    $safeLabel = $label -replace '[^A-Za-z0-9_.-]', '_'
    $watchOut = Join-Path $SnapshotDirectory "plugin-load-$safeLabel-watch.json"
    $watchErr = Join-Path $SnapshotDirectory "plugin-load-$safeLabel-watch.stderr.txt"
    $watchStop = Join-Path $StageRoot "plugin-load-$safeLabel-watch.stop"
    if (Test-Path -LiteralPath $watchStop) { Remove-Item -LiteralPath $watchStop -Force }
    $watchProcess = $null
    $opens = @()
    try {
        $watchProcess = Start-Process -FilePath $captureProbe -ArgumentList @("--render", "`"$renderConnection`"", "--watch-render-opens", "$watchSeconds", "--stop-file", "`"$watchStop`"") `
            -PassThru -NoNewWindow -RedirectStandardOutput $watchOut -RedirectStandardError $watchErr
        Start-Sleep -Seconds 1
        $opens += Invoke-PluginCaptureOpen "open1"
        Start-Sleep -Seconds ($GraphSettleSeconds + 2)
        $opens += Invoke-PluginCaptureOpen "open2"
        Start-Sleep -Seconds ($GraphSettleSeconds + 2)
        $opens += Invoke-PluginCaptureOpen "open3" -Communications
        Start-Sleep -Seconds 2
        Set-Content -LiteralPath $watchStop -Value "stop"
        $watchExited = $watchProcess.WaitForExit(60000)
        if (-not $watchExited) {
            Write-Warning "plugin-load/$label render-open watcher did not stop within 60 seconds of its stop file"
            try { $watchProcess.Kill() } catch {}
            $watchProcess.WaitForExit(5000) | Out-Null
        }
    }
    finally {
        if ($watchProcess -and -not $watchProcess.HasExited) {
            try { $watchProcess.Kill() } catch {}
            $watchProcess.WaitForExit(5000) | Out-Null
        }
    }

    $watchText = Get-Content -LiteralPath $watchOut -Raw -ErrorAction SilentlyContinue
    $watchError = Get-Content -LiteralPath $watchErr -Raw -ErrorAction SilentlyContinue
    if ($watchError) { Write-Host ($watchError.TrimEnd()) }
    $watchJson = $null
    if ($watchText) {
        $watchLine = ($watchText -split "`n" | Where-Object { $_.Trim().StartsWith("{") } | Select-Object -Last 1)
        if ($watchLine) {
            try { $watchJson = $watchLine | ConvertFrom-Json } catch { Write-Warning "plugin-load/$label watcher returned invalid JSON: $($_.Exception.Message)" }
        }
    }

    $watcher = [pscustomobject][ordered]@{
        exitCode = if ($watchProcess -and $watchProcess.HasExited) { $watchProcess.ExitCode } else { -1 }
        cycles = Get-JsonField $watchJson "cycles"
        failed = Get-JsonField $watchJson "failed"
        medianMs = Get-JsonField $watchJson "medianMs"
        worstMs = Get-JsonField $watchJson "worstMs"
        worstAtUnixMs = Get-JsonField $watchJson "worstAtUnixMs"
        open1Slow = if ($opens.Count -ge 1) { Get-OverlappingSlowCount $watchJson $opens[0] } else { $null }
        open2Slow = if ($opens.Count -ge 2) { Get-OverlappingSlowCount $watchJson $opens[1] } else { $null }
        open3Slow = if ($opens.Count -ge 3) { Get-OverlappingSlowCount $watchJson $opens[2] } else { $null }
    }
    Write-Host "plugin-load/$label capture opens:"
    $opens | Format-Table -AutoSize name, exitCode, gainDb, activateMs, initializeMs, startMs, firstPacketMs, openMs | Out-String | Write-Host
    Write-Host ("plugin-load/{0} watcher: cycles {1}, failed {2}, median {3} ms, worst {4} ms at {5}; overlapping slow cycles {6}/{7}/{8}" -f `
        $label, $watcher.cycles, $watcher.failed, $watcher.medianMs, $watcher.worstMs, $watcher.worstAtUnixMs,
        $watcher.open1Slow, $watcher.open2Slow, $watcher.open3Slow)
    return [pscustomobject][ordered]@{ label = $label; opens = $opens; watcher = $watcher }
}

# The fixture's verdict. Open 1 must take the fixture's load time, or the
# audio engine never loaded the plugin and the later opens prove nothing.
# Opens 2 and 3 come after the pipeline was torn down; before the engine kept
# plugins loaded, each of them paid the whole load again (measured on this
# runner: 4.0 s for every open).
function Test-PluginLoadReuse($record) {
    $verdict = Get-PluginLoadReuseVerdict $record $SlowLoadMilliseconds
    foreach ($reason in $verdict.Reasons) { Add-Failure $reason }
}

function Measure-Cable($measurement, [string] $round = "") {
    $noRender = $measurement.PSObject.Properties["NoRender"] -and $measurement.NoRender
    $arguments = @("--capture", $captureConnection, "--json",
        "--expect-gain-db", $measurement.ExpectGainDb.ToString([cultureinfo]::InvariantCulture),
        "--tolerance-db", $measurement.ToleranceDb.ToString([cultureinfo]::InvariantCulture))
    # Something else plays into the cable (the ASIO probe): listen only, and
    # give it a moment to be up before the window opens.
    if ($noRender) { $arguments += @("--no-render", "--settle", "3.5", "--seconds", "2") } else { $arguments += @("--render", $renderConnection) }
    if ($measurement.Category -ne "default") { $arguments += @("--category", $measurement.Category) }
    if ($measurement.Raw) { $arguments += "--raw" }
    $period = if ($measurement.PSObject.Properties["Period"]) { [string]$measurement.Period } else { "" }
    if ($period) { $arguments += @("--period", $period) }
    if ($measurement.PSObject.Properties["HoldDefault"] -and $measurement.HoldDefault) { $arguments += "--hold-default" }
    $run = Invoke-ExternalProgram $captureProbe $arguments 60
    $json = $null
    if ($run.StdOut) {
        $line = ($run.StdOut -split "`n" | Where-Object { $_.Trim().StartsWith("{") } | Select-Object -Last 1)
        if ($line) { $json = $line | ConvertFrom-Json }
    }
    $label = if ($round) { "$round/$($measurement.Name)" } else { $measurement.Name }
    $record = [ordered]@{
        name = $label
        round = $round
        category = $measurement.Category
        raw = $measurement.Raw
        expectGainDb = $measurement.ExpectGainDb
        toleranceDb = $measurement.ToleranceDb
        required = $measurement.Required
        exitCode = $run.ExitCode
        gainDb = if ($json) { $json.gainDb } else { $null }
        toneDb = if ($json) { $json.toneDb } else { $null }
        rmsDb = if ($json) { $json.rmsDb } else { $null }
        silentPackets = if ($json) { $json.silentPackets } else { $null }
        rate = if ($json) { $json.rate } else { $null }
        period = $period
        renderPeriodFrames = Get-JsonField $json "renderPeriodFrames"
        engineDefaultPeriodFrames = Get-JsonField $json "engineDefaultPeriodFrames"
        engineMinPeriodFrames = Get-JsonField $json "engineMinPeriodFrames"
        enginePeriodFrames = Get-JsonField $json "enginePeriodFrames"
        holdEnginePeriodFrames = Get-JsonField $json "holdEnginePeriodFrames"
        smallPeriodAvailable = $null
        passed = $null
        note = $measurement.Note
    }
    $decision = Get-CaptureMeasurementVerdict $record $roundRequired
    $record.passed = $decision.Passed
    $record.smallPeriodAvailable = $decision.SmallPeriodAvailable
    $record.note = $decision.Note
    $summary.measurements += [pscustomobject]$record
    $verdict = $decision.Label
    Write-Host ("measurement {0}: gain {1} dB (expected {2} +- {3}) -> {4}" -f $label, $record.gainDb, $measurement.ExpectGainDb, $measurement.ToleranceDb, $verdict)
    if ($period) {
        Write-Host ("  playback period {0} frames (engine default {1}, min {2}); engine ran at {3}, held stream at {4}" -f $record.renderPeriodFrames, $record.engineDefaultPeriodFrames, $record.engineMinPeriodFrames, $record.enginePeriodFrames, $record.holdEnginePeriodFrames)
    }
    foreach ($reason in $decision.Reasons) { Add-Failure $reason }
    return $record
}

# ---------------------------------------------------------------------------
Write-Phase "audio services"
foreach ($service in @("AudioEndpointBuilder", "AudioSrv")) {
    try { Set-Service -Name $service -StartupType Automatic -ErrorAction Stop } catch { Write-Warning "Set-Service ${service}: $($_.Exception.Message)" }
    try { Start-Service -Name $service -ErrorAction Stop } catch { Write-Warning "Start-Service ${service}: $($_.Exception.Message)" }
}
Get-Service AudioEndpointBuilder, AudioSrv | Format-Table -AutoSize Name, Status | Out-String | Write-Host

# ---------------------------------------------------------------------------
Write-Phase "microphone access"
# Second run on the runner: every capture stream, the probe's and the device
# test's alike, failed with E_ACCESSDENIED. Windows gates microphone access
# per app through the privacy settings, and a server image denies it by
# default. The consent store is what the Settings toggle writes; the machine
# and the user hive both, and the NonPackaged branch that desktop programs
# fall under.
$consentRoots = @(
    "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\CapabilityAccessManager\ConsentStore\microphone",
    "HKCU:\SOFTWARE\Microsoft\Windows\CurrentVersion\CapabilityAccessManager\ConsentStore\microphone"
)
foreach ($root in $consentRoots) {
    foreach ($key in @($root, "$root\NonPackaged")) {
        New-Item -Path $key -Force | Out-Null
        Set-ItemProperty -Path $key -Name Value -Value "Allow" -Type String
    }
}
New-Item -Path "HKLM:\SOFTWARE\Policies\Microsoft\Windows\AppPrivacy" -Force | Out-Null
Set-ItemProperty -Path "HKLM:\SOFTWARE\Policies\Microsoft\Windows\AppPrivacy" -Name LetAppsAccessMicrophone -Value 1 -Type DWord
Write-Host "microphone consent: Allow (machine and user, packaged and desktop)"

# ---------------------------------------------------------------------------
Write-Phase "virtual cable"
$endpoints = Wait-CableEndpoints 1
if ($endpoints) {
    Write-Host "VB-CABLE endpoints already present"
    $summary.driver = "present"
} elseif ($SkipDriverInstall) {
    throw "no VB-CABLE endpoints and -SkipDriverInstall was given"
} else {
    $work = Join-Path ([System.IO.Path]::GetTempPath()) "vbcable-gate"
    New-Item -ItemType Directory -Force -Path $work | Out-Null
    $zip = Join-Path $work "vbcable.zip"
    $attempt = 0
    do {
        $attempt++
        try {
            Invoke-WebRequest -Uri $VbCableUrl -OutFile $zip -UseBasicParsing -TimeoutSec 120
            break
        } catch {
            if ($attempt -ge 3) {
                # This gate blocks the release, so an unreachable download
                # site must not read like a product regression: it gets its
                # own annotation and exit code, and re-running the failed job
                # is the remedy (a re-run also re-runs create-release).
                Write-Host "::error title=capture-gate infrastructure::VB-CABLE could not be downloaded after $attempt attempts ($($_.Exception.Message)). This is not a product failure; re-run the failed job."
                exit $InfrastructureExitCode
            }
            Write-Warning "download attempt $attempt failed: $($_.Exception.Message)"
            Start-Sleep -Seconds 15
        }
    } while ($true)
    $hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash
    if ($hash -ne $VbCableSha256.ToUpperInvariant()) {
        throw "VB-CABLE download hash $hash does not match the pinned $VbCableSha256"
    }
    $unpacked = Join-Path $work "unpacked"
    if (Test-Path $unpacked) { Remove-Item -LiteralPath $unpacked -Recurse -Force }
    Expand-Archive -LiteralPath $zip -DestinationPath $unpacked -Force

    # The driver is signed by its publisher. Trusting the signer in advance is
    # what keeps the "install this device software?" dialog from appearing on
    # a headless runner.
    $catalog = Get-ChildItem -LiteralPath $unpacked -Filter "vbaudio_cable64_win7.cat" -Recurse | Select-Object -First 1
    if ($catalog) {
        $signature = Get-AuthenticodeSignature -LiteralPath $catalog.FullName
        Write-Host "driver catalog signature: $($signature.Status) $($signature.SignerCertificate.Subject)"
        if ($signature.SignerCertificate) {
            $cer = Join-Path $work "vbaudio-signer.cer"
            Export-Certificate -Cert $signature.SignerCertificate -FilePath $cer -Force | Out-Null
            Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\TrustedPublisher | Out-Null
        }
    }

    $setup = Get-ChildItem -LiteralPath $unpacked -Filter "VBCABLE_Setup_x64.exe" -Recurse | Select-Object -First 1
    if (-not $setup) { throw "VBCABLE_Setup_x64.exe not found in the pack" }
    Write-Host "running $($setup.FullName) -i -h"
    $setupRun = Invoke-ExternalProgram $setup.FullName @("-i", "-h") 240 $setup.DirectoryName
    Write-Host "setup exit code $($setupRun.ExitCode)$(if ($setupRun.TimedOut) { ' (timed out)' })"

    foreach ($service in @("AudioEndpointBuilder", "AudioSrv")) {
        try { Start-Service -Name $service -ErrorAction Stop } catch { Write-Warning "Start-Service ${service}: $($_.Exception.Message)" }
    }
    try { Restart-Service -Name AudioEndpointBuilder -Force -ErrorAction Stop } catch { Write-Warning "Restart AudioEndpointBuilder: $($_.Exception.Message)" }
    try { Start-Service -Name AudioSrv -ErrorAction Stop } catch { Write-Warning "Start-Service AudioSrv: $($_.Exception.Message)" }
    $endpoints = Wait-CableEndpoints 90
    if (-not $endpoints) {
        & pnputil /enum-devices /class MEDIA 2>&1 | Out-File -FilePath (Join-Path $SnapshotDirectory "pnputil-media-devices.txt") -Encoding utf8
        $global:LASTEXITCODE = 0
        throw "VB-CABLE produced no active '$renderConnection' / '$captureConnection' endpoints (setup exit $($setupRun.ExitCode))"
    }
    $summary.driver = "installed"
}
$summary.endpoints = [ordered]@{ render = $endpoints.Render; capture = $endpoints.Capture }
# A convolution impulse response is refused at another rate than its
# endpoint's. With the two sides apart, the low-latency and render-tail
# phases once ran without their convolution (PR #599). Impulse responses
# still follow each endpoint's own rate in case setting it did not take.
$cableFormat = [ordered]@{ target = $cableRate; changed = @(); ownershipTaken = [System.Collections.ArrayList]::new(); render = $null; capture = $null; error = $null }
foreach ($side in @(@{ Flow = "Render"; Guid = $endpoints.Render }, @{ Flow = "Capture"; Guid = $endpoints.Capture })) {
    try {
        if (Set-EndpointMixRate $side.Flow $side.Guid $cableRate $cableFormat.ownershipTaken) { $cableFormat.changed += $side.Flow }
    } catch {
        $cableFormat.error = "$($side.Flow): $($_.Exception.Message)"
        Write-Warning "cable format: $($cableFormat.error)"
    }
}
if ($cableFormat.changed.Count -gt 0) {
    try { Restart-Service -Name AudioEndpointBuilder -Force -ErrorAction Stop } catch { Write-Warning "Restart AudioEndpointBuilder: $($_.Exception.Message)" }
    try { Start-Service -Name AudioSrv -ErrorAction Stop } catch { Write-Warning "Start-Service AudioSrv: $($_.Exception.Message)" }
    $endpoints = Wait-CableEndpoints 90
    if (-not $endpoints) { throw "the cable endpoints did not come back after their format was set to $cableRate Hz" }
}
$cableFormat.render = Get-EndpointMixRate "Render" $endpoints.Render
$cableFormat.capture = Get-EndpointMixRate "Capture" $endpoints.Capture
$summary.cableFormat = [pscustomobject]$cableFormat
Write-Host "cable format: playback $($cableFormat.render) Hz, recording $($cableFormat.capture) Hz (changed: $($cableFormat.changed -join ', '))"
if ($cableFormat.render -ne $cableRate -or $cableFormat.capture -ne $cableRate) {
    Write-Warning "the cable is not at $cableRate Hz on both sides; impulse responses follow each endpoint's own rate"
}
Write-Host "render endpoint  $($endpoints.Render)"
Write-Host "capture endpoint $($endpoints.Capture)"
Save-EndpointSnapshot $endpoints.Capture "10-before"

# ---------------------------------------------------------------------------
Write-Phase "stage the product"
$current = Join-Path $StageRoot "current"
if (Test-Path -LiteralPath $current) { Remove-Item -LiteralPath $current -Recurse -Force }
New-Item -ItemType Directory -Force -Path $current | Out-Null
Copy-Item -Path (Join-Path $ArtifactPath "*") -Destination $current -Recurse -Force
foreach ($file in @("EqualizerAPO.dll", "Editor.exe", "DeviceSelector.exe")) {
    if (-not (Test-Path -LiteralPath (Join-Path $current $file))) { throw "artifact lacks $file" }
}
# The product's own install hook: HKLM vocabulary, DisableProtectedAudioDG,
# the ACL the audio engine needs on the tree, DllRegisterServer.
$hook = Invoke-ExternalProgram (Join-Path $current "Editor.exe") @("--veloapp-install") 180 $current
if ($hook.ExitCode -ne 0) { throw "Editor.exe --veloapp-install exited with $($hook.ExitCode)" }
$app = Get-ItemProperty -Path "Registry::HKEY_LOCAL_MACHINE\SOFTWARE\EqualizerAPO"
$configDir = $app.ConfigPath
if (-not $configDir) { throw "the install hook left no ConfigPath" }
New-Item -ItemType Directory -Force -Path $configDir | Out-Null
$configFile = Join-Path $configDir "config.txt"
$config = "Preamp: $($PreampDb.ToString([cultureinfo]::InvariantCulture)) dB`r`n"
Set-GateConfig $config
# The audio engine's copy of the DLL writes its trace to its own temp; that
# file is what tells a capture failure apart from a silent success.
& reg add "HKLM\SOFTWARE\EqualizerAPO" /v EnableTrace /t REG_SZ /d true /f | Out-Null
# The CPU management option changes the power plan from inside the audio
# service, under LOCAL SERVICE. No test process can stand in for that account,
# so the gate turns the option on and reads what the engine said about it.
& reg add "HKLM\SOFTWARE\EqualizerAPO" /v ManageProcessorMinimum /t REG_SZ /d true /f | Out-Null
# The hosted runner is a server image whose power-plan security descriptors give
# the Users group read access only, so the audio service (LOCAL SERVICE, a member
# of Users) cannot write them there: without the grant below the service logged
# 'this account may not change the power plan' (2026-12-11). Client Windows
# grants Users write access (checked on Windows 11: a LOCAL SERVICE task wrote
# the setting), so the product changes no permissions; the runner is brought to
# the client state here.
$floorActiveScheme = ((powercfg /getactivescheme) -replace '^.*?([0-9a-fA-F]{8}-[0-9a-fA-F-]{27}).*$', '$1')
foreach ($floorTarget in @("893dee8e-2bef-41e0-89c6-b55d0929964c", "893dee8e-2bef-41e0-89c6-b55d0929964d", "54533251-82be-4824-96c1-47b60b740d00", $floorActiveScheme, "ActionSetActive", "ActionDefault")) {
    $floorSd = (@(powercfg /getsecuritydescriptor $floorTarget) | Where-Object { $_ -match 'D:' } | Select-Object -First 1)
    if (-not $floorSd) { Write-Host "power SD ${floorTarget}: none read"; continue }
    $floorSd = $floorSd.Trim()
    if ($floorSd -match ';;;LS\)') { Write-Host "power SD ${floorTarget}: already grants LS"; continue }
    $floorNew = [regex]::Replace($floorSd, 'D:(P?)', 'D:$1(A;CI;KRKW;;;LS)', 1)
    & powercfg /setsecuritydescriptor $floorTarget $floorNew | Out-Null
    Write-Host "power SD ${floorTarget}: $floorSd -> exit $LASTEXITCODE"
}
$summary.stage = [ordered]@{ installPath = $app.InstallPath; configPath = $configDir; config = $config.Trim() }
Write-Host "InstallPath $($app.InstallPath)"
Write-Host "ConfigPath  $configDir  ($($config.Trim()))"

# ---------------------------------------------------------------------------
Write-Phase "baseline"
Measure-Cable $measurements[0] | Out-Null

# ---------------------------------------------------------------------------
Write-Phase "the DLL hosted for the capture endpoint (no audio engine)"
$hostRun = Invoke-ExternalProgram $apoHostProbe @("--dll", (Join-Path $current "EqualizerAPO.dll"),
    "--endpoint", $endpoints.Capture, "--json",
    "--expect-gain-db", $PreampDb.ToString([cultureinfo]::InvariantCulture), "--tolerance-db", "0.5") 60
$summary.apoHost = [ordered]@{ exitCode = $hostRun.ExitCode; output = ($hostRun.StdOut + $hostRun.StdErr) }
if ($hostRun.ExitCode -ne 0) {
    Add-Failure "apo-host: EqualizerAPO.dll hosted for the capture endpoint did not apply the preamp (exit $($hostRun.ExitCode))"
}
Invoke-AsanHostRound "apo-host-asan" $PreampDb

# ---------------------------------------------------------------------------
Write-Phase "the DLL hosted for two playback endpoints, one sending to the other (no audio engine)"
$renderEndpoints = @(Get-ActiveRenderEndpoints)
$summary.renderEndpoints = @($renderEndpoints | ForEach-Object { "$($_.Guid) $($_.Connection) ($($_.Device))" })
foreach ($line in $summary.renderEndpoints) { Write-Host "active playback endpoint $line" }
$receiver = $renderEndpoints | Where-Object { $_.Guid -ne $endpoints.Render } | Select-Object -First 1
if ($null -eq $receiver) {
    $summary.sendRound = [ordered]@{ verdict = "skipped"; reason = "the runner shows one active playback endpoint" }
    Write-Host "send-round skipped: the runner shows one active playback endpoint"
}
else {
    # Device: keeps the Send line to the sending instance; the receiver loads
    # the same file and must not try to send to itself.
    $sendConfig = "Device: $($endpoints.Render)`r`nSend: $($receiver.Guid) L=L R=R Compensate=false`r`n"
    Set-GateConfig $sendConfig
    try {
        $sendRun = Invoke-ExternalProgram $apoHostProbe @("--dll", (Join-Path $current "EqualizerAPO.dll"),
            "--endpoint", $endpoints.Render, "--stage", "postmix", "--send-to", $receiver.Guid, "--json",
            "--expect-gain-db", $sendRound.ExpectGainDb.ToString([cultureinfo]::InvariantCulture),
            "--tolerance-db", $sendRound.ToleranceDb.ToString([cultureinfo]::InvariantCulture)) 60
    }
    finally {
        Set-GateConfig $config
    }
    $summary.sendRound = [ordered]@{
        verdict = if ($sendRun.ExitCode -eq 0) { "passed" } else { "failed" }
        receiver = "$($receiver.Guid) $($receiver.Connection) ($($receiver.Device))"
        config = $sendConfig.Trim()
        exitCode = $sendRun.ExitCode
        output = ($sendRun.StdOut + $sendRun.StdErr)
    }
    if ($sendRun.ExitCode -ne 0) {
        Add-Failure "send-round: the receiving instance did not play the sender's tone at $($sendRound.ExpectGainDb) dB (exit $($sendRun.ExitCode))"
    }
}

if ($Phases -contains "rounds") {
    # ---------------------------------------------------------------------------
    foreach ($mode in $installModes) {
        $round = $mode.Name
        $roundRequired = $mode.Required
        $roundRecord = [ordered]@{ mode = $round; install = $null; installMode = $null; uninstall = $null }

        Write-Phase "install the APO on the recording endpoint ($round)"
        $install = Invoke-ExternalProgram (Join-Path $current "DeviceSelector.exe") (@("--install-endpoint", $endpoints.Capture) + $mode.Arguments) 300 $current
        $roundRecord.install = [ordered]@{ exitCode = $install.ExitCode; timedOut = $install.TimedOut }
        Save-EndpointSnapshot $endpoints.Capture "30-$round-installed"
        $roundRecord.installMode = Get-EffectChain "Capture" $endpoints.Capture
        if ($null -ne $roundRecord.installMode) { Write-Host "effect chain now: $($roundRecord.installMode)" }
        if ($install.ExitCode -ne 0 -and $roundRequired) {
            Add-Failure "$round/install: DeviceSelector --install-endpoint exited with $($install.ExitCode) (the device test did not see the APO come up)"
        }
        Copy-Logs "30-$round-installed"

        Write-Phase "measure with the APO ($round)"
        Measure-Cable $measurements[1] $round | Out-Null
        Measure-Cable $measurements[2] $round | Out-Null
        Measure-Cable $measurements[3] $round | Out-Null
        Copy-Logs "40-$round-measured"

        Write-Phase "uninstall ($round)"
        $uninstall = Invoke-ExternalProgram (Join-Path $current "DeviceSelector.exe") @("--uninstall-endpoint", $endpoints.Capture) 180 $current
        $eqLeft = Test-EqClsidLeft "Capture" $endpoints.Capture
        $roundRecord.uninstall = [ordered]@{ exitCode = $uninstall.ExitCode; eqClsidLeft = $eqLeft }
        Save-EndpointSnapshot $endpoints.Capture "50-$round-uninstalled"
        if ($uninstall.ExitCode -ne 0) { Add-Failure "$round/uninstall: DeviceSelector --uninstall-endpoint exited with $($uninstall.ExitCode)" }
        if ($eqLeft) { Add-Failure "$round/uninstall: the endpoint's FxProperties still names an EQ APO CLSID" }
        Wait-GraphSettle
        Measure-Cable $measurements[4] $round | Out-Null
        Copy-Logs "50-$round-uninstalled"
        $summary.rounds += [pscustomobject]$roundRecord
    }
    $roundRequired = $true
} else {
    Write-Phase "rounds: skipped (-Phases)"
    $summary.rounds = @()
}

# ---------------------------------------------------------------------------
if ($Phases -contains "child-chain") {
    $childRecord = [ordered]@{ clsid = $childChain.Clsid; expectGainDb = $childChain.ExpectGainDb; install = $null; apoHost = $null; engineCreatedChild = $null; uninstall = $null }
    $childStage = Join-Path $StageRoot "child"
    $childDll = Join-Path $childStage "TestChildApo.dll"
    $childClassKey = "HKLM:\SOFTWARE\Classes\CLSID\$($childChain.Clsid)"
    $childApoRecord = "Registry::" + ((Get-ApoEndpointContract).CHILD_APO_ROOT -replace '^HKLM\\', 'HKEY_LOCAL_MACHINE\') + "\$($endpoints.Capture)"
    $audiodgLog = "C:\Windows\ServiceProfiles\LocalService\AppData\Local\Temp\EqualizerAPO.log"
    $createdLine = "Successfully created and initialized child APO"
    try {
        Write-Phase "child-chain: register the child effect and install the APO in front of it"
        New-Item -ItemType Directory -Force -Path $childStage | Out-Null
        Copy-Item -LiteralPath $childApoDll -Destination $childDll -Force
        # The fixture has no DllRegisterServer: an in-process COM class needs
        # only this key for CoCreateInstance, and the child is never named in
        # FxProperties, so the audio engine's own APO catalogue is not involved.
        New-Item -Path "$childClassKey\InprocServer32" -Force | Out-Null
        Set-ItemProperty -Path "$childClassKey\InprocServer32" -Name "(default)" -Value $childDll -Type String
        Set-ItemProperty -Path "$childClassKey\InprocServer32" -Name "ThreadingModel" -Value "Both" -Type String

        $install = Invoke-ExternalProgram (Join-Path $current "DeviceSelector.exe") @("--install-endpoint", $endpoints.Capture) 300 $current
        $childRecord.install = [ordered]@{ exitCode = $install.ExitCode; timedOut = $install.TimedOut; effectChain = (Get-EffectChain "Capture" $endpoints.Capture) }
        if ($install.ExitCode -ne 0) { Add-Failure "child-chain/install: DeviceSelector --install-endpoint exited with $($install.ExitCode)" }
        # The cable has no driver effect for the installer to find, so the
        # child goes into the product's own record of the endpoint, the value
        # the DLL reads at Initialize (readApoRuntimeFacts).
        if (-not (Test-Path -LiteralPath $childApoRecord)) {
            Add-Failure "child-chain/install: the install left no record at $childApoRecord"
        }
        else {
            Set-ItemProperty -LiteralPath $childApoRecord -Name (Get-ApoEndpointContract).CHILD_PREMIX_VALUE -Value $childChain.Clsid -Type String
        }
        Save-EndpointSnapshot $endpoints.Capture "60-child-chain-installed"
        # The device test's stream is gone; let the engine drop that graph so
        # the next stream initializes the APO again and reads the record.
        Wait-GraphSettle
        $createdBefore = if (Test-Path -LiteralPath $audiodgLog) { @(Select-String -LiteralPath $audiodgLog -SimpleMatch $createdLine).Count } else { 0 }

        Write-Phase "child-chain: the DLL hosted with its child (no audio engine)"
        $childHost = Invoke-ExternalProgram $apoHostProbe @("--dll", (Join-Path $current "EqualizerAPO.dll"),
            "--endpoint", $endpoints.Capture, "--json",
            "--expect-gain-db", $childChain.ExpectGainDb.ToString([cultureinfo]::InvariantCulture), "--tolerance-db", "0.5") 60
        $childRecord.apoHost = [ordered]@{ exitCode = $childHost.ExitCode; output = ($childHost.StdOut + $childHost.StdErr) }
        if ($childHost.ExitCode -ne 0) {
            Add-Failure "child-chain/apo-host: the hosted DLL did not deliver the preamp and the child's gain, $($childChain.ExpectGainDb) dB (exit $($childHost.ExitCode))"
        }
        Invoke-AsanHostRound "child-chain/apo-host-asan" $childChain.ExpectGainDb

        Write-Phase "child-chain: measure through the audio engine"
        Measure-Cable $childChain "child-chain" | Out-Null
        Copy-Logs "60-child-chain-measured"
        $createdAfter = if (Test-Path -LiteralPath $audiodgLog) { @(Select-String -LiteralPath $audiodgLog -SimpleMatch $createdLine).Count } else { 0 }
        $childRecord.engineCreatedChild = [ordered]@{ log = $audiodgLog; linesBefore = $createdBefore; linesAfter = $createdAfter }
        if ($createdAfter -le $createdBefore) {
            Add-Failure "child-chain/engine: the audio engine's copy of the DLL did not log '$createdLine' while the cable was measured"
        }
    }
    finally {
        Write-Phase "child-chain: uninstall and unregister the child effect"
        $uninstall = Invoke-ExternalProgram (Join-Path $current "DeviceSelector.exe") @("--uninstall-endpoint", $endpoints.Capture) 180 $current
        $eqLeft = Test-EqClsidLeft "Capture" $endpoints.Capture
        $childRecord.uninstall = [ordered]@{ exitCode = $uninstall.ExitCode; eqClsidLeft = $eqLeft; recordLeft = (Test-Path -LiteralPath $childApoRecord) }
        Save-EndpointSnapshot $endpoints.Capture "60-child-chain-uninstalled"
        if ($uninstall.ExitCode -ne 0) { Add-Failure "child-chain/uninstall: DeviceSelector --uninstall-endpoint exited with $($uninstall.ExitCode)" }
        if ($eqLeft) { Add-Failure "child-chain/uninstall: the endpoint's FxProperties still names an EQ APO CLSID" }
        if ($childRecord.uninstall.recordLeft) { Add-Failure "child-chain/uninstall: the product's record of the endpoint is still there" }
        Wait-GraphSettle
        if (Test-Path -LiteralPath $childClassKey) { Remove-Item -LiteralPath $childClassKey -Recurse -Force }
    }
    Measure-Cable $measurements[4] "child-chain" | Out-Null
    Copy-Logs "60-child-chain-uninstalled"
    $summary.childChain = $childRecord
} else {
    Write-Phase "child-chain: skipped (-Phases)"
    $summary.childChain = [ordered]@{ verdict = "skipped"; reason = "-Phases" }
}

# ---------------------------------------------------------------------------
if ($Phases -contains "plugin-load") {
    Write-Phase "plugin-load: a plugin that holds the loader lock while it loads, on the recording endpoint"
    $pluginLoadRecord = [ordered]@{
        verdict = "recorded"
        reason = $null
        fixture = $null
        realPlugin = @()
        install = $null
        uninstall = $null
    }
    $fixtureSource = Join-Path $ProbeDirectory "TestVst2Plugin.dll"
    $fixtureVerdict = Get-GateFileVerdict (Test-Path -LiteralPath $fixtureSource) "plugin-load: TestVst2Plugin.dll is not in the probe directory (the capture-probes artifact lost it)"
    if (-not $fixtureVerdict.Passed) {
        $pluginLoadRecord.verdict = "skipped"
        $pluginLoadRecord.reason = "TestVst2Plugin.dll is not in the probe directory"
        $pluginLoadRecord.fixture = [ordered]@{ verdict = "skipped"; reason = $pluginLoadRecord.reason }
        Add-Failure $fixtureVerdict.Reasons[0]
    }
    else {
        $originalConfig = $null
        $installAttempted = $false
        try {
            $pluginDirectory = Join-Path $StageRoot "plugins"
            New-Item -ItemType Directory -Force -Path $pluginDirectory | Out-Null
            $fixturePath = Join-Path $pluginDirectory "TestVst2Plugin.SlowLoad$SlowLoadMilliseconds.dll"
            Copy-Item -LiteralPath $fixtureSource -Destination $fixturePath -Force

            $installAttempted = $true
            $install = Invoke-ExternalProgram (Join-Path $current "DeviceSelector.exe") @("--install-endpoint", $endpoints.Capture) 300 $current
            $pluginLoadRecord.install = [ordered]@{ exitCode = $install.ExitCode; timedOut = $install.TimedOut }
            Save-EndpointSnapshot $endpoints.Capture "90-plugin-load-installed"
            if ($install.ExitCode -ne 0) {
                Add-Failure "plugin-load/install: DeviceSelector --install-endpoint exited with $($install.ExitCode)"
            }
            # The install's device test builds a pipeline with the old config. If it
            # were still up when the fixture config lands, the APO's config watcher
            # would load (and keep) the plugin before open1, and open1 would read as
            # "the engine never loaded it".
            Wait-GraphSettle

            $originalConfig = [System.IO.File]::ReadAllText($configFile)
            $fixtureConfig = "Preamp: -20 dB`r`nVSTPlugin: Library `"$fixturePath`"`r`n"
            Set-GateConfig $fixtureConfig
            Wait-GraphSettle
            try {
                $pluginLoadRecord.fixture = Invoke-PluginLoadMeasurement "fixture"
                Test-PluginLoadReuse $pluginLoadRecord.fixture
            }
            catch {
                $pluginLoadRecord.fixture = [ordered]@{ verdict = "failed"; reason = $_.Exception.Message }
                Add-Failure "plugin-load/fixture: the measurement did not run: $($_.Exception.Message)"
            }

            if ([string]::IsNullOrWhiteSpace($RealPluginInstallerUrl)) {
                $pluginLoadRecord.realPlugin += [pscustomobject][ordered]@{ verdict = "skipped"; reason = "no real plugin installer URL was supplied" }
            }
            else {
                $realPluginDirectory = Join-Path $StageRoot "real-plugin"
                New-Item -ItemType Directory -Force -Path $realPluginDirectory | Out-Null
                $installer = Join-Path $realPluginDirectory "installer.exe"
                try {
                    Invoke-WebRequest -Uri $RealPluginInstallerUrl -OutFile $installer -UseBasicParsing -TimeoutSec 300
                    $installerHash = (Get-FileHash -LiteralPath $installer -Algorithm SHA256).Hash
                    if ([string]::IsNullOrWhiteSpace($RealPluginInstallerSha256) -or $installerHash -ne $RealPluginInstallerSha256.ToUpperInvariant()) {
                        $pluginLoadRecord.realPlugin += [pscustomobject][ordered]@{
                            verdict = "skipped"
                            reason = "installer hash changed"
                            actualSha256 = $installerHash
                            expectedSha256 = $RealPluginInstallerSha256
                        }
                        Write-Warning "plugin-load/real-plugin skipped: installer hash changed"
                    }
                    else {
                        $installerRun = Invoke-ExternalProgram $installer @("/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/SP-") 300 $realPluginDirectory
                        $pluginLoadRecord.realPlugin += [pscustomobject][ordered]@{
                            label = "installer"
                            exitCode = $installerRun.ExitCode
                            timedOut = $installerRun.TimedOut
                        }
                        if ($installerRun.ExitCode -ne 0) {
                            Write-Warning "plugin-load/real-plugin installer exited with $($installerRun.ExitCode); recording evidence without failing the gate"
                        }
                        foreach ($plugin in @(
                            [pscustomobject]@{ Label = "clear-vst2"; Name = "Clear.dll" },
                            [pscustomobject]@{ Label = "clear-vst3"; Name = "Clear.vst3" }
                        )) {
                            try {
                                $found = Get-ChildItem -LiteralPath "C:\Program Files" -Recurse -Depth 5 -Filter $plugin.Name -ErrorAction SilentlyContinue | Select-Object -First 1
                                if (-not $found) {
                                    $pluginLoadRecord.realPlugin += [pscustomobject][ordered]@{ label = $plugin.Label; verdict = "skipped"; reason = "$($plugin.Name) was not found under C:\Program Files" }
                                    Write-Warning "plugin-load/$($plugin.Label) skipped: $($plugin.Name) was not found"
                                    continue
                                }
                                $realConfig = "Preamp: -20 dB`r`nVSTPlugin: Library `"$($found.FullName)`"`r`n"
                                Set-GateConfig $realConfig
                                Wait-GraphSettle
                                $pluginLoadRecord.realPlugin += Invoke-PluginLoadMeasurement $plugin.Label
                            }
                            catch {
                                $pluginLoadRecord.realPlugin += [pscustomobject][ordered]@{ label = $plugin.Label; verdict = "failed"; reason = $_.Exception.Message }
                                Write-Warning "plugin-load/$($plugin.Label) failed: $($_.Exception.Message)"
                            }
                        }
                    }
                }
                catch {
                    $pluginLoadRecord.realPlugin += [pscustomobject][ordered]@{ verdict = "failed"; reason = $_.Exception.Message }
                    Write-Warning "plugin-load/real-plugin failed: $($_.Exception.Message)"
                }
            }
        }
        catch {
            $pluginLoadRecord.verdict = "failed"
            $pluginLoadRecord.reason = $_.Exception.Message
            if ($null -eq $pluginLoadRecord.fixture) {
                $pluginLoadRecord.fixture = [ordered]@{ verdict = "failed"; reason = $_.Exception.Message }
            }
            Add-Failure "plugin-load: $($_.Exception.Message)"
        }
        finally {
            try { Copy-Logs "90-plugin-load" } catch { Write-Warning "plugin-load could not copy logs: $($_.Exception.Message)" }
            if ($null -ne $originalConfig) {
                try {
                    Set-GateConfig $originalConfig
                }
                catch {
                    $pluginLoadRecord.verdict = "failed"
                    $pluginLoadRecord.reason = "config.txt could not be restored: $($_.Exception.Message)"
                    Add-Failure "plugin-load: config.txt could not be restored: $($_.Exception.Message)"
                }
            }
            if ($installAttempted) {
                try {
                    $uninstall = Invoke-ExternalProgram (Join-Path $current "DeviceSelector.exe") @("--uninstall-endpoint", $endpoints.Capture) 180 $current
                    $pluginLoadRecord.uninstall = [ordered]@{ exitCode = $uninstall.ExitCode; timedOut = $uninstall.TimedOut }
                    if ($uninstall.ExitCode -ne 0) {
                        $pluginLoadRecord.verdict = "failed"
                        $pluginLoadRecord.reason = "capture endpoint uninstall exited with $($uninstall.ExitCode)"
                        Add-Failure "plugin-load/uninstall: DeviceSelector --uninstall-endpoint exited with $($uninstall.ExitCode)"
                    }
                }
                catch {
                    $pluginLoadRecord.verdict = "failed"
                    $pluginLoadRecord.reason = "capture endpoint could not be uninstalled: $($_.Exception.Message)"
                    $pluginLoadRecord.uninstall = [ordered]@{ exitCode = $null; error = $_.Exception.Message }
                    Add-Failure "plugin-load/uninstall: $($_.Exception.Message)"
                }
                finally {
                    try { Wait-GraphSettle } catch { Write-Warning "plugin-load could not wait after uninstall: $($_.Exception.Message)" }
                    try { Save-EndpointSnapshot $endpoints.Capture "90-plugin-load-uninstalled" } catch { Write-Warning "plugin-load could not save the uninstall snapshot: $($_.Exception.Message)" }
                }
            }
        }
    }
    $summary.pluginLoad = [pscustomobject]$pluginLoadRecord
} else {
    Write-Phase "plugin-load: skipped (-Phases)"
    $summary.pluginLoad = [pscustomobject]@{ verdict = "skipped"; reason = "not in -Phases" }
}

# ---------------------------------------------------------------------------
if ($Phases -contains "low-latency") {
    Write-Phase "low-latency: the playback endpoint, a convolution, the engine's smallest period"
    # The impulse response is for the playback endpoint, so it takes that
    # endpoint's rate, not the recording side's the baseline measured.
    $impulseRate = Get-EndpointMixRate "Render" $endpoints.Render
    if (-not $impulseRate) { $impulseRate = $cableRate }
    $impulse = Join-Path $configDir "gate-impulse.wav"
    Write-ImpulseWav $impulse $impulseRate 4096
    $lowLatencyConfig = "Preamp: $($PreampDb.ToString([cultureinfo]::InvariantCulture)) dB`r`nConvolution: gate-impulse.wav`r`n"
    Set-GateConfig $lowLatencyConfig
    $lowLatency = [ordered]@{
        config = $lowLatencyConfig.Trim()
        impulseRate = $impulseRate
        install = $null
        installMode = $null
        uninstall = $null
        lockFrameCounts = @()
        smallPeriodAvailable = $null
    }
    Write-Host "config now: $($lowLatencyConfig.Trim() -replace "`r`n", ' | ') (impulse at $impulseRate Hz)"

    $install = Invoke-ExternalProgram (Join-Path $current "DeviceSelector.exe") @("--install-endpoint", $endpoints.Render) 300 $current
    $lowLatency.install = [ordered]@{ exitCode = $install.ExitCode; timedOut = $install.TimedOut }
    Save-EndpointSnapshot $endpoints.Render "60-low-latency-installed" "Render"
    $lowLatency.installMode = Get-EffectChain "Render" $endpoints.Render
    Write-Host "effect chain now (playback): $($lowLatency.installMode)"
    if ($install.ExitCode -ne 0) {
        Add-Failure "low-latency/install: DeviceSelector --install-endpoint on the playback endpoint exited with $($install.ExitCode)"
    }
    Copy-Logs "60-low-latency-installed"

    Measure-Cable $lowLatencyMeasurements[0] "low-latency" | Out-Null
    Measure-Cable $lowLatencyMeasurements[1] "low-latency" | Out-Null
    Measure-Cable $lowLatencyMeasurements[2] "low-latency" | Out-Null
    Copy-Logs "70-low-latency-measured"
    # Every frame count the audio engine locked the DLL with, in order: the last
    # field of the trace line LockForProcess writes for its input connection.
    $apoLog = "C:\Windows\ServiceProfiles\LocalService\AppData\Local\Temp\EqualizerAPO.log"
    if (Test-Path -LiteralPath $apoLog) {
        $lowLatency.lockFrameCounts = @(Select-String -LiteralPath $apoLog -Pattern "Input format in LockForProcess = \{.*, (\d+) \}" |
            ForEach-Object { [int]$_.Matches[0].Groups[1].Value })
    }
    Write-Host "LockForProcess max frame counts, whole run: $($lowLatency.lockFrameCounts -join ' ')"
    $minRecord = $summary.measurements | Where-Object { $_.name -eq "low-latency/ll-min" } | Select-Object -First 1
    if ($minRecord) { $lowLatency.smallPeriodAvailable = $minRecord.smallPeriodAvailable }

    $uninstall = Invoke-ExternalProgram (Join-Path $current "DeviceSelector.exe") @("--uninstall-endpoint", $endpoints.Render) 180 $current
    $eqLeftRender = Test-EqClsidLeft "Render" $endpoints.Render
    $lowLatency.uninstall = [ordered]@{ exitCode = $uninstall.ExitCode; eqClsidLeft = $eqLeftRender }
    Save-EndpointSnapshot $endpoints.Render "80-low-latency-uninstalled" "Render"
    if ($uninstall.ExitCode -ne 0) { Add-Failure "low-latency/uninstall: DeviceSelector --uninstall-endpoint on the playback endpoint exited with $($uninstall.ExitCode)" }
    if ($eqLeftRender) { Add-Failure "low-latency/uninstall: the playback endpoint's FxProperties still names an EQ APO CLSID" }
    Wait-GraphSettle
    Measure-Cable $lowLatencyMeasurements[3] "low-latency" | Out-Null
    Copy-Logs "80-low-latency-uninstalled"
    Set-GateConfig $config
    $summary.lowLatency = [pscustomobject]$lowLatency
} else {
    Write-Phase "low-latency: skipped (-Phases)"
    $summary.lowLatency = [pscustomobject]@{ verdict = "skipped"; reason = "not in -Phases" }
}

# ---------------------------------------------------------------------------
if ($Phases -contains "asio-entry") {
    Write-Phase "asio-entry: the playback endpoint offered to ASIO applications"
    $asioProbe = Join-Path $ProbeDirectory "AsioProbe.exe"
    $asioRoot = "Registry::HKEY_LOCAL_MACHINE\SOFTWARE\ASIO"
    $asioEntry = [ordered]@{ install = $null; entryName = $null; wrapperClsid = $null; probes = @(); uninstall = $null; entryLeft = $null; recordLeft = $null }
    function Get-EqApoAsioEntries {
        if (-not (Test-Path $asioRoot)) { return @() }
        return @(Get-ChildItem $asioRoot -ErrorAction SilentlyContinue | Where-Object { $_.PSChildName -like "* (EQ APO XT)" })
    }
    $probeVerdict = Get-GateFileVerdict (Test-Path -LiteralPath $asioProbe) "asio-entry: AsioProbe.exe is not in the probe directory"
    if (-not $probeVerdict.Passed) {
        Add-Failure $probeVerdict.Reasons[0]
    } else {
        $install = Invoke-ExternalProgram (Join-Path $current "DeviceSelector.exe") @("--install-endpoint", $endpoints.Render, "--asio-entry") 300 $current
        $asioEntry.install = [ordered]@{ exitCode = $install.ExitCode; timedOut = $install.TimedOut }
        if ($install.ExitCode -ne 0) { Add-Failure "asio-entry/install: DeviceSelector --install-endpoint --asio-entry exited with $($install.ExitCode)" }
        & reg export "HKLM\SOFTWARE\ASIO" (Join-Path $SnapshotDirectory "90-asio-entry-installed-asio.reg") /y 2>$null | Out-Null
        & reg export "HKLM\SOFTWARE\EqualizerAPO\ASIO" (Join-Path $SnapshotDirectory "90-asio-entry-installed-records.reg") /y 2>$null | Out-Null
        $global:LASTEXITCODE = 0
        $entries = @(Get-EqApoAsioEntries)
        if ($entries.Count -ne 1) {
            Add-Failure "asio-entry/install: expected one '(EQ APO XT)' entry under HKLM\SOFTWARE\ASIO, found $($entries.Count)"
        } else {
            $asioEntry.entryName = $entries[0].PSChildName
            $asioEntry.wrapperClsid = (Get-ItemProperty -Path $entries[0].PSPath).CLSID
            Write-Host "ASIO entry: $($asioEntry.entryName) -> $($asioEntry.wrapperClsid)"
            # The probe stands in for the DAW: it activates the registered CLSID
            # through COM, which loads the wrapper DLL from the class tree, which
            # reads its record, opens the cable in exclusive mode and starts the
            # engine host. A sine at -6 dBFS for fourteen seconds; the far side is
            # measured once the stream has been running (the engine host starts
            # cold, config load included, before the device opens).
            #
            # Three buffer sizes, the small one gated. The runner's cable used to
            # signal every 15.9 ms against a 5.8 ms period: the system timer's
            # default 15.6 ms resolution, which nothing on a hosted runner raises.
            # The target asks for 1 ms while it streams, as DAWs do; the larger
            # sizes are recorded as evidence of how this driver behaves.
            # The probe asks for the cable's own rate, the one the recording side
            # runs at; the entry's default is the endpoint's device format.
            # --wrapper none: the entry is driven as the DAW would drive it. A
            # probe wrapper around it (passthrough) used to report its own late
            # and gone counts, not the product's (audit #348 F14).
            $env:PATH = "$current;$env:PATH"
            $asioEntry.probes = @()
            # One probe pass over the registered entry: the tone runs, the far
            # side is measured as $name, and the probe's exit code and text
            # come back for the caller to judge.
            function Invoke-AsioEntryProbe([int] $frames, [string] $name, [bool] $required, $measurement) {
                Write-Host "-- $name, $frames frames"
                $probeOut = [System.IO.Path]::GetTempFileName()
                $probeErr = [System.IO.Path]::GetTempFileName()
                $probeProcess = Start-Process -FilePath $asioProbe -ArgumentList @("--target", "clsid:$($asioEntry.wrapperClsid)", "--wrapper", "none", "--seconds", "25", "--sine", "1000", "--rate", "$impulseRate", "--frames", "$frames") -PassThru -NoNewWindow -RedirectStandardOutput $probeOut -RedirectStandardError $probeErr -WorkingDirectory $current
                # Measure only once the stream runs: the probe prints its latency
                # line after createBuffers and start succeeded. The first probe
                # starts the engine host cold, which on a busy runner took long
                # enough for a fixed wait to open the window before the tone
                # (-23.6 dB read once for that reason, 2405 switches all the same).
                $deadline = (Get-Date).AddSeconds(40)
                $streaming = $false
                while ((Get-Date) -lt $deadline -and -not $probeProcess.HasExited) {
                    $soFar = Get-Content -LiteralPath $probeOut -Raw -ErrorAction SilentlyContinue
                    if ($soFar -and $soFar -match "latency input=") { $streaming = $true; break }
                    Start-Sleep -Milliseconds 250
                }
                if (-not $streaming) { Write-Host "the probe did not report a running stream within 40 s" }
                # The bridge calibration (a dozen events) and its reopen, then settle.
                Start-Sleep -Seconds 2
                $null = Measure-Cable ([pscustomobject]@{ Name = $name; Category = "default"; Raw = $false; ExpectGainDb = $measurement.ExpectGainDb; ToleranceDb = $measurement.ToleranceDb; Required = $required; Note = "$($measurement.Note) ($frames frames)"; NoRender = $true }) "asio-entry"
                $probeProcess.WaitForExit(45000) | Out-Null
                if (-not $probeProcess.HasExited) { try { $probeProcess.Kill() } catch {} }
                $probeText = (Get-Content -LiteralPath $probeOut -Raw -ErrorAction SilentlyContinue) + (Get-Content -LiteralPath $probeErr -Raw -ErrorAction SilentlyContinue)
                Remove-Item -LiteralPath $probeOut, $probeErr -Force -ErrorAction SilentlyContinue
                if ($probeText) { Write-Host ($probeText.TrimEnd()) }
                return [pscustomobject]@{ name = $name; frames = $frames; exitCode = $probeProcess.ExitCode; output = $probeText }
            }
            foreach ($frames in $asioEntryFrames) {
                $required = $frames -eq $asioEntryFrames[0]
                $name = if ($required) { $asioEntryMeasurement.Name } else { "$($asioEntryMeasurement.Name)-$frames" }
                $pass = Invoke-AsioEntryProbe $frames $name $required $asioEntryMeasurement
                $asioEntry.probes += $pass
                if ($pass.exitCode -ne 0 -and $required) { Add-Failure "asio-entry/probe: AsioProbe over the registered entry exited with $($pass.exitCode) at $frames frames" }
            }
            # 64-bit float samples (issue #528). The same command that made the
            # entry turns the option on; it keeps the entry and rewrites its
            # record, which the wrapper DLL reads at the next activation.
            $float64 = [ordered]@{ install = $null; recordValue = $null; reportedType = $null; probeExitCode = $null }
            $float64Install = Invoke-ExternalProgram (Join-Path $current "DeviceSelector.exe") @("--install-endpoint", $endpoints.Render, "--asio-entry", "--asio-float64") 300 $current
            $float64.install = [ordered]@{ exitCode = $float64Install.ExitCode; timedOut = $float64Install.TimedOut }
            if ($float64Install.ExitCode -ne 0) { Add-Failure "asio-entry-float64/install: DeviceSelector --install-endpoint --asio-entry --asio-float64 exited with $($float64Install.ExitCode)" }
            & reg export "HKLM\SOFTWARE\EqualizerAPO\ASIO" (Join-Path $SnapshotDirectory "92-asio-entry-float64-records.reg") /y 2>$null | Out-Null
            $global:LASTEXITCODE = 0
            $float64Record = Get-ItemProperty -Path "Registry::HKEY_LOCAL_MACHINE\SOFTWARE\EqualizerAPO\ASIO\$($asioEntry.wrapperClsid)" -ErrorAction SilentlyContinue
            $float64.recordValue = if ($float64Record -and $float64Record.PSObject.Properties["Float64Samples"]) { [int]$float64Record.Float64Samples } else { $null }
            if ($float64.recordValue -ne 1) { Add-Failure "asio-entry-float64/install: the entry's record holds Float64Samples='$($float64.recordValue)', expected 1" }
            if (@(Get-EqApoAsioEntries).Count -ne 1) { Add-Failure "asio-entry-float64/install: expected the one '(EQ APO XT)' entry to remain, found $(@(Get-EqApoAsioEntries).Count)" }
            $float64Pass = Invoke-AsioEntryProbe ($asioEntryFrames[0]) ($asioEntryFloat64Measurement.Name) $true $asioEntryFloat64Measurement
            $asioEntry.probes += $float64Pass
            $float64.probeExitCode = $float64Pass.exitCode
            if ($float64Pass.exitCode -ne 0) { Add-Failure "asio-entry-float64/probe: AsioProbe over the registered entry exited with $($float64Pass.exitCode)" }
            # The probe prints the type the driver reported for the channel it
            # asked about ("target channels ... type=<n>").
            if ($float64Pass.output -and $float64Pass.output -match "target channels .* type=(?<type>-?\d+)") { $float64.reportedType = [int]$Matches.type }
            if ($float64.reportedType -ne $asioEntryFloat64Measurement.SampleType) {
                Add-Failure "asio-entry-float64/probe: the entry reported sample type '$($float64.reportedType)' to the host, expected $($asioEntryFloat64Measurement.SampleType) (ASIOSTFloat64LSB)"
            }
            $asioEntry.float64 = [pscustomobject]$float64
            # Diagnosis: the same target opened directly (no registration, no
            # engine), which prints the driver's real event interval and how
            # long each period took to serve. Recorded, never gated.
            foreach ($frames in $asioEntryFrames) {
                Write-Host "-- direct target, $frames frames (diagnosis)"
                $diag = Invoke-ExternalProgram $asioProbe @("--target", "wasapi:$($endpoints.Render)", "--wrapper", "static", "--processor", "passthrough", "--seconds", "6", "--sine", "1000", "--rate", "$impulseRate", "--frames", "$frames") 40 $current
                $asioEntry.probes += [pscustomobject]@{ frames = $frames; direct = $true; exitCode = $diag.ExitCode; output = ($diag.StdOut + $diag.StdErr) }
            }
        }
        Copy-Logs "90-asio-entry-measured"

        $uninstall = Invoke-ExternalProgram (Join-Path $current "DeviceSelector.exe") @("--uninstall-endpoint", $endpoints.Render) 180 $current
        $asioEntry.uninstall = [ordered]@{ exitCode = $uninstall.ExitCode }
        if ($uninstall.ExitCode -ne 0) { Add-Failure "asio-entry/uninstall: DeviceSelector --uninstall-endpoint exited with $($uninstall.ExitCode)" }
        $asioEntry.entryLeft = @(Get-EqApoAsioEntries).Count
        $recordRoot = "Registry::HKEY_LOCAL_MACHINE\SOFTWARE\EqualizerAPO\ASIO"
        $asioEntry.recordLeft = if (Test-Path $recordRoot) { @(Get-ChildItem $recordRoot -ErrorAction SilentlyContinue).Count } else { 0 }
        if ($asioEntry.entryLeft -ne 0) { Add-Failure "asio-entry/uninstall: $($asioEntry.entryLeft) '(EQ APO XT)' entries remain under HKLM\SOFTWARE\ASIO" }
        if ($asioEntry.recordLeft -ne 0) { Add-Failure "asio-entry/uninstall: $($asioEntry.recordLeft) wrapper records remain" }
        Copy-Logs "95-asio-entry-uninstalled"
    }
    $summary.asioEntry = [pscustomobject]$asioEntry
} else {
    Write-Phase "asio-entry: skipped (-Phases)"
    $summary.asioEntry = [pscustomobject]@{ verdict = "skipped"; reason = "not in -Phases" }
}

# ---------------------------------------------------------------------------
if ($Phases -contains "render-tail") {
    # Windows calls a playback endpoint's post-mix APO only while a stream
    # plays there. "Allow silent buffer modification" promises that delayed
    # sound plays out; since the fix the engine host keeps a silent stream
    # open while applications play and until the APO reports its output
    # quiet (docs/features/tails.md). The probe plays a short burst into the
    # cable and stops its stream, the way a paused player does, while the
    # cable's recording side is captured; the configuration convolves with a
    # click every 250 ms up to 6.5 s, so a cut tail shows as missing clicks.
    Write-Phase "render-tail: a tail keeps playing after the only application stops"
    $tailRate = Get-EndpointMixRate "Render" $endpoints.Render
    if (-not $tailRate) { $tailRate = $cableRate }
    Write-ClickTrainWav (Join-Path $configDir "gate-clicks.wav") $tailRate $renderTail.ClickSpacingMs $renderTail.LastClickMs
    $tailConfig = "Device: $($endpoints.Render)`r`nConvolution: gate-clicks.wav`r`n"
    Set-GateConfig $tailConfig
    $tail = [ordered]@{ config = $tailConfig.Trim(); rate = $tailRate; install = $null; installMode = $null; runs = @(); uninstall = $null; hostLog = $null }
    $hostExe = Join-Path $current "EqualizerAPOHost.exe"
    function Stop-EngineHost {
        Get-Process -Name "EqualizerAPOHost" -ErrorAction SilentlyContinue | ForEach-Object {
            try { $_.Kill(); $_.WaitForExit(5000) | Out-Null } catch { Write-Warning "stop host $($_.Id): $($_.Exception.Message)" }
        }
    }
    # One probe run and its reading: the 50 ms windows after the stop that
    # still carry a click, and the time of the last one.
    function Invoke-TailRun([string] $scenario, [string] $label) {
        $wav = Join-Path $SnapshotDirectory "render-tail-$label.wav"
        $arguments = @("--render", $renderConnection, "--capture", $captureConnection,
            "--tail-timeline", $scenario, "--lead-ms", "$($renderTail.LeadMs)", "--burst-ms", "$($renderTail.BurstMs)",
            "--tail-seconds", $renderTail.TailSeconds.ToString([cultureinfo]::InvariantCulture), "--wav", $wav, "--json")
        $run = Invoke-ExternalProgram $captureProbe $arguments 60
        $json = $null
        try { $json = ($run.StdOut.Trim() -split "`r?`n")[-1] | ConvertFrom-Json } catch { }
        $record = [ordered]@{ label = $label; scenario = $scenario; exitCode = $run.ExitCode; loudWindows = $null; lastLoudMs = $null; afterRestartLoudWindows = $null; discontinuities = $null }
        if ($json) {
            $windowFrames = [int]($json.rate * 0.05)
            $stopWindow = [math]::Floor(($json.stopFrame - $json.envelopeStartFrame) / $windowFrames)
            $from = $stopWindow + [math]::Ceiling($renderTail.WindowStartMs / 50)
            $to = $stopWindow + [math]::Floor($renderTail.WindowEndMs / 50)
            $loud = 0; $last = $null
            for ($i = $stopWindow; $i -lt $json.envelopeDb.Count; $i++) {
                if ($json.envelopeDb[$i] -gt $renderTail.LoudDb) {
                    if ($i -ge $from -and $i -le $to) { $loud++ }
                    if ($json.restartFrame -lt 0 -or $i -lt [math]::Floor(($json.restartFrame - $json.envelopeStartFrame) / $windowFrames)) { $last = ($i - $stopWindow) * 50 }
                }
            }
            $record.loudWindows = $loud
            $record.lastLoudMs = $last
            $record.discontinuities = $json.discontinuities
            if ($json.restartFrame -ge 0) {
                $restartWindow = [math]::Floor(($json.restartFrame - $json.envelopeStartFrame) / $windowFrames)
                $record.afterRestartLoudWindows = @($json.envelopeDb | Select-Object -Skip $restartWindow | Where-Object { $_ -gt $renderTail.LoudDb }).Count
            }
        } else {
            $record.output = ($run.StdOut + $run.StdErr)
        }
        Write-Host ("{0}: exit {1}, loud windows {2} in [{3}, {4}] ms after the stop, last loud {5} ms, after restart {6}" -f $label, $run.ExitCode, $record.loudWindows, $renderTail.WindowStartMs, $renderTail.WindowEndMs, $record.lastLoudMs, $record.afterRestartLoudWindows)
        return [pscustomobject]$record
    }

    $install = Invoke-ExternalProgram (Join-Path $current "DeviceSelector.exe") @("--install-endpoint", $endpoints.Render, "--allow-silent") 300 $current
    $tail.install = [ordered]@{ exitCode = $install.ExitCode; timedOut = $install.TimedOut; output = ($install.StdOut + $install.StdErr) }
    $tail.installMode = Get-EffectChain "Render" $endpoints.Render
    Save-EndpointSnapshot $endpoints.Render "96-render-tail-installed" "Render"
    Write-Host "effect chain now (playback): $($tail.installMode)"
    if ($install.ExitCode -ne 0) { Add-Failure "render-tail/install: DeviceSelector --install-endpoint --allow-silent on the playback endpoint exited with $($install.ExitCode)" }

    # Evidence without the host: what the audio engine does on its own.
    Stop-EngineHost
    foreach ($scenario in @("alone", "restart", "hold-zeros", "hold-silent", "hold-dither")) {
        $tail.runs += Invoke-TailRun $scenario "without-host-$scenario"
    }
    # The fix: the host the product starts at logon, started here by hand.
    Start-Process -FilePath $hostExe -ArgumentList @("--resident") -WorkingDirectory $current | Out-Null
    Start-Sleep -Seconds 3
    $fixed = Invoke-TailRun "alone" "with-host-alone"
    $tail.runs += $fixed
    $tail.runs += Invoke-TailRun "restart" "with-host-restart"
    if ($fixed.exitCode -ne 0) {
        Add-Failure "render-tail/with-host: CaptureProbe --tail-timeline exited with $($fixed.exitCode)"
    } elseif ($null -eq $fixed.loudWindows -or $fixed.loudWindows -lt $renderTail.MinLoudWindows) {
        Add-Failure "render-tail/with-host: the tail stopped with the application ($($fixed.loudWindows) windows with a click between $($renderTail.WindowStartMs) and $($renderTail.WindowEndMs) ms after the stop, expected at least $($renderTail.MinLoudWindows))"
    }
    Stop-EngineHost
    $hostLog = Join-Path $env:LOCALAPPDATA "EqualizerAPO\logs\EqualizerAPOHost.log"
    if (Test-Path -LiteralPath $hostLog) {
        $tail.hostLog = @(Select-String -LiteralPath $hostLog -Pattern "keepalive" | ForEach-Object { $_.Line })
    }
    Copy-Logs "97-render-tail-measured"

    $uninstall = Invoke-ExternalProgram (Join-Path $current "DeviceSelector.exe") @("--uninstall-endpoint", $endpoints.Render) 180 $current
    $tail.uninstall = [ordered]@{ exitCode = $uninstall.ExitCode; eqClsidLeft = (Test-EqClsidLeft "Render" $endpoints.Render) }
    if ($uninstall.ExitCode -ne 0) { Add-Failure "render-tail/uninstall: DeviceSelector --uninstall-endpoint on the playback endpoint exited with $($uninstall.ExitCode)" }
    Set-GateConfig $config
    $summary.renderTail = [pscustomobject]$tail
} else {
    Write-Phase "render-tail: skipped (-Phases)"
    $summary.renderTail = [pscustomobject]@{ verdict = "skipped"; reason = "not in -Phases" }
}

# ---------------------------------------------------------------------------
if ($Phases -contains "quantization") {
    # What the audio engine does when it turns the float mix into the cable's
    # PCM format, at 24 and at 16 bits, with no APO on either side. A Dither
    # command (#597) is only useful where the engine neither dithers again nor
    # moves a sample that already sits on a PCM step. Recorded, not judged.
    Write-Phase "quantization: the audio engine's float-to-PCM conversion on the cable"
    Add-QuantizationProbeType
    $quant = [ordered]@{ readings = @(); restored = $null; ownershipTaken = [System.Collections.ArrayList]::new(); error = $null }
    $originalBits = [ordered]@{
        Render = (Get-EndpointFormatBits "Render" $endpoints.Render).Bits
        Capture = (Get-EndpointFormatBits "Capture" $endpoints.Capture).Bits
    }
    function Set-CableBits([int] $renderBits, [int] $captureBits) {
        $changed = $false
        foreach ($side in @(@{ Flow = "Render"; Guid = $endpoints.Render; Bits = $renderBits }, @{ Flow = "Capture"; Guid = $endpoints.Capture; Bits = $captureBits })) {
            if (Set-EndpointFormatBits $side.Flow $side.Guid $side.Bits $quant.ownershipTaken) { $changed = $true }
        }
        if ($changed) {
            try { Restart-Service -Name AudioEndpointBuilder -Force -ErrorAction Stop } catch { Write-Warning "Restart AudioEndpointBuilder: $($_.Exception.Message)" }
            try { Start-Service -Name AudioSrv -ErrorAction Stop } catch { Write-Warning "Start-Service AudioSrv: $($_.Exception.Message)" }
            $script:endpoints = Wait-CableEndpoints 90
            if (-not $script:endpoints) { throw "the cable endpoints did not come back after their depth was set to $renderBits/$captureBits bits" }
        }
    }
    try {
        foreach ($q in $quantization.Runs) {
            Set-CableBits $q.Render $q.Capture
            $bits = $q.SignalBits
            $label = "r$($q.Render)$(if ($q.RenderExclusive) { 'x' } else { 's' })-c$($q.Capture)$(if ($q.CaptureExclusive) { 'x' } else { 's' })"
            $shareArguments = @()
            if ($q.RenderExclusive) { $shareArguments += "--render-exclusive" }
            if ($q.CaptureExclusive) { $shareArguments += "--capture-exclusive" }
            $renderFormat = Get-EndpointFormatBits "Render" $endpoints.Render
            $captureFormat = Get-EndpointFormatBits "Capture" $endpoints.Capture
            $raw = Join-Path $SnapshotDirectory "quantization-$label.raw"
            $wav = Join-Path $SnapshotDirectory "quantization-$label.wav"
            [void][QuantizationProbe]::WriteSignal($raw, $renderFormat.Rate, $renderFormat.Channels, $bits)
            $run = Invoke-ExternalProgram $captureProbe (@("--render", $renderConnection, "--capture", $captureConnection,
                "--tail-timeline", "alone", "--burst-raw", $raw, "--lead-ms", "$($quantization.LeadMs)",
                "--tail-seconds", $quantization.TailSeconds.ToString([cultureinfo]::InvariantCulture), "--wav", $wav, "--json") + $shareArguments) 60
            $json = $null
            try { $json = ($run.StdOut.Trim() -split "`r?`n")[-1] | ConvertFrom-Json } catch { }
            $record = [ordered]@{
                label = $label
                renderBits = $q.Render
                captureBits = $q.Capture
                signalBits = $bits
                renderShare = $(if ($q.RenderExclusive) { "exclusive" } else { "shared" })
                captureShare = $(if ($q.CaptureExclusive) { "exclusive" } else { "shared" })
                render = $renderFormat
                capture = $captureFormat
                exitCode = $run.ExitCode
                discontinuities = $(if ($json) { $json.discontinuities } else { $null })
                reading = $null
            }
            if ($run.ExitCode -eq 0 -and (Test-Path -LiteralPath $wav)) {
                $reading = [QuantizationProbe]::Analyze($wav, $bits)
                $record.reading = $reading
                Write-Host ("quantization {0} ({12}-bit steps): tone {1:N2} steps, H2 {2:N1} H3 {3:N1} H5 {4:N1} dB, residual {5:N3} steps rms, sine on grid {6:P1}; +2/3 step -> mean {7:N3} [{8}]; -2/3 step -> mean {9:N3} [{10}]; grid exact {11:P2}" -f `
                    $label, $reading.ToneSteps, $reading.H2Db, $reading.H3Db, $reading.H5Db, $reading.ResidualRmsSteps, $reading.SineOnGrid,
                    $reading.DcPositive.MeanSteps, $reading.DcPositive.Values, $reading.DcNegative.MeanSteps, $reading.DcNegative.Values, $reading.GridExact, $bits)
                Write-Host ("quantization {0} grid: {1}" -f $label, ($reading.GridObserved -join "; "))
                if (-not $reading.MarkerFound -or $reading.Note) { Write-Warning "quantization ${label}: $($reading.Note)" }
            } else {
                Write-Warning "quantization ${label}: CaptureProbe exited with $($run.ExitCode): $($run.StdErr.Trim())"
            }
            $quant.readings += [pscustomobject]$record
        }
    } catch {
        $quant.error = $_.Exception.Message
        Write-Warning "quantization: $($quant.error)"
    }
    try {
        foreach ($side in @(@{ Flow = "Render"; Guid = $endpoints.Render }, @{ Flow = "Capture"; Guid = $endpoints.Capture })) {
            if ($originalBits[$side.Flow]) { [void](Set-EndpointFormatBits $side.Flow $side.Guid $originalBits[$side.Flow] $quant.ownershipTaken) }
        }
        try { Restart-Service -Name AudioEndpointBuilder -Force -ErrorAction Stop } catch { }
        try { Start-Service -Name AudioSrv -ErrorAction Stop } catch { }
        $endpoints = Wait-CableEndpoints 90
        $quant.restored = [ordered]@{ render = (Get-EndpointFormatBits "Render" $endpoints.Render).Bits; capture = (Get-EndpointFormatBits "Capture" $endpoints.Capture).Bits }
    } catch {
        Write-Warning "quantization: restoring the cable's depth: $($_.Exception.Message)"
    }
    $summary.quantization = [pscustomobject]$quant
} else {
    Write-Phase "quantization: skipped (-Phases)"
    $summary.quantization = [pscustomobject]@{ verdict = "skipped"; reason = "not in -Phases" }
}

# ---------------------------------------------------------------------------
Write-Phase "processor-minimum: what the audio service could do with the power plan"
$floorLog = "C:\Windows\ServiceProfiles\LocalService\AppData\Local\Temp\EqualizerAPO.log"
$floorLines = @()
if (Test-Path -LiteralPath $floorLog) {
    # The manager's routine lines are trace output (this gate turns it on).
    $floorLines = @(Select-String -LiteralPath $floorLog -Pattern "Processor minimum" | ForEach-Object { ($_.Line -replace '^.*\): (\(TRACE\) )?', '').Trim() } | Select-Object -Unique)
}
$floorEngineRan = (Test-Path -LiteralPath $floorLog) -and [bool](Select-String -LiteralPath $floorLog -Pattern "Loading configuration" -Quiet)
$floorReady = @($floorLines | Where-Object { $_ -like "Processor minimum management: ready*" }).Count -gt 0
$summary.processorMinimum = [ordered]@{ ready = $floorReady; lines = $floorLines }
$floorLines | ForEach-Object { Write-Host "  $_" }
if (-not $floorEngineRan) {
    # A partial run (-Phases) may never install the APO into the audio service.
    Write-Host "processor-minimum: skipped, no engine ran inside the audio service in this run"
} elseif ($floorReady) {
    Write-Host "processor-minimum: the audio service read the power plan and may write it"
} else {
    # The hosted runner's audio service reported 'ready' on 2026-12-11; a
    # service that cannot manage the setting would leave the option,
    # which is on by default, doing nothing for every user.
    Add-Failure "processor-minimum: the audio service did not report 'ready' ($(if ($floorLines.Count) { $floorLines -join ' | ' } else { 'no line in its log' }))"
}

# ---------------------------------------------------------------------------
Write-Phase "summary"
$summaryPath = Join-Path $SnapshotDirectory "capture-gate.json"
[pscustomobject]$summary | ConvertTo-Json -Depth 8 | Out-File -FilePath $summaryPath -Encoding utf8
$summary.rounds | Format-Table -AutoSize mode, installMode | Out-String | Write-Host
$summary.measurements | Format-Table -AutoSize name, category, raw, period, enginePeriodFrames, expectGainDb, gainDb, passed, required | Out-String | Write-Host
if (-not (Get-CaptureGateVerdict $summary.failures).Passed) {
    Write-Host "capture gate FAILED:"
    $summary.failures | ForEach-Object { Write-Host "  - $_" }
    exit 1
}
Write-Host "capture gate passed: the EQ APO processes the recording endpoint"
exit 0
