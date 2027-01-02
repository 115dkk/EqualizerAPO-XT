<#
.SYNOPSIS
    Runs one of the Editor's offscreen gates (self-tests and screenshot
    galleries) with the shared headless preamble.

.DESCRIPTION
    Extracted from six inline build.yml steps (audit #275 D6/TD-24): every
    gate repeated the same preamble - the velopack_libc SONAME copy, the
    dependency PATH, the QT_QPA offscreen setup with the platform-plugin
    search pointed at the full Qt install (without which the offscreen plugin
    fails to load and Qt parks a fatal-error dialog forever on a headless
    runner), stderr log capture for a GUI-subsystem binary, and the
    Start-Process exit-code collection. The knowledge lived in six copies;
    now it lives here once, and adding a gate is a table entry instead of a
    YAML block.

    The plan phase is pure: -PlanOnly answers which arguments, environment
    additions and post-checks a gate would run with, for Pester.

    One gate is not offscreen: frame-hittest asks real Win32 windows for
    WM_NCHITTEST answers, so it runs on the windows platform plugin (QtPlatform
    in its entry). It sends the messages itself and never needs the desktop
    pointer, so other windows on the runner's desktop cannot disturb it.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $WorkspaceRoot,
    [Parameter(Mandatory)] [string] $Gate,
    [string] $Platform = "x64",
    # Where deps\ lives; a git worktree has none of its own. Defaults to the
    # workspace root, which is the layout CI and setup-build.ps1 create.
    [string] $DepsRoot,
    [switch] $PlanOnly
)

$ErrorActionPreference = "Stop"
if (-not $DepsRoot) { $DepsRoot = $WorkspaceRoot }

$buildDir = Join-Path $WorkspaceRoot "build-Editor-$Platform\release"
$editorExe = Join-Path $buildDir "Editor.exe"

