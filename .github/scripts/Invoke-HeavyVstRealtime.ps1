<#
.SYNOPSIS
    Measures, on a real audio engine, whether a heavy convolution reverb plug-in
    after a large MultiConvolution makes the EQ APO miss its block deadline.
.DESCRIPTION
    A maintainer heard dropouts with this chain: an upmixer to 7.1.4, a
    22-channel binaural room response (MultiConvolution), the ears summed to
    L R, then a convolution reverb plug-in at Wet 50%. Offline renders on the
    maintainer's PC stayed far inside the 10 ms block, and the playback there
    showed no gap, so the question has to be answered where the audio engine
    runs the APO under its own deadline and the APO's log can be read without
    elevation prompts: a hosted runner.

    The runner gets VB-CABLE, the product staged from a build artifact and
    registered on the cable's playback endpoint (DeviceSelector
    --install-endpoint, the dialog's OK), and EnableTrace. For each variant the
    config is written, the tone is played into the cable for -Seconds with
    Tests/CaptureProbe, and the APO's own block statistics are read from the
    audio engine's log: "Audio blocks ...: N callbacks of 10.00 ms; M took
    longer than the audio they carry (longest X ms ...)". With tracing on the
    APO writes that line for every stream that stops, overruns or not.

    Variants (in order): base (the chain with a Copy upmix and no plug-in),
    base + reverb (Wet 0.5, on L R), upmixer (the upmixer plug-in writing the
    twelve 7.1.4 channels instead of the Copy line), upmixer + reverb (the
    chain the maintainer reported), reverb alone. Both plug-ins are the real
    ones, installed from repository secrets: -ReverbUrl (the HEAVY_REVERB_URL
    secret; the plug-in's author asked that its link not be spread, so no
    workflow file names it, nothing prints it, and no artifact carries it)
    and -UpmixerSource (the ZDOLBI_BINARY secret). A secret's value is an
    http(s) address or base64 text; its bytes may be a zip, an installer or
    the binary itself (Install-SecretPlugin). A variant whose plug-in has no
    secret in this run is skipped. The reverb's default room is small, so
    each generic room category (church, stadium, concert hall) adds two more
    variants with a large room picked from the installed library: the
    upmixer chain with the reverb in that room, and that reverb alone.
    The binaural response is a synthetic one
    of the same size as the maintainer's (22 channels, 2 s): theirs is a
    personal file, and so is the upmixer's saved state (it runs with its
    defaults here).

    The same configs also go through Benchmark offline, with the convolution
    workers adaptive and off (--fanout-fixed 0), which is where the
    maintainer's PC showed the reverb costing 2.5 times more next to the
    workers than alone.

    This is a diagnostic, not a gate: it exits 0 whenever it measured, and 3
    when the runner could not be prepared (driver or plug-in download).
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $WorkspaceRoot,
    [Parameter(Mandatory)] [string] $ArtifactPath,
    [Parameter(Mandatory)] [string] $ProbeDirectory,
    [Parameter(Mandatory)] [string] $SnapshotDirectory,
    [string] $ReverbUrl = $env:HEAVY_REVERB_URL,
    [string] $UpmixerSource = $env:UPMIXER_BINARY,
    # Where plug-in packages unpack; empty = the root of the drive with the
    # most free space (a 5 GB package does not fit everywhere on a runner).
    [string] $PluginWorkRoot,
    [int] $Seconds = 60,
    [string] $StageRoot = "C:\EqualizerAPO-XT-heavy-vst",
    [string] $VbCableUrl = "https://download.vb-audio.com/Download_CABLE/VBCABLE_Driver_Pack43.zip",
    [string] $VbCableSha256 = "66FD0A4D9F4896FF41632B7E3D53892C085C4561F53E8AE8D0F0BC10EEDD1CDD",
    [int] $InfrastructureExitCode = 3
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest
Import-Module (Join-Path $PSScriptRoot "ApoEndpointHarness.psm1") -Force

$renderConnection = "CABLE Input"
$captureConnection = "CABLE Output"
$apoLog = "C:\Windows\ServiceProfiles\LocalService\AppData\Local\Temp\EqualizerAPO.log"
# Where a VST3 installer puts its bundle, for all users and for one user. The
# plug-in is found as the bundle its installer added, so no file here names it.
$vst3Folders = @((Join-Path $env:CommonProgramFiles "VST3"), (Join-Path $env:LOCALAPPDATA "Programs\Common\VST3"))
New-Item -ItemType Directory -Force -Path $SnapshotDirectory | Out-Null
$captureProbe = Join-Path $ProbeDirectory "CaptureProbe.exe"
if (-not (Test-Path -LiteralPath $captureProbe)) { throw "CaptureProbe.exe not found in $ProbeDirectory" }
# The APO's log and Benchmark's output name the plug-in's path. They are
# written here, outside the uploaded folder, and only copies with the path
# replaced reach -SnapshotDirectory (Publish-Diagnostics). A run that fails or
# is cancelled midway therefore uploads nothing that names the plug-in.
$rawDirectory = Join-Path $StageRoot "raw"
New-Item -ItemType Directory -Force -Path $rawDirectory | Out-Null

$summary = [ordered]@{
    runner = [ordered]@{ cores = [Environment]::ProcessorCount; cpu = (Get-CimInstance Win32_Processor | Select-Object -First 1).Name }
    reverb = $null
    realtime = @()
    offline = @()
    notes = @()
}

function Write-Phase([string] $title) { Write-Host ""; Write-Host "== $title" }

