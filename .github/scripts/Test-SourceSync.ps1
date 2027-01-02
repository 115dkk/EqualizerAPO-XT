<#
.SYNOPSIS
    Fails when an engine source Common.vcxproj compiles is missing from
    Editor/Editor.pro.

.DESCRIPTION
    The Editor deliberately does not link Common.lib: it compiles the engine
    sources itself so the analysis panel's FilterEngine runs under the Editor's
    own SIMD flags (audit #146 TD013, maintainer decision 2026-07-04, recorded in
    Editor.pro). The price of that decision is one engine source list maintained
    by hand in two files, and the two have drifted before (d66a523, b7c04a4).

    The drift is asymmetric, which is what makes it expensive: MSBuild stays
    green, and only the qmake Editor build notices, twenty minutes into a matrix
    leg on the runner, at the link step. This lint runs before the matrix starts.

    Only the Common.vcxproj -> Editor.pro direction is an error. The reverse is
    normal: Editor.pro also reaches outside the Editor directory for helpers
    Common.vcxproj does not compile at all (WindowsServiceControl, ApoRegistration,
    AudioFormatProbe, services/update - shared with DeviceSelector), so a ../
    entry with no ClCompile behind it is not reported.

    It then checks that every source and header the test projects list actually
    exists. Those lists are hand-written too and nothing checked them: a renamed
    or moved file leaves a stale entry that only surfaces as a compiler error
    partway through a matrix leg.
#>
param(
  [string]$RepoRoot = (Join-Path $PSScriptRoot ".." "..")
)

$ErrorActionPreference = "Stop"

# Sources Common.vcxproj compiles that Editor.pro is expected NOT to list. Each
# entry carries its reason; an exception without one is how such a list rots.
#
# Keep this list short. A self-registering translation unit that nothing names
# directly is an island in the link graph, so leaving it out of Editor.pro does
# not fail the link - it just silently removes the feature from the Editor. That
# is how the two MultiConvolution files went missing from #130 until this lint
# was written; they are now listed in Editor.pro rather than excused here.
$knownEditorOmissions = [ordered]@{
  "stdafx.cpp" = "MSBuild's precompiled-header creator (/Yc stdafx.h); qmake builds its own PCH unit from Editor/stable.h"
  "diagnostics/benchmark/MeasurementRun.cpp" = "Benchmark tools only; Editor launches BenchmarkApp as a separate process (audit #669 TD-165)"
  "diagnostics/benchmark/Verdict.cpp" = "Benchmark tools only; Editor launches BenchmarkApp as a separate process (audit #669 TD-165)"
  "diagnostics/benchmark/ProcessMemory.cpp" = "Benchmark tools only; Editor launches BenchmarkApp as a separate process (audit #669 TD-165)"
  "diagnostics/benchmark/MeasurementSession.cpp" = "Benchmark tools only; Editor launches BenchmarkApp as a separate process (audit #669 TD-165)"
  "diagnostics/benchmark/ImpulseResponse.cpp" = "Benchmark tools only; Editor launches BenchmarkApp as a separate process (audit #669 TD-165)"
  "diagnostics/benchmark/MeasurementRecord.cpp" = "Benchmark tools only; Editor launches BenchmarkApp as a separate process (audit #669 TD-165)"
}

$projectPath = Join-Path $RepoRoot "Common.vcxproj"
$proPath = Join-Path $RepoRoot "Editor" "Editor.pro"

# XmlDocument.Load handles the file's BOM and encoding declaration itself, but it
# resolves a relative path against the process directory rather than the
# PowerShell one, so hand it a fully resolved path.
$project = New-Object System.Xml.XmlDocument
$project.Load((Resolve-Path -LiteralPath $projectPath).ProviderPath)
# local-name() spares us an XmlNamespaceManager for the single MSBuild namespace;
# requiring @Include skips the ItemDefinitionGroup <ClCompile> setting blocks.
$commonSources = @(
  $project.SelectNodes("//*[local-name()='ClCompile'][@Include]") |
    ForEach-Object { $_.Include -replace '\\', '/' }
)

if ($commonSources.Count -eq 0) {
  throw "No <ClCompile Include=...> entries found in $projectPath, so this lint checked nothing."
}

# qmake lists the engine sources as "../<path>.cpp" continuation lines. Anchoring
# both ends keeps a ../ inside a comment or a variable assignment out of the set.
$proText = Get-Content -LiteralPath $proPath -Raw
$editorSources = @(
  [regex]::Matches($proText, '(?m)^\s*\.\./(\S+\.cpp)(?:\s*\\)?\s*$') |
    ForEach-Object { $_.Groups[1].Value }
)

# MSVC and qmake both treat these paths case-insensitively, so a case-only
# difference is not a build failure and must not be reported as one.
$editorLookup = [System.Collections.Generic.HashSet[string]]::new(
  [string[]]$editorSources, [System.StringComparer]::OrdinalIgnoreCase)

$missingInEditor = @($commonSources | Where-Object {
  -not $editorLookup.Contains($_) -and -not $knownEditorOmissions.Contains($_)
})
$omissionsNowInEditor = @($knownEditorOmissions.Keys | Where-Object { $editorLookup.Contains($_) })
$omissionsGoneFromCommon = @($knownEditorOmissions.Keys | Where-Object { $commonSources -notcontains $_ })

foreach ($source in $missingInEditor) {
  Write-Host "::error file=Editor/Editor.pro::Common.vcxproj compiles $source but Editor.pro does not. Add '../$source' to SOURCES, or record it in `$knownEditorOmissions in .github/scripts/Test-SourceSync.ps1 with its reason."
}
foreach ($source in $omissionsNowInEditor) {
  Write-Host "::error file=.github/scripts/Test-SourceSync.ps1::$source is recorded as a known omission but Editor.pro now compiles it. Drop it from `$knownEditorOmissions so the lint guards it from now on."
}
foreach ($source in $omissionsGoneFromCommon) {
  Write-Host "::error file=.github/scripts/Test-SourceSync.ps1::$source is recorded as a known omission but Common.vcxproj no longer compiles it. Drop it from `$knownEditorOmissions."
}