# Per-gate table. Env values are resolved lazily at execution; the plan lists
# names and static values so tests can pin them.
$gates = @{
    "selftest-vst" = [pscustomobject]@{
        Arguments  = @("--selftest-vst")
        # The upmixer part chooses real plug-ins; without the fixture it only
        # says that it was skipped (the installer check runs it that way).
        ExtraEnv   = @{
            EAPO_GALLERY_VST3_PLUGIN = Join-Path $WorkspaceRoot "Tests\TestVst3Plugin\$Platform\Release\TestVst3Plugin.vst3"
        }
        LogPath    = Join-Path $WorkspaceRoot "selftest-vst.log"
        PostChecks = @()
    }
    "harness-negative-control" = [pscustomobject]@{
        # The one check that must fail (audit #566 TD-38). It records one
        # failure through the verdict every check shares and does nothing
        # else. ExpectedFailure names its closing line: this run passes only
        # when the Editor exits 1 and that line says FAIL.
        Arguments  = @("--harness-negative-control")
        ExtraEnv   = @{ QT_FORCE_STDERR_LOGGING = "1" }
        LogPath    = Join-Path $WorkspaceRoot "harness-negative-control.log"
        PostChecks = @()
        ExpectedFailure = "HarnessNegativeControl"
    }
    "skin-gallery" = [pscustomobject]@{
        Arguments  = @("--skin-gallery", (Join-Path $WorkspaceRoot "skin-gallery"))
        # Deterministic VST bus scenes against the actually loaded ABI: the
        # solution's test plugins provide accepted / auto / rejected VST3
        # states and the VST2 stale-keys warning. A copy named Upmixer.vst3
        # flips TestVst3Plugin into its Stereo -> 7.1 mode (filename-driven).
        ExtraEnv   = @{
            EAPO_GALLERY_VST3_PLUGIN  = Join-Path $WorkspaceRoot "Tests\TestVst3Plugin\$Platform\Release\TestVst3Plugin.vst3"
            EAPO_GALLERY_VST2_PLUGIN  = Join-Path $WorkspaceRoot "Tests\TestVst2Plugin\$Platform\Release\TestVst2Plugin.dll"
            QT_FORCE_STDERR_LOGGING   = "1"
        }
        # The gallery reports its findings as qWarning lines; without a log a
        # failing run says only its exit code.
        LogPath    = Join-Path $WorkspaceRoot "skin-gallery.log"
        PostChecks = @("gallery-not-empty")
    }
    "skin-switch" = [pscustomobject]@{
        Arguments  = @("--skin-switch-test")
        # Milliseconds for each row of the document, which gets six more rows
        # with every new command. Hosted runners take 6.5 to 13.7 ms per row:
        # a fixed 5 s, set when the document had about 140 rows, failed a slow
        # one at 372 rows.
        ExtraEnv   = @{
            QT_FORCE_STDERR_LOGGING = "1"
            EAPO_SWITCH_ROW_WARN_MS  = "10"
            EAPO_SWITCH_ROW_LIMIT_MS = "20"
        }
        LogPath    = Join-Path $WorkspaceRoot "skin-switch-test.log"
        PostChecks = @()
    }
    "analysis-layout" = [pscustomobject]@{
        Arguments  = @(
            "--analysis-layout-test",
            (Join-Path $WorkspaceRoot "analysis-layout\right-dock.png"),
            (Join-Path $WorkspaceRoot "Setup\config\config.txt"))
        ExtraEnv   = @{ QT_FORCE_STDERR_LOGGING = "1" }
        LogPath    = Join-Path $WorkspaceRoot "analysis-layout\analysis-layout-test.log"
        PostChecks = @("analysis-screenshot")
    }
    "analysis-dock" = [pscustomobject]@{
        # The live window on the shipped sample config: the dock stays docked
        # under a drag on its title, resizes from its separator, shows its
        # fields at one height from the first paint, leaves no band under the
        # control column and keeps a dragged height across the base-delay row
        # and a skin switch. The probe walks all five skins in both finishes.
        Arguments  = @("--analysis-dock-test", (Join-Path $WorkspaceRoot "Setup\config\config.txt"))
        ExtraEnv   = @{ QT_FORCE_STDERR_LOGGING = "1" }
        LogPath    = Join-Path $WorkspaceRoot "analysis-dock\analysis-dock-test.log"
        PostChecks = @()
    }
    "analysis-pointer" = [pscustomobject]@{
        # No window: graphs on their own, in every skin. The picture painted
        # from the kept resting image equals the one-pass picture byte for
        # byte, and 200 pointer moves draw the resting part zero times. The
        # two pictures of a mismatch land in the proof directory beside the
        # log; the times in the log are for reading, not judged.
        Arguments  = @("--analysis-pointer-test", (Join-Path $WorkspaceRoot "analysis-pointer"))
        ExtraEnv   = @{ QT_FORCE_STDERR_LOGGING = "1" }
        LogPath    = Join-Path $WorkspaceRoot "analysis-pointer\analysis-pointer-test.log"
        PostChecks = @()
    }
    "plugin-load" = [pscustomobject]@{
        Arguments  = @("--plugin-load-test", (Join-Path $WorkspaceRoot "plugin-load\config.txt"))
        ExtraEnv   = @{
            QT_FORCE_STDERR_LOGGING         = "1"
            EAPO_PLUGIN_LOAD_GAP_LIMIT_MS   = "2000"
        }
        LogPath    = Join-Path $WorkspaceRoot "plugin-load\plugin-load-test.log"
        PostChecks = @()
    }
    "card-move" = [pscustomobject]@{
        Arguments  = @("--card-move-test")
        # The limit sits below the measured full-rebuild cost on the hosted
        # runner (1.4-1.6 s per move): a return to the rebuild fails the gate
        # while leaving the incremental path 6x headroom for slow days.
        ExtraEnv   = @{
            QT_FORCE_STDERR_LOGGING = "1"
            EAPO_MOVE_WARN_MS       = "250"
            EAPO_MOVE_LIMIT_MS      = "1000"
        }
        LogPath    = Join-Path $WorkspaceRoot "card-move-test.log"
        PostChecks = @()
    }
    "card-selection" = [pscustomobject]@{
        Arguments  = @("--card-selection-test", (Join-Path $WorkspaceRoot "card-selection"))
        ExtraEnv   = @{ QT_FORCE_STDERR_LOGGING = "1" }
        LogPath    = Join-Path $WorkspaceRoot "card-selection\card-selection-test.log"
        PostChecks = @("card-selection-shots")
    }
    # View > Interface: the two modern presentations with a skin each, the
    # Legacy editor entry and its restart, the Ctrl+Alt+1..5 shortcuts, and
    # that a choice made in the check never reaches the saved preferences.
    "interface-menu" = [pscustomobject]@{
        Arguments  = @("--interface-menu-test")
        ExtraEnv   = @{ QT_FORCE_STDERR_LOGGING = "1" }
        LogPath    = Join-Path $WorkspaceRoot "interface-menu-test.log"
        PostChecks = @()
    }
    "power-toggle" = [pscustomobject]@{
        Arguments  = @("--power-toggle-test")
        ExtraEnv   = @{ QT_FORCE_STDERR_LOGGING = "1" }
        LogPath    = Join-Path $WorkspaceRoot "power-toggle-test.log"
        PostChecks = @()
    }
    "routing-edit" = [pscustomobject]@{
        Arguments  = @("--routing-edit-test")
        ExtraEnv   = @{ QT_FORCE_STDERR_LOGGING = "1" }
        LogPath    = Join-Path $WorkspaceRoot "routing-edit-test.log"
        PostChecks = @()
    }
    "close-save" = [pscustomobject]@{
        Arguments  = @("--close-save-test")
        ExtraEnv   = @{ QT_FORCE_STDERR_LOGGING = "1" }
        LogPath    = Join-Path $WorkspaceRoot "close-save-test.log"
        PostChecks = @()
    }
    # Every gallery card row times every edit its body offers, saved through
    # the close prompt and through Ctrl+S, and every text field of every row
    # only focused, left, or given Enter: an untouched field must leave its
    # line exactly as written and announce no edit. Two passes, so a failure
    # that comes and goes has two chances to show; a pass (1306 cases) took
    # 172 s locally.
    "close-save-sweep" = [pscustomobject]@{
        Arguments  = @("--close-save-sweep", "2")
        ExtraEnv   = @{ QT_FORCE_STDERR_LOGGING = "1" }
        LogPath    = Join-Path $WorkspaceRoot "close-save-sweep.log"
        PostChecks = @()
    }
    # A plug-in that writes its state as a fresh archive on every read and
    # calls automate while its state is written back (Kilohearts, #459) must
    # not mark the document unsaved; a real change must still do so. A plug-in
    # that calls automate from inside the state read (zDolbi) must not send the
    # Editor into reading its state from inside that read: the Editor closed
    # with its stack used up. The VST2 fixture plays these plug-ins through
    # EAPO_TEST_VST_STATE, which the gate sets itself for each case.
    "vst-untouched" = [pscustomobject]@{
        Arguments  = @("--vst-untouched-test")
        ExtraEnv   = @{
            QT_FORCE_STDERR_LOGGING  = "1"
            EAPO_GALLERY_VST2_PLUGIN = Join-Path $WorkspaceRoot "Tests\TestVst2Plugin\$Platform\Release\TestVst2Plugin.dll"
        }
        LogPath    = Join-Path $WorkspaceRoot "vst-untouched-test.log"
        PostChecks = @()
    }
    # The custom frame under a native child cascade (an embedded VST panel
    # turns the chrome host into a child HWND): caption and edges must stay
    # draggable (diagnostics/FrameHitTestProbe).
    "frame-hittest" = [pscustomobject]@{
        Arguments  = @("--frame-hittest-test", (Join-Path $WorkspaceRoot "Setup\config\config.txt"))
        ExtraEnv   = @{ QT_FORCE_STDERR_LOGGING = "1" }
        QtPlatform = "windows"
        LogPath    = Join-Path $WorkspaceRoot "frame-hittest-test.log"
        PostChecks = @()
    }
}