function Get-EndpointGuid([string] $flow, [string] $connectionName) {
    $root = "Registry::HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\$flow"
    if (-not (Test-Path $root)) { return $null }
    foreach ($key in Get-ChildItem $root -ErrorAction SilentlyContinue) {
        $properties = Get-ItemProperty -Path "$($key.PSPath)\Properties" -ErrorAction SilentlyContinue
        if ($null -eq $properties) { continue }
        $connection = $properties."{a45c254e-df1c-4efd-8020-67d146a850e0},2"
        $state = (Get-ItemProperty -Path $key.PSPath -Name DeviceState -ErrorAction SilentlyContinue).DeviceState
        if ($connection -eq $connectionName -and [int]$state -eq 1) { return $key.PSChildName }
    }
    return $null
}

function Wait-CableEndpoints([int] $timeoutSeconds) {
    $deadline = (Get-Date).AddSeconds($timeoutSeconds)
    do {
        $render = Get-EndpointGuid "Render" $renderConnection
        $capture = Get-EndpointGuid "Capture" $captureConnection
        if ($render -and $capture) { return [pscustomobject]@{ Render = $render; Capture = $capture } }
        Start-Sleep -Seconds 3
    } while ((Get-Date) -lt $deadline)
    return $null
}

function Get-LogLength {
    if (Test-Path -LiteralPath $apoLog) { return (Get-Item -LiteralPath $apoLog).Length }
    return 0
}

# The block statistics lines the APO wrote after byte offset $from.
$blockLinePattern = 'Audio blocks (?<when>[^:]+): (?<blocks>\d+) callbacks of (?<budget>[\d.]+) ms; (?<over>\d+) took longer than the audio they carry \(longest (?<longest>[\d.]+) ms, for [\d.]+ ms of audio\); (?<late>\d+) began more than 1\.5 block lengths after the previous one \(longest gap (?<gap>[\d.]+) ms\)'
function Get-BlockLines([long] $from) {
    if (-not (Test-Path -LiteralPath $apoLog)) { return @() }
    $stream = [System.IO.File]::Open($apoLog, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, [System.IO.FileShare]::ReadWrite)
    try {
        [void]$stream.Seek($from, [System.IO.SeekOrigin]::Begin)
        $text = (New-Object System.IO.StreamReader($stream)).ReadToEnd()
    } finally { $stream.Dispose() }
    $found = @()
    foreach ($match in [regex]::Matches($text, $blockLinePattern)) {
        $found += [pscustomobject][ordered]@{
            when = $match.Groups["when"].Value
            callbacks = [long]$match.Groups["blocks"].Value
            budgetMs = [double]::Parse($match.Groups["budget"].Value, [cultureinfo]::InvariantCulture)
            overBudget = [long]$match.Groups["over"].Value
            longestMs = [double]::Parse($match.Groups["longest"].Value, [cultureinfo]::InvariantCulture)
            lateStarts = [long]$match.Groups["late"].Value
            longestGapMs = [double]::Parse($match.Groups["gap"].Value, [cultureinfo]::InvariantCulture)
        }
    }
    return $found
}

function Set-Config([string] $configFile, [string] $text) {
    [System.IO.File]::WriteAllText($configFile, $text, (New-Object System.Text.UTF8Encoding($false)))
}

# ---------------------------------------------------------------------------
Write-Phase "runner"
Get-PSDrive -PSProvider FileSystem | ForEach-Object { Write-Host ("drive {0}: free {1:N1} GB" -f $_.Name, ($_.Free / 1GB)) }
Write-Host "cores $($summary.runner.cores), $($summary.runner.cpu)"

Write-Phase "audio services"
foreach ($service in @("AudioEndpointBuilder", "AudioSrv")) {
    try { Set-Service -Name $service -StartupType Automatic -ErrorAction Stop } catch { Write-Warning "Set-Service ${service}: $($_.Exception.Message)" }
    try { Start-Service -Name $service -ErrorAction Stop } catch { Write-Warning "Start-Service ${service}: $($_.Exception.Message)" }
}
# Recording needs microphone consent for desktop apps (the capture gate does the same).
foreach ($root in @("HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\CapabilityAccessManager\ConsentStore\microphone",
                    "HKCU:\SOFTWARE\Microsoft\Windows\CurrentVersion\CapabilityAccessManager\ConsentStore\microphone")) {
    foreach ($key in @($root, "$root\NonPackaged")) {
        New-Item -Path $key -Force | Out-Null
        Set-ItemProperty -Path $key -Name Value -Value "Allow" -Type String
    }
}

