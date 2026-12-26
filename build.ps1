#Requires -Version 7.0
param(
    [switch]$Release,
    [switch]$Test,
    # A release build, then the installer build\goodnet-setup-<version>.exe (installer\goodnet.iss) and
    # its SHA-256 file next to it. Needs Inno Setup 6.
    [switch]$Package,
    # The release signing tool (tools\release_sign) into build\release_sign.exe. Alone, it stops there.
    [switch]$ReleaseTools,
    # Test files or folders to run in place of all: -Only tests/nav,tests/app/keys_test.iyi
    [string[]]$Only = @(),
    # Only the tests that make no window and start no page engine: a few minutes.
    [switch]$NoWindow,
    # One part of the tests, such as 3/16, for several machines side by side.
    [string]$Part = '',
    # Tests start page engines; a few at a time keeps the machine usable: half the cores, at
    # most four.
    [int]$Jobs = [Math]::Max(1, [Math]::Min(4, [int][Math]::Floor([Environment]::ProcessorCount / 2)))
)

$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
# Started with pwsh -File, a list arrives as one text.
$Only = @($Only -split ',' | Where-Object { $_ })

# The tests that make no window: those whose imports lead neither to the page engine nor to kilim's windows.
function Get-WindowlessTests {
    $kilim = 'github.com/tuntii/kilim/'
    $imports = @{}
    foreach ($test in Get-ChildItem tests -Recurse -Filter *_test.iyi | Sort-Object FullName) {
        $path = [IO.Path]::GetRelativePath($PSScriptRoot, $test.FullName).Replace('\', '/')
        $seen = [Collections.Generic.HashSet[string]]::new()
        $next = [Collections.Generic.Stack[string]]::new()
        $next.Push($path)
        while ($next.Count -gt 0) {
            $file = $next.Pop()
            if (-not $seen.Add($file)) { continue }
            if (-not $imports.ContainsKey($file)) {
                $found = [regex]::Matches([IO.File]::ReadAllText("$PSScriptRoot/$file"), '(?m)^import ([^\s:]+)') | ForEach-Object { $_.Groups[1].Value }
                $imports[$file] = @($found | ForEach-Object { ($_.StartsWith($kilim) ? "third_party/kilim/$($_.Substring($kilim.Length))" : $_) + '.iyi' } |
                    Where-Object { Test-Path "$PSScriptRoot/$_" })
            }
            foreach ($i in $imports[$file]) { $next.Push($i) }
        }
        if (-not $seen.Contains('src/web/web_view.iyi') -and -not $seen.Contains('third_party/kilim/kilim/win_window.iyi')) { $path }
    }
}

if ($NoWindow) { $Only = @(Get-WindowlessTests) }
if ($Part) {
    if ($Part -notmatch '^(\d+)/(\d+)$' -or [int]$Matches[1] -lt 1 -or [int]$Matches[1] -gt [int]$Matches[2]) { throw "-Part is like 3/16, not '$Part'" }
    $n, $of = [int]$Matches[1], [int]$Matches[2]
    if (-not $Only) { $Only = @(Get-ChildItem tests -Recurse -Filter *_test.iyi | Sort-Object FullName | ForEach-Object { [IO.Path]::GetRelativePath($PSScriptRoot, $_.FullName).Replace('\', '/') }) }
    $Only = @(for ($i = $n - 1; $i -lt $Only.Count; $i += $of) { $Only[$i] })
}

if ($Package -and $Test) { throw '-Package and -Test do not go together' }
if ($Package) {
    $Release = $true
    # The version is the VERSION file's; the app's own copy in src\app\version.iyi must agree with it.
    $version = (Get-Content VERSION -Raw).Trim()
    if ($version -notmatch '^\d+\.\d+\.\d+$') { throw "VERSION must be x.y.z, found '$version'" }
    $appVersion = ([regex]'VERSION = "([^"]*)"').Match((Get-Content src\app\version.iyi -Raw)).Groups[1].Value
    if ($appVersion -ne $version) { throw "src\app\version.iyi says '$appVersion' but VERSION says '$version'" }
}

if ($ReleaseTools) {
    cmake -S tools/release_sign -B build/release-tools -A x64
    if ($LASTEXITCODE -ne 0) { throw 'cmake configure failed for tools\release_sign' }
    cmake --build build/release-tools --config Release
    if ($LASTEXITCODE -ne 0) { throw 'cmake build failed for tools\release_sign' }
    New-Item -ItemType Directory -Force build | Out-Null
    Copy-Item 'build/release-tools/Release/release_sign.exe' 'build/release_sign.exe' -Force
    Write-Host (Join-Path $PSScriptRoot 'build\release_sign.exe')
    if (-not ($Release -or $Test)) { exit 0 }
}

# A test that fails can exit before its page engine does; the engine then runs on. After a
# test run, the engines of its tests' data folders (goodnet-test-* under the run's own temp
# folder) whose test has ended are closed, and that temp folder is removed. Other checkouts
# may run their tests at the same time, each in a temp folder of its own. Nothing else is
# touched.
function Stop-TestEngines {
    $root = [IO.Path]::GetTempPath()
    $mark = [regex]::Escape((Join-Path $root 'goodnet-test-'))
    $all = @(Get-CimInstance Win32_Process -ErrorAction SilentlyContinue)
    $byId = @{}
    foreach ($p in $all) { $byId[[int]$p.ProcessId] = $p }
    $all |
        Where-Object { $_.Name -eq 'msedgewebview2.exe' -and $_.CommandLine -match "--user-data-dir=`"?$mark" } |
        Where-Object {
            # A parent id that a newer process has taken again is not the parent.
            $parent = $byId[[int]$_.ParentProcessId]
            -not $parent -or $parent.CreationDate -gt $_.CreationDate
        } |
        ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
    Remove-RunTemp $root
}

# A run's temp folder is goodnet-run-<process id>. Only a folder with that name is removed; a
# closing engine may hold its files a moment longer.
function Remove-RunTemp([string]$dir) {
    if ((Split-Path $dir.TrimEnd('\') -Leaf) -notmatch '^goodnet-run-\d+$') { return }
    foreach ($try in 1..5) {
        Remove-Item $dir -Recurse -Force -ErrorAction SilentlyContinue
        if (-not (Test-Path $dir)) { return }
        Start-Sleep -Milliseconds 300
    }
}

# Gives this run its temp folder, and removes those of runs that were stopped before their end.
function New-RunTemp {
    $base = [IO.Path]::GetTempPath()
    Get-ChildItem $base -Directory -Filter 'goodnet-run-*' -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match '^goodnet-run-(\d+)$' -and -not (Get-Process -Id $Matches[1] -ErrorAction SilentlyContinue) } |
        ForEach-Object { Remove-RunTemp $_.FullName }
    $dir = Join-Path $base "goodnet-run-$PID"
    New-Item -ItemType Directory -Force $dir | Out-Null
    $env:TEMP = $dir
    $env:TMP = $dir
}

# PATH, IYI_PATH, LIB and the test variables are changed for this run only and put
# back afterwards, so repeated runs in one session do not pile them up and an
# interactive session does not keep them (a goodnet started there would be invisible).
$names = 'PATH', 'IYI_PATH', 'LIB', 'KILIM_QUIET', 'GOODNET_TEST_ALONE', 'WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS', 'TEMP', 'TMP'
$saved = @{}
foreach ($n in $names) { $saved[$n] = [Environment]::GetEnvironmentVariable($n, 'Process') }
try {
    if (-not (Get-Command iyi -ErrorAction SilentlyContinue)) {
        $env:PATH = "$env:LOCALAPPDATA\Programs\iyi\bin;$env:PATH"
    }
    $iyiExe = (Get-Command iyi).Source
    $stdSource = Join-Path (Split-Path (Split-Path $iyiExe)) 'share\iyi\src'
    if (-not (Test-Path $stdSource)) { throw "iyi std tree not found at $stdSource" }

    $config = if ($Release) { 'Release' } else { 'Debug' }
    New-Item -ItemType Directory -Force build | Out-Null

    # The patched prelude only works from a full copy of the std tree on IYI_PATH.
    $ourPrelude = Join-Path $PSScriptRoot 'third_party\iyi\prelude.iyi'
    $srcCopy = Join-Path $PSScriptRoot 'build\iyi-src'
    $stamp = Join-Path $PSScriptRoot 'build\iyi-src.stamp'
    $sourceFiles = @(Get-ChildItem $stdSource -Recurse -File) + (Get-Item $ourPrelude)
    $state = ($sourceFiles | ForEach-Object { "$($_.FullName)|$($_.Length)|$($_.LastWriteTimeUtc.Ticks)" }) -join "`n"
    $hash = [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([Text.Encoding]::UTF8.GetBytes($state)))
    if (-not (Test-Path $stamp) -or (Get-Content $stamp -Raw).Trim() -ne $hash -or -not (Test-Path $srcCopy)) {
        if (Test-Path $stamp) { Remove-Item -Force $stamp }
        if (Test-Path $srcCopy) { Remove-Item -Recurse -Force $srcCopy }
        Copy-Item $stdSource $srcCopy -Recurse
        Copy-Item $ourPrelude (Join-Path $srcCopy 'iyi\prelude.iyi') -Force
        Set-Content $stamp $hash
    }
    $env:IYI_PATH = $srcCopy

    # The tests' goodnet.exe and shim have the test seams in them (below), so they are built
    # apart in build\test, and build\goodnet.exe and its shim, which may be running by hand,
    # are left alone by a -Test run.
    $outDir = if ($Test) { 'build/test' } else { 'build' }
    New-Item -ItemType Directory -Force $outDir | Out-Null

    if (Test-Path native\wvshim\CMakeLists.txt) {
        $shimDir = if ($Test) { 'build/wvshim-test' } else { 'build/wvshim' }
        $shimSeams = if ($Test) { 'ON' } else { 'OFF' }
        cmake -S native/wvshim -B $shimDir -A x64 "-DWVSHIM_TEST=$shimSeams"
        if ($LASTEXITCODE -ne 0) { throw 'cmake configure failed' }
        cmake --build $shimDir --config $config
        if ($LASTEXITCODE -ne 0) { throw 'cmake build failed' }
        Copy-Item "$shimDir\$config\wvshim.dll" $outDir -Force
        Copy-Item "$shimDir\$config\wvshim.lib" $outDir -Force
        # The normal shim has no CRX or agent proxy test seam: its export names (kept as ASCII in the DLL) must not
        # include one.
        if (-not $Test) {
            $shimText = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes((Resolve-Path "$shimDir\$config\wvshim.dll")))
            if ($shimText.Contains('wv_test_crx_')) { throw 'the normal wvshim exports a CRX test seam' }
            if ($shimText.Contains('wv_test_agent_')) { throw 'the normal wvshim exports a test seam of the agent proxy' }
        }
    }

    # rc.exe from PATH, else from the newest Windows SDK that has it: the kits root the
    # registry names (64-bit or 32-bit view), then the default install folder.
    function Find-Rc {
        $onPath = Get-Command rc.exe -ErrorAction SilentlyContinue
        if ($onPath) { return $onPath.Source }
        $kits = @()
        foreach ($key in 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots', 'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows Kits\Installed Roots') {
            $roots = Get-ItemProperty $key -ErrorAction SilentlyContinue
            if ($roots -and $roots.KitsRoot10) { $kits += $roots.KitsRoot10 }
        }
        $x86 = [Environment]::GetEnvironmentVariable('ProgramFiles(x86)')
        if ($x86) { $kits += (Join-Path $x86 'Windows Kits\10') }
        foreach ($kit in $kits) {
            $sdk = Get-ChildItem (Join-Path $kit 'bin') -Directory -ErrorAction SilentlyContinue |
                Where-Object { $_.Name -match '^\d+(\.\d+){3}$' -and (Test-Path (Join-Path $_.FullName 'x64\rc.exe')) } |
                Sort-Object { [version]$_.Name } -Descending |
                Select-Object -First 1
            if ($sdk) { return (Join-Path $sdk.FullName 'x64\rc.exe') }
        }
        throw 'rc.exe not found: install the Windows SDK (Visual Studio Installer, "Windows 11 SDK") or put rc.exe on PATH'
    }

    # The app icon. src/app/app_icon links build/goodnet.res into every program that uses
    # it, goodnet.exe and the tests, through LIB.
    $rcExe = Find-Rc
    & $rcExe /nologo /i assets /fo build\goodnet.res assets\goodnet.rc
    if ($LASTEXITCODE -ne 0) { throw "rc.exe failed with exit code $LASTEXITCODE" }

    # iyi finds a @[Link] library's .lib through LIB, before the linker runs: the shim's in
    # the output folder, goodnet.res in build.
    $buildDir = Join-Path $PSScriptRoot 'build'
    $shimLibDir = Join-Path $PSScriptRoot $outDir
    $env:LIB = "$shimLibDir;$buildDir;$env:LIB"

    $buildArgs = @(
        'build', 'src/main.iyi', '-o', "$outDir/goodnet.exe",
        '--prelude', 'iyi/prelude',
        '--link-flags', "/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup /LIBPATH:$outDir"
    )
    if ($Release) { $buildArgs += '--release'; $buildArgs += @('-D', 'goodnet_release') }
    # A build for the tests has the seams of agent access in it (the pipe's name from the
    # environment, the relaxed check of the pipe's server); a normal build does not.
    if ($Test) { $buildArgs += @('-D', 'goodnet_test') }
    # iyi writes the full paths of its sources into the program and has no switch against it. A release would tell the
    # folders, and with them the user name, of whoever built it: so it is compiled from a drive letter that stands for
    # this folder while the compiler runs.
    $drive = ''
    if ($Release -and -not $Test) {
        $taken = [IO.DriveInfo]::GetDrives().Name | ForEach-Object { $_[0] }
        $drive = "$('GNORSTUVWXYZ'.ToCharArray() | Where-Object { $_ -notin $taken } | Select-Object -First 1):"
        if ($drive -eq ':') { throw 'no free drive letter from G to Z to compile a release from' }
        subst $drive $PSScriptRoot
        if ($LASTEXITCODE -ne 0) { throw "subst $drive failed" }
    }
    try {
        if ($drive) {
            Set-Location "$drive\"
            $env:IYI_PATH = "$drive\build\iyi-src"
        }
        & iyi @buildArgs
        $code = $LASTEXITCODE
    } finally {
        Set-Location $PSScriptRoot
        $env:IYI_PATH = $srcCopy
        if ($drive) { subst $drive /D }
    }
    if ($code -ne 0) { throw "iyi build failed with exit code $code" }
    if ($drive) {
        foreach ($file in 'goodnet.exe', 'wvshim.dll') {
            $text = [Text.Encoding]::Latin1.GetString([IO.File]::ReadAllBytes((Resolve-Path "$outDir\$file")))
            foreach ($folder in $PSScriptRoot, $env:USERPROFILE) {
                if ($text.Contains($folder, 'OrdinalIgnoreCase') -or $text.Contains($folder.Replace('\', '/'), 'OrdinalIgnoreCase')) { throw "$file names the folder $folder" }
            }
        }
    }

    if ($Test) {
        $env:PATH = "$shimLibDir;$buildDir;$env:PATH"
        $env:IYI_PATH = "$srcCopy;$PSScriptRoot"
        # Test windows are made off-screen and never take the focus or the foreground
        # (kilim's own tests want KILIM_QUIET=1 too). Chromium must keep painting them.
        $env:KILIM_QUIET = '1'
        # Test pages are never heard.
        $testArgs = '--disable-features=CalculateNativeWinOcclusion --mute-audio'
        $browserArgs = $saved['WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS']
        if (-not $browserArgs) { $env:WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS = $testArgs }
        else { $env:WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS = "$browserArgs $testArgs" }
        # Below normal priority, which the tests and their page engines inherit, so the
        # user's own programs come first.
        (Get-Process -Id $PID).PriorityClass = 'BelowNormal'
        New-RunTemp
        # A test still running after this many seconds hangs. The longest take about 40 s on a PC with cores to spare, and
        # twice as long and more on one with a few, with another test beside them.
        $limit = if ([Environment]::ProcessorCount -ge 8) { 60 } else { 240 }
        if ($Only) {
            & iyi test --timeout $limit -p $Jobs -D goodnet_test @Only
            $code = $LASTEXITCODE
            Stop-TestEngines
            exit $code
        }
        & iyi test --timeout $limit -p $Jobs -D goodnet_test tests
        $code = $LASTEXITCODE
        if ($code -eq 0) {
            # Keyboard focus is only certain with no other test's window coming and going: it
            # runs again, alone. Its real key input also needs GOODNET_REAL_INPUT, as it brings
            # the window in front of whatever is in use.
            $env:GOODNET_TEST_ALONE = '1'
            & iyi test --timeout $limit -D goodnet_test -v tests/app/keys_test.iyi
            $code = $LASTEXITCODE
        }
        Stop-TestEngines
        exit $code
    }

    if ($Package) {
        $candidates = @(Get-Command iscc -ErrorAction SilentlyContinue | ForEach-Object Source)
        $candidates += Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe'
        $candidates += Join-Path $env:ProgramFiles 'Inno Setup 6\ISCC.exe'
        $x86 = [Environment]::GetEnvironmentVariable('ProgramFiles(x86)')
        if ($x86) { $candidates += Join-Path $x86 'Inno Setup 6\ISCC.exe' }
        $iscc = $candidates | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
        if (-not $iscc) { throw 'ISCC.exe not found: install Inno Setup 6 (winget install --id JRSoftware.InnoSetup -e --scope user)' }
        & $iscc installer\goodnet.iss
        if ($LASTEXITCODE -ne 0) { throw "iscc failed with exit code $LASTEXITCODE" }
        $setup = Join-Path $PSScriptRoot "build\goodnet-setup-$version.exe"
        if (-not (Test-Path $setup)) { throw "iscc did not write $setup" }
        $hash = (Get-FileHash $setup -Algorithm SHA256).Hash.ToLowerInvariant()
        [IO.File]::WriteAllText("$setup.sha256", "$hash  $(Split-Path $setup -Leaf)`n")
        Write-Host $setup
        Write-Host "SHA-256 $hash"
    }
} finally {
    foreach ($n in $names) { [Environment]::SetEnvironmentVariable($n, $saved[$n], 'Process') }
}