if ($missingInEditor.Count -gt 0 -or $omissionsNowInEditor.Count -gt 0 -or $omissionsGoneFromCommon.Count -gt 0) {
  throw "Common.vcxproj and Editor/Editor.pro engine source lists are out of sync."
}

$sharedCount = $commonSources.Count - $knownEditorOmissions.Count
Write-Host "Editor.pro compiles all $sharedCount shared engine sources from Common.vcxproj; known omissions: $($knownEditorOmissions.Keys -join ', ')."

# audit #669 TD-132: android/engine/CMakeLists.txt is a third list of the
# engine's sources, written by hand like Editor.pro's. A source added to
# Common.vcxproj and forgotten there builds on Windows, and the gap shows only
# when something in the Android or Linux build refers to it. So every Common
# source must be in the CMake list, or have its POSIX
# counterpart there (XPosix.cpp or XUnix.cpp beside X.cpp, and SendRingPosix
# for SendRingWin32), or be named below as Windows-only with the reason.
# A key that ends in '/' covers the sources directly in that folder.
$windowsOnlyEngineSources = [ordered]@{
  "stdafx.cpp" = "MSBuild's precompiled-header creator"
  "asio/AsioRegistration.cpp" = "registers ASIO drivers in the Windows registry"
  "asio/WrapperRecord.cpp" = "the ASIO wrapper's registry record"
  "asio/StreamFacts.cpp" = "facts about a running ASIO wrapper stream, read by the Windows tools"
  "devices/" = "Windows audio endpoints: APO registration, the install check, ASIO and Voicemeeter entries"
  "diagnostics/benchmark/" = "the Windows benchmark tools; nothing on Android runs them"
  "platform/windows/" = "Win32 adapters"
  "services/install/" = "COM self-registration"
  "services/power/" = "the Windows power scheme"
  "services/registry/ClsidRegistration.cpp" = "COM class registration"
  "services/registry/RegistryTransaction.cpp" = "transacted Windows registry writes"
  "services/registry/WindowsRegistry.cpp" = "the Windows registry itself"
  "vst/AbstractLibrary.cpp" = "the in-process Windows VST host"
  "vst/VST3PluginIIDs.cpp" = "the in-process Windows VST host"
  "vst/VST3Lifecycle.cpp" = "the in-process Windows VST host"
  "vst/VST3SpeakerMapping.cpp" = "the in-process Windows VST host"
  "vst/PluginUiThread.cpp" = "the in-process Windows VST host"
  "vst/PanelOpening.cpp" = "the in-process Windows VST host"
  "vst/PluginOpening.cpp" = "the in-process Windows VST host"
  "vst/FaultQuarantine.cpp" = "the in-process Windows VST host"
  "vst/InstanceBringUp.cpp" = "the in-process Windows VST host"
  "vst/VSTPluginInstance.cpp" = "the in-process Windows VST host"
  "vst/VST2Instance.cpp" = "the in-process Windows VST host"
  "vst/VST3Instance.cpp" = "the in-process Windows VST host"
  "vst/VST3Instance.Editor.cpp" = "the in-process Windows VST host"
  "vst/VST3Instance.Processing.cpp" = "the in-process Windows VST host"
  "vst/VST3Instance.State.cpp" = "the in-process Windows VST host"
  "vst/VSTPluginLibrary.cpp" = "the in-process Windows VST host"
  "filters/VSTPluginFilter.cpp" = "the filter of the in-process VST host"
  "filters/loudnessCorrection/LoudnessCorrectionFilter.cpp" = "follows the Windows endpoint volume"
  "filters/loudnessCorrection/VolumeController.cpp" = "reads the Windows endpoint volume"
  "runtime/concurrency/CorePlacement.cpp" = "Windows CPU sets"
  "runtime/ipc/EngineBeacon.cpp" = "a Windows named section read by the Windows tools"
  "runtime/ipc/NamedSection.cpp" = "Windows section mappings and security descriptors"
  "runtime/ipc/TailBeacon.cpp" = "a Windows named section read by the engine host"
  "text/TextFile.cpp" = "whole-file text writing for the Windows registry export"
}
$cmakePath = Join-Path $RepoRoot "android" "engine" "CMakeLists.txt"
# The Pester cases run this script against a minimal fake tree without android/.
if (Test-Path -LiteralPath $cmakePath) {
  # Only what the engine library compiles counts: the set() and the
  # list(APPEND) blocks of EAPO_ENGINE_SOURCES, without comments. The same
  # file also lists the sources of test programs, and a source that only a
  # test still names, or one commented out of the engine list, is not in the
  # engine.
  $cmakeText = (Get-Content -LiteralPath $cmakePath -Raw) -replace '(?m)#.*$', ''
  $cmakeSources = @(
    [regex]::Matches($cmakeText, '(?s)\b(?:set\s*\(\s*|list\s*\(\s*APPEND\s+)EAPO_ENGINE_SOURCES\b(.*?)\)') |
      ForEach-Object { [regex]::Matches($_.Groups[1].Value, '\$\{EAPO_ROOT\}/([\w./+-]+\.(?:cpp|c))') } |
      ForEach-Object { $_.Groups[1].Value }
  )
  if ($cmakeSources.Count -eq 0) {
    throw "No `${EAPO_ROOT}/... sources found in the EAPO_ENGINE_SOURCES blocks of $cmakePath, so this lint checked nothing."
  }
  # CMake builds on case-sensitive file systems, so the comparison is exact.
  $cmakeLookup = [System.Collections.Generic.HashSet[string]]::new([string[]]$cmakeSources, [System.StringComparer]::Ordinal)
  function Test-WindowsOnlyEngineSource {
    param([string]$Source)
    if ($windowsOnlyEngineSources.Contains($Source)) { return $true }
    $slash = $Source.LastIndexOf('/')
    return $slash -ge 0 -and $windowsOnlyEngineSources.Contains($Source.Substring(0, $slash + 1))
  }
  function Test-PosixCounterpart {
    param([string]$Source)
    $stem = $Source.Substring(0, $Source.Length - '.cpp'.Length)
    if ($stem.EndsWith('Win32')) { $stem = $stem.Substring(0, $stem.Length - 'Win32'.Length) }
    return $cmakeLookup.Contains("${stem}Posix.cpp") -or $cmakeLookup.Contains("${stem}Unix.cpp")
  }
  $missingInCmake = @($commonSources | Where-Object {
    -not $cmakeLookup.Contains($_) -and -not (Test-PosixCounterpart $_) -and -not (Test-WindowsOnlyEngineSource $_)
  })
  $staleWindowsOnly = @($windowsOnlyEngineSources.Keys | Where-Object {
    $key = $_
    if ($key.EndsWith('/')) {
      -not ($commonSources | Where-Object { $_.StartsWith($key, [System.StringComparison]::Ordinal) -and $_.IndexOf('/', $key.Length) -lt 0 })
    } else {
      $commonSources -cnotcontains $key
    }
  })
  $windowsOnlyNowInCmake = @($commonSources | Where-Object { (Test-WindowsOnlyEngineSource $_) -and $cmakeLookup.Contains($_) })
  foreach ($source in $missingInCmake) {
    Write-Host "::error file=android/engine/CMakeLists.txt::Common.vcxproj compiles $source but android/engine/CMakeLists.txt does not. Add it to the engine sources there (or its POSIX counterpart), or record it in `$windowsOnlyEngineSources in .github/scripts/Test-SourceSync.ps1 with the reason it is Windows-only."
  }
  foreach ($key in $staleWindowsOnly) {
    Write-Host "::error file=.github/scripts/Test-SourceSync.ps1::$key is recorded as Windows-only but Common.vcxproj compiles nothing it names. Drop it from `$windowsOnlyEngineSources."
  }
  foreach ($source in $windowsOnlyNowInCmake) {
    Write-Host "::error file=.github/scripts/Test-SourceSync.ps1::$source is recorded as Windows-only but android/engine/CMakeLists.txt compiles it. Drop it from `$windowsOnlyEngineSources so the lint guards it from now on."
  }
  if ($missingInCmake.Count -gt 0 -or $staleWindowsOnly.Count -gt 0 -or $windowsOnlyNowInCmake.Count -gt 0) {
    throw "Common.vcxproj and android/engine/CMakeLists.txt engine source lists are out of sync."
  }
  $windowsOnlyCount = @($commonSources | Where-Object { Test-WindowsOnlyEngineSource $_ }).Count
  Write-Host "android/engine/CMakeLists.txt compiles every Common.vcxproj engine source or its POSIX counterpart; $windowsOnlyCount are recorded as Windows-only."
}