# ---------------------------------------------------------------------------
Write-Phase "virtual cable"
$endpoints = Wait-CableEndpoints 1
if (-not $endpoints) {
    $work = Join-Path ([System.IO.Path]::GetTempPath()) "vbcable-heavy"
    New-Item -ItemType Directory -Force -Path $work | Out-Null
    $zip = Join-Path $work "vbcable.zip"
    $attempt = 0
    do {
        $attempt++
        try { Invoke-WebRequest -Uri $VbCableUrl -OutFile $zip -UseBasicParsing -TimeoutSec 120; break }
        catch {
            if ($attempt -ge 3) {
                Write-Host "::error title=heavy-vst infrastructure::VB-CABLE could not be downloaded ($($_.Exception.Message))"
                exit $InfrastructureExitCode
            }
            Start-Sleep -Seconds 15
        }
    } while ($true)
    $hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash
    if ($hash -ne $VbCableSha256.ToUpperInvariant()) { throw "VB-CABLE download hash $hash does not match the pinned $VbCableSha256" }
    $unpacked = Join-Path $work "unpacked"
    Expand-Archive -LiteralPath $zip -DestinationPath $unpacked -Force
    $catalog = Get-ChildItem -LiteralPath $unpacked -Filter "vbaudio_cable64_win7.cat" -Recurse | Select-Object -First 1
    if ($catalog) {
        $signature = Get-AuthenticodeSignature -LiteralPath $catalog.FullName
        if ($signature.SignerCertificate) {
            $cer = Join-Path $work "vbaudio-signer.cer"
            Export-Certificate -Cert $signature.SignerCertificate -FilePath $cer -Force | Out-Null
            Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\TrustedPublisher | Out-Null
        }
    }
    $setup = Get-ChildItem -LiteralPath $unpacked -Filter "VBCABLE_Setup_x64.exe" -Recurse | Select-Object -First 1
    if (-not $setup) { throw "VBCABLE_Setup_x64.exe not found in the pack" }
    $setupRun = Invoke-ExternalProgram $setup.FullName @("-i", "-h") 240 $setup.DirectoryName
    Write-Host "VB-CABLE setup exit code $($setupRun.ExitCode)"
    try { Restart-Service -Name AudioEndpointBuilder -Force -ErrorAction Stop } catch { Write-Warning "Restart AudioEndpointBuilder: $($_.Exception.Message)" }
    try { Start-Service -Name AudioSrv -ErrorAction Stop } catch { Write-Warning "Start-Service AudioSrv: $($_.Exception.Message)" }
    $endpoints = Wait-CableEndpoints 90
    if (-not $endpoints) { throw "VB-CABLE produced no active '$renderConnection' / '$captureConnection' endpoints" }
}
Write-Host "render endpoint  $($endpoints.Render)"
Write-Host "capture endpoint $($endpoints.Capture)"

# ---------------------------------------------------------------------------
Write-Phase "stage the product"
$current = Join-Path $StageRoot "current"
if (Test-Path -LiteralPath $current) { Remove-Item -LiteralPath $current -Recurse -Force }
New-Item -ItemType Directory -Force -Path $current | Out-Null
Copy-Item -Path (Join-Path $ArtifactPath "*") -Destination $current -Recurse -Force
foreach ($file in @("EqualizerAPO.dll", "Editor.exe", "DeviceSelector.exe", "Benchmark.exe")) {
    if (-not (Test-Path -LiteralPath (Join-Path $current $file))) { throw "artifact lacks $file" }
}
$hook = Invoke-ExternalProgram (Join-Path $current "Editor.exe") @("--veloapp-install") 180 $current
if ($hook.ExitCode -ne 0) { throw "Editor.exe --veloapp-install exited with $($hook.ExitCode)" }
$configDir = (Get-ItemProperty -Path "Registry::HKEY_LOCAL_MACHINE\SOFTWARE\EqualizerAPO").ConfigPath
if (-not $configDir) { throw "the install hook left no ConfigPath" }
New-Item -ItemType Directory -Force -Path $configDir | Out-Null
$configFile = Join-Path $configDir "config.txt"
Set-Config $configFile "Preamp: -20 dB`r`n"
& reg add "HKLM\SOFTWARE\EqualizerAPO" /v EnableTrace /t REG_SZ /d true /f | Out-Null
$global:LASTEXITCODE = 0

# The cable's own rate, before any APO: a response at another rate loads as a
# silent convolution and would measure nothing.
$rateProbe = Invoke-ExternalProgram $captureProbe @("--render", $renderConnection, "--capture", $captureConnection, "--seconds", "2", "--json") 60
$rate = 48000
$rateLine = ($rateProbe.StdOut -split "`n" | Where-Object { $_.Trim().StartsWith("{") } | Select-Object -Last 1)
if ($rateLine) {
    $rateJson = $rateLine | ConvertFrom-Json
    if ($rateJson.PSObject.Properties["renderRate"] -and [int]$rateJson.renderRate -gt 0) { $rate = [int]$rateJson.renderRate }
    elseif ($rateJson.PSObject.Properties["rate"] -and [int]$rateJson.rate -gt 0) { $rate = [int]$rateJson.rate }
}
$summary.runner.cableRate = $rate
Write-Host "cable rate $rate Hz"

# ---------------------------------------------------------------------------
Write-Phase "synthetic binaural response (22 channels, 2 s, $rate Hz)"
$brirName = "synthetic_22ch_2s.wav"
$brirPath = Join-Path $configDir $brirName
$generator = Join-Path ([System.IO.Path]::GetTempPath()) "make_brir.py"
@'
import array, math, random, struct, sys
path, channels, rate, seconds = sys.argv[1], 22, int(sys.argv[2]), 2.0
frames = int(rate * seconds)
random.seed(4351)
data = array.array("f", [0.0]) * (frames * channels)
for c in range(channels):
    decay = 6.9 / (seconds * rate) * (0.8 + 0.4 * c / channels)
    for f in range(frames):
        data[f * channels + c] = (random.random() * 2.0 - 1.0) * 0.05 * math.exp(-decay * f)
