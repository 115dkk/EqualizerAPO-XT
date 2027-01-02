Set-StrictMode -Version Latest

function Get-ApoEndpointContract {
    [CmdletBinding()]
    param()

    [ordered]@{
        EQ_PREMIX_GUID        = "{EACD2258-FCAC-4FF4-B36D-419E924A6D79}"
        EQ_POSTMIX_GUID       = "{EC1CC9CE-FAED-4822-828A-82A81A6F018F}"
        FX_LFX                = "{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},1"
        FX_GFX                = "{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},2"
        FX_SFX                = "{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},5"
        FX_MFX                = "{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},6"
        FX_EFX                = "{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},7"
        DEVICE_FRIENDLY_VALUE = "{b3f8fa53-0004-438e-9003-51a46e139bfc},6"
        MMDEVICES_ROOT        = "HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio"
        CHILD_APO_ROOT        = "HKLM\SOFTWARE\EqualizerAPO\Child APOs"
        CHILD_PREMIX_VALUE    = "PreMixChild"
    }
}

function Export-ApoEndpointContract {
    [CmdletBinding()]
    param([Parameter(Mandatory)] [string] $GitHubEnvironmentPath)

    foreach ($entry in (Get-ApoEndpointContract).GetEnumerator()) {
        "$($entry.Key)=$($entry.Value)" |
            Out-File -FilePath $GitHubEnvironmentPath -Append -Encoding utf8
    }
}

function Get-ApoFxValueNames {
    $contract = Get-ApoEndpointContract
    @($contract.FX_LFX, $contract.FX_GFX, $contract.FX_SFX,
        $contract.FX_MFX, $contract.FX_EFX)
}

# The five effect slots by their short names, in install order. The capture
# gate spelled this table out twice (audit #348 F23).
function Get-ApoFxSlots {
    $contract = Get-ApoEndpointContract
    [ordered]@{
        LFX = $contract.FX_LFX
        GFX = $contract.FX_GFX
        SFX = $contract.FX_SFX
        MFX = $contract.FX_MFX
        EFX = $contract.FX_EFX
    }
}

# An endpoint's FxProperties values, or $null when the key is absent.
function Get-ApoFxProperties {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)] [ValidateSet("Render", "Capture")] [string] $Flow,
        [Parameter(Mandatory)] [string] $EndpointGuid
    )

    $root = (Get-ApoEndpointContract).MMDEVICES_ROOT -replace '^HKLM\\', 'HKEY_LOCAL_MACHINE\'
    Get-ItemProperty -Path "Registry::$root\$Flow\$EndpointGuid\FxProperties" -ErrorAction SilentlyContinue
}

# The effect chain an FxProperties value set names, as "LFX=... GFX=...";
# empty slots are left out.
function Format-ApoEffectChain {
    [CmdletBinding()]
    param([Parameter(Mandatory)] [AllowNull()] $FxProperties)

    if ($null -eq $FxProperties) { return $null }
    $slots = @()
    foreach ($slot in (Get-ApoFxSlots).GetEnumerator()) {
        $property = $FxProperties.PSObject.Properties[$slot.Value]
        if ($property -and $property.Value) { $slots += "$($slot.Key)=$($property.Value)" }
    }
    return ($slots -join " ")
}

# Whether any FxProperties value still names one of the EQ APO's CLSIDs.
function Test-ApoEqClsid {
    [CmdletBinding()]
    param([Parameter(Mandatory)] [AllowNull()] $FxProperties)

    if ($null -eq $FxProperties) { return $false }
    $contract = Get-ApoEndpointContract
    $clsids = @($contract.EQ_PREMIX_GUID, $contract.EQ_POSTMIX_GUID) |
        ForEach-Object { $_.Trim('{', '}') }
    foreach ($property in $FxProperties.PSObject.Properties) {
        foreach ($clsid in $clsids) {
            if ("$($property.Value)" -match [regex]::Escape($clsid)) { return $true }
        }
    }
    return $false
}

# Audit #422 T4: shared by the gate scripts of this family.
# Runs a program, waits (with a deadline), and returns exit code and output.
# GUI-subsystem programs (DeviceSelector) print to the console they attach
# to and to their log; their stdout here is often empty, and their exit code
# is the verdict.
# The live-audio checks find the virtual cable's endpoints by the connection
# name the driver gives them. Two scripts carried the same lookup and the same
# wait (TECH_DEBT_AUDIT TD-108).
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

