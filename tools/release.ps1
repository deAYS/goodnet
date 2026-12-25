#Requires -Version 7.0
# Stages a goodnet release in build\release\<version>\: the installer, manifest.json and its signature, and SHA256SUMS.
# It signs with the key at %LOCALAPPDATA%\goodnet-release\signing.key, refuses to sign while src\update\keys.iyi trusts
# the placeholder key or not the signing key, and never publishes: it prints the gh command that does.
# Manual check (build.ps1 -Test runs only the iyi tests): pwsh -NoProfile -File tests/release/release_check.ps1
param(
    [string]$KeyPath = (Join-Path $env:LOCALAPPDATA 'goodnet-release\signing.key'),
    [string]$KeysPath = (Join-Path $PSScriptRoot '..\src\update\keys.iyi'),
    # The lowest running version the manifest lets update; 0.0.0 lets every version update.
    [string]$MinFrom = '0.0.0',
    # Skips build.ps1; the installer to release is -InstallerPath (default build\goodnet-setup-<version>.exe).
    [switch]$SkipBuild,
    [string]$InstallerPath = '',
    [string]$OutRoot = (Join-Path $PSScriptRoot '..\build\release')
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$tool = Join-Path $root 'build\release_sign.exe'
$placeholder = 'd75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a'

function Stop-Release([string]$message) {
    Write-Host "release: $message" -ForegroundColor Red
    exit 1
}

$version = (Get-Content (Join-Path $root 'VERSION') -Raw).Trim()
if ($version -notmatch '^\d+\.\d+\.\d+$') { Stop-Release "VERSION must be x.y.z, found '$version'" }
if ($MinFrom -notmatch '^\d+\.\d+\.\d+$') { Stop-Release "-MinFrom must be x.y.z, found '$MinFrom'" }

if (-not (Test-Path $tool)) {
    & (Join-Path $root 'build.ps1') -ReleaseTools
    if ($LASTEXITCODE -ne 0) { throw 'build.ps1 -ReleaseTools failed' }
}

if (-not (Test-Path $KeyPath)) {
    Write-Host "No signing key at $KeyPath. Create it once, outside the repository:"
    Write-Host "  & '$tool' keygen '$(Split-Path $KeyPath)'"
    Write-Host 'Then back up signing.key offline (a copy kept somewhere safe, not on this PC). A lost key means no update'
    Write-Host 'reaches anyone; a leaked key lets anyone ship code. Paste the printed public_key into src\update\keys.iyi'
    Write-Host 'as a trusted key with its key_id, then run this script again.'
    exit 1
}

$keysText = Get-Content $KeysPath -Raw
if ($keysText.Contains($placeholder)) {
    Stop-Release 'src\update\keys.iyi still trusts the placeholder key, whose secret is public. Replace it with the signing key first.'
}
$identity = & $tool info $KeyPath
if ($LASTEXITCODE -ne 0) { Stop-Release "cannot read the key at $KeyPath" }
$publicKey = (($identity | Where-Object { $_ -like 'public_key=*' }) -replace '^public_key=', '').Trim()
$keyId = [int64](($identity | Where-Object { $_ -like 'key_id=*' }) -replace '^key_id=', '').Trim()
if ($publicKey -notmatch '^[0-9a-f]{64}$') { Stop-Release 'the key tool printed no public key' }
if (-not $keysText.Contains($publicKey)) {
    Stop-Release "src\update\keys.iyi does not trust this key ($publicKey, key_id $keyId). Add it before releasing."
}

if (-not $SkipBuild) {
    & (Join-Path $root 'build.ps1') -ReleaseTools -Release -Package
    if ($LASTEXITCODE -ne 0) { throw 'build.ps1 -Release -Package failed' }
}
if (-not $InstallerPath) { $InstallerPath = Join-Path $root "build\goodnet-setup-$version.exe" }
if (-not (Test-Path $InstallerPath)) { Stop-Release "no installer at $InstallerPath" }
$installer = Get-Item $InstallerPath
if ($installer.Name -notmatch '^[A-Za-z0-9._-]+\.exe$') { Stop-Release "the installer's name must be plain: $($installer.Name)" }

$sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $installer.FullName).Hash.ToLowerInvariant()
$utf8 = [Text.UTF8Encoding]::new($false)

$outDir = Join-Path ([IO.Path]::GetFullPath($OutRoot)) $version
if (Test-Path $outDir) { Stop-Release "$outDir already exists; remove it to stage this version again" }
New-Item -ItemType Directory -Path $outDir | Out-Null

# The manifest's exact bytes are what the signature covers; the updater reads the same bytes.
$manifestPath = Join-Path $outDir 'manifest.json'
$manifest = '{{"version":"{0}","file":"{1}","size":{2},"sha256":"{3}","min_from":"{4}","key_id":{5}}}' -f `
    $version, $installer.Name, $installer.Length, $sha256, $MinFrom, $keyId
[IO.File]::WriteAllText($manifestPath, "$manifest`n", $utf8)

& $tool sign $KeyPath $manifestPath
if ($LASTEXITCODE -ne 0) { Stop-Release 'signing failed' }
& $tool verify $publicKey $manifestPath
if ($LASTEXITCODE -ne 0) { Stop-Release 'the new signature does not verify against the key' }

Copy-Item -LiteralPath $installer.FullName -Destination $outDir
$names = @($installer.Name, 'manifest.json', 'manifest.json.sig')
$sums = foreach ($name in $names) {
    $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $outDir $name)).Hash.ToLowerInvariant()
    "$hash  $name"
}
[IO.File]::WriteAllText((Join-Path $outDir 'SHA256SUMS'), (($sums -join "`n") + "`n"), $utf8)

$assets = (@($names + 'SHA256SUMS') | ForEach-Object { '"' + (Join-Path $outDir $_) + '"' }) -join ' '
Write-Host "Staged goodnet $version in $outDir"
Write-Host "Installer SHA-256 $sha256"
Write-Host 'Not published. To publish it, with the text of the release in notes.md:'
Write-Host "gh release create v$version $assets --title `"goodnet $version`" --notes-file notes.md --latest"
Write-Host 'Not as a pre-release: goodnet asks GitHub for the latest release, and a pre-release is never that.'