payload = data.tobytes()
# WAVE_FORMAT_EXTENSIBLE with the IEEE float subformat: the plain float tag is
# not meant for more than two channels.
subformat = struct.pack("<IHH", 3, 0, 0x10) + bytes([0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71])
fmt = struct.pack("<HHIIHHHHI", 0xFFFE, channels, rate, rate * 4 * channels, 4 * channels, 32, 22, 32, 0) + subformat
with open(path, "wb") as out:
    out.write(b"RIFF" + struct.pack("<I", 4 + 8 + len(fmt) + 8 + len(payload)) + b"WAVE")
    out.write(b"fmt " + struct.pack("<I", len(fmt)) + fmt)
    out.write(b"data" + struct.pack("<I", len(payload)) + payload)
'@ | Set-Content -LiteralPath $generator -Encoding ascii
& python $generator $brirPath $rate
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $brirPath)) { throw "could not write the synthetic response" }
Write-Host ("{0}: {1:N1} MB" -f $brirName, ((Get-Item -LiteralPath $brirPath).Length / 1MB))

# The maintainer's chain with its personal parts replaced (see .DESCRIPTION).
$ears = "VFL=0 EFL=1 VFC=2 EFC=3 VFR=4 EFR=5 VSL=6 ESL=7 VSR=8 ESR=9 VBL=10 EBL=11 VBR=12 EBR=13 VTFL=14 ETFL=15 VTFR=16 ETFR=17 VTBL=18 ETBL=19 VTBR=20 ETBR=21"
$chain = @(
    "Preamp: -20 dB",
    "NewChannel: VFL VFR VFC VLFE VBL VBR VSL VSR VTFL VTFR VTBL VTBR",
    "Copy: VFL=L VFR=R VFC=0.5*L+0.5*R VBL=0.7*L VBR=0.7*R VSL=0.7*L VSR=0.7*R VTFL=0.5*L VTFR=0.5*R VTBL=0.5*L VTBR=0.5*R",
    "Copy: VFC=VFC+VLFE",
    "Copy: EFL=VFL EFR=VFR EFC=VFC EBL=VBL EBR=VBR ESL=VSL ESR=VSR ETFL=VTFL ETFR=VTFR ETBL=VTBL ETBR=VTBR",
    "MultiConvolution: $ears $brirName",
    "Copy: L=VFL+VFR+VFC+VBL+VBR+VSL+VSR+VTFL+VTFR+VTBL+VTBR R=EFL+EFR+EFC+EBL+EBR+ESL+ESR+ETFL+ETFR+ETBL+ETBR"
) -join "`r`n"

# ---------------------------------------------------------------------------
function Get-Vst3Bundles {
    return @(foreach ($folder in $vst3Folders) { if (Test-Path -LiteralPath $folder) { Get-ChildItem -LiteralPath $folder -Directory -Filter "*.vst3" | ForEach-Object FullName } })
}

# A share page serves HTML rather than the file. Google Drive's file id goes to
# its direct download host (confirm=t passes the large-file warning), and a
# Dropbox link asks for the file with dl=1. Anything else is used as given.
function Resolve-DownloadAddress([string] $address) {
    if ($address -match '://(drive|docs)\.google\.com/|://drive\.usercontent\.google\.com/') {
        if ($address -match '/file/d/([A-Za-z0-9_-]+)' -or $address -match '[?&]id=([A-Za-z0-9_-]+)') {
            return "https://drive.usercontent.google.com/download?id=$($Matches[1])&export=download&confirm=t"
        }
    }
    if ($address -match '://(www\.)?dropbox\.com/') {
        if ($address -match '([?&])dl=0') { return $address -replace '([?&])dl=0', '${1}dl=1' }
        if ($address -notmatch '[?&]dl=1') { return $address + $(if ($address.Contains('?')) { '&dl=1' } else { '?dl=1' }) }
    }
    return $address
}

function Test-InnoInstaller([string] $path) {
    $file = Get-Item -LiteralPath $path
    if ($file.Length -gt 200MB) { return $false }
    $text = [System.Text.Encoding]::ASCII.GetString([System.IO.File]::ReadAllBytes($path))
    return $text.Contains("Inno Setup")
}