function Wait-EndpointPair {
    param(
        [Parameter(Mandatory)] [string] $RenderConnection,
        [Parameter(Mandatory)] [string] $CaptureConnection,
        [Parameter(Mandatory)] [int] $TimeoutSeconds,
        [int] $PollSeconds = 3
    )
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    do {
        $render = Get-EndpointGuid "Render" $RenderConnection
        $capture = Get-EndpointGuid "Capture" $CaptureConnection
        if ($render -and $capture) {
            return [pscustomobject]@{ Render = $render; Capture = $capture }
        }
        Start-Sleep -Seconds $PollSeconds
    } while ((Get-Date) -lt $deadline)
    return $null
}

# The job's GitHub token, under both names a step may be given it by.
$script:JobCredentialVariables = @("GH_TOKEN", "GITHUB_TOKEN")

function Invoke-WithoutJobCredentials([scriptblock] $Action) {
    <#
    .SYNOPSIS
        Runs a block with the job's GitHub token taken out of this process's
        environment, and puts it back afterwards.

    .DESCRIPTION
        A child process inherits the environment of the moment it is
        started. The programs the checks start are installers, the product
        and probes, some of them third-party, and none needs the token; in
        the release job that token can write (TECH_DEBT_AUDIT TD-114,
        audit #566). Downloads that do need it (gh) run outside the block.
    #>
    $withheld = @{}
    foreach ($name in $script:JobCredentialVariables) {
        $value = [Environment]::GetEnvironmentVariable($name)
        if ($null -ne $value) {
            $withheld[$name] = $value
            [Environment]::SetEnvironmentVariable($name, $null)
        }
    }
    try { & $Action }
    finally {
        foreach ($name in $withheld.Keys) { [Environment]::SetEnvironmentVariable($name, $withheld[$name]) }
    }
}

function Invoke-ExternalProgram([string] $file, [string[]] $arguments, [int] $timeoutSeconds, [string] $workingDirectory) {
    $stdout = [System.IO.Path]::GetTempFileName()
    $stderr = [System.IO.Path]::GetTempFileName()
    $quoted = @($arguments | ForEach-Object {
        if ($_ -match '[\s"]') { '"' + ($_ -replace '"', '\"') + '"' } else { $_ }
    })
    $startArgs = @{
        FilePath = $file
        ArgumentList = $quoted
        PassThru = $true
        NoNewWindow = $true
        RedirectStandardOutput = $stdout
        RedirectStandardError = $stderr
    }
    if ($workingDirectory) { $startArgs.WorkingDirectory = $workingDirectory }
    try {
        $process = Invoke-WithoutJobCredentials { Start-Process @startArgs -ErrorAction Stop }
    } catch {
        Remove-Item -LiteralPath $stdout, $stderr -Force -ErrorAction SilentlyContinue
        throw
    }
    $exited = $process.WaitForExit($timeoutSeconds * 1000)
    if (-not $exited) {
        Write-Warning "$file did not exit within ${timeoutSeconds}s; killing it"
        try { $process.Kill() } catch {}
        $process.WaitForExit(5000) | Out-Null
    }
    $result = [pscustomobject]@{
        ExitCode = if ($exited) { $process.ExitCode } else { -1 }
        StdOut = (Get-Content -LiteralPath $stdout -Raw -ErrorAction SilentlyContinue)
        StdErr = (Get-Content -LiteralPath $stderr -Raw -ErrorAction SilentlyContinue)
        TimedOut = -not $exited
    }
    Remove-Item -LiteralPath $stdout, $stderr -Force -ErrorAction SilentlyContinue
    if ($result.StdErr) { Write-Host ($result.StdErr.TrimEnd()) }
    if ($result.StdOut) { Write-Host ($result.StdOut.TrimEnd()) }
    return $result
}

function Get-ApoLogPath {
    Join-Path $env:SystemRoot "ServiceProfiles\LocalService\AppData\Local\Temp\EqualizerAPO.log"
}

function Get-CableSettings([string] $Url, [string] $Sha256) {
    $pin = (Import-PowerShellDataFile (Join-Path $PSScriptRoot "..\simd-variants.psd1")).Shared.VbCable
    if (-not $Url) { $Url = $pin.Url }
    if (-not $Sha256) { $Sha256 = $pin.Sha256 }
    [pscustomobject]@{ Url = $Url; Sha256 = $Sha256; Render = "CABLE Input"; Capture = "CABLE Output" }
}

function Wait-CableEndpoints($Cable, [int] $TimeoutSeconds) {
    Wait-EndpointPair -RenderConnection $Cable.Render -CaptureConnection $Cable.Capture -TimeoutSeconds $TimeoutSeconds
}

function Initialize-ApoCable {
    param(
        [Parameter(Mandatory)] $Cable,
        [Parameter(Mandatory)] [string] $Gate,
        [Parameter(Mandatory)] [int] $InfrastructureExitCode,
        [switch] $SkipDriverInstall,
        [switch] $SetMicrophonePolicy,
        [string] $SnapshotDirectory
    )
    foreach ($service in @("AudioEndpointBuilder", "AudioSrv")) {
        try { Set-Service -Name $service -StartupType Automatic -ErrorAction Stop } catch { Write-Warning "Set-Service ${service}: $($_.Exception.Message)" }
        try { Start-Service -Name $service -ErrorAction Stop } catch { Write-Warning "Start-Service ${service}: $($_.Exception.Message)" }
    }
    Get-Service AudioEndpointBuilder, AudioSrv | Format-Table -AutoSize Name, Status | Out-String | Write-Host

    # Server images deny desktop capture by default.
    foreach ($hive in "HKLM", "HKCU") {
        $root = "${hive}:\SOFTWARE\Microsoft\Windows\CurrentVersion\CapabilityAccessManager\ConsentStore\microphone"
        foreach ($key in @($root, "$root\NonPackaged")) {
            New-Item -Path $key -Force | Out-Null
            Set-ItemProperty -Path $key -Name Value -Value "Allow" -Type String
        }
    }
    if ($SetMicrophonePolicy) {
        $policy = "HKLM:\SOFTWARE\Policies\Microsoft\Windows\AppPrivacy"
        New-Item -Path $policy -Force | Out-Null
        Set-ItemProperty -Path $policy -Name LetAppsAccessMicrophone -Value 1 -Type DWord
    }

    $endpoints = Wait-CableEndpoints $Cable 1
    if ($endpoints) { return [pscustomobject]@{ Driver = "present"; Endpoints = $endpoints } }
    if ($SkipDriverInstall) { throw "no VB-CABLE endpoints and -SkipDriverInstall was given" }

    $work = Join-Path ([System.IO.Path]::GetTempPath()) ("vbcable-" + [guid]::NewGuid())
    New-Item -ItemType Directory -Path $work | Out-Null
    $zip = Join-Path $work "vbcable.zip"
    for ($attempt = 1; ; $attempt++) {
        try {
            Invoke-WebRequest -Uri $Cable.Url -OutFile $zip -UseBasicParsing -TimeoutSec 120
            break
        } catch {
            if ($attempt -ge 3) {
                Write-Host "::error title=$Gate infrastructure::VB-CABLE could not be downloaded after $attempt attempts ($($_.Exception.Message)). This is not a product failure; re-run the failed job."
                exit $InfrastructureExitCode
            }
            Write-Warning "download attempt $attempt failed: $($_.Exception.Message)"
            Start-Sleep -Seconds 15
        }
    }
    $hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash
    if ($hash -ne $Cable.Sha256) { throw "VB-CABLE download hash $hash does not match the pinned $($Cable.Sha256)" }
    $unpacked = Join-Path $work "unpacked"
    Expand-Archive -LiteralPath $zip -DestinationPath $unpacked -Force
    # Trust the pinned pack's signer before setup to avoid an interactive prompt.
    $catalog = Get-ChildItem -LiteralPath $unpacked -Filter "vbaudio_cable64_win7.cat" -Recurse | Select-Object -First 1
    if ($catalog) {
        $signature = Get-AuthenticodeSignature -LiteralPath $catalog.FullName
        if ($signature.SignerCertificate) {
            Write-Host "driver catalog signature: $($signature.Status) $($signature.SignerCertificate.Subject)"
            $cer = Join-Path $work "vbaudio-signer.cer"
            Export-Certificate -Cert $signature.SignerCertificate -FilePath $cer -Force | Out-Null
            Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\TrustedPublisher | Out-Null
        }
    }
    $setup = Get-ChildItem -LiteralPath $unpacked -Filter "VBCABLE_Setup_x64.exe" -Recurse | Select-Object -First 1
    if (-not $setup) { throw "VBCABLE_Setup_x64.exe not found in the pack" }
    $setupRun = Invoke-ExternalProgram $setup.FullName @("-i", "-h") 240 $setup.DirectoryName
    Write-Host "VB-CABLE setup exit code $($setupRun.ExitCode)$(if ($setupRun.TimedOut) { ' (timed out)' })"
    foreach ($service in @("AudioEndpointBuilder", "AudioSrv")) {
        try { Start-Service -Name $service -ErrorAction Stop } catch { Write-Warning "Start-Service ${service}: $($_.Exception.Message)" }
    }
    try { Restart-Service -Name AudioEndpointBuilder -Force -ErrorAction Stop } catch { Write-Warning "Restart AudioEndpointBuilder: $($_.Exception.Message)" }
    try { Start-Service -Name AudioSrv -ErrorAction Stop } catch { Write-Warning "Start-Service AudioSrv: $($_.Exception.Message)" }
    $endpoints = Wait-CableEndpoints $Cable 90
    if (-not $endpoints) {
        if ($SnapshotDirectory) {
            & pnputil /enum-devices /class MEDIA 2>&1 | Out-File -FilePath (Join-Path $SnapshotDirectory "pnputil-media-devices.txt") -Encoding utf8
            $global:LASTEXITCODE = 0
        }
        throw "VB-CABLE produced no active '$($Cable.Render)' / '$($Cable.Capture)' endpoints (setup exit $($setupRun.ExitCode))"
    }
    [pscustomobject]@{ Driver = "installed"; Endpoints = $endpoints }
}

function Install-ApoTestProduct {
    param(
        [Parameter(Mandatory)] [string] $StageRoot,
        [Parameter(Mandatory)] [string] $ArtifactPath,
        [double] $PreampDb = -20,
        [string[]] $AdditionalFiles = @()
    )
    $current = Join-Path $StageRoot "current"
    if (Test-Path -LiteralPath $current) { Remove-Item -LiteralPath $current -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $current | Out-Null
    Copy-Item -Path (Join-Path $ArtifactPath "*") -Destination $current -Recurse -Force
    foreach ($file in @("EqualizerAPO.dll", "Editor.exe", "DeviceSelector.exe") + $AdditionalFiles) {
        if (-not (Test-Path -LiteralPath (Join-Path $current $file))) { throw "artifact lacks $file" }
    }
    $hook = Invoke-ExternalProgram (Join-Path $current "Editor.exe") @("--veloapp-install") 180 $current
    if ($hook.ExitCode -ne 0) { throw "Editor.exe --veloapp-install exited with $($hook.ExitCode)" }
    $app = Get-ItemProperty -Path "Registry::HKEY_LOCAL_MACHINE\SOFTWARE\EqualizerAPO"
    if (-not $app.ConfigPath) { throw "the install hook left no ConfigPath" }
    New-Item -ItemType Directory -Force -Path $app.ConfigPath | Out-Null
    $configFile = Join-Path $app.ConfigPath "config.txt"
    $config = "Preamp: $($PreampDb.ToString([cultureinfo]::InvariantCulture)) dB`r`n"
    [System.IO.File]::WriteAllText($configFile, $config, (New-Object System.Text.UTF8Encoding($false)))
    & reg add "HKLM\SOFTWARE\EqualizerAPO" /v EnableTrace /t REG_SZ /d true /f | Out-Null
    [pscustomobject]@{ Current = $current; App = $app; ConfigFile = $configFile; Config = $config }
}

Export-ModuleMember -Function Get-ApoLogPath, Get-CableSettings, Wait-CableEndpoints, Initialize-ApoCable, Install-ApoTestProduct, `
    Invoke-ExternalProgram, Invoke-WithoutJobCredentials, Get-EndpointGuid, Wait-EndpointPair, Get-ApoEndpointContract, Export-ApoEndpointContract, Get-ApoFxValueNames, `
    Get-ApoFxSlots, Get-ApoFxProperties, Format-ApoEffectChain, Test-ApoEqClsid
