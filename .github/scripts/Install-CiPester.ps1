param(
    [Parameter(Mandatory)] [version] $Version,
    [Parameter(Mandatory)] [string] $Sha256
)
$ErrorActionPreference = "Stop"

# Only the CDN download is checked against the pin. Outages warrant a
# fallback to the gallery installers, a hash mismatch must stop the job.
$installers = [ordered]@{
    "Gallery CDN" = {
        $archive = Join-Path $env:RUNNER_TEMP "pester.$Version.zip"
        Invoke-WebRequest "https://cdn.powershellgallery.com/packages/pester.$Version.nupkg" -OutFile $archive -ErrorAction Stop
        $hash = (Get-FileHash $archive -Algorithm SHA256).Hash
        if ($hash -ne $Sha256) {
            throw [System.IO.InvalidDataException]::new("pester.$Version.nupkg is $hash, not the pinned $Sha256")
        }
        $target = Join-Path ([Environment]::GetFolderPath("MyDocuments")) "PowerShell\Modules\Pester\$Version"
        Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue
        Expand-Archive -LiteralPath $archive -DestinationPath $target -Force
        foreach ($packaging in "_rels", "package", "[Content_Types].xml", "Pester.nuspec") {
            Remove-Item -LiteralPath (Join-Path $target $packaging) -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
    "PSResourceGet" = {
        Install-PSResource Pester -Version $Version -Repository PSGallery -TrustRepository -Scope CurrentUser -Reinstall -Quiet -ErrorAction Stop
    }
    "PowerShellGet" = {
        if ($null -eq (Get-PSRepository -Name PSGallery -ErrorAction SilentlyContinue)) {
            Register-PSRepository -Default
        }
        Set-PSRepository -Name PSGallery -InstallationPolicy Trusted
        Install-Module Pester -RequiredVersion $Version -Force -SkipPublisherCheck -Scope CurrentUser -ErrorAction Stop
    }
}
for ($round = 1; $round -le 3; $round++) {
    foreach ($name in $installers.Keys) {
        if ($name -eq "PSResourceGet" -and -not (Get-Command Install-PSResource -ErrorAction SilentlyContinue)) {
            continue
        }
        try {
            & $installers[$name]
            if (Get-Module -ListAvailable Pester | Where-Object { $_.Version -eq $Version }) {
                Write-Host "Pester $Version installed via $name (round $round)"
                if ($name -ne "Gallery CDN") {
                    Write-Host "::warning::Pester $Version came from $name, which is not checked against the pinned hash."
                }
                return
            }
            Write-Host "$name returned without installing Pester $Version"
        } catch [System.IO.InvalidDataException] {
            throw
        } catch {
            Write-Host "$name failed (round $round): $($_.Exception.Message)"
        }
    }
    if ($round -lt 3) { Start-Sleep -Seconds 30 }
}
throw "Pester $Version could not be installed from the PowerShell Gallery or its CDN"