# Installs one plug-in from a secret's value: an http(s) address or base64
# text, whose bytes are a zip, an Inno Setup installer, or the plug-in binary
# itself. A zip may hold an installer (run from where it unpacked, beside its
# data), a .vst3 bundle folder, or a bare binary. Returns the bundle and its
# x86_64-win binary, or $null for an empty secret. Nothing here prints the
# value; the runner masks it as well.
function Install-SecretPlugin([string] $source, [string] $label) {
    if ([string]::IsNullOrWhiteSpace($source)) { return $null }
    $workRoot = $PluginWorkRoot
    if (-not $workRoot) {
        $drive = Get-PSDrive -PSProvider FileSystem | Where-Object { $_.Free -gt 15GB } | Sort-Object Free -Descending | Select-Object -First 1
        if (-not $drive) { Write-Host "::error title=heavy-vst infrastructure::no drive with 15 GB free for the $label package"; exit $InfrastructureExitCode }
        $workRoot = "$($drive.Name):\"
    }
    $work = Join-Path $workRoot "secret-plugin-$label"
    if (Test-Path -LiteralPath $work) { Remove-Item -LiteralPath $work -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $work | Out-Null
    $payload = Join-Path $work "payload.bin"
    $value = $source.Trim()
    if ($value -match '^https?://') {
        # -s keeps the address out of the log; -L follows the host's redirects.
        & curl.exe -s -S -L --retry 3 -A "Mozilla/5.0" -o $payload (Resolve-DownloadAddress $value)
        $global:LASTEXITCODE = 0
    } else {
        try { [System.IO.File]::WriteAllBytes($payload, [Convert]::FromBase64String(($value -replace '\s', ''))) }
        catch { throw "the $label secret is neither an http(s) address nor base64" }
    }
    $size = if (Test-Path -LiteralPath $payload) { (Get-Item -LiteralPath $payload).Length } else { 0 }
    Write-Host ("{0} payload: {1:N1} MB" -f $label, ($size / 1MB))
    if ($size -lt 4KB) { Write-Host "::error title=heavy-vst infrastructure::the $label payload did not download (got $size bytes)"; exit $InfrastructureExitCode }
    $magic = New-Object byte[] 2
    $stream = [System.IO.File]::OpenRead($payload)
    try { [void]$stream.Read($magic, 0, 2) } finally { $stream.Dispose() }
    if ($magic[0] -eq 0x3C) {
        Write-Host "::error title=heavy-vst infrastructure::the $label address served a web page ($size bytes), not a file. Give the secret a direct download address (a Google Drive or Dropbox share link is converted; other hosts need their direct link)."
        exit $InfrastructureExitCode
    }
    $root = Join-Path $work "unpacked"
    New-Item -ItemType Directory -Force -Path $root | Out-Null
    if ($magic[0] -eq 0x50 -and $magic[1] -eq 0x4B) {
        # Windows' own tar (bsdtar): Git's tar, also on the runner's PATH, reads
        # "D:" as a host name.
        & (Join-Path $env:SystemRoot "System32\tar.exe") -xf $payload -C $root
        if ($LASTEXITCODE -ne 0) { throw "tar could not unpack the $label package (exit $LASTEXITCODE)" }
        Remove-Item -LiteralPath $payload -Force
    } elseif ($magic[0] -eq 0x4D -and $magic[1] -eq 0x5A) {
        Move-Item -LiteralPath $payload -Destination (Join-Path $root "payload.exe")
    } else {
        throw "the $label payload is neither a zip nor a Windows binary"
    }

    $bundle = $null
    $installer = Get-ChildItem -LiteralPath $root -Recurse -File -Filter "*.exe" | Where-Object { Test-InnoInstaller $_.FullName } | Select-Object -First 1
    if ($installer) {
        $before = Get-Vst3Bundles
        # The installer's log names the plug-in, so it stays on the runner.
        $run = Invoke-ExternalProgram $installer.FullName @("/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/ALLUSERS", "/LOG=$(Join-Path $work 'install.log')") 1200 $installer.DirectoryName
        Write-Host "$label installer exit code $($run.ExitCode)"
        $bundle = @(Get-Vst3Bundles | Where-Object { $before -notcontains $_ }) | Select-Object -First 1
        if (-not $bundle) { throw "the $label installer added no VST3 bundle to Common Files or the user's VST3 folder" }
    } else {
        $target = Join-Path $StageRoot "plugins\$label.vst3"
        if (Test-Path -LiteralPath $target) { Remove-Item -LiteralPath $target -Recurse -Force }
        $folder = Get-ChildItem -LiteralPath $root -Recurse -Directory -Filter "*.vst3" | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName "Contents\x86_64-win") } | Select-Object -First 1
        if ($folder) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Copy-Item -LiteralPath $folder.FullName -Destination $target -Recurse -Force
        } else {
            $binary = Get-ChildItem -LiteralPath $root -Recurse -File | Where-Object { $_.Extension -in ".vst3", ".dll", ".exe" } | Sort-Object Length -Descending | Select-Object -First 1
            if (-not $binary) { throw "the $label package holds no installer, bundle or binary" }
            $binDir = Join-Path $target "Contents\x86_64-win"
            New-Item -ItemType Directory -Force -Path $binDir | Out-Null
            Copy-Item -LiteralPath $binary.FullName -Destination (Join-Path $binDir "$label.vst3") -Force
        }
        $bundle = $target
    }
    Remove-Item -LiteralPath $root -Recurse -Force -ErrorAction SilentlyContinue
    # The audio engine runs as LOCAL SERVICE; neither a per-user install nor
    # the stage folder is readable to it by default.
    & icacls $bundle /grant "*S-1-5-19:(OI)(CI)RX" /T /Q | Out-Null
    $global:LASTEXITCODE = 0
    $library = Get-ChildItem -LiteralPath (Join-Path $bundle "Contents\x86_64-win") -Filter "*.vst3" -File | Select-Object -First 1 -ExpandProperty FullName
    if (-not $library) { throw "no x86_64-win binary in the $label bundle" }
    $scope = if ($installer -and $bundle.StartsWith($env:CommonProgramFiles, [System.StringComparison]::OrdinalIgnoreCase)) { "installed for all users" }
        elseif ($installer) { "installed for this user (granted to LOCAL SERVICE)" } else { "unpacked into the stage folder" }
    Write-Host "${label}: $scope"
    return [pscustomobject]@{ Bundle = $bundle; Library = $library; Scope = $scope }
}

Write-Phase "plug-ins"
$reverb = Install-SecretPlugin $ReverbUrl "reverb"
$upmixer = Install-SecretPlugin $UpmixerSource "upmixer"
$reverbLibrary = if ($reverb) { $reverb.Library } else { $null }
$reverbBundle = if ($reverb) { $reverb.Bundle } else { $null }
$summary.reverb = if ($reverb) { [ordered]@{ verdict = "installed"; scope = $reverb.Scope } } else { [ordered]@{ verdict = "skipped"; reason = "no HEAVY_REVERB_URL secret (a fork, or the secret is not set)" } }
$summary.upmixer = if ($upmixer) { [ordered]@{ verdict = "installed"; scope = $upmixer.Scope } } else { [ordered]@{ verdict = "skipped"; reason = "no ZDOLBI_BINARY secret" } }
if (-not $reverb) { Write-Host "::notice::the reverb variants are skipped: the HEAVY_REVERB_URL secret is not available to this run" }
if (-not $upmixer) { Write-Host "::notice::the upmixer variants are skipped: the ZDOLBI_BINARY secret is not available to this run" }

