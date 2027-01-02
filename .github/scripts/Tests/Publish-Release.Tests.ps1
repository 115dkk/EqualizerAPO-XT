Describe "Publish-Release.ps1 resume planning" {
    BeforeAll {
        $previousExitCode = $global:LASTEXITCODE
        $scriptPath = Join-Path $PSScriptRoot "..\Publish-Release.ps1"
        $manifestPath = Join-Path $PSScriptRoot "..\..\simd-variants.psd1"
        $channels = @((Import-PowerShellDataFile $manifestPath).Variants.Channel)
        function CompleteAssets([string] $version) {
            $assets = @(
                "EqualizerAPO-XT-Setup.exe"
                "EqualizerAPO-XT-source-$version.zip"
                "SHA256SUMS.txt"
            )
            foreach ($channel in $channels) {
                $assets += "EqualizerAPO-XT-$channel-$channel-Setup.exe"
                $assets += "releases.$channel.json"
            }
            $assets
        }
    }

    AfterAll { $global:LASTEXITCODE = $previousExitCode }

    It "treats checksums plus notes and every channel as complete" {
        $plan = & $scriptPath -Repository owner/repo -Tag v9.9.9 -PackVersion 9.9.9 `
            -ManifestPath $manifestPath -AssetNames (CompleteAssets 9.9.9) `
            -ReleaseNotes "release notes" -PassThru
        $plan.Complete | Should -BeTrue
        $plan.MissingChannels | Should -HaveCount 0
        $plan.NeedsChecksums | Should -BeFalse
    }

    It "resumes a staged release by tag even when only promotion remains" {
        function gh {
            $args[0..2] | Should -Be @('release', 'view', 'v9.9.9')
            $global:LASTEXITCODE = 0
            $assets = @(CompleteAssets 9.9.9 | ForEach-Object { @{ name = $_; state = "uploaded" } })
            @{ assets = $assets; body = "notes"; isPrerelease = $false; isDraft = $true } | ConvertTo-Json -Depth 3
        }
        $plan = & $scriptPath -Repository owner/repo -Tag v9.9.9 -PackVersion 9.9.9 -PassThru
        $plan.NeedsNotes | Should -BeFalse
        $plan.Complete | Should -BeFalse
        $plan.Ready | Should -BeTrue
        $plan.StaleAssets | Should -HaveCount 0
    }

    It "uploads again what a broken upload left behind" {
        # GitHub keeps the entry of an upload that broke off as a "starter".
        function gh {
            $global:LASTEXITCODE = 0
            $assets = @(CompleteAssets 9.9.9 | ForEach-Object { @{ name = $_; state = "uploaded" } })
            $assets | Where-Object { $_.name -eq "SHA256SUMS.txt" } | ForEach-Object { $_.state = "starter" }
            @{ assets = $assets; body = "notes"; isPrerelease = $false; isDraft = $true } | ConvertTo-Json -Depth 3
        }
        $plan = & $scriptPath -Repository owner/repo -Tag v9.9.9 -PackVersion 9.9.9 -PassThru
        $plan.NeedsChecksums | Should -BeTrue
        $plan.Ready | Should -BeFalse
    }

    It "names the files a channel left behind when its upload stopped before the feed" {
        $left = @("EqualizerAPO-XT-x64-avx-9.9.9-x64-avx-full.nupkg", "EqualizerAPO-XT-x64-avx-x64-avx-Setup.exe")
        function gh {
            $global:LASTEXITCODE = 0
            $names = @(CompleteAssets 9.9.9 | Where-Object { $_ -ne "releases.x64-avx.json" }) + $left[0] +
                "EqualizerAPO-XT-x64-avx2-9.9.9-x64-avx2-full.nupkg"
            @{ assets = @($names | ForEach-Object { @{ name = $_; state = "uploaded" } }); body = ""; isPrerelease = $false; isDraft = $true } |
                ConvertTo-Json -Depth 3
        }
        $plan = & $scriptPath -Repository owner/repo -Tag v9.9.9 -PackVersion 9.9.9 -PassThru
        $plan.MissingChannels | Should -Be @("x64-avx")
        $plan.StaleAssets | Sort-Object | Should -Be ($left | Sort-Object)
    }

    It "resumes only the missing channel from a partial release" {
        $assets = @(CompleteAssets 9.9.9)
        $missing = $channels[2]
        $assets = @($assets | Where-Object {
            $_ -ne "EqualizerAPO-XT-$missing-$missing-Setup.exe" -and
            $_ -ne "releases.$missing.json"
        })
        $plan = & $scriptPath -Repository owner/repo -Tag v9.9.9 -PackVersion 9.9.9 `
            -ManifestPath $manifestPath -AssetNames $assets `
            -ReleaseNotes "old notes" -PassThru
        $plan.Complete | Should -BeFalse
        $plan.MissingChannels | Should -Be @($missing)
        $plan.NeedsChecksums | Should -BeTrue
        $plan.NeedsNotes | Should -BeTrue
    }

    It "does not accept an asset-complete release with empty notes" {
        $plan = & $scriptPath -Repository owner/repo -Tag v9.9.9 -PackVersion 9.9.9 `
            -ManifestPath $manifestPath -AssetNames (CompleteAssets 9.9.9) `
            -ReleaseNotes "" -PassThru
        $plan.Complete | Should -BeFalse
        $plan.NeedsNotes | Should -BeTrue
    }

    It "treats only release not found as absence" {
        function gh {
            $global:LASTEXITCODE = 1
            Write-Error $problem -ErrorAction Continue
        }
        $problem = "release not found"
        $invoke = { & $scriptPath -Repository owner/repo -Tag v9.9.9 -PackVersion 9.9.9 -PassThru }
        (& $invoke).ReleaseExists | Should -BeFalse
        $problem = "HTTP 403: access denied"
        $invoke | Should -Throw "*HTTP 403*"
    }

    It "plans every phase for a new release" {
        $plan = & $scriptPath -Repository owner/repo -Tag v9.9.9 -PackVersion 9.9.9 `
            -ManifestPath $manifestPath -AssetNames @() -ReleaseNotes "" -PassThru
        $plan.MissingChannels | Should -HaveCount $channels.Count
        $plan.NeedsSource | Should -BeTrue
        $plan.NeedsInstaller | Should -BeTrue
        $plan.NeedsChecksums | Should -BeTrue
        $plan.NeedsNotes | Should -BeTrue
    }
}

Describe "Complete-Release.ps1" {
    BeforeAll {
        $previousExitCode = $global:LASTEXITCODE
        $promote = Join-Path $PSScriptRoot "..\Complete-Release.ps1"
        $channels = @((Import-PowerShellDataFile (Join-Path $PSScriptRoot "..\..\simd-variants.psd1")).Variants.Channel)
        $edits = [System.Collections.Generic.List[string]]::new()
        function Invoke-Promotion([string] $latest, [string[]] $without = @()) {
            $names = @("EqualizerAPO-XT-Setup.exe", "EqualizerAPO-XT-source-9.9.9.zip", "SHA256SUMS.txt") +
                @($channels | ForEach-Object { "EqualizerAPO-XT-$_-$_-Setup.exe"; "releases.$_.json" })
            $edits.Clear()
            function gh {
                $global:LASTEXITCODE = 0
                if ($args[1] -eq "edit") { $edits.Add($args -join " "); return }
                if ($args[2] -ne "v9.9.9") { return $latest }
                $assets = @($names | Where-Object { $without -notcontains $_ } | ForEach-Object { @{ name = $_; state = "uploaded" } })
                @{ assets = $assets; body = "notes"; isPrerelease = $false; isDraft = $true } | ConvertTo-Json -Depth 3
            }
            & $promote -Repository owner/repo -Tag v9.9.9 -PackVersion 9.9.9
        }
    }

    AfterAll { $global:LASTEXITCODE = $previousExitCode }

    It "publishes the finished draft as the latest release" {
        Invoke-Promotion v9.9.8
        $edits | Should -Be "release edit v9.9.9 --repo owner/repo --draft=false --prerelease=false --latest=true"
    }

    It "leaves latest with a newer release when an older job is run again" {
        Invoke-Promotion v9.10.0
        $edits | Should -Be "release edit v9.9.9 --repo owner/repo --draft=false --prerelease=false --latest=false"
    }

    It "publishes nothing while a file is missing" {
        { Invoke-Promotion v9.9.8 -without SHA256SUMS.txt } | Should -Throw "*not ready*"
        $edits | Should -HaveCount 0
    }
}