# Every tracked MSBuild project, imported source list and .filters file is
# checked (audit #348 TD-74). The hand-written list this replaced named nine
# projects, so new probes and the product projects outside it went unchecked,
# and nothing looked at .filters files or at an entry listed twice. The Pester
# fixtures are plain folders rather than repositories, so without git the
# tree is walked instead.
function Get-ProjectFileList {
  param([string]$Root)
  $listed = @()
  if (Get-Command git -ErrorAction SilentlyContinue) {
    $listed = @(& git -C $Root ls-files -- '*.vcxproj' '*.props' '*.vcxproj.filters' 2>$null)
    if ($LASTEXITCODE -ne 0) { $listed = @() }
  }
  if ($listed.Count -eq 0) {
    $listed = @(Get-ChildItem -LiteralPath $Root -Recurse -File |
      Where-Object { $_.Name -like '*.vcxproj' -or $_.Name -like '*.props' -or $_.Name -like '*.vcxproj.filters' } |
      ForEach-Object { [System.IO.Path]::GetRelativePath($Root, $_.FullName) })
  }
  return @($listed | ForEach-Object { $_ -replace '\\', '/' })
}

# The ClCompile and ClInclude entries of one project file, each with the full
# path MSBuild resolves it to. MSBuild resolves a relative Include against the
# project directory; an imported source list spells its own directory as a
# property instead.
function Get-ProjectEntries {
  param([string]$Root, [string]$RelativePath)
  $path = Join-Path $Root $RelativePath
  $document = New-Object System.Xml.XmlDocument
  $document.Load((Resolve-Path -LiteralPath $path).ProviderPath)
  $directory = Split-Path -Parent $path
  foreach ($node in $document.SelectNodes("//*[local-name()='ClCompile' or local-name()='ClInclude'][@Include]")) {
    $include = $node.Include.Replace('$(MSBuildThisFileDirectory)', '')
    [pscustomobject]@{
      Include = $node.Include
      FullPath = [System.IO.Path]::GetFullPath((Join-Path $directory $include))
    }
  }
}

$projectFiles = Get-ProjectFileList -Root $RepoRoot
$projectErrors = @()
$checkedEntries = 0
$entriesByProject = @{}
foreach ($relative in @($projectFiles | Where-Object { $_ -notlike '*.filters' })) {
  $entries = @(Get-ProjectEntries -Root $RepoRoot -RelativePath $relative)
  $entriesByProject[$relative.ToLowerInvariant()] = $entries
  $seen = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::OrdinalIgnoreCase)
  foreach ($entry in $entries) {
    $checkedEntries++
    if (-not (Test-Path -LiteralPath $entry.FullPath)) {
      $projectErrors += "::error file=$relative::$relative lists $($entry.Include), which is not on disk. Update the project's source list or restore the file."
    }
    if (-not $seen.Add($entry.FullPath)) {
      $projectErrors += "::error file=$relative::$relative lists $($entry.Include) twice. MSBuild compiles it once but the duplicate hides which entry is meant; remove one."
    }
  }
}