# The upmixer chain: the plug-in writes the twelve 7.1.4 channels in place of
# the Copy line (its default state, no ChunkData).
$upmixChain = $null
if ($upmixer) {
    $upmixLine = "VSTPlugin: Library `"$($upmixer.Library)`" Input Stereo InputChannels L,R Output 7.1.4 OutputChannels VFL,VFR,VFC,VLFE,VBL,VBR,VSL,VSR,VTFL,VTFR,VTBL,VTBR"
    $upmixChain =($chain -split "`r`n" | ForEach-Object { if ($_.StartsWith("Copy: VFL=L ")) { $upmixLine } else { $_ } }) -join "`r`n"
}

$variants = @([pscustomobject]@{ Name = "base"; Text = $chain })
$reverbLine = if ($reverbLibrary) { "VSTPlugin: Library `"$reverbLibrary`" Input Stereo Output Stereo InputChannels L,R OutputChannels L,R Wet 0.5" } else { $null }
if ($reverbLine) { $variants += [pscustomobject]@{ Name = "base+reverb"; Text = "$chain`r`n$reverbLine" } }
if ($upmixChain) { $variants += [pscustomobject]@{ Name = "upmixer"; Text = $upmixChain } }
if ($upmixChain -and $reverbLine) { $variants += [pscustomobject]@{ Name = "upmixer+reverb"; Text = "$upmixChain`r`n$reverbLine" } }
if ($reverbLine) { $variants += [pscustomobject]@{ Name = "reverb"; Text = "Preamp: -20 dB`r`n$reverbLine" } }

# Rooms. The reverb's default room is a small one, and a large room means a
# much longer response. Its state, as XT stores it, is: int32 4, float wet in
# percent, the IR library root and the selected room's path inside it (both
# NUL-terminated UTF-8), then 82 constant bytes (decay, flags and JUCE's
# private block, no path). The room is picked from the installed library: for
# each generic category, the true-stereo position with the farthest
# microphone. Tables and logs name the category only.
$roomTail = [Convert]::FromHexString("0000000000000000000000000000000001000000c84200000000000000004a554345507269766174654461746100010142797061737300010103001d000000000000004a5543455072697661746544617461")
function New-ReverbState([string] $libraryRoot, [string] $room, [single] $wetPercent) {
    $memory = New-Object System.IO.MemoryStream
    $writer = New-Object System.IO.BinaryWriter($memory)
    $writer.Write([int32]4)
    $writer.Write($wetPercent)
    $writer.Write([System.Text.Encoding]::UTF8.GetBytes($libraryRoot)); $writer.Write([byte]0)
    $writer.Write([System.Text.Encoding]::UTF8.GetBytes($room)); $writer.Write([byte]0)
    $writer.Write($roomTail)
    $writer.Flush()
    return [Convert]::ToBase64String($memory.ToArray())
}
$roomCategories = [ordered]@{ "church" = "church"; "stadium" = "stadium"; "concert hall" = "concert halls" }
$summary.rooms = @()
if ($reverbBundle) {
    $libraryRoot = Join-Path $reverbBundle "Contents\Resources\Factory IRs"
    $rooms = @()
    foreach ($bulk in Get-ChildItem -LiteralPath $libraryRoot -Filter "*.irbulk" -File -ErrorAction SilentlyContinue) {
        $stream = [System.IO.File]::OpenRead($bulk.FullName)
        try {
            # [long] on both sides: a library file is larger than Int32 allows.
            $head = New-Object byte[] ([int][Math]::Min([long]4MB, [long]$bulk.Length))
            [void]$stream.Read($head, 0, $head.Length)
        } finally { $stream.Dispose() }
        $text = [System.Text.Encoding]::Latin1.GetString($head)
        $rooms += @([regex]::Matches($text, 'ir_ae/[\x20-\x7e]{3,160}?info\.iri2') | ForEach-Object Value)
    }
    $rooms = @($rooms | Sort-Object -Unique)
    Write-Host "reverb library: $($rooms.Count) rooms"
    foreach ($label in $roomCategories.Keys) {
        $category = $roomCategories[$label]
        $room = $rooms | Where-Object { $_ -like "*/$category/*" -and $_ -like "* s-s/info.iri2" } |
            Sort-Object @{ Expression = { if ($_ -match '/([0-9.]+)m[^/]*/info\.iri2$') { [double]$Matches[1] } else { 0.0 } }; Descending = $true }, @{ Expression = { $_ } } |
            Select-Object -First 1
        if (-not $room) { Write-Host "no true-stereo $label room in the library"; continue }
        $distance = if ($room -match '/([0-9.]+)m[^/]*/info\.iri2$') { "$($Matches[1]) m" } else { "?" }
        $summary.rooms += [pscustomobject]@{ label = $label; microphone = $distance }
        Write-Host "room for '$label': the farthest true-stereo position, microphone at $distance"
        $roomLine = "VSTPlugin: Library `"$reverbLibrary`" Input Stereo Output Stereo InputChannels L,R OutputChannels L,R ChunkData `"$(New-ReverbState $libraryRoot $room 50)`""
        $front = if ($upmixChain) { "upmixer" } else { "base" }
        $frontChain = if ($upmixChain) { $upmixChain } else { $chain }
        $slug = $label -replace ' ', '-'
        $variants += [pscustomobject]@{ Name = "$front+reverb-$slug"; Text = "$frontChain`r`n$roomLine" }
        $variants += [pscustomobject]@{ Name = "reverb-$slug"; Text = "Preamp: -20 dB`r`n$roomLine" }
    }
}

function Publish-Diagnostics {
    $names = @()
    if ($reverbBundle) {
        $leaf = Split-Path -Leaf $reverbBundle
        $names = @($reverbBundle, $leaf, [System.IO.Path]::GetFileNameWithoutExtension($leaf)) | Sort-Object Length -Descending
    }
    foreach ($file in Get-ChildItem -LiteralPath $rawDirectory -File -ErrorAction SilentlyContinue) {
        $text = [System.IO.File]::ReadAllText($file.FullName)
        foreach ($name in $names) { $text = [regex]::Replace($text, [regex]::Escape($name), "<reverb>", [System.Text.RegularExpressions.RegexOptions]::IgnoreCase) }
        [System.IO.File]::WriteAllText((Join-Path $SnapshotDirectory $file.Name), $text, (New-Object System.Text.UTF8Encoding($false)))
    }
}

# Everything from here writes raw files; the finally block publishes their
# cleaned copies whether the measurements finish or throw.
try {
# ---------------------------------------------------------------------------
Write-Phase "install the APO on the cable's playback endpoint"
$install = Invoke-ExternalProgram (Join-Path $current "DeviceSelector.exe") @("--install-endpoint", $endpoints.Render) 300 $current
Write-Host "DeviceSelector --install-endpoint exit code $($install.ExitCode)"
if ($install.ExitCode -ne 0) { throw "DeviceSelector --install-endpoint on the playback endpoint exited with $($install.ExitCode)" }
Start-Sleep -Seconds 3

# ---------------------------------------------------------------------------
foreach ($variant in $variants) {
    Write-Phase "real time: $($variant.Name) ($Seconds s)"
    Set-Config $configFile "$($variant.Text)`r`n"
    # The engine reloads on the change; give it the time a plug-in load and a
    # 2 s response take, and start counting after that load's own line.
    Start-Sleep -Seconds 8
    $offset = Get-LogLength
    $audiodg = Get-Process audiodg -ErrorAction SilentlyContinue | Select-Object -First 1
    $cpuBefore = if ($audiodg) { $audiodg.TotalProcessorTime.TotalSeconds } else { 0 }
    $wallBefore = Get-Date
    $probe = Invoke-ExternalProgram $captureProbe @("--render", $renderConnection, "--capture", $captureConnection,
        "--seconds", "$Seconds", "--json") ($Seconds + 90)
    $wall = ((Get-Date) - $wallBefore).TotalSeconds
    $cpu = if ($audiodg -and -not $audiodg.HasExited) { (Get-Process -Id $audiodg.Id).TotalProcessorTime.TotalSeconds - $cpuBefore } else { $null }
    $json = $null
    $line = ($probe.StdOut -split "`n" | Where-Object { $_.Trim().StartsWith("{") } | Select-Object -Last 1)
    if ($line) { try { $json = $line | ConvertFrom-Json } catch { } }
    # The stream's own line comes when the engine stops the stream; when it
    # does not within 20 s, a rewrite of the same config makes the APO report
    # the interval at the reload instead.
    $lines = @()
    $deadline = (Get-Date).AddSeconds(20)
    do { Start-Sleep -Seconds 2; $lines = @(Get-BlockLines $offset) } while ($lines.Count -eq 0 -and (Get-Date) -lt $deadline)
    if ($lines.Count -eq 0) {
        Set-Config $configFile "$($variant.Text)`r`n"
        Start-Sleep -Seconds 6
        $lines = @(Get-BlockLines $offset)
    }
    $worst = $lines | Sort-Object overBudget, longestMs -Descending | Select-Object -First 1
    $record = [ordered]@{
        variant = $variant.Name
        probeExit = $probe.ExitCode
        gainDb = if ($json) { $json.gainDb } else { $null }
        silentPackets = if ($json) { $json.silentPackets } else { $null }
        audiodgCpuPercent = if ($null -ne $cpu -and $wall -gt 0) { [math]::Round(100 * $cpu / $wall, 1) } else { $null }
        callbacks = if ($worst) { $worst.callbacks } else { $null }
        overBudget = if ($worst) { $worst.overBudget } else { $null }
        longestMs = if ($worst) { $worst.longestMs } else { $null }
        lateStarts = if ($worst) { $worst.lateStarts } else { $null }
        lines = $lines
    }
    $summary.realtime += [pscustomobject]$record
    Write-Host ("{0}: {1} callbacks, {2} over the {3} ms block (longest {4} ms), audiodg {5}% of one core, gain {6} dB, probe exit {7}" -f `
        $variant.Name, $record.callbacks, $record.overBudget, $(if ($worst) { $worst.budgetMs } else { "?" }), $record.longestMs, $record.audiodgCpuPercent, $record.gainDb, $record.probeExit)
    foreach ($l in $lines) { Write-Host ("  line '{0}': {1} callbacks, {2} over, longest {3} ms, {4} late starts" -f $l.when, $l.callbacks, $l.overBudget, $l.longestMs, $l.lateStarts) }
}
Set-Config $configFile "Preamp: -20 dB`r`n"
Start-Sleep -Seconds 3
if (Test-Path -LiteralPath $apoLog) { Copy-Item -LiteralPath $apoLog -Destination (Join-Path $rawDirectory "audiodg-EqualizerAPO.log") -Force }

# ---------------------------------------------------------------------------
$offlineConfig = Join-Path $StageRoot "offline-config"
New-Item -ItemType Directory -Force -Path $offlineConfig | Out-Null
Copy-Item -LiteralPath $brirPath -Destination (Join-Path $offlineConfig $brirName) -Force
$bench = Join-Path $current "Benchmark.exe"
foreach ($variant in $variants) {
    foreach ($fanout in @("adaptive", "off")) {
        Write-Phase "offline: $($variant.Name), convolution workers $fanout"
        Set-Config (Join-Path $offlineConfig "config.txt") "$($variant.Text)`r`n"
        $csv = Join-Path $rawDirectory ("offline-{0}-{1}.csv" -f ($variant.Name -replace '\+', '-'), $fanout)
        $arguments = @("--config-path", "`"$offlineConfig`"", "-r", "$rate", "-c", "2", "-l", "30", "--batchsize", "$([int]($rate / 100))", "--dump-batches", "`"$csv`"", "--nopause")
        if ($fanout -eq "off") { $arguments += @("--fanout-fixed", "0") }
        $stdoutFile = Join-Path $rawDirectory ("offline-{0}-{1}.txt" -f ($variant.Name -replace '\+', '-'), $fanout)
        # Benchmark reports a plug-in's latency on stderr with its path, so both
        # streams go to files rather than to the public job log.
        $process = Start-Process -FilePath $bench -ArgumentList $arguments -WorkingDirectory $current -NoNewWindow -PassThru `
            -RedirectStandardOutput $stdoutFile -RedirectStandardError ($stdoutFile -replace '\.txt$', '.err.txt')
        # Holding the handle keeps the exited process's CPU time readable.
        $null = $process.Handle
        $process.WaitForExit()
        $processCpu = $process.TotalProcessorTime.TotalSeconds
        $times = @()
        if (Test-Path -LiteralPath $csv) {
            $times = @(Get-Content -LiteralPath $csv | ForEach-Object { $parts = $_ -split ","; if ($parts.Count -ge 2) { $v = 0.0; if ([double]::TryParse($parts[1], [System.Globalization.NumberStyles]::Float, [cultureinfo]::InvariantCulture, [ref]$v)) { $v * 1000.0 } } })
        }
        $sorted = @($times | Sort-Object)
        $record = [ordered]@{
            variant = $variant.Name
            workers = $fanout
            exitCode = $process.ExitCode
            blocks = $sorted.Count
            medianMs = if ($sorted.Count) { [math]::Round($sorted[[int]($sorted.Count / 2)], 3) } else { $null }
            p99Ms = if ($sorted.Count) { [math]::Round($sorted[[int]($sorted.Count * 0.99)], 3) } else { $null }
            maxMs = if ($sorted.Count) { [math]::Round($sorted[-1], 3) } else { $null }
            over10ms = @($sorted | Where-Object { $_ -gt 10.0 }).Count
            processCpuSeconds = [math]::Round($processCpu, 2)
        }
        $summary.offline += [pscustomobject]$record
        Write-Host ("{0}, workers {1}: median {2} ms, p99 {3} ms, max {4} ms, {5} blocks over 10 ms; process CPU {6} s for 30 s of audio" -f `
            $record.variant, $fanout, $record.medianMs, $record.p99Ms, $record.maxMs, $record.over10ms, $record.processCpuSeconds)
    }
}
} finally {
    if (Test-Path -LiteralPath $apoLog) { Copy-Item -LiteralPath $apoLog -Destination (Join-Path $rawDirectory "audiodg-EqualizerAPO.log") -Force -ErrorAction SilentlyContinue }
    Publish-Diagnostics
}

