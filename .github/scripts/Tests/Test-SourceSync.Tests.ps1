# Pester 5 tests for .github/scripts/Test-SourceSync.ps1
#
# The lint guards the one list this repository keeps by hand in two places: the
# engine sources Common.vcxproj compiles, and the ../ SOURCES entries Editor.pro
# compiles itself because the Editor deliberately does not link Common.lib
# (audit #146 TD013). The cases below lock the contract CI depends on - a
# matching pair passes, a dropped entry fails, separator and case differences are
# absorbed, Editor-only ../ sources are not an error, and the known-omission list
# has to stay true on both sides.
#
# Every case builds a temporary fixture tree instead of reading the real project
# files, so the tests keep their meaning when someone legitimately adds an engine
# source. The script runs out of process through `pwsh -Command ". '<script>'"`,
# the same shape GitHub's `shell: pwsh` uses, so the exit-code assertions
# describe what the workflow step actually gets when the lint throws.

BeforeAll {
    $script:ScriptPath = (Resolve-Path (Join-Path $PSScriptRoot '..' 'Test-SourceSync.ps1')).Path
    $script:SolutionPath = (Resolve-Path (Join-Path $PSScriptRoot '..' '..' '..' 'EqualizerAPO.sln')).Path
    $script:PwshExe = (Get-Process -Id $PID).Path
    $script:TempRoots = [System.Collections.Generic.List[string]]::new()

    # Mirrors $knownEditorOmissions in the script under test. Fixtures must carry
    # these on the Common side and only there, otherwise the lint reports the
    # list itself as stale - which is the behaviour two of the cases below check.
    $script:KnownOmissions = @(
        'stdafx.cpp'
        'diagnostics/benchmark/MeasurementRun.cpp'
        'diagnostics/benchmark/Verdict.cpp'
        'diagnostics/benchmark/ProcessMemory.cpp'
        'diagnostics/benchmark/MeasurementSession.cpp'
        'diagnostics/benchmark/ImpulseResponse.cpp'
        'diagnostics/benchmark/MeasurementRecord.cpp'
    )

    function New-FixtureRepo {
        param(
            [string[]]$CommonSources,
            [string[]]$EditorSources,
            [switch]$SkipKnownOmissions
        )
        $root = Join-Path ([System.IO.Path]::GetTempPath()) ("sourcesync-" + [guid]::NewGuid().ToString('N'))
        $script:TempRoots.Add($root)
        New-Item -ItemType Directory -Path (Join-Path $root 'Editor') -Force | Out-Null
        # The solution check compares against BuildModel.psm1 beside the
        # script, so the fixture carries the real solution file.
        Copy-Item -LiteralPath $script:SolutionPath -Destination (Join-Path $root 'EqualizerAPO.sln')

        $allCommon = @($CommonSources)
        if (-not $SkipKnownOmissions) { $allCommon += $script:KnownOmissions }

        # Backslash separators and an ItemDefinitionGroup <ClCompile> without an
        # Include, exactly like the real Common.vcxproj.
        $items = ($allCommon | ForEach-Object { '    <ClCompile Include="' + ($_ -replace '/', '\') + '" />' }) -join "`r`n"
        $vcxproj = @"
<?xml version="1.0" encoding="utf-8"?>
<Project DefaultTargets="Build" ToolsVersion="4.0" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <ItemDefinitionGroup>
    <ClCompile>
      <WarningLevel>Level3</WarningLevel>
    </ClCompile>
  </ItemDefinitionGroup>
  <ItemGroup>
$items
  </ItemGroup>
</Project>
"@
        # UTF-8 with BOM, like the real file.
        [System.IO.File]::WriteAllText((Join-Path $root 'Common.vcxproj'), $vcxproj, (New-Object System.Text.UTF8Encoding($true)))
        # Every project's entries must exist on disk (audit #348 TD-74), so the
        # fixture carries the sources Common.vcxproj lists.
        foreach ($source in $allCommon) {
            $sourcePath = Join-Path $root $source
            New-Item -ItemType Directory -Path (Split-Path -Parent $sourcePath) -Force | Out-Null
            [System.IO.File]::WriteAllText($sourcePath, '')
        }

        # A qmake SOURCES block: tab-indented continuation lines, Editor-local
        # entries mixed in, and a final line without the trailing backslash.
        $lines = @('SOURCES += main.cpp\')
        $lines += ($EditorSources | ForEach-Object { "`t$_ \" })
        $lines += "`tMainWindow.cpp"
        $lines += ''
        $lines += '# ../filters/CommentedOut.cpp'
        [System.IO.File]::WriteAllLines((Join-Path $root 'Editor' 'Editor.pro'), $lines)

        return $root
    }

    function Write-Project {
        param([string]$Path, [string[]]$Includes)
        New-Item -ItemType Directory -Path (Split-Path -Parent $Path) -Force | Out-Null
        $items = ($Includes | ForEach-Object { '    <ClCompile Include="' + $_ + '" />' }) -join "`r`n"
        $xml = @"
<?xml version="1.0" encoding="utf-8"?>
<Project DefaultTargets="Build" ToolsVersion="4.0" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <ItemGroup>
$items
  </ItemGroup>
</Project>
"@
        [System.IO.File]::WriteAllText($Path, $xml, (New-Object System.Text.UTF8Encoding($true)))
    }

    function Add-ApoContractFixture {
        param([string]$Root)
        $realRoot = Split-Path -Parent $script:SolutionPath
        foreach ($relative in @('.github/scripts/ApoEndpointHarness.psm1',
                'services/registry/RegistryPaths.h', 'services/registry/DeviceAPOInfoKeys.h')) {
            $destination = Join-Path $Root $relative
            New-Item -ItemType Directory -Path (Split-Path -Parent $destination) -Force | Out-Null
            Copy-Item -LiteralPath (Join-Path $realRoot $relative) -Destination $destination
        }
    }

    function Invoke-SourceSync {
        param([string]$RepoRoot)
        $output = & $script:PwshExe -NoProfile -NonInteractive -Command ". '$script:ScriptPath' -RepoRoot '$RepoRoot'" 2>&1
        return [pscustomobject]@{ ExitCode = $LASTEXITCODE; Output = ($output -join "`n") }
    }
}

AfterAll {
    foreach ($root in $script:TempRoots) {
        if (Test-Path -LiteralPath $root) { Remove-Item -LiteralPath $root -Recurse -Force }
    }
}

Describe "Test-SourceSync.ps1" {
    It "checks the real APO endpoint contract without a build" {
        $result = Invoke-SourceSync -RepoRoot (Split-Path -Parent $script:SolutionPath)
        $result.ExitCode | Should -Be 0
        $result.Output | Should -Match 'All 11 APO endpoint contract values match the C\+\+ headers'
    }

    It "rejects a changed APO contract value <Key>" -ForEach @(
        @{ Key = 'EQ_PREMIX_GUID'; Before = 'EACD2258'; After = 'EACD2259' }
        @{ Key = 'FX_SFX'; Before = '},5"'; After = '},99"' }
        @{ Key = 'MMDEVICES_ROOT'; Before = 'MMDevices'; After = 'ChangedDevices' }
        @{ Key = 'CHILD_APO_ROOT'; Before = 'Child APOs'; After = 'Changed APOs' }
    ) {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        Add-ApoContractFixture -Root $root
        $module = Join-Path $root '.github/scripts/ApoEndpointHarness.psm1'
        $text = [System.IO.File]::ReadAllText($module).Replace($Before, $After)
        [System.IO.File]::WriteAllText($module, $text)
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match ([regex]::Escape("APO endpoint contract $Key differs"))
    }

    It "rejects a missing C++ APO contract declaration" {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        Add-ApoContractFixture -Root $root
        $header = Join-Path $root 'services/registry/DeviceAPOInfoKeys.h'
        $text = [System.IO.File]::ReadAllText($header).Replace('sfxGuidValueName', 'renamedGuidValueName')
        [System.IO.File]::WriteAllText($header, $text)
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match 'Cannot extract APO contract declaration sfxGuidValueName'
    }

    It "passes when Editor.pro carries every engine source Common.vcxproj compiles" {
        $root = New-FixtureRepo `
            -CommonSources @('FilterEngine.cpp', 'filters/BiQuadFilter.cpp', 'services/logging/Logging.cpp') `
            -EditorSources @('../FilterEngine.cpp', '../filters/BiQuadFilter.cpp', '../services/logging/Logging.cpp')
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Be 0
        $result.Output | Should -Match "all 3 shared engine sources"
    }

    It "fails and names the file when Editor.pro is missing one engine source" {
        $root = New-FixtureRepo `
            -CommonSources @('FilterEngine.cpp', 'filters/BiQuadFilter.cpp', 'services/logging/Logging.cpp') `
            -EditorSources @('../FilterEngine.cpp', '../services/logging/Logging.cpp')
        $result = Invoke-SourceSync -RepoRoot $root

        # A non-zero exit code is the whole point in CI: the workflow step runs
        # this the same way and must not swallow the throw.
        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match ([regex]::Escape("::error file=Editor/Editor.pro::"))
        $result.Output | Should -Match ([regex]::Escape("filters/BiQuadFilter.cpp"))
    }

    It "does not fail on Editor-only sources that Common.vcxproj never compiles" {
        $root = New-FixtureRepo `
            -CommonSources @('FilterEngine.cpp') `
            -EditorSources @(
                '../FilterEngine.cpp'
                '../services/windows/WindowsService.cpp'
                '../services/install/ApoRegistration.cpp'
                '../services/audio/AudioFormatProbe.cpp'
                '../services/update/UpdateSession.cpp'
                '../services/update/VelopackBootstrap.cpp'
            )
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Be 0
    }

    It "absorbs the separator and case differences between the two file formats" {
        $root = New-FixtureRepo `
            -CommonSources @('engine/FilterEngine.Process.cpp', 'filters/loudnessCorrection/VolumeController.cpp') `
            -EditorSources @('../engine/filterengine.process.cpp', '../filters/loudnesscorrection/VolumeController.cpp')
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Be 0
    }

    It "fails when a known omission has become an Editor.pro source" {
        $root = New-FixtureRepo `
            -CommonSources @('FilterEngine.cpp') `
            -EditorSources @('../FilterEngine.cpp', '../stdafx.cpp')
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match "known omission but Editor.pro now compiles it"
    }

    It "fails when a known omission is no longer compiled by Common.vcxproj" {
        $root = New-FixtureRepo -SkipKnownOmissions `
            -CommonSources @('FilterEngine.cpp') `
            -EditorSources @('../FilterEngine.cpp')
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match "no longer compiles it"
    }

    It "reports a test project that lists a source which is not on disk" {
        $root = New-FixtureRepo `
            -CommonSources @('FilterEngine.cpp') `
            -EditorSources @('../FilterEngine.cpp')
        # A test project alongside the fixture, listing one file that exists and
        # one that does not - the shape a rename leaves behind.
        $projectDir = Join-Path $root 'Tests' 'EditorLogicTests'
        New-Item -ItemType Directory -Path $projectDir -Force | Out-Null
        [System.IO.File]::WriteAllText((Join-Path $projectDir 'Present.cpp'), '')
        $testProject = @"
<?xml version="1.0" encoding="utf-8"?>
<Project DefaultTargets="Build" ToolsVersion="4.0" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <ItemGroup>
    <ClCompile Include="Present.cpp" />
    <ClCompile Include="..\..\Editor\Renamed.cpp" />
  </ItemGroup>
</Project>
"@
        [System.IO.File]::WriteAllText((Join-Path $projectDir 'EditorLogicTests.vcxproj'), $testProject, (New-Object System.Text.UTF8Encoding($true)))

        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match "which is not on disk"
        $result.Output | Should -Match ([regex]::Escape("Renamed.cpp"))
    }

    It "passes when every source a test project lists exists" {
        $root = New-FixtureRepo `
            -CommonSources @('FilterEngine.cpp') `
            -EditorSources @('../FilterEngine.cpp')
        $projectDir = Join-Path $root 'Tests' 'HybridConvTests'
        New-Item -ItemType Directory -Path $projectDir -Force | Out-Null
        [System.IO.File]::WriteAllText((Join-Path $projectDir 'Suite.cpp'), "TEST_CASE(HybridConvTests, testPresent)`n{`n}`n")
        $testProject = @"
<?xml version="1.0" encoding="utf-8"?>
<Project DefaultTargets="Build" ToolsVersion="4.0" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <ItemGroup>
    <ClCompile Include="Suite.cpp" />
    <ClCompile Include="..\..\FilterEngine.cpp" />
  </ItemGroup>
</Project>
"@
        [System.IO.File]::WriteAllText((Join-Path $projectDir 'HybridConvTests.vcxproj'), $testProject, (New-Object System.Text.UTF8Encoding($true)))
        [System.IO.File]::WriteAllText((Join-Path $root 'FilterEngine.cpp'), '')

        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Be 0
        $result.Output | Should -Match "listed sources and headers all exist"
    }

    It "checks every project in the tree, not only the test suites" {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        Write-Project -Path (Join-Path $root 'Benchmark' 'Benchmark.vcxproj') -Includes @('Benchmark.cpp')
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match ([regex]::Escape("Benchmark/Benchmark.vcxproj lists Benchmark.cpp, which is not on disk"))
    }

    It "reports an entry a project lists twice" {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        $projectDir = Join-Path $root 'Tests' 'EditorLogicTests'
        Write-Project -Path (Join-Path $projectDir 'EditorLogicTests.vcxproj') -Includes @('Suite.cpp', '..\..\FilterEngine.cpp', '..\..\filterengine.cpp')
        [System.IO.File]::WriteAllText((Join-Path $projectDir 'Suite.cpp'), '')
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match "twice"
    }

    It "reports a .filters entry its project does not list" {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        Write-Project -Path (Join-Path $root 'Common.vcxproj.filters') -Includes @('FilterEngine.cpp', 'Removed.cpp')
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match ([regex]::Escape("Common.vcxproj.filters groups Removed.cpp"))
    }

    It "reports a .filters file whose project is gone" {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        Write-Project -Path (Join-Path $root 'DeviceSelector' 'DeviceSelector.vcxproj.filters') -Includes @('main.cpp')
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match "which is not in the repository"
    }

    It "passes when a .filters file groups a subset of its project" {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp', 'Other.cpp') -EditorSources @('../FilterEngine.cpp', '../Other.cpp')
        Write-Project -Path (Join-Path $root 'Common.vcxproj.filters') -Includes @('FilterEngine.cpp')
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Be 0
        $result.Output | Should -Match "list only their projects' entries"
    }

    It "reports a test source on disk that its suite's project does not compile" {
        # TECH_DEBT_AUDIT TD-72 (audit #566): static registration only happens
        # for a file the project compiles. A .cpp left out of the list builds
        # nothing, fails nothing, and its TEST_CASEs never run.
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        $suiteDir = Join-Path $root 'Tests' 'AsioTests'
        New-Item -ItemType Directory -Path $suiteDir -Force | Out-Null
        [System.IO.File]::WriteAllText((Join-Path $suiteDir 'Listed.cpp'), "TEST_CASE(AsioTests, testListed)`n{`n}`n")
        [System.IO.File]::WriteAllText((Join-Path $suiteDir 'Forgotten.cpp'), "TEST_CASE(AsioTests, testForgotten)`n{`n}`n")
        Write-Project -Path (Join-Path $suiteDir 'AsioTests.vcxproj') -Includes @('Listed.cpp')
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match ([regex]::Escape("Tests/AsioTests/Forgotten.cpp is not compiled by Tests/AsioTests/AsioTests.vcxproj"))
        $result.Output | Should -Not -Match ([regex]::Escape("Listed.cpp is not compiled"))
    }

    It "passes a suite whose project compiles every test source in its folder" {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        $suiteDir = Join-Path $root 'Tests' 'AsioTests'
        New-Item -ItemType Directory -Path $suiteDir -Force | Out-Null
        [System.IO.File]::WriteAllText((Join-Path $suiteDir 'Listed.cpp'), "TEST_CASE(AsioTests, testListed)`n{`n}`n")
        Write-Project -Path (Join-Path $suiteDir 'AsioTests.vcxproj') -Includes @('Listed.cpp')
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Be 0
        $result.Output | Should -Match "compile every test source in their folders"
    }

    It "reports an install source that one of the Qt applications does not compile" {
        # TECH_DEBT_AUDIT TD-72: the installation closure is listed three
        # times (InstallSources.props for the suites, the two .pro files for
        # the applications) and nothing compared the three.
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @(
            '../FilterEngine.cpp', '../services/install/ApoRegistration.cpp', '../services/windows/WindowsService.cpp')
        $installDir = Join-Path $root 'services' 'install'
        New-Item -ItemType Directory -Path $installDir, (Join-Path $root 'services' 'windows'), (Join-Path $root 'DeviceSelector') -Force | Out-Null
        [System.IO.File]::WriteAllText((Join-Path $installDir 'ApoRegistration.cpp'), '')
        [System.IO.File]::WriteAllText((Join-Path $root 'services' 'windows' 'WindowsService.cpp'), '')
        $props = @"
<?xml version="1.0" encoding="utf-8"?>
<Project>
  <ItemGroup>
    <ClCompile Include="`$(MSBuildThisFileDirectory)ApoRegistration.cpp" />
    <ClCompile Include="`$(MSBuildThisFileDirectory)..\windows\WindowsService.cpp" />
  </ItemGroup>
</Project>
"@
        [System.IO.File]::WriteAllText((Join-Path $installDir 'InstallSources.props'), $props, (New-Object System.Text.UTF8Encoding($true)))
        [System.IO.File]::WriteAllLines((Join-Path $root 'DeviceSelector' 'DeviceSelector.pro'), @(
            'SOURCES += main.cpp \', "`t../services/install/ApoRegistration.cpp \", "`tstdafx.cpp"))
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match ([regex]::Escape("DeviceSelector/DeviceSelector.pro does not compile services/windows/WindowsService.cpp"))
        $result.Output | Should -Not -Match ([regex]::Escape("Editor/Editor.pro does not compile"))

        [System.IO.File]::WriteAllLines((Join-Path $root 'DeviceSelector' 'DeviceSelector.pro'), @(
            'SOURCES += main.cpp \', "`t../services/install/ApoRegistration.cpp \", "`t../services/windows/WindowsService.cpp \", "`tstdafx.cpp"))
        $result = Invoke-SourceSync -RepoRoot $root
        $result.ExitCode | Should -Be 0
        $result.Output | Should -Match "Both Qt applications compile the 2 install sources"
    }

    It "accepts tests declared through the self-registration seam" {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        $suiteDir = Join-Path $root 'Tests' 'EditorLogicTests'
        New-Item -ItemType Directory -Path $suiteDir -Force | Out-Null
        [System.IO.File]::WriteAllText((Join-Path $suiteDir 'Registered.cpp'),
            "TEST_CASE(EditorLogicTests, testRegistered)`n{`n}`n")
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Be 0
        $result.Output | Should -Match "All 1 tests in the self-registering suites use TEST_CASE"
    }

    It "rejects a no-argument test function outside TEST_CASE" {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        $suiteDir = Join-Path $root 'Tests' 'EngineOrchestrationTests'
        New-Item -ItemType Directory -Path $suiteDir -Force | Out-Null
        [System.IO.File]::WriteAllText((Join-Path $suiteDir 'Forgotten.cpp'),
            "TEST_CASE(EngineOrchestrationTests, testRegistered)`n{`n}`nstatic void testForgotten()`n{`n}`n")
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match "testForgotten is a plain test function"
        $result.Output | Should -Match "defines a test outside TEST_CASE"
    }

    It "requires every EAPO_ variable the code reads to be in the environment variable list" {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        New-Item -ItemType Directory -Path (Join-Path $root 'docs') -Force | Out-Null
        [System.IO.File]::WriteAllText((Join-Path $root 'docs' 'EnvironmentVariables.md'), "- ``EAPO_KNOWN`` - listed.")
        [System.IO.File]::WriteAllText((Join-Path $root 'FilterEngine.cpp'),
            'auto a = qEnvironmentVariableIsSet("EAPO_KNOWN"); auto b = GetEnvironmentVariableW(L"EAPO_HIDDEN", v, 8);')
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match "reads EAPO_HIDDEN"
        $result.Output | Should -Not -Match "reads EAPO_KNOWN"

        [System.IO.File]::WriteAllText((Join-Path $root 'docs' 'EnvironmentVariables.md'), "- ``EAPO_KNOWN``, ``EAPO_HIDDEN``")
        $result = Invoke-SourceSync -RepoRoot $root
        $result.ExitCode | Should -Be 0
        $result.Output | Should -Match "All 2 EAPO_\* environment variables"
    }

    It "recognises the environment read <Read>" -ForEach @(
        @{ Read = '_wdupenv_s(&buffer, &length, L"EAPO_XT_HIDDEN");' }
        @{ Read = '_dupenv_s(&buffer, &length, "EAPO_XT_HIDDEN");' }
        @{ Read = 'GetEnvironmentVariableA("EAPO_XT_HIDDEN", buffer, 32);' }
        @{ Read = 'GetEnvironmentVariableW(L"EAPO_XT_HIDDEN", buffer, 32);' }
        @{ Read = 'GetEnvironmentVariable(L"EAPO_XT_HIDDEN", buffer, 32);' }
        @{ Read = 'pathutil::environmentVariable (L"EAPO_XT_HIDDEN");' }
        @{ Read = 'qEnvironmentVariable("EAPO_XT_HIDDEN");' }
        @{ Read = 'qEnvironmentVariableIsSet("EAPO_XT_HIDDEN");' }
        @{ Read = 'qEnvironmentVariableIsEmpty("EAPO_XT_HIDDEN");' }
        @{ Read = 'qEnvironmentVariableIntValue("EAPO_XT_HIDDEN", &ok);' }
        @{ Read = 'qgetenv("EAPO_XT_HIDDEN");' }
        @{ Read = '_wgetenv(L"EAPO_XT_HIDDEN");' }
        @{ Read = 'getenv("EAPO_XT_HIDDEN");' }
        @{ Read = 'ConfigFileReference::target(L"", L"\"%EAPO_XT_HIDDEN%\"");' }
    ) {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        New-Item -ItemType Directory -Path (Join-Path $root 'docs') -Force | Out-Null
        $doc = Join-Path $root 'docs' 'EnvironmentVariables.md'
        [System.IO.File]::WriteAllText($doc, '# Environment variables')
        [System.IO.File]::WriteAllText((Join-Path $root 'FilterEngine.cpp'), $Read)
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match 'reads EAPO_XT_HIDDEN'

        [System.IO.File]::WriteAllText($doc, '- `EAPO_XT_HIDDEN` - listed.')
        $result = Invoke-SourceSync -RepoRoot $root
        $result.ExitCode | Should -Be 0
        $result.Output | Should -Match 'All 1 EAPO_\* environment variables'
    }

    It "checks PowerShell environment reads in <Script>" -ForEach @(
        @{ Script = 'local.ps1'; Read = '$value = $env:EAPO_SCRIPT_ONLY' }
        @{ Script = '.github/scripts/Read.ps1'; Read = 'Write-Host "$env:EAPO_SCRIPT_ONLY"' }
        @{ Script = '.github/scripts/nested/Read.psm1'; Read = '$value = ${env:EAPO_SCRIPT_ONLY}' }
        @{ Script = '.github/scripts/Read.ps1'; Read = '$env:EAPO_SCRIPT_ONLY += "suffix"' }
        @{ Script = '.github/scripts/Read.ps1'; Read = '$env:EAPO_SCRIPT_ONLY = $env:EAPO_SCRIPT_ONLY' }
    ) {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        New-Item -ItemType Directory -Path (Join-Path $root 'docs') -Force | Out-Null
        $doc = Join-Path $root 'docs' 'EnvironmentVariables.md'
        [System.IO.File]::WriteAllText($doc, '# Environment variables')
        $path = Join-Path $root $Script
        New-Item -ItemType Directory -Path (Split-Path -Parent $path) -Force | Out-Null
        [System.IO.File]::WriteAllText($path, $Read)
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match 'reads EAPO_SCRIPT_ONLY'

        [System.IO.File]::WriteAllText($doc, '- `EAPO_SCRIPT_ONLY` - listed.')
        $result = Invoke-SourceSync -RepoRoot $root
        $result.ExitCode | Should -Be 0
    }

    It "does not count assignments, comments, literal strings or standard PowerShell variables as reads" {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        New-Item -ItemType Directory -Path (Join-Path $root 'docs') -Force | Out-Null
        [System.IO.File]::WriteAllText((Join-Path $root 'docs' 'EnvironmentVariables.md'), '# Environment variables')
        [System.IO.File]::WriteAllText((Join-Path $root 'local.ps1'), @'
$env:EAPO_WRITE_ONLY = 'value'
# $env:EAPO_COMMENT
$text = '$env:EAPO_LITERAL'
$value = "$env:PATH;$env:TEMP;$env:GITHUB_WORKSPACE;$env:RUNNER_TEMP"
'@)
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Be 0
        $result.Output | Should -Match 'All 0 EAPO_\* environment variables'
    }

    It "rejects a documented variable with no reader even if a script writes it" {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        New-Item -ItemType Directory -Path (Join-Path $root 'docs') -Force | Out-Null
        [System.IO.File]::WriteAllText((Join-Path $root 'docs' 'EnvironmentVariables.md'), '- `EAPO_REMOVED` - stale.')
        [System.IO.File]::WriteAllText((Join-Path $root 'local.ps1'), '$env:EAPO_REMOVED = "value"')
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match 'lists EAPO_REMOVED, but no source or script reads it'
    }

    It "does not treat C++ setters or commented-out reads as readers" {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        New-Item -ItemType Directory -Path (Join-Path $root 'docs') -Force | Out-Null
        [System.IO.File]::WriteAllText((Join-Path $root 'docs' 'EnvironmentVariables.md'), '- `EAPO_REMOVED` - stale.')
        [System.IO.File]::WriteAllText((Join-Path $root 'FilterEngine.cpp'), @'
// getenv("EAPO_REMOVED");
/* ConfigFileReference::target(L"", L"%EAPO_REMOVED%"); */
SetEnvironmentVariableW(L"EAPO_REMOVED", L"value");
_wputenv_s(L"EAPO_REMOVED", L"value");
qputenv("EAPO_REMOVED", "value");
'@)
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match 'lists EAPO_REMOVED, but no source or script reads it'
    }

    It "keeps scripts outside the root and .github/scripts out of the scan" {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        New-Item -ItemType Directory -Path (Join-Path $root 'docs'), (Join-Path $root 'tools') -Force | Out-Null
        [System.IO.File]::WriteAllText((Join-Path $root 'docs' 'EnvironmentVariables.md'), '# Environment variables')
        [System.IO.File]::WriteAllText((Join-Path $root 'tools' 'fixture.ps1'), '$value = $env:EAPO_OUTSIDE')
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Be 0
        $result.Output | Should -Match 'All 0 EAPO_\* environment variables'
    }

    It "counts the CodeQL model-pack read only in its owning workflow" {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        New-Item -ItemType Directory -Path (Join-Path $root 'docs'), (Join-Path $root '.github' 'workflows') -Force | Out-Null
        [System.IO.File]::WriteAllText((Join-Path $root 'docs' 'EnvironmentVariables.md'), '- `EAPO_CODEQL_MODEL_PACK` - workflow-only.')
        $workflow = Join-Path $root '.github' 'workflows' 'codeql.yml'
        [System.IO.File]::WriteAllText($workflow, 'value: "${{ env.EAPO_CODEQL_MODEL_PACK }}"')
        $result = Invoke-SourceSync -RepoRoot $root
        $result.ExitCode | Should -Be 0

        [System.IO.File]::WriteAllText($workflow, 'EAPO_CODEQL_MODEL_PACK: set-only')
        $result = Invoke-SourceSync -RepoRoot $root
        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match 'lists EAPO_CODEQL_MODEL_PACK, but no source or script reads it'
    }

    It "fails on a second licence header or a second SPDX licence in one source" {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        $header = "/*`n`tThis file is part of EqualizerAPO-XT, a system-wide equalizer.`n`tSPDX-License-Identifier: GPL-2.0-or-later`n*/`n"
        [System.IO.File]::WriteAllText((Join-Path $root 'FilterEngine.cpp'), $header + "/*`n`tThis file is part of EqualizerAPO-XT, a system-wide equalizer.`n*/`n")
        [System.IO.File]::WriteAllText((Join-Path $root 'Vendor.h'), $header + "/* SPDX-License-Identifier: BSD-2-Clause */`n")
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match ([regex]::Escape("::error file=FilterEngine.cpp::names the project in 2 licence headers"))
        $result.Output | Should -Match ([regex]::Escape("::error file=Vendor.h::declares 2 SPDX licences"))

        [System.IO.File]::WriteAllText((Join-Path $root 'FilterEngine.cpp'), $header)
        [System.IO.File]::WriteAllText((Join-Path $root 'Vendor.h'), "/* SPDX-License-Identifier: BSD-2-Clause */`n")
        $result = Invoke-SourceSync -RepoRoot $root
        $result.ExitCode | Should -Be 0
        $result.Output | Should -Match "at most one licence header and one SPDX licence"
    }

    It "fails when the solution and the build model list different projects" {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        $solution = Join-Path $root 'EqualizerAPO.sln'
        $text = [System.IO.File]::ReadAllText($solution)
        $text = $text -replace '"Benchmark\\Benchmark\.vcxproj"', '"Tools\Renamed\Renamed.vcxproj"'
        [System.IO.File]::WriteAllText($solution, $text)
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match ([regex]::Escape("Tools\Renamed\Renamed.vcxproj is in the solution but not in"))
        $result.Output | Should -Match ([regex]::Escape("Benchmark\Benchmark.vcxproj is in the build model but not in EqualizerAPO.sln"))
    }

    It "fails when a skin source includes SkinManager.h, except SkinChromeOverlay.h" {
        $root = New-FixtureRepo -CommonSources @('FilterEngine.cpp') -EditorSources @('../FilterEngine.cpp')
        $skins = Join-Path $root 'Editor' 'skins'
        New-Item -ItemType Directory -Path (Join-Path $skins 'shared'), (Join-Path $skins 'rack' 'cards') -Force | Out-Null
        [System.IO.File]::WriteAllText((Join-Path $skins 'shared' 'SkinChromeOverlay.h'), "#include `"Editor/SkinManager.h`"`n")
        [System.IO.File]::WriteAllText((Join-Path $skins 'rack' 'cards' 'RackCard.cpp'), "#include `"Editor/SkinTokens.h`"`n")
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Be 0
        $result.Output | Should -Match "None of the 2 sources under Editor/skins includes SkinManager.h"

        [System.IO.File]::WriteAllText((Join-Path $skins 'rack' 'cards' 'RackCard.cpp'), "#include `"Editor/SkinTokens.h`"`n#include `"Editor/SkinManager.h`"`n")
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match ([regex]::Escape("::error file=Editor/skins/rack/cards/RackCard.cpp::includes SkinManager.h"))
        $result.Output | Should -Not -Match ([regex]::Escape("file=Editor/skins/shared/SkinChromeOverlay.h"))
    }

    It "refuses to pass when it could not read any ClCompile entry" {
        $root = New-FixtureRepo -SkipKnownOmissions -CommonSources @() -EditorSources @('../FilterEngine.cpp')
        $result = Invoke-SourceSync -RepoRoot $root

        $result.ExitCode | Should -Not -Be 0
        $result.Output | Should -Match "checked nothing"
    }

    Context "android/engine/CMakeLists.txt (audit #669 TD-132)" {
        BeforeAll {
            # One source for every record of $windowsOnlyEngineSources in the
            # script under test, so the fixture's Common list keeps those
            # records true the way the real one does. Read from the script, so
            # a new record needs no change here.
            $scriptText = [System.IO.File]::ReadAllText($script:ScriptPath)
            $table = [regex]::Match($scriptText, '(?s)\$windowsOnlyEngineSources = \[ordered\]@\{(.*?)\r?\n\}').Groups[1].Value
            $script:WindowsOnlySamples = @(
                [regex]::Matches($table, '(?m)^\s*"([^"]+)"\s*=') | ForEach-Object {
                    $key = $_.Groups[1].Value
                    if ($key -eq 'stdafx.cpp') { return }
                    if ($key.EndsWith('/')) { "${key}WindowsOnly.cpp" } else { $key }
                }
            )
            $script:WindowsOnlySamples.Count | Should -BeGreaterThan 5

            function New-CmakeFixture {
                param([string[]]$CommonSources, [string[]]$CmakeSources)
                $allCommon = @($CommonSources) + $script:WindowsOnlySamples
                $root = New-FixtureRepo -CommonSources $allCommon -EditorSources @($allCommon | ForEach-Object { "../$_" })
                $lines = @('set(EAPO_ENGINE_SOURCES')
                $lines += ($CmakeSources | ForEach-Object { '    ${EAPO_ROOT}/' + $_ })
                $lines += ')'
                $cmake = Join-Path $root 'android/engine/CMakeLists.txt'
                New-Item -ItemType Directory -Path (Split-Path -Parent $cmake) -Force | Out-Null
                [System.IO.File]::WriteAllLines($cmake, $lines)
                return $root
            }
        }

        It "passes when the CMake list carries each engine source or its POSIX counterpart" {
            $root = New-CmakeFixture `
                -CommonSources @('filters/Gain.cpp', 'engine/Reader.cpp', 'Editor/Codec.cpp', 'runtime/ipc/RingWin32.cpp') `
                -CmakeSources @('filters/Gain.cpp', 'engine/ReaderPosix.cpp', 'Editor/CodecUnix.cpp', 'runtime/ipc/RingPosix.cpp')
            $result = Invoke-SourceSync -RepoRoot $root

            $result.ExitCode | Should -Be 0 -Because $result.Output
            $result.Output | Should -Match 'android/engine/CMakeLists.txt compiles every Common.vcxproj engine source'
        }

        It "rejects an engine source the CMake list does not carry" {
            $root = New-CmakeFixture `
                -CommonSources @('filters/Gain.cpp', 'filters/NewFilterFactory.cpp') `
                -CmakeSources @('filters/Gain.cpp')
            $result = Invoke-SourceSync -RepoRoot $root

            $result.ExitCode | Should -Not -Be 0
            $result.Output | Should -Match 'Common.vcxproj compiles filters/NewFilterFactory.cpp but android/engine/CMakeLists.txt does not'
        }

        It "rejects an engine source that only a test program or a comment still names" -ForEach @(
            @{ Tail = @('add_executable(SomeTests', '    ${EAPO_ROOT}/filters/NewFilterFactory.cpp', ')') }
            @{ Tail = @('list(APPEND EAPO_ENGINE_SOURCES', '    # ${EAPO_ROOT}/filters/NewFilterFactory.cpp', ')') }
        ) {
            $root = New-CmakeFixture `
                -CommonSources @('filters/Gain.cpp', 'filters/NewFilterFactory.cpp') `
                -CmakeSources @('filters/Gain.cpp')
            Add-Content -LiteralPath (Join-Path $root 'android/engine/CMakeLists.txt') -Value $Tail
            $result = Invoke-SourceSync -RepoRoot $root

            $result.ExitCode | Should -Not -Be 0
            $result.Output | Should -Match 'Common.vcxproj compiles filters/NewFilterFactory.cpp but android/engine/CMakeLists.txt does not'
        }

        It "reads a source appended to the engine list in a later block" {
            $root = New-CmakeFixture `
                -CommonSources @('filters/Gain.cpp', 'filters/NewFilterFactory.cpp') `
                -CmakeSources @('filters/Gain.cpp')
            Add-Content -LiteralPath (Join-Path $root 'android/engine/CMakeLists.txt') `
                -Value @('if(SOMETHING)', '    list(APPEND EAPO_ENGINE_SOURCES', '        ${EAPO_ROOT}/filters/NewFilterFactory.cpp)', 'endif()')
            $result = Invoke-SourceSync -RepoRoot $root

            $result.ExitCode | Should -Be 0 -Because $result.Output
        }

        It "rejects a Windows-only record that the CMake list compiles" {
            $sample = $script:WindowsOnlySamples[0]
            $root = New-CmakeFixture -CommonSources @('filters/Gain.cpp') -CmakeSources @('filters/Gain.cpp', $sample)
            $result = Invoke-SourceSync -RepoRoot $root

            $result.ExitCode | Should -Not -Be 0
            $result.Output | Should -Match ([regex]::Escape("$sample is recorded as Windows-only but android/engine/CMakeLists.txt compiles it"))
        }

        It "rejects a Windows-only record that names nothing Common.vcxproj compiles" {
            $root = New-CmakeFixture -CommonSources @('filters/Gain.cpp') -CmakeSources @('filters/Gain.cpp')
            $project = Join-Path $root 'Common.vcxproj'
            $gone = $script:WindowsOnlySamples[0]
            $text = [System.IO.File]::ReadAllText($project).Replace(('    <ClCompile Include="' + ($gone -replace '/', '\') + '" />'), '')
            [System.IO.File]::WriteAllText($project, $text, (New-Object System.Text.UTF8Encoding($true)))
            $pro = Join-Path $root 'Editor/Editor.pro'
            [System.IO.File]::WriteAllText($pro, [System.IO.File]::ReadAllText($pro).Replace("`t../$gone \", "`t../filters/Gain.cpp \"))
            $result = Invoke-SourceSync -RepoRoot $root

            $result.ExitCode | Should -Not -Be 0
            $result.Output | Should -Match 'is recorded as Windows-only but Common.vcxproj compiles nothing it names'
        }
    }
}