# A .filters file only groups the entries of its project for the IDE. An entry
# the project does not list is a leftover of a rename or a removal.
# The other direction is not an error: an entry the project lists and its
# .filters file does not is shown at the top of the project in the IDE and
# builds the same (TECH_DEBT_AUDIT TD-72, audit #566).
$checkedFilters = 0
foreach ($relative in @($projectFiles | Where-Object { $_ -like '*.vcxproj.filters' })) {
  $checkedFilters++
  $projectRelative = $relative.Substring(0, $relative.Length - '.filters'.Length)
  $projectEntries = $entriesByProject[$projectRelative.ToLowerInvariant()]
  if ($null -eq $projectEntries) {
    $projectErrors += "::error file=$relative::$relative belongs to $projectRelative, which is not in the repository. Delete it."
    continue
  }
  $known = [System.Collections.Generic.HashSet[string]]::new(
    [string[]]@($projectEntries | ForEach-Object { $_.FullPath }), [System.StringComparer]::OrdinalIgnoreCase)
  foreach ($entry in @(Get-ProjectEntries -Root $RepoRoot -RelativePath $relative)) {
    if (-not $known.Contains($entry.FullPath)) {
      $projectErrors += "::error file=$relative::$relative groups $($entry.Include), which $projectRelative does not list. Remove the entry or add the file to the project."
    }
  }
}

foreach ($message in $projectErrors) {
  Write-Host $message
}
if ($projectErrors.Count -gt 0) {
  throw "A project file lists a missing or duplicate source, or a .filters file lists what its project does not."
}

Write-Host "The $($entriesByProject.Count) project files' $checkedEntries listed sources and headers all exist, none is listed twice, and the $checkedFilters .filters files list only their projects' entries."

# Audit #250 F071 compared the Qt apps' .pro and .vcxproj source lists here.
# Audit #348 TD-29 deleted the .vcxproj files (and UpdateChecker itself), so
# DeviceSelector builds from its .pro alone and there is no second list.

# Audit #422 T2: these suites self-register each no-argument test through
# TEST_CASE. A plain function can compile without entering the registry, so
# reject that spelling before it can silently return.
$selfRegisteringSuites = @(
  "HybridConvTests",
  "EngineOrchestrationTests",
  "EditorLogicTests",
  "AsioTests"
)
$plainTests = @()
$registeredCases = 0
$checkedSuites = 0
foreach ($suite in $selfRegisteringSuites) {
  $suiteDir = Join-Path $RepoRoot "Tests" $suite
  # The Pester cases run this script against a minimal fake tree.
  if (-not (Test-Path -LiteralPath $suiteDir)) { continue }
  $checkedSuites++
  foreach ($file in @(Get-ChildItem -LiteralPath $suiteDir -Filter "*.cpp" -File)) {
    $text = Get-Content -LiteralPath $file.FullName -Raw
    $registeredCases += [regex]::Matches($text, '(?m)^\s*TEST_CASE\s*\(').Count
    foreach ($match in [regex]::Matches($text, '(?m)^\s*(?:static\s+)?void\s+(test\w+)\s*\(\s*\)\s*(?:\r?\n\s*)?\{')) {
      $plainTests += "$suite/$($file.Name): $($match.Groups[1].Value) is a plain test function; define it with TEST_CASE"
    }
  }
}
if ($checkedSuites -gt 0 -and $registeredCases -eq 0) {
  throw "No TEST_CASE registrations found in the self-registering suites, so this lint checked nothing."
}
foreach ($entry in $plainTests) {
  Write-Host "::error::$entry"
}
if ($plainTests.Count -gt 0) {
  throw "A self-registering suite defines a test outside TEST_CASE."
}
Write-Host "All $registeredCases tests in the self-registering suites use TEST_CASE."

# TECH_DEBT_AUDIT TD-72 (audit #566): a test registers itself only when its
# file is compiled, and the suites' source lists are written by hand. A .cpp
# that sits in a suite's folder and is not in the suite's project builds
# nothing and fails nothing; its cases never run. A wildcard in the project
# would close the same gap, but it changes what an incremental build and the
# IDE do with a new file, so the list stays explicit and is checked here.
$uncompiledTests = @()
$suitesWithProject = 0
foreach ($suite in $selfRegisteringSuites) {
  $suiteProject = "Tests/$suite/$suite.vcxproj"
  $suiteEntries = $entriesByProject[$suiteProject.ToLowerInvariant()]
  # A fixture tree may hold a suite's folder without its project.
  if ($null -eq $suiteEntries) { continue }
  $suitesWithProject++
  $compiled = [System.Collections.Generic.HashSet[string]]::new(
    [string[]]@($suiteEntries | ForEach-Object { $_.FullPath }), [System.StringComparer]::OrdinalIgnoreCase)
  foreach ($file in @(Get-ChildItem -LiteralPath (Join-Path $RepoRoot "Tests" $suite) -Filter "*.cpp" -File)) {
    if (-not $compiled.Contains([System.IO.Path]::GetFullPath($file.FullName))) {
      $uncompiledTests += "::error file=Tests/$suite/$($file.Name)::Tests/$suite/$($file.Name) is not compiled by $suiteProject, so the tests in it never run. Add it to the project or delete it."
    }
  }
}
foreach ($message in $uncompiledTests) {
  Write-Host $message
}
if ($uncompiledTests.Count -gt 0) {
  throw "A self-registering suite has a test source on disk that its project does not compile."
}
Write-Host "The $suitesWithProject self-registering suites compile every test source in their folders."