# ---------------------------------------------------------------------------
$summary | ConvertTo-Json -Depth 6 | Out-File -FilePath (Join-Path $SnapshotDirectory "summary.json") -Encoding utf8
if ($env:GITHUB_STEP_SUMMARY) {
    $md = @("## Heavy VST real-time check", "",
        "Runner: $($summary.runner.cores) cores, $($summary.runner.cpu). Reverb: $($summary.reverb.verdict).", "",
        "### Real time ($Seconds s per variant, the APO's own block statistics)", "",
        "| Variant | Callbacks | Over the block | Longest (ms) | Late starts | audiodg (% of one core) | Gain (dB) |",
        "|---|---|---|---|---|---|---|")
    foreach ($r in $summary.realtime) { $md += "| $($r.variant) | $($r.callbacks) | $($r.overBudget) | $($r.longestMs) | $($r.lateStarts) | $($r.audiodgCpuPercent) | $($r.gainDb) |" }
    $md += @("", "### Offline (Benchmark, 480-frame blocks, 30 s)", "",
        "| Variant | Workers | Median (ms) | p99 (ms) | Max (ms) | Blocks over 10 ms | Process CPU (s) |",
        "|---|---|---|---|---|---|---|")
    foreach ($r in $summary.offline) { $md += "| $($r.variant) | $($r.workers) | $($r.medianMs) | $($r.p99Ms) | $($r.maxMs) | $($r.over10ms) | $($r.processCpuSeconds) |" }
    $md -join "`n" | Out-File -FilePath $env:GITHUB_STEP_SUMMARY -Append -Encoding utf8
}
exit 0