# The gallery again in each shipped translation a headless runner can draw.
# Its layout checks (a card wider than the list, a legend that does not fit
# its cap) depend on how long the translated strings are, and the English run
# cannot see that: the French filter card was wider than the list in all five
# skins and nothing reported it. Simplified Chinese is left out because the
# offscreen platform has no CJK face and draws every character as a box.
$translatedGalleryLanguages = @("fr", "de", "ko")
foreach ($language in $translatedGalleryLanguages) {
    $translated = [pscustomobject]@{
        Arguments  = @("--skin-gallery", (Join-Path $WorkspaceRoot "skin-gallery-$language"))
        ExtraEnv   = @{
            EAPO_GALLERY_VST3_PLUGIN  = $gates["skin-gallery"].ExtraEnv["EAPO_GALLERY_VST3_PLUGIN"]
            EAPO_GALLERY_VST2_PLUGIN  = $gates["skin-gallery"].ExtraEnv["EAPO_GALLERY_VST2_PLUGIN"]
            EAPO_GALLERY_LANG         = $language
            QT_FORCE_STDERR_LOGGING   = "1"
        }
        LogPath    = Join-Path $WorkspaceRoot "skin-gallery-$language.log"
        PostChecks = @("gallery-not-empty")
    }
    $gates["skin-gallery-$language"] = $translated
}