$portableSuites = @{
  HybridConvTests = 'HYBRID_CONV_TEST_SOURCES'
  EngineOrchestrationTests = 'ENGINE_ORCHESTRATION_TEST_SOURCES'
}
$windowsOnlyTests = @{
  HybridConvTests = @(
    'SubwooferRoutingVst3Tests.cpp', 'ConfigPathPolicyTests.cpp', 'LoudnessCorrectionCommandTests.cpp',
    'VST3SpeakerMappingTests.cpp', 'VST3LifecycleTests.cpp', 'VstHostTests.cpp', 'Vst3HostTests.cpp',
    'HostEditServerTests.cpp', 'HostPanelTests.cpp'
  )
  EngineOrchestrationTests = @(
    'ApoFormatTests.cpp', 'AudioPathAllocationTests.cpp', 'ApoRegistrationTests.cpp', 'ChildApoTests.cpp',
    'CheckLoadTests.cpp', 'ClaudePluginTests.cpp', 'EditReviewTests.cpp', 'ConfigCheckerTests.cpp',
    'ConfigurationFileReaderTests.cpp', 'DeviceApoInfoTests.cpp', 'DevicePlanTests.cpp', 'DeviceTestPlanTests.cpp',
    'DeviceTestReceiverTests.cpp', 'DeviceTestRunTests.cpp', 'DeviceVocabularyTests.cpp', 'EngineBeaconTests.cpp',
    'TailBeaconTests.cpp', 'ProcessorFloorTests.cpp', 'CorePlacementTests.cpp', 'EngineOptionTests.cpp',
    'EngineLifecycleTests.cpp', 'MeasurementRunTests.cpp', 'BenchmarkResultTests.cpp', 'MeasurementSessionTests.cpp',
    'ImpulseResponseTests.cpp', 'InstallDiagnosticsTests.cpp', 'JudgedPathTests.cpp', 'NamedPipeSecurityTests.cpp',
    'RegistryConformanceTests.cpp', 'RegistryTransactionTests.cpp', 'RuntimeUtilityTests.cpp', 'TextFileTests.cpp',
    'SendRingTests.cpp', 'SendSeamTests.cpp', 'SendTests.cpp', 'SpatialCaptureTests.cpp', 'SpatialRenderTests.cpp',
    'SpatialBeaconTests.cpp', 'SampleIoTests.cpp', 'VoicemeeterTests.cpp'
  )
}
foreach ($suite in $portableSuites.Keys) {
  $entries = $entriesByProject["Tests/$suite/$suite.vcxproj"]
  if (-not $entries -or -not (Test-Path -LiteralPath $cmakePath)) { continue }
  $list = $portableSuites[$suite]
  $block = [regex]::Match($cmakeText, "(?s)\bset\s*\(\s*$list\b(.*?)\)").Groups[1].Value
  # Only files in the suite itself are shared, not POSIX adapters or dependencies.
  $portable = @([regex]::Matches($block, '\$\{EAPO_ROOT\}/Tests/' + $suite + '/([^/\s]+\.cpp)') |
    ForEach-Object { $_.Groups[1].Value })
  $windows = @($entries.Include | Where-Object { $_ -match '^[^/\\]+\.cpp$' })
  $drift = Compare-Object $windows ($portable + $windowsOnlyTests[$suite]) -CaseSensitive
  if ($drift) {
    throw "$suite.vcxproj and $list plus Windows-only tests disagree: $($drift.InputObject -join ', ')"
  }
}

# TECH_DEBT_AUDIT TD-72: the installation closure is listed three times. The
# suites import services/install/InstallSources.props; the two Qt applications
# list the same sources in their .pro files. Each application has to compile
# every one of them, and nothing compared the three lists.
$installEntries = $entriesByProject["services/install/installsources.props"]
if ($null -ne $installEntries) {
  $fullRoot = [System.IO.Path]::GetFullPath($RepoRoot)
  $installSources = @($installEntries | Where-Object { $_.FullPath -like '*.cpp' } | ForEach-Object {
      [System.IO.Path]::GetRelativePath($fullRoot, $_.FullPath) -replace '\\', '/' })
  $installErrors = @()
  foreach ($pro in @("Editor/Editor.pro", "DeviceSelector/DeviceSelector.pro")) {
    $proFile = Join-Path $RepoRoot $pro
    if (-not (Test-Path -LiteralPath $proFile)) {
      $installErrors += "::error::$pro is missing, so its install sources could not be compared."
      continue
    }
    $listed = [System.Collections.Generic.HashSet[string]]::new([string[]]@(
        [regex]::Matches((Get-Content -LiteralPath $proFile -Raw), '(?m)^\s*\.\./(\S+\.cpp)(?:\s*\\)?\s*$') |
          ForEach-Object { $_.Groups[1].Value }), [System.StringComparer]::OrdinalIgnoreCase)
    foreach ($source in $installSources) {
      if (-not $listed.Contains($source)) {
        $installErrors += "::error file=$pro::$pro does not compile $source, which services/install/InstallSources.props lists. Add '../$source' to its SOURCES."
      }
    }
  }
  foreach ($message in $installErrors) {
    Write-Host $message
  }
  if ($installErrors.Count -gt 0) {
    throw "A Qt application does not compile an install source that InstallSources.props lists."
  }
  Write-Host "Both Qt applications compile the $($installSources.Count) install sources of InstallSources.props."
}

