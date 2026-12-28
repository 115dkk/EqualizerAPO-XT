Describe "Invoke-EditorOffscreenTest.ps1 planning" {
    BeforeAll {
        $scriptPath = Join-Path $PSScriptRoot "..\Invoke-EditorOffscreenTest.ps1"
        $editorGatesSource = Join-Path $PSScriptRoot "..\..\..\Editor\EditorGates.cpp"
        function PlanFor([string] $gate) {
            & $scriptPath -WorkspaceRoot "C:\ws" -Gate $gate -Platform x64 -PlanOnly
        }
    }

    It "targets the qmake build directory's Editor" {
        $plan = PlanFor "selftest-vst"
        $plan.EditorExe | Should -Be "C:\ws\build-Editor-x64\release\Editor.exe"
        $plan.EditorFlags | Should -Be @("--selftest-vst")
    }

    It "hands the VST self-test the VST3 fixture its upmixer part chooses, and keeps the log" {
        $plan = PlanFor "selftest-vst"
        $plan.ExtraEnv["EAPO_GALLERY_VST3_PLUGIN"] |
            Should -Be "C:\ws\Tests\TestVst3Plugin\x64\Release\TestVst3Plugin.vst3"
        $plan.LogPath | Should -Be "C:\ws\selftest-vst.log"
    }

    It "declares every script Editor flag in the C++ table" {
        $scriptText = Get-Content -LiteralPath $scriptPath -Raw
        $gateNames = @(
            [regex]::Matches($scriptText, '(?m)^\s+"(?<gate>[a-z0-9-]+)"\s*=\s*\[pscustomobject\]@\{') |
                ForEach-Object { $_.Groups["gate"].Value }
        )
        $gateNames.Count | Should -BeGreaterThan 0
        # The row runs are generated from the table, so the pattern above
        # does not see them; their names come from the plan's own list.
        $gateNames += @((PlanFor "power-toggle").RowGates)
        $scriptFlags = @(
            $gateNames | ForEach-Object { (PlanFor $_).EditorFlags } | Sort-Object -Unique
        )
        $scriptFlags | Should -Contain "--list-mode"
        $scriptFlags | Should -Contain "--window-skin"

        $gateSource = Get-Content -LiteralPath $editorGatesSource -Raw
        $declaredFlags = @(
            [regex]::Matches($gateSource, '(?m)^\s*"(?<flag>--[a-z0-9-]+)",\s*$') |
                ForEach-Object { $_.Groups["flag"].Value }
        )
        foreach ($flag in $scriptFlags) {
            $declaredFlags | Should -Contain $flag
        }
    }

    It "expects the harness's negative control, and no other gate, to fail" {
        $plan = PlanFor "harness-negative-control"
        $plan.EditorFlags | Should -Be @("--harness-negative-control")
        $plan.ExpectedFailure | Should -Be "HarnessNegativeControl"
        $plan.LogPath | Should -Be "C:\ws\harness-negative-control.log"
        (PlanFor "selftest-vst").ExpectedFailure | Should -Be ""
        (PlanFor "close-save").ExpectedFailure | Should -Be ""
    }

    It "rejects an unknown gate with the valid names" {
        { PlanFor "not-a-gate" } | Should -Throw "*Unknown Editor offscreen gate 'not-a-gate'. Valid gates:*"
    }

    It "copies the velopack SONAME for every gate" {
        foreach ($gate in @("selftest-vst", "skin-gallery", "skin-switch", "analysis-layout", "analysis-dock", "analysis-pointer", "card-move", "card-selection", "power-toggle", "routing-edit", "close-save", "close-save-sweep", "vst-untouched", "frame-hittest")) {
            (PlanFor $gate).VelopackDllSource |
                Should -Be "C:\ws\deps\velopack_libc\lib\velopack_libc_win_x64_msvc.dll"
        }
    }

    It "hands the gallery its deterministic VST fixtures and the empty-run check" {
        $plan = PlanFor "skin-gallery"
        $plan.Arguments | Should -Be @("--skin-gallery", "C:\ws\skin-gallery")
        $plan.ExtraEnv["EAPO_GALLERY_VST3_PLUGIN"] |
            Should -Be "C:\ws\Tests\TestVst3Plugin\x64\Release\TestVst3Plugin.vst3"
        $plan.ExtraEnv["EAPO_GALLERY_VST2_PLUGIN"] |
            Should -Be "C:\ws\Tests\TestVst2Plugin\x64\Release\TestVst2Plugin.dll"
        $plan.PostChecks | Should -Contain "gallery-not-empty"
    }

    It "runs the gallery in the shipped translations with the same fixtures, each with its own output and log" {
        $languages = @((PlanFor "skin-gallery").TranslatedGalleryLanguages)
        $languages | Should -Be @("fr", "de", "ko")
        foreach ($language in $languages) {
            $plan = PlanFor "skin-gallery-$language"
            $plan.Arguments | Should -Be @("--skin-gallery", "C:\ws\skin-gallery-$language")
            $plan.ExtraEnv["EAPO_GALLERY_LANG"] | Should -Be $language
            $plan.ExtraEnv["EAPO_GALLERY_VST3_PLUGIN"] |
                Should -Be "C:\ws\Tests\TestVst3Plugin\x64\Release\TestVst3Plugin.vst3"
            $plan.ExtraEnv["EAPO_GALLERY_VST2_PLUGIN"] |
                Should -Be "C:\ws\Tests\TestVst2Plugin\x64\Release\TestVst2Plugin.dll"
            $plan.LogPath | Should -Be "C:\ws\skin-gallery-$language.log"
            $plan.PostChecks | Should -Contain "gallery-not-empty"
            $plan.QtPlatform | Should -Be "offscreen"
        }
    }

    It "has the workflow run exactly the translated galleries the script defines" {
        $workflow = Get-Content -LiteralPath (Join-Path $PSScriptRoot "..\..\workflows\build.yml") -Raw
        $loop = [regex]::Match($workflow, 'foreach \(\$language in @\((?<list>[^)]*)\)\) \{\s*&[^\r\n]*Invoke-EditorOffscreenTest\.ps1')
        $loop.Success | Should -BeTrue
        $inWorkflow = @($loop.Groups["list"].Value -split "," | ForEach-Object { $_.Trim().Trim('"') })
        $inWorkflow | Should -Be @((PlanFor "skin-gallery").TranslatedGalleryLanguages)
        $workflow | Should -Match '-Gate "skin-gallery-\$language"'
    }

    It "keeps a log for every gallery run, because the findings are qWarning lines" {
        foreach ($gate in @("skin-gallery", "skin-gallery-fr", "skin-gallery-de", "skin-gallery-ko")) {
            $plan = PlanFor $gate
            $plan.LogPath | Should -Not -BeNullOrEmpty
            $plan.ExtraEnv["QT_FORCE_STDERR_LOGGING"] | Should -Be "1"
        }
    }

    It "names every row run, in the order CI runs them" {
        $plan = PlanFor "power-toggle"
        $plan.RowSkins | Should -Be @("flat", "matrix", "minimal", "rack", "studio")
        $plan.RowListGates | Should -Be @("power-toggle", "routing-edit", "skin-switch", "card-move", "card-selection")
        @($plan.RowWindowGates.Keys) | Should -Be @("close-save", "close-save-sweep")
        $plan.RowGates | Should -Be @(
            "power-toggle-rows", "routing-edit-rows", "skin-switch-rows", "card-move-rows", "card-selection-rows",
            "close-save-rows-flat", "close-save-rows-matrix", "close-save-rows-minimal", "close-save-rows-rack", "close-save-rows-studio",
            "close-save-sweep-rows-studio"
        )
    }

    It "runs each list check again in Modern rows, with its own log and output folder" {
        $plan = PlanFor "power-toggle"
        foreach ($rowGate in $plan.RowGates) {
            $gate = $rowGate -replace '-rows(-[a-z]+)?$', ''
            $cards = PlanFor $gate
            $rows = PlanFor $rowGate
            $rows.EditorFlags | Should -Contain $cards.EditorFlags[0]
            ($rows.Arguments -join " ") | Should -Match '--list-mode rows'
            $rows.LogPath | Should -Not -Be $cards.LogPath
            $rows.LogPath | Should -Match 'rows'
            $rows.PostChecks | Should -Contain "rows-coverage"
            foreach ($check in $cards.PostChecks) {
                $rows.PostChecks | Should -Contain $check
            }
            foreach ($name in $cards.ExtraEnv.Keys) {
                $rows.ExtraEnv[$name] | Should -Be $cards.ExtraEnv[$name]
            }
            $rows.QtPlatform | Should -Be "offscreen"
        }
        @($plan.RowGates | ForEach-Object { (PlanFor $_).LogPath } | Sort-Object -Unique).Count | Should -Be $plan.RowGates.Count
        (PlanFor "card-selection-rows").Arguments[1] | Should -Be "C:\ws\card-selection-rows"
        (PlanFor "card-selection-rows").LogPath | Should -Be "C:\ws\card-selection-rows\card-selection-test.log"
        (PlanFor "close-save-sweep-rows-studio").LogPath | Should -Be "C:\ws\close-save-sweep-rows-studio.log"
        (PlanFor "close-save-rows-rack").LogPath | Should -Be "C:\ws\close-save-test-rows-rack.log"
    }

    It "names the window's skin for the row runs that open one Editor window" {
        # A runner has no saved skin; without the name these checks open the
        # default skin whatever the run is meant to cover.
        $plan = PlanFor "power-toggle"
        $plan.RowWindowGates["close-save"] | Should -Be $plan.RowSkins
        # The sweep runs where the card sweep runs: in the skin a new
        # installation opens.
        $plan.RowWindowGates["close-save-sweep"] | Should -Be @("studio")
        foreach ($gate in $plan.RowWindowGates.Keys) {
            foreach ($skin in $plan.RowWindowGates[$gate]) {
                $rows = PlanFor "$gate-rows-$skin"
                ($rows.Arguments -join " ") | Should -Match "--window-skin $skin$"
                $rows.ExpectedRowSkins | Should -Be @($skin)
            }
        }
        foreach ($gate in $plan.RowListGates) {
            $rows = PlanFor "$gate-rows"
            # A check that walks every skin fails when handed a window skin.
            ($rows.Arguments -join " ") | Should -Not -Match '--window-skin'
            $rows.ExpectedRowSkins | Should -Be $plan.RowSkins
        }
        (PlanFor "power-toggle").ExpectedRowSkins | Should -Be @()
    }

    It "names the skins that draw rows in the Editor" {
        # Every skin folder is in the list: a new skin has to draw rows or be
        # left out of it on purpose, with the row runs then failing on it.
        $skinsRoot = Join-Path $PSScriptRoot "..\..\..\Editor\skins"
        $folders = @(Get-ChildItem -LiteralPath $skinsRoot -Directory | Where-Object { $_.Name -ne "shared" } | ForEach-Object { $_.Name } | Sort-Object)
        (PlanFor "power-toggle").RowSkins | Should -Be $folders
    }

    It "has the workflow run the row checks the plan names" {
        $workflow = Get-Content -LiteralPath (Join-Path $PSScriptRoot "..\..\workflows\build.yml") -Raw
        $workflow | Should -Match 'foreach \(\$gate in \$plan\.RowGates\) \{\s*&[^\r\n]*Invoke-EditorOffscreenTest\.ps1'
        $workflow | Should -Match '-Gate power-toggle -Platform "\$\{\{ matrix\.platform \}\}" -PlanOnly'
        $workflow | Should -Match '-Gate interface-menu'
    }

    It "runs the Interface menu check with a log" {
        $plan = PlanFor "interface-menu"
        $plan.Arguments | Should -Be @("--interface-menu-test")
        $plan.LogPath | Should -Be "C:\ws\interface-menu-test.log"
        $plan.ExtraEnv["QT_FORCE_STDERR_LOGGING"] | Should -Be "1"
    }

    It "keeps the switch and move latency budgets" {
        $switch = PlanFor "skin-switch"
        $switch.ExtraEnv["EAPO_SWITCH_ROW_WARN_MS"] | Should -Be "10"
        $switch.ExtraEnv["EAPO_SWITCH_ROW_LIMIT_MS"] | Should -Be "20"
        $move = PlanFor "card-move"
        $move.ExtraEnv["EAPO_MOVE_WARN_MS"] | Should -Be "250"
        $move.ExtraEnv["EAPO_MOVE_LIMIT_MS"] | Should -Be "1000"
    }

    It "drives the analysis probe with the shipped sample config and demands the screenshot" {
        $plan = PlanFor "analysis-layout"
        $plan.Arguments[1] | Should -Be "C:\ws\analysis-layout\right-dock.png"
        $plan.Arguments[2] | Should -Be "C:\ws\Setup\config\config.txt"
        $plan.PostChecks | Should -Contain "analysis-screenshot"
    }

    It "runs the analysis dock probe on the shipped sample config and the pointer gate into its proof directory" {
        (PlanFor "analysis-dock").Arguments |
            Should -Be @("--analysis-dock-test", "C:\ws\Setup\config\config.txt")
        $pointer = PlanFor "analysis-pointer"
        $pointer.Arguments | Should -Be @("--analysis-pointer-test", "C:\ws\analysis-pointer")
        $pointer.LogPath | Should -Be "C:\ws\analysis-pointer\analysis-pointer-test.log"
    }

    It "takes the velopack DLL from -DepsRoot when a worktree has no deps of its own" {
        $plan = & $scriptPath -WorkspaceRoot "C:\wt" -DepsRoot "C:\ws" -Gate selftest-vst -Platform x64 -PlanOnly
        $plan.EditorExe | Should -Be "C:\wt\build-Editor-x64\release\Editor.exe"
        $plan.VelopackDllSource | Should -Be "C:\ws\deps\velopack_libc\lib\velopack_libc_win_x64_msvc.dll"
    }

    It "refuses an empty card selection proof directory" {
        $plan = PlanFor "card-selection"
        $plan.Arguments[1] | Should -Be "C:\ws\card-selection"
        $plan.PostChecks | Should -Contain "card-selection-shots"
    }

    It "runs the close-and-save gates on their own temporary configurations" {
        (PlanFor "close-save").Arguments | Should -Be @("--close-save-test")
        (PlanFor "close-save-sweep").Arguments | Should -Be @("--close-save-sweep", "2")
    }

    It "hands the untouched-panel gate the VST2 fixture" {
        $plan = PlanFor "vst-untouched"
        $plan.Arguments | Should -Be @("--vst-untouched-test")
        $plan.ExtraEnv["EAPO_GALLERY_VST2_PLUGIN"] |
            Should -Be "C:\ws\Tests\TestVst2Plugin\x64\Release\TestVst2Plugin.dll"
    }

    It "captures stderr for the GUI-subsystem gates that log through qWarning" {
        foreach ($gate in @("skin-switch", "analysis-layout", "analysis-dock", "analysis-pointer", "card-move", "card-selection", "power-toggle", "routing-edit", "close-save", "close-save-sweep", "vst-untouched", "frame-hittest")) {
            $plan = PlanFor $gate
            $plan.LogPath | Should -Not -BeNullOrEmpty
            $plan.ExtraEnv["QT_FORCE_STDERR_LOGGING"] | Should -Be "1"
        }
    }

    It "runs the frame hit-test probe on real windows and every other gate offscreen" {
        $plan = PlanFor "frame-hittest"
        $plan.Arguments | Should -Be @("--frame-hittest-test", "C:\ws\Setup\config\config.txt")
        $plan.QtPlatform | Should -Be "windows"
        foreach ($gate in @("selftest-vst", "skin-gallery", "skin-switch", "analysis-layout", "analysis-dock", "analysis-pointer", "plugin-load", "card-move", "card-selection", "power-toggle", "routing-edit", "close-save", "close-save-sweep", "vst-untouched")) {
            (PlanFor $gate).QtPlatform | Should -Be "offscreen"
        }
    }
}

Describe "New-ReleaseChecksums.ps1" {
    BeforeAll {
        $scriptPath = Join-Path $PSScriptRoot "..\New-ReleaseChecksums.ps1"
        # The writer lives in ReleaseAssets.psm1, the module the script uses.
        Import-Module (Join-Path $PSScriptRoot "..\ReleaseAssets.psm1") -Force
    }

    It "plans the grammar-derived checksum asset" {
        $plan = & $scriptPath -Repository owner/repo -Tag v9.9.9 -WorkspaceRoot "C:\ws" -PlanOnly
        $plan.ChecksumsAssetName | Should -Be "SHA256SUMS.txt"
        $plan.SumsPath | Should -Be "C:\ws\SHA256SUMS.txt"
    }

    It "writes the exact format Installer/AutoInstaller.cpp parses" {
        # sha256sum-compatible: lowercase hex, two spaces, LF, sorted, final LF.
        $lines = Format-ChecksumLines -Hashes @{
            "B-Setup.exe" = "ABCDEF0123"
            "A-Setup.exe" = "0123ABCDEF"
        }
        $lines | Should -Be "0123abcdef  A-Setup.exe`nabcdef0123  B-Setup.exe`n"
        $lines.Contains("`r") | Should -BeFalse
    }
}
