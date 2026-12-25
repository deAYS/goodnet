# Manual check of tools/release.ps1 and tools/release_sign (build.ps1 -Test runs only the iyi tests, so run this by hand:
# pwsh -NoProfile -File tests/release/release_check.ps1). It stages a release from a temp key and a fake installer
# with -SkipBuild, and checks each refusal. It never touches %LOCALAPPDATA%\goodnet-release or a real release.
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$tool = Join-Path $root 'build\release_sign.exe'
$release = Join-Path $root 'tools\release.ps1'
$version = (Get-Content (Join-Path $root 'VERSION') -Raw).Trim()
if (-not (Test-Path $tool)) { & pwsh -NoProfile -File (Join-Path $root 'build.ps1') -ReleaseTools | Out-Null }

$work = Join-Path ([IO.Path]::GetTempPath()) ('release-check-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null
$failures = 0

function Check([string]$name, [bool]$ok, [string]$detail = '') {
    if ($ok) { Write-Host "ok    $name" }
    else { Write-Host "FAIL  $name $detail"; $script:failures++ }
}

function Invoke-Release([string[]]$arguments) {
    $output = & pwsh -NoProfile -File $release @arguments 2>&1
    return [pscustomobject]@{ Code = $LASTEXITCODE; Text = ($output | Out-String) }
}

try {
    $keyDir = Join-Path $work 'keys'
    $keygen = & $tool keygen $keyDir
    $keyCode = $LASTEXITCODE
    $publicKey = (($keygen | Where-Object { $_ -like 'public_key=*' }) -replace '^public_key=', '').Trim()
    $keyFile = Join-Path $keyDir 'signing.key'
    Check 'keygen writes a key and prints its public key' ($keyCode -eq 0 -and $publicKey -match '^[0-9a-f]{64}$')

    $trusted = Join-Path $work 'trusted.iyi'
    Set-Content -LiteralPath $trusted -Value "trusted: $publicKey" -Encoding utf8
    $other = Join-Path $work 'other.iyi'
    Set-Content -LiteralPath $other -Value 'trusted: 00' -Encoding utf8

    $public = Join-Path $work 'placeholder.iyi'
    Set-Content -LiteralPath $public -Value 'trusted: d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a' -Encoding utf8

    $in = Join-Path $work 'in'
    New-Item -ItemType Directory -Path $in | Out-Null
    $installer = Join-Path $in "goodnet-setup-$version.exe"
    [IO.File]::WriteAllBytes($installer, [Text.Encoding]::ASCII.GetBytes('fake installer bytes'))
    $out = Join-Path $work 'out'
    $common = @('-SkipBuild', '-InstallerPath', $installer, '-OutRoot', $out)

    $missing = Invoke-Release (@('-KeyPath', (Join-Path $work 'none\signing.key'), '-KeysPath', $trusted) + $common)
    Check 'missing key stops with the keygen command' ($missing.Code -eq 1 -and $missing.Text -match 'keygen')

    $placeholder = Invoke-Release (@('-KeyPath', $keyFile, '-KeysPath', $public) + $common)
    Check 'a keys file with the placeholder stops the release' ($placeholder.Code -eq 1 -and $placeholder.Text -match 'placeholder')

    $own = Invoke-Release (@('-KeyPath', $keyFile) + $common)
    Check 'the keys.iyi of the repository does not trust a new key' ($own.Code -eq 1 -and $own.Text -match 'does not trust')

    $untrusted = Invoke-Release (@('-KeyPath', $keyFile, '-KeysPath', $other) + $common)
    Check 'a keys file without this key stops the release' ($untrusted.Code -eq 1 -and $untrusted.Text -match 'does not trust')

    $inRepo = & $tool keygen (Join-Path $root 'build\release-check-key')
    Check 'keygen refuses a folder inside the repository' ($LASTEXITCODE -eq 1 -and -not (Test-Path (Join-Path $root 'build\release-check-key')))

    $staged = Invoke-Release (@('-KeyPath', $keyFile, '-KeysPath', $trusted) + $common)
    $dir = Join-Path $out $version
    Check 'a release stages with the four files' ($staged.Code -eq 0 -and
        (Test-Path (Join-Path $dir "goodnet-setup-$version.exe")) -and (Test-Path (Join-Path $dir 'manifest.json')) -and
        (Test-Path (Join-Path $dir 'manifest.json.sig')) -and (Test-Path (Join-Path $dir 'SHA256SUMS'))) $staged.Text

    if (Test-Path (Join-Path $dir 'manifest.json')) {
        $manifest = Get-Content (Join-Path $dir 'manifest.json') -Raw | ConvertFrom-Json
        $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $installer).Hash.ToLowerInvariant()
        Check 'the manifest names the version, file, size, hash, floor and key' ($manifest.version -eq $version -and
            $manifest.file -eq "goodnet-setup-$version.exe" -and $manifest.size -eq (Get-Item $installer).Length -and $manifest.sha256 -eq $hash -and
            $manifest.min_from -eq '0.0.0' -and $manifest.key_id -gt 0)
        $sums = Get-Content (Join-Path $dir 'SHA256SUMS')
        Check 'SHA256SUMS lists the installer and the manifest' ($sums -contains "$hash  goodnet-setup-$version.exe" -and
            ($sums | Where-Object { $_ -like '* manifest.json' }).Count -eq 1)
        & $tool verify $publicKey (Join-Path $dir 'manifest.json') | Out-Null
        Check 'the signature verifies with the public key' ($LASTEXITCODE -eq 0)
        Add-Content -LiteralPath (Join-Path $dir 'manifest.json') -Value ' '
        & $tool verify $publicKey (Join-Path $dir 'manifest.json') | Out-Null
        Check 'an edited manifest does not verify' ($LASTEXITCODE -eq 2)
    }

    $again = Invoke-Release (@('-KeyPath', $keyFile, '-KeysPath', $trusted) + $common)
    Check 'staging the same version twice stops' ($again.Code -eq 1 -and $again.Text -match 'already exists')
}
finally {
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}

if ($failures -gt 0) { Write-Host "$failures check(s) failed"; exit 1 }
Write-Host 'all release checks passed'