# Audit #348 TD-80: docs/EnvironmentVariables.md calls itself the one list of
# EAPO_* variables, and ten the code reads were missing from it. Every EAPO_*
# name a C++ source reads from the environment must be written there.
# Audit #467 TD-74: include CRT, pathutil and script reads, and check the
# reverse direction too. EAPO_XT_* is included in the EAPO_* prefix.
$environmentDoc = Join-Path $RepoRoot "docs" "EnvironmentVariables.md"
if (Test-Path -LiteralPath $environmentDoc) {
  $documented = Get-Content -LiteralPath $environmentDoc -Raw
  $documentedNames = @([regex]::Matches($documented, '\bEAPO_[A-Z0-9_]+\b') |
    ForEach-Object { $_.Value } | Sort-Object -Unique)
  $readPatterns = @(
    '\b(?:qEnvironmentVariable\w*|qgetenv|GetEnvironmentVariable[AW]?|_wgetenv|getenv|pathutil::environmentVariable)\s*\(\s*(?:QStringLiteral\s*\(\s*)?L?"(?<name>EAPO_[A-Z0-9_]+)"',
    '\b_w?dupenv_s\s*\(\s*[^,;]+,\s*[^,;]+,\s*L?"(?<name>EAPO_[A-Z0-9_]+)"',
    # ConfigFileReference expands these literals via ExpandEnvironmentStringsW;
    # the read is indirect, so matching only environment API calls misses it.
    '%(?<name>EAPO_[A-Z0-9_]+)%'
  )
  $sources = @()
  if (Get-Command git -ErrorAction SilentlyContinue) {
    $sources = @(& git -C $RepoRoot ls-files -- '*.cpp' '*.h' '*.ps1' '*.psm1' 2>$null)
    if ($LASTEXITCODE -ne 0) { $sources = @() }
  }
  if ($sources.Count -eq 0) {
    $sources = @(Get-ChildItem -LiteralPath $RepoRoot -Recurse -File -Include '*.cpp', '*.h', '*.ps1', '*.psm1' |
      ForEach-Object { [System.IO.Path]::GetRelativePath($RepoRoot, $_.FullName) })
  }
  $read = @{}
  foreach ($source in $sources) {
    $source = $source -replace '\\', '/'
    $isScript = $source -match '\.ps(m)?1$'
    if ($isScript -and $source -notmatch '^(?:[^/]+|\.github/scripts/.+)\.ps(m)?1$') { continue }
    $text = Get-Content -LiteralPath (Join-Path $RepoRoot $source) -Raw
    if ($null -eq $text -or $text -notmatch 'EAPO_') { continue }
    if ($isScript) {
      # The AST distinguishes reads (including expandable strings) from plain
      # assignments, comments and single-quoted fixture text in Pester tests.
      $tokens = $null
      $parseErrors = $null
      $ast = [System.Management.Automation.Language.Parser]::ParseInput($text, [ref]$tokens, [ref]$parseErrors)
      if ($parseErrors.Count -gt 0) { throw "Cannot scan environment reads in ${source}: $($parseErrors[0].Message)" }
      $variables = $ast.FindAll({ param($node)
        $node -is [System.Management.Automation.Language.VariableExpressionAst] -and
          $node.VariablePath.UserPath -match '^env:EAPO_[A-Z0-9_]+$'
      }, $true)
      foreach ($variable in $variables) {
        $parent = $variable.Parent
        if ($parent -is [System.Management.Automation.Language.AssignmentStatementAst] -and
            $parent.Left -eq $variable -and $parent.Operator -eq 'Equals') { continue }
        $read[$variable.VariablePath.UserPath.Substring(4).ToUpperInvariant()] = $source
      }
      continue
    }
    # Preserve string/character literals while removing comments, so an example
    # in a comment cannot keep a removed variable in the document indefinitely.
    $text = [regex]::Replace($text, '(?s)"(?:\\.|[^"\\])*"|''(?:\\.|[^''\\])*''|(?<comment>//[^\r\n]*|/\*.*?\*/)',
      [System.Text.RegularExpressions.MatchEvaluator]{ param($match)
        if ($match.Groups['comment'].Success) { return ' ' }
        return $match.Value
      })
    foreach ($pattern in $readPatterns) {
      foreach ($match in [regex]::Matches($text, $pattern)) {
        $read[$match.Groups['name'].Value] = $source
      }
    }
  }
  # audit #669 TD-174: the Android build scripts read EAPO_* switches too, and
  # eleven of them were in no list. A shell read is $EAPO_X or ${EAPO_X...};
  # a Python read goes through os.environ. Comment lines are skipped, so an
  # example in a script's header does not count as a reader.
  foreach ($folder in @('android/scripts', 'android/runtime')) {
    $folderPath = Join-Path $RepoRoot $folder
    if (-not (Test-Path -LiteralPath $folderPath)) { continue }
    foreach ($file in @(Get-ChildItem -LiteralPath $folderPath -File | Where-Object { $_.Extension -in '.sh', '.py' })) {
      $code = (Get-Content -LiteralPath $file.FullName | Where-Object { $_ -notmatch '^\s*#' }) -join "`n"
      foreach ($match in [regex]::Matches($code, '\$\{?(?<name>EAPO_[A-Z0-9_]+)|os\.environ(?:\.get)?\s*[\[(]\s*[''"](?<name>EAPO_[A-Z0-9_]+)')) {
        $read[$match.Groups['name'].Value] = "$folder/$($file.Name)"
      }
    }
  }
  # The only workflow-only variable in this catalogue. Check its actual read
  # at its owning location, not assignments or arbitrary mentions in YAML.
  $codeqlPath = Join-Path $RepoRoot '.github' 'workflows' 'codeql.yml'
  if ((Test-Path -LiteralPath $codeqlPath) -and
      (Get-Content -LiteralPath $codeqlPath -Raw) -match '\$\{\{\s*env\.EAPO_CODEQL_MODEL_PACK\s*\}\}') {
    $read['EAPO_CODEQL_MODEL_PACK'] = '.github/workflows/codeql.yml'
  }
  $undocumented = @($read.Keys | Where-Object { $documentedNames -notcontains $_ } | Sort-Object)
  $unread = @($documentedNames | Where-Object { -not $read.ContainsKey($_) })
  foreach ($name in $undocumented) {
    Write-Host "::error file=docs/EnvironmentVariables.md::$($read[$name]) reads $name from the environment, but docs/EnvironmentVariables.md does not list it."
  }
  foreach ($name in $unread) {
    Write-Host "::error file=docs/EnvironmentVariables.md::docs/EnvironmentVariables.md lists $name, but no source or script reads it. Remove the stale entry or add its reader to this lint."
  }
  if ($undocumented.Count -gt 0 -or $unread.Count -gt 0) {
    throw "EAPO_* environment reads and docs/EnvironmentVariables.md are out of sync."
  }
  Write-Host "All $($read.Count) EAPO_* environment variables the code reads are listed in docs/EnvironmentVariables.md, and every listed variable has a reader."
}