# The list checks again in Modern rows. A row and a card hold the same editors
# in a different layout, and a check that passes in one can fail in the other:
# the save sweep found a Send line rewritten without an edit only in rows,
# where one of its steps reached a control that a card does not expose.
#
# Every skin draws rows (ISkin::supportsRowMode). They are named here, so a
# skin that stops drawing rows, or a new skin without them, fails these runs
# instead of passing them in cards (the list falls back to cards under a skin
# that has no rows).
#
# - A check that walks every skin has one row run, "<check>-rows", and must
#   report rows in every skin of the list.
# - A check that opens one Editor window takes the skin saved on the machine,
#   and a runner has none saved, so its row runs name the window's skin:
#   "<check>-rows-<skin>". The quick check runs in every skin. The sweep takes
#   minutes, so it runs where the card sweep runs: in the skin a new
#   installation opens.
# - The Editor ends a row run with the skins that drew rows and the skins
#   that fell back to cards; rows-coverage below reads that line from the
#   log, so a check that ends the process on a path of its own cannot pass
#   without it.
#
# Each row run has its own log and output folder, so it never replaces the
# card run's proof before the upload.
$rowSkins = @("flat", "matrix", "minimal", "rack", "studio")
$rowListGates = @("power-toggle", "routing-edit", "skin-switch", "card-move", "card-selection")
$rowWindowGates = [ordered]@{
    "close-save"       = $rowSkins
    "close-save-sweep" = @("studio")
}
$rowGates = @()
foreach ($name in @($rowListGates) + @($rowWindowGates.Keys)) {
    $base = $gates[$name]
    $outDir = Join-Path $WorkspaceRoot $name
    # An empty name stands for "no window skin": the check walks every skin.
    $windowSkins = if ($rowWindowGates.Contains($name)) { @($rowWindowGates[$name]) } else { @("") }
    foreach ($windowSkin in $windowSkins) {
        $suffix = if ($windowSkin) { "-rows-$windowSkin" } else { "-rows" }
        $arguments = @($base.Arguments | ForEach-Object { if ($_ -eq $outDir) { "$outDir$suffix" } else { $_ } })
        $arguments += @("--list-mode", "rows")
        if ($windowSkin) {
            $arguments += @("--window-skin", $windowSkin)
        }
        $logPath = if ($base.LogPath.StartsWith("$outDir\")) {
            Join-Path "$outDir$suffix" (Split-Path $base.LogPath -Leaf)
        } else {
            $base.LogPath -replace '\.log$', "$suffix.log"
        }
        $gates["$name$suffix"] = [pscustomobject]@{
            Arguments  = $arguments
            ExtraEnv   = $base.ExtraEnv
            LogPath    = $logPath
            PostChecks = @($base.PostChecks) + @("rows-coverage")
            RowSkins   = if ($windowSkin) { @($windowSkin) } else { @($rowSkins) }
        }
        $rowGates += "$name$suffix"
    }
}

if (-not $gates.ContainsKey($Gate)) {
    $validGates = @($gates.Keys | Sort-Object)
    throw "Unknown Editor offscreen gate '$Gate'. Valid gates: $($validGates -join ', ')"
}

$spec = $gates[$Gate]
$plan = [pscustomobject]@{
    Gate        = $Gate
    EditorExe   = $editorExe
    Arguments   = @($spec.Arguments)
    EditorFlags = @($spec.Arguments | Where-Object { $_ -is [string] -and $_.StartsWith("--") })
    ExtraEnv   = $spec.ExtraEnv
    LogPath    = $spec.LogPath
    PostChecks = @($spec.PostChecks)
    ExpectedFailure = if ($spec.PSObject.Properties["ExpectedFailure"]) { [string]$spec.ExpectedFailure } else { "" }
    QtPlatform = if ($spec.PSObject.Properties["QtPlatform"]) { $spec.QtPlatform } else { "offscreen" }
    TranslatedGalleryLanguages = @($translatedGalleryLanguages)
    # The row runs: every generated gate in the order CI runs them, the
    # skins that must draw rows, and what this gate itself must report.
    RowGates = @($rowGates)
    RowSkins = @($rowSkins)
    RowListGates = @($rowListGates)
    RowWindowGates = $rowWindowGates
    ExpectedRowSkins = if ($spec.PSObject.Properties["RowSkins"]) { @($spec.RowSkins) } else { @() }
    # The import lib embeds the SONAME velopack_libc.dll (see Package-
    # Artifacts); the gates run from the build dir, so the renamed DLL must
    # sit next to Editor.exe. Idempotent, so every gate does it.
    VelopackDllSource = Join-Path $DepsRoot "deps\velopack_libc\lib\velopack_libc_win_${Platform}_msvc.dll".ToLowerInvariant()
}
if ($PlanOnly) {
    return $plan
}

if (-not (Test-Path $editorExe)) {
    throw "Editor executable not found at $editorExe"
}

if ($Gate -eq "plugin-load") {
    $pluginLoadDir = Join-Path $WorkspaceRoot "plugin-load"
    New-Item -ItemType Directory -Force -Path $pluginLoadDir | Out-Null
    $fixture = Join-Path $WorkspaceRoot "Tests\TestVst2Plugin\$Platform\Release\TestVst2Plugin.dll"
    if (-not (Test-Path $fixture)) {
        throw "VST load fixture not found: $fixture"
    }
    $slowPlugin = Join-Path $pluginLoadDir "TestVst2Plugin.SlowLoad4000.dll"
    Copy-Item $fixture -Destination $slowPlugin -Force
    Set-Content -LiteralPath (Join-Path $pluginLoadDir "config.txt") `
        -Value "VSTPlugin: Library `"$slowPlugin`"" -Encoding utf8NoBOM
}

Copy-Item $plan.VelopackDllSource -Destination (Join-Path $buildDir "velopack_libc.dll") -Force

# Shared headless preamble. QT_QPA_PLATFORM_PLUGIN_PATH must point at the
# full Qt install: windeployqt deploys only qwindows next to Editor.exe, and
# the deployed Qt6Core.dll wins the DLL search, so without this the offscreen
# plugin fails to load and Qt parks a fatal-error dialog forever.
# A fresh shell on a prepared checkout has neither the dependency paths nor
# QT_ROOT; without them the Editor exits 0xC0000135 (a DLL it cannot find).
# Derive both from the checkout, as Build-Solution.ps1 does.
if (-not $env:FFTW_LIB -and (Test-Path (Join-Path $DepsRoot "deps"))) {
    & (Join-Path $PSScriptRoot "Initialize-DepsEnvironment.ps1") -DepsPath (Join-Path $DepsRoot "deps") | Out-Null
}
if (-not $env:QT_ROOT) {
    Import-Module (Join-Path $PSScriptRoot "Provisioning.psm1") -Force
    $gateManifest = Import-PowerShellDataFile -Path (Join-Path $PSScriptRoot "..\simd-variants.psd1")
    $gateVariant = Resolve-BuildVariant -Manifest $gateManifest -Platform $Platform -Simd ""
    $env:QT_ROOT = Join-Path $DepsRoot "Qt\$($gateManifest.Shared.QtVersion)\$($gateVariant.QtArchDir)"
}
$env:PATH = "$env:FFTW_LIB;$env:LIBSNDFILE_LIB;$env:QT_ROOT\bin;$env:PATH"
$env:QT_QPA_PLATFORM_PLUGIN_PATH = "$env:QT_ROOT\plugins\platforms"
$env:QT_QPA_PLATFORM = $plan.QtPlatform
foreach ($name in $spec.ExtraEnv.Keys) {
    Set-Item -Path "env:$name" -Value $spec.ExtraEnv[$name]
}

if ($Gate -like "skin-gallery*" -or $Gate -eq "selftest-vst") {
    foreach ($name in @("EAPO_GALLERY_VST3_PLUGIN", "EAPO_GALLERY_VST2_PLUGIN")) {
        if ($spec.ExtraEnv.ContainsKey($name) -and -not (Test-Path $spec.ExtraEnv[$name])) {
            throw "VST gallery fixture not found: $($spec.ExtraEnv[$name])"
        }
    }
    $copyFolder = if ($env:RUNNER_TEMP) { $env:RUNNER_TEMP } else { [System.IO.Path]::GetTempPath() }
    $env:EAPO_GALLERY_VST3_UPMIXER = Join-Path $copyFolder "Upmixer.vst3"
    $env:EAPO_GALLERY_VST3_SYMMETRIC_UPMIXER = Join-Path $copyFolder "SymmetricUpmixer.vst3"
    foreach ($copy in @($env:EAPO_GALLERY_VST3_UPMIXER, $env:EAPO_GALLERY_VST3_SYMMETRIC_UPMIXER)) {
        Copy-Item $env:EAPO_GALLERY_VST3_PLUGIN -Destination $copy -Force
    }
}

if ($Gate -eq "vst-untouched" -and -not (Test-Path $env:EAPO_GALLERY_VST2_PLUGIN)) {
    throw "VST fixture not found: $env:EAPO_GALLERY_VST2_PLUGIN"
}

if ($spec.LogPath) {
    New-Item -ItemType Directory -Force -Path (Split-Path $spec.LogPath -Parent) | Out-Null
}

# Editor.exe is a GUI-subsystem binary; Start-Process -Wait is the reliable
# way to collect its exit code from PowerShell, and stderr only carries
# qWarning output when redirected (with QT_FORCE_STDERR_LOGGING where set).
$startArgs = @{
    FilePath     = $editorExe
    ArgumentList = $plan.Arguments
    PassThru     = $true
    Wait         = $true
    NoNewWindow  = $true
}
if ($spec.LogPath) {
    $startArgs.RedirectStandardError = $spec.LogPath
}
$proc = Start-Process @startArgs

if ($spec.LogPath -and (Test-Path $spec.LogPath)) {
    Get-Content $spec.LogPath | Write-Host
}
if ($plan.ExpectedFailure) {
    Import-Module (Join-Path $PSScriptRoot "GateVerdicts.psm1") -Force
    $logLines = if ($spec.LogPath -and (Test-Path $spec.LogPath)) { @(Get-Content $spec.LogPath) } else { @() }
    $verdict = Get-ExpectedFailureVerdict -LogLines $logLines -Name $plan.ExpectedFailure -ExitCode $proc.ExitCode
    if (-not $verdict.Passed) {
        throw "Editor offscreen gate '$Gate' must fail and did not fail as expected: $($verdict.Reasons -join '; ')"
    }
    Write-Host "Gate '$Gate' failed as it must (exit code $($proc.ExitCode))."
}
elseif ($proc.ExitCode -ne 0) {
    throw "Editor offscreen gate '$Gate' failed (exit code $($proc.ExitCode))"
}

foreach ($check in $plan.PostChecks) {
    switch ($check) {
        "gallery-not-empty" {
            $outDir = $plan.Arguments[1]
            $pngs = @(Get-ChildItem $outDir -Filter *.png)
            Write-Host "Gallery wrote $($pngs.Count) PNGs"
            # SkinGallery self-checks the exact shot count and exits non-zero
            # on a mismatch; this only guards against an empty run.
            if ($pngs.Count -lt 1) {
                throw "Gallery produced no PNGs"
            }
        }
        "analysis-screenshot" {
            $shot = $plan.Arguments[1]
            if (-not (Test-Path $shot)) {
                throw "Analysis dock layout test produced no screenshot"
            }
        }
        "rows-coverage" {
            $coverage = [string](@(Get-Content $spec.LogPath | Where-Object { $_ -match '^ListMode: rows in ' }) |
                Select-Object -Last 1)
            Import-Module (Join-Path $PSScriptRoot "GateVerdicts.psm1") -Force
            $verdict = Get-RowCoverageVerdict -Line $coverage -ExpectedSkins $plan.ExpectedRowSkins
            if (-not $verdict.Passed) {
                throw "Gate '$Gate' row coverage: $($verdict.Reasons -join '; ') (reported: '$coverage')"
            }
            Write-Host "Row coverage: $coverage"
        }
        "card-selection-shots" {
            # Audit #422 TD-41: the gate exits 0 after its own checks, but an
            # empty proof directory must not pass as a proof.
            $outDir = $plan.Arguments[1]
            $pngs = @(Get-ChildItem $outDir -Filter *_card-selection.png -ErrorAction SilentlyContinue)
            Write-Host "Card selection wrote $($pngs.Count) PNGs"
            if ($pngs.Count -lt 1) {
                throw "Card selection test produced no screenshots"
            }
        }
    }
}
