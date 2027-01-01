Describe "CI build steps" {
    It "stops on a Pester CDN hash mismatch before trying unpinned sources" {
        $previous = $env:RUNNER_TEMP
        try {
            $env:RUNNER_TEMP = $TestDrive
            function Invoke-WebRequest { param($Uri, $OutFile) Set-Content $OutFile "unexpected package" }
            function Install-PSResource { throw "unexpected fallback" }
            function Install-Module { throw "unexpected fallback" }
            { & "$PSScriptRoot/../Install-CiPester.ps1" -Version 5.6.1 -Sha256 ('0' * 64) } |
                Should -Throw "*not the pinned*"
        } finally { $env:RUNNER_TEMP = $previous }
    }

    It "does not advertise a version whose push failed" {
        $output = $env:GITHUB_OUTPUT
        $previous = $global:LASTEXITCODE
        Push-Location $TestDrive
        try {
            $env:GITHUB_OUTPUT = Join-Path $TestDrive "outputs"
            Set-Content version.h @("#define MAJOR 2", "#define MINOR 1", "#define REVISION 0")
            function git { $global:LASTEXITCODE = [int]($args[0] -in "diff", "push") }
            { & "$PSScriptRoot/../Commit-Version.ps1" } | Should -Throw "*git push*"
            $env:GITHUB_OUTPUT | Should -Not -Exist
        } finally {
            Pop-Location
            $env:GITHUB_OUTPUT = $output
            $global:LASTEXITCODE = $previous
        }
    }
}