# Audit #348 TD-66: a bulk insert once put a second licence header above
# files that already opened with the project sentence, and a GPL SPDX line
# above a BSD vendor header. A source file names the project once and
# declares one licence.
$headerSources = @()
if (Get-Command git -ErrorAction SilentlyContinue) {
  $headerSources = @(& git -C $RepoRoot ls-files -- '*.cpp' '*.h' 2>$null)
  if ($LASTEXITCODE -ne 0) { $headerSources = @() }
}
if ($headerSources.Count -eq 0) {
  $headerSources = @(Get-ChildItem -LiteralPath $RepoRoot -Recurse -File -Include '*.cpp', '*.h' |
    ForEach-Object { [System.IO.Path]::GetRelativePath($RepoRoot, $_.FullName) })
}
$headerProblems = @()
foreach ($source in $headerSources) {
  $text = Get-Content -LiteralPath (Join-Path $RepoRoot $source) -Raw
  if ($null -eq $text) { continue }
  $sentences = [regex]::Matches($text, 'This file is part of EqualizerAPO-XT, a system-wide equalizer').Count
  $licences = [regex]::Matches($text, 'SPDX-License-Identifier:').Count
  if ($sentences -gt 1) {
    $headerProblems += "::error file=$($source -replace '\\', '/')::names the project in $sentences licence headers; keep one."
  }
  if ($licences -gt 1) {
    $headerProblems += "::error file=$($source -replace '\\', '/')::declares $licences SPDX licences; a file declares one."
  }
}
foreach ($problem in $headerProblems) {
  Write-Host $problem
}
if ($headerProblems.Count -gt 0) {
  throw "A source file carries a duplicated licence header or more than one SPDX licence."
}
Write-Host "All $($headerSources.Count) C++ sources carry at most one licence header and one SPDX licence."

# Audit #422 TD-49: audit #275 B1 took the SkinManager singleton out of the
# skins' paint code, but eighteen skin sources kept including its header,
# which leaves the way back open. Skin code receives its tokens from its
# caller. Only SkinChromeOverlay.h may include the header: an overlay
# persists across skin switches on the real toolbar and asks which skin is
# current. The Pester fixtures have no Editor/skins, so the check skips them.
$skinsRoot = Join-Path $RepoRoot "Editor" "skins"
if (Test-Path -LiteralPath $skinsRoot) {
  $allowedSkinManagerIncludes = @("Editor/skins/shared/SkinChromeOverlay.h")
  $skinSources = @(Get-ChildItem -LiteralPath $skinsRoot -Recurse -File -Include '*.cpp', '*.h')
  $skinManagerIncludes = @()
  foreach ($file in $skinSources) {
    $relative = [System.IO.Path]::GetRelativePath($RepoRoot, $file.FullName) -replace '\\', '/'
    if ($allowedSkinManagerIncludes -contains $relative) { continue }
    $text = Get-Content -LiteralPath $file.FullName -Raw
    if ($null -ne $text -and $text -match '(?m)^\s*#\s*include\s*[<"](?:[^">]*/)?SkinManager\.h[">]') {
      $skinManagerIncludes += $relative
    }
  }
  foreach ($relative in $skinManagerIncludes) {
    Write-Host "::error file=$relative::includes SkinManager.h. Skin code receives its tokens from its caller (audit #275 B1); only Editor/skins/shared/SkinChromeOverlay.h may include it."
  }
  if ($skinManagerIncludes.Count -gt 0) {
    throw "A source under Editor/skins includes SkinManager.h."
  }
  Write-Host "None of the $($skinSources.Count) sources under Editor/skins includes SkinManager.h, apart from SkinChromeOverlay.h."
}

