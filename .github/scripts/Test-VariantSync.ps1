<#
.SYNOPSIS
    Fails when the channel strings compiled into Installer/AutoInstallerLogic.cpp drift
    from .github/simd-variants.psd1.

.DESCRIPTION
    AutoInstallerLogic.cpp cannot read the manifest (it is a dependency-free compiled
    C++ binary), so detectChannel() returns hardcoded channel literals. This lint
    extracts every channel-shaped wide-string literal (L"x64-..." / L"arm64-...")
    from the installer source and requires set equality with the manifest's
    Variants[].Channel, turning the file's "MUST stay in sync" comment into a
    build failure instead of a hope.
#>
param(
  [string]$RepoRoot = (Join-Path $PSScriptRoot ".." "..")
)

$ErrorActionPreference = "Stop"
# A full path without "..", so the relative paths below cut at the right place.
$RepoRoot = (Resolve-Path -LiteralPath $RepoRoot).Path.TrimEnd('\', '/')

$manifestPath = Join-Path $RepoRoot ".github" "simd-variants.psd1"
$manifest = Import-PowerShellDataFile -Path $manifestPath
$manifestChannels = @($manifest.Variants | ForEach-Object { $_.Channel } | Sort-Object -Unique)

$installerPath = Join-Path $RepoRoot "Installer" "AutoInstallerLogic.cpp"
$source = Get-Content -Path $installerPath -Raw
$pattern = 'L"((?:x64|arm64)-[a-z0-9][a-z0-9-]*)"'
$installerChannels = @(
  [regex]::Matches($source, $pattern) | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique
)

$missingInInstaller = @($manifestChannels | Where-Object { $installerChannels -notcontains $_ })
$unknownInInstaller = @($installerChannels | Where-Object { $manifestChannels -notcontains $_ })

if ($missingInInstaller.Count -gt 0 -or $unknownInInstaller.Count -gt 0) {
  if ($missingInInstaller.Count -gt 0) {
    Write-Host "::error file=Installer/AutoInstallerLogic.cpp::Missing manifest channels: $($missingInInstaller -join ', ')"
  }
  if ($unknownInInstaller.Count -gt 0) {
    Write-Host "::error file=Installer/AutoInstallerLogic.cpp::Channels not in simd-variants.psd1: $($unknownInInstaller -join ', ')"
  }
  throw "Installer/AutoInstallerLogic.cpp and .github/simd-variants.psd1 are out of sync."
}

Write-Host "AutoInstallerLogic.cpp channels match simd-variants.psd1: $($manifestChannels -join ', ')"

# Audit #348 TD-52/F18: the channel table (ids and descriptions) lives in
# AutoInstallerLogic.cpp, but a channel literal anywhere else in the installer
# (a preview fixture, a message) must still name a channel the manifest knows.
$otherInstallerSources = @(Get-ChildItem -Path (Join-Path $RepoRoot "Installer" "*") -File -Include "*.cpp", "*.h" |
  Where-Object { $_.Name -ne "AutoInstallerLogic.cpp" })
$strayChannels = @()
foreach ($file in $otherInstallerSources) {
  $text = Get-Content -LiteralPath $file.FullName -Raw
  foreach ($match in [regex]::Matches($text, $pattern)) {
    $channel = $match.Groups[1].Value
    if ($manifestChannels -notcontains $channel) {
      $strayChannels += "$($file.Name): $channel"
    }
  }
}
if ($strayChannels.Count -gt 0) {
  foreach ($entry in $strayChannels) {
    Write-Host "::error file=Installer/$($entry.Split(':')[0])::Channel not in simd-variants.psd1: $($entry.Split(':')[1].Trim())"
  }
  throw "An installer source names a channel that .github/simd-variants.psd1 does not have."
}
Write-Host "The other $($otherInstallerSources.Count) installer sources name only manifest channels."

# Audit #275 D2/TD-21: the /arch decision has exactly one mechanism - the
# EapoVariantArch opt-in resolved by Directory.Build.props (locally AVX2,
# overridden per CI leg via /p:EnableEnhancedInstructionSet). A literal
# EnableEnhancedInstructionSet in a project file is a second mechanism that
# silently beats both, which is how a Debug|x64 Benchmark once ignored every
# /p: override. Fail on any such literal.
# The exclusions match below the repository root only: a checkout that itself
# lives under .claude\worktrees must still lint its own projects.
$projectFiles = @(Get-ChildItem -Path $RepoRoot -Recurse -Filter *.vcxproj -File |
  Where-Object { $_.FullName.Substring($RepoRoot.Length) -notmatch '[\\/](deps|_deps|build|build-[^\\/]+|\.claude|\.codex-worktrees)[\\/]' })
$offenders = @()
foreach ($project in $projectFiles) {
  $content = Get-Content -Path $project.FullName -Raw
  if ($content -match '<EnableEnhancedInstructionSet>') {
    $offenders += $project.FullName.Substring($RepoRoot.Length).TrimStart('\', '/')
  }
}
if ($offenders.Count -gt 0) {
  foreach ($offender in $offenders) {
    Write-Host "::error file=$offender::Literal <EnableEnhancedInstructionSet> found; use the EapoVariantArch opt-in in Directory.Build.props instead."
  }
  throw "Per-project EnableEnhancedInstructionSet literals bypass the single /arch mechanism."
}

Write-Host "No per-project EnableEnhancedInstructionSet literals outside Directory.Build.props."

# Audit #348 D2/TD-28/TD-33: the engine link contract - Common.lib and its
# companions, /WHOLEARCHIVE, the *_LIB defaults and MUP_USE_WIDE_STRING - is
# written once, in EngineConsumer.props (the test suites reach it through
# Tests/Tests.props). Hand copies in project files had drifted: the ARM64
# Benchmark shipped without /WHOLEARCHIVE and the ARM64 APO without the
# muparserx define. Fail on any copy outside comments. Common.vcxproj is the
# one exception, because it builds the library the contract links.
$contractLiterals = @('Common.lib', 'WHOLEARCHIVE', 'MUP_USE_WIDE_STRING', '_LIB Condition=')
$contractOffenders = @()
foreach ($project in $projectFiles) {
  if ($project.Name -eq 'Common.vcxproj') { continue }
  $content = [regex]::Replace((Get-Content -Path $project.FullName -Raw), '<!--.*?-->', '',
    [System.Text.RegularExpressions.RegexOptions]::Singleline)
  $found = @($contractLiterals | Where-Object { $content.Contains($_) })
  if ($found.Count -gt 0) {
    $relative = $project.FullName.Substring($RepoRoot.Length).TrimStart('\', '/')
    $contractOffenders += "$relative ($($found -join ', '))"
  }
}
if ($contractOffenders.Count -gt 0) {
  foreach ($offender in $contractOffenders) {
    Write-Host "::error file=$($offender.Split(' ')[0])::Engine link contract spelled in a project file: $offender. Import EngineConsumer.props (or Tests/Tests.props) instead."
  }
  throw "Project files copy the engine link contract that EngineConsumer.props owns."
}

Write-Host "No project file outside Common.vcxproj copies the engine link contract of EngineConsumer.props."

# Audit #422 TD-05: a project states its compile and link settings once per
# configuration. The six '$(Configuration)|$(Platform)' copies Visual Studio
# writes had drifted (conformance mode in four of Common.vcxproj's six groups,
# SDLCheck missing from the APO's Debug|ARM64); a real platform difference goes
# in a delta group conditioned on '$(Platform)'. The language mode has one owner
# too: /std:c++20 from Directory.Build.props, which also turns on /permissive-,
# so a per-project ConformanceMode or C standard only restates or overrides it.
# A single ClCompile item may still pin its own LanguageStandard
# (EngineOrchestrationTests' SampleIoTests.cpp does, for a calibrated bar).
# NOMINMAX, /Zc:__cplusplus and /utf-8 have the same owner; seven test
# projects had re-added NOMINMAX and EditorLogicTests the switches (TD-39).
$configPlatformGroup = '<ItemDefinitionGroup Condition="''$(Configuration)|$(Platform)''=='
$languageLiterals = @('<ConformanceMode>', '<LanguageStandard_C>', '<LanguageStandard>',
  'NOMINMAX', '/Zc:__cplusplus', '/utf-8', '/permissive')
$shapeOffenders = @()
foreach ($project in $projectFiles) {
  $content = [regex]::Replace((Get-Content -Path $project.FullName -Raw), '<!--.*?-->', '',
    [System.Text.RegularExpressions.RegexOptions]::Singleline)
  $outsideItems = [regex]::Replace($content, '<ClCompile Include="[^"]*">.*?</ClCompile>', '',
    [System.Text.RegularExpressions.RegexOptions]::Singleline)
  $found = @()
  if ($content.Contains($configPlatformGroup)) { $found += 'a per-configuration-and-platform ItemDefinitionGroup' }
  $found += @($languageLiterals | Where-Object { $outsideItems.Contains($_) })
  if ($found.Count -gt 0) {
    $relative = $project.FullName.Substring($RepoRoot.Length).TrimStart('\', '/')
    $shapeOffenders += "$relative ($($found -join ', '))"
  }
}
if ($shapeOffenders.Count -gt 0) {
  foreach ($offender in $shapeOffenders) {
    Write-Host "::error file=$($offender.Split(' ')[0])::Project setting shape: $offender. Write one ItemDefinitionGroup per configuration, put platform differences in a '`$(Platform)' delta group, and leave the language mode and the shared defines to Directory.Build.props."
  }
  throw "Project files repeat settings per configuration and platform or restate what Directory.Build.props owns."
}

Write-Host "Every project states its settings per configuration and leaves the language mode and the shared defines to Directory.Build.props."

# TECH_DEBT_AUDIT TD-111 (audit #566): every project whose code ships (the
# build graph's product and engine tags) compiles its Release configuration
# with control-flow guard and the SDL checks. The Subwoofer Routing VST3
# plug-in and the core library linked into it had the first and not the
# second, while common.pri's comment said every MSBuild product has both.
# The test projects get the pair from Tests/TestScaffold.props. A fixture
# tree holds only the projects its case needs, so a graph project that is
# not there is passed over; BuildScripts.Tests.ps1 holds the graph to the
# real tree.
Import-Module (Join-Path $PSScriptRoot "BuildModel.psm1") -Force
$hardeningOffenders = @()
$shipped = @(Get-EapoProjectGraph | Where-Object { $_.Tags -contains 'product' -or $_.Tags -contains 'engine' })
foreach ($entry in $shipped) {
  $projectPath = Join-Path $RepoRoot $entry.Path
  if (-not (Test-Path -LiteralPath $projectPath)) { continue }
  $content = [regex]::Replace((Get-Content -LiteralPath $projectPath -Raw), '<!--.*?-->', '',
    [System.Text.RegularExpressions.RegexOptions]::Singleline)
  $release = ([regex]::Matches($content, '<ItemDefinitionGroup[^>]*Release[^>]*>.*?</ItemDefinitionGroup>',
      [System.Text.RegularExpressions.RegexOptions]::Singleline) | ForEach-Object Value) -join "`n"
  $missing = @()
  if (-not $release.Contains('<ControlFlowGuard>Guard</ControlFlowGuard>')) { $missing += 'ControlFlowGuard' }
  if (-not $release.Contains('<SDLCheck>true</SDLCheck>')) { $missing += 'SDLCheck' }
  if ($missing.Count -gt 0) { $hardeningOffenders += "$($entry.Path) ($($missing -join ', '))" }
}
if ($hardeningOffenders.Count -gt 0) {
  foreach ($offender in $hardeningOffenders) {
    Write-Host "::error file=$($offender.Split(' ')[0])::Hardening switches missing: $offender. A shipped project sets <ControlFlowGuard>Guard</ControlFlowGuard> and <SDLCheck>true</SDLCheck> in its Release ItemDefinitionGroup."
  }
  throw "A shipped project's Release build lacks control-flow guard or the SDL checks."
}

Write-Host "Every shipped project compiles its Release build with control-flow guard and the SDL checks."

# audit #669 TD-172: the Android lock files repeat three pins of the manifest
# (their headers say "bump the two together"), and nothing compared them, so a
# bump on the Windows side alone left both CIs green on different versions.
# A fixture tree has no android/ folder and is passed over.
function Read-ShellPins {
  param([string]$Path)
  $pins = @{}
  foreach ($match in [regex]::Matches((Get-Content -LiteralPath $Path -Raw), "(?m)^([A-Z][A-Z0-9_]*)='([^']*)'\s*$")) {
    $pins[$match.Groups[1].Value] = $match.Groups[2].Value
  }
  return $pins
}
$depsLockPath = Join-Path $RepoRoot "android" "deps.lock"
$qtLockPath = Join-Path $RepoRoot "android" "qt.lock"
if ((Test-Path -LiteralPath $depsLockPath) -and (Test-Path -LiteralPath $qtLockPath)) {
  $depsLock = Read-ShellPins $depsLockPath
  $qtLock = Read-ShellPins $qtLockPath
  $qtbase = (Get-Content -LiteralPath (Join-Path $RepoRoot ".github/astra-review/reference-sources.json") -Raw | ConvertFrom-Json).qtbase
  $muparserx = $manifest.DependencyReleases['115dkk/muparserx']
  $lockPins = @(
    @{ File = 'android/deps.lock'; Name = 'MUPARSERX_VERSION'; Actual = $depsLock['MUPARSERX_VERSION']; Expected = $muparserx.Tag; Source = "DependencyReleases['115dkk/muparserx'].Tag" }
    @{ File = 'android/deps.lock'; Name = 'MUPARSERX_SHA256'; Actual = $depsLock['MUPARSERX_SHA256']; Expected = $muparserx.Sha256[[string]$depsLock['MUPARSERX_ASSET']]; Source = "DependencyReleases['115dkk/muparserx'].Sha256 of the asset MUPARSERX_ASSET names" }
    @{ File = 'android/deps.lock'; Name = 'HIGHWAY_COMMIT'; Actual = $depsLock['HIGHWAY_COMMIT']; Expected = $manifest.Shared.HighwayCommit; Source = 'Shared.HighwayCommit' }
    @{ File = 'android/qt.lock'; Name = 'QT_VERSION'; Actual = $qtLock['QT_VERSION']; Expected = $manifest.Shared.QtVersion; Source = 'Shared.QtVersion' }
    @{ File = 'android/qt.lock'; Name = 'QT_VERSION'; Actual = $qtLock['QT_VERSION']; Expected = $qtbase.version; Source = 'reference-sources.json qtbase.version' }
    @{ File = 'android/qt.lock'; Name = 'QT_SOURCE_URL'; Actual = $qtLock['QT_SOURCE_URL']; Expected = $qtbase.url; Source = 'reference-sources.json qtbase.url' }
    @{ File = 'android/qt.lock'; Name = 'QT_SOURCE_SHA256'; Actual = $qtLock['QT_SOURCE_SHA256']; Expected = $qtbase.sha256; Source = 'reference-sources.json qtbase.sha256' }
  )
  $lockErrors = 0
  foreach ($pin in $lockPins) {
    if ([string]::IsNullOrEmpty($pin.Actual) -or [string]::IsNullOrEmpty($pin.Expected) -or $pin.Actual -cne $pin.Expected) {
      Write-Host "::error file=$($pin.File)::$($pin.Name) is '$($pin.Actual)' but $($pin.Source) is '$($pin.Expected)'. Bump the two together."
      $lockErrors++
    }
  }
  if ($lockErrors -gt 0) {
    throw "An Android lock file disagrees with the manifest or ASTRA reference pins."
  }
  Write-Host "The $($lockPins.Count) pins the Android lock files share with the manifest and ASTRA match."
}