# Audit #467 TD-68: the endpoint harness must use the same APO identities,
# property keys and registry roots as the native installer. Parse literals only;
# importing the module is unnecessary, and this gate requires no build or registry.
$apoHarnessPath = Join-Path $RepoRoot '.github' 'scripts' 'ApoEndpointHarness.psm1'
# Other source-sync fixtures intentionally contain no endpoint harness.
if (Test-Path -LiteralPath $apoHarnessPath) {
  function Read-ContractHeader {
    param([string]$RelativePath)
    $text = Get-Content -LiteralPath (Join-Path $RepoRoot $RelativePath) -Raw
    return [regex]::Replace($text, '(?s)"(?:\\.|[^"\\])*"|''(?:\\.|[^''\\])*''|(?<comment>//[^\r\n]*|/\*.*?\*/)',
      [System.Text.RegularExpressions.MatchEvaluator]{ param($match)
        if ($match.Groups['comment'].Success) { return ' ' }
        return $match.Value
      })
  }

  function Get-ContractDeclaration {
    param([string]$Text, [string]$Name, [string]$Pattern)
    $matches = [regex]::Matches($Text, $Pattern.Replace('@NAME@', [regex]::Escape($Name)))
    if ($matches.Count -ne 1) { throw "Cannot extract APO contract declaration $Name (expected one declaration)." }
    return $matches[0].Groups['value'].Value
  }

  function Get-ContractGuid {
    param([string]$Text, [string]$Name)
    $body = Get-ContractDeclaration $Text $Name '(?s)\bGUID\s+@NAME@\s*=\s*\{(?<value>[^;]+)\};'
    $numbers = @([regex]::Matches($body, '0x[0-9a-fA-F]+') | ForEach-Object {
      [Convert]::ToUInt32($_.Value.Substring(2), 16)
    })
    if ($numbers.Count -ne 11 -or ($body -replace '0x[0-9a-fA-F]+|[\s,{}]', '') -ne '') {
      throw "Cannot extract APO contract GUID $Name."
    }
    return '{' + ('{0:X8}-{1:X4}-{2:X4}-{3:X2}{4:X2}-{5:X2}{6:X2}{7:X2}{8:X2}{9:X2}{10:X2}' -f $numbers) + '}'
  }

  $registry = Read-ContractHeader 'services/registry/RegistryPaths.h'
  $device = Read-ContractHeader 'services/registry/DeviceAPOInfoKeys.h'
  $expected = [ordered]@{
    EQ_PREMIX_GUID = Get-ContractGuid $registry 'EQUALIZERAPO_PRE_MIX_GUID'
    EQ_POSTMIX_GUID = Get-ContractGuid $registry 'EQUALIZERAPO_POST_MIX_GUID'
  }
  $propertyNames = [ordered]@{
    FX_LFX = 'lfxGuidValueName'
    FX_GFX = 'gfxGuidValueName'
    FX_SFX = 'sfxGuidValueName'
    FX_MFX = 'mfxGuidValueName'
    FX_EFX = 'efxGuidValueName'
    DEVICE_FRIENDLY_VALUE = 'deviceValueName'
    CHILD_PREMIX_VALUE = 'preMixChildGuidValueName'
  }
  foreach ($entry in $propertyNames.GetEnumerator()) {
    $expected[$entry.Key] = Get-ContractDeclaration $device $entry.Value '\b@NAME@\s*\[\s*\]\s*=\s*L"(?<value>[^"\r\n]+)"\s*;'
  }
  $macroPattern = '(?m)^\s*#define\s+@NAME@\s+L"(?<value>[^"\r\n]+)"\s*$'
  $commonRoot = Get-ContractDeclaration $device 'commonKeyPath' $macroPattern
  $appRoot = Get-ContractDeclaration $registry 'APP_REGPATH' $macroPattern
  $childSuffix = Get-ContractDeclaration $device 'childApoPath' '(?m)^\s*#define\s+@NAME@\s+APP_REGPATH\s+L"(?<value>[^"\r\n]+)"\s*$'
  $expected['MMDEVICES_ROOT'] = $commonRoot.Replace('\\', '\').Replace('HKEY_LOCAL_MACHINE\', 'HKLM\')
  $expected['CHILD_APO_ROOT'] = ($appRoot + $childSuffix).Replace('\\', '\').Replace('HKEY_LOCAL_MACHINE\', 'HKLM\')

  $tokens = $null
  $parseErrors = $null
  $ast = [System.Management.Automation.Language.Parser]::ParseFile($apoHarnessPath, [ref]$tokens, [ref]$parseErrors)
  if ($parseErrors.Count -gt 0) { throw "Cannot parse APO endpoint harness: $($parseErrors[0].Message)" }
  $functions = @($ast.FindAll({ param($node)
    $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq 'Get-ApoEndpointContract'
  }, $true))
  if ($functions.Count -ne 1) { throw 'Cannot find one Get-ApoEndpointContract function in the harness.' }
  $tables = @($functions[0].Body.FindAll({ param($node)
    $node -is [System.Management.Automation.Language.HashtableAst]
  }, $true))
  if ($tables.Count -ne 1) { throw 'Cannot find one literal APO endpoint contract table in the harness.' }
  $actual = $tables[0].SafeGetValue()
  $contractErrors = @()
  foreach ($entry in $expected.GetEnumerator()) {
    if (-not $actual.ContainsKey($entry.Key) -or $actual[$entry.Key] -ne $entry.Value) {
      $contractErrors += "APO endpoint contract $($entry.Key) differs: harness '$($actual[$entry.Key])', C++ '$($entry.Value)'."
    }
  }
  foreach ($key in $actual.Keys) {
    if (-not $expected.Contains($key)) { $contractErrors += "APO endpoint contract $key has no C++ declaration mapping in this lint." }
  }
  foreach ($message in $contractErrors) {
    Write-Host "::error file=.github/scripts/ApoEndpointHarness.psm1::$message"
  }
  if ($contractErrors.Count -gt 0) { throw 'APO endpoint harness and C++ headers are out of sync.' }
  Write-Host "All $($expected.Count) APO endpoint contract values match the C++ headers."
}

# Audit #422 T1/TD-47: EqualizerAPO.sln is kept for Visual Studio, but it
# is a third list of the MSBuild projects. It must name exactly the projects
# BuildModel.psm1 knows, or a project added to one silently misses the other.
Import-Module (Join-Path $PSScriptRoot "BuildModel.psm1") -Force
$solutionPath = Join-Path $RepoRoot "EqualizerAPO.sln"
$solutionProjects = @([regex]::Matches((Get-Content -LiteralPath $solutionPath -Raw),
    'Project\("\{[^}]+\}"\) = "[^"]+", "([^"]+\.vcxproj)"') | ForEach-Object { $_.Groups[1].Value })
$modelProjects = @(Get-EapoProjectGraph | ForEach-Object Path)
if ($solutionProjects.Count -eq 0) {
  throw "No projects found in $solutionPath, so this lint checked nothing."
}
$onlyInSolution = @($solutionProjects | Where-Object { $modelProjects -notcontains $_ })
$onlyInModel = @($modelProjects | Where-Object { $solutionProjects -notcontains $_ })
foreach ($path in $onlyInSolution) {
  Write-Host "::error file=EqualizerAPO.sln::$path is in the solution but not in .github/scripts/BuildModel.psm1."
}
foreach ($path in $onlyInModel) {
  Write-Host "::error file=.github/scripts/BuildModel.psm1::$path is in the build model but not in EqualizerAPO.sln."
}
if ($onlyInSolution.Count -gt 0 -or $onlyInModel.Count -gt 0) {
  throw "EqualizerAPO.sln and BuildModel.psm1 list different projects."
}
Write-Host "EqualizerAPO.sln and BuildModel.psm1 list the same $($modelProjects.Count) projects."
