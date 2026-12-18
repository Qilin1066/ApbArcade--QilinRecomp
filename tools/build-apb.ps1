# Builds apb in one go: the recompiler, the lift of both CPUs from your
# ROMs, then the game. Run it again after a `git pull`: only what changed is
# rebuilt (the lift leaves unchanged files alone).
#
#   powershell -ExecutionPolicy Bypass -File tools\build-apb.ps1 [-RomDir <folder>] [-Run] [-Pull]
#
# On Windows, "Play APB.bat" and "Update APB.bat" in the project's folder run
# it for you: double-click them. It needs Visual Studio 2022 17.10 or newer
# (with "Desktop development with C++") and finds its CMake and Git itself,
# from any window. With no -RomDir it uses the folder apb last used
# (apb.ini), else asks with a folder picker. -Run starts the game after;
# -Pull fetches the latest code first.
# The lifted code goes to gen\ and gen-sound\, which git ignores: it's made
# from your ROMs and never leaves your computer.
param(
    [string]$RomDir = "",
    [switch]$Run,
    [switch]$Pull      # git pull first (Update APB.bat)
)
$ErrorActionPreference = "Stop"
trap {   # any failure: say what in one red line, and end with an error code
    Write-Host ""
    Write-Host "Stopped: $_" -ForegroundColor Red
    exit 1
}
$root = Split-Path -Parent $PSScriptRoot
$onWindows = ($PSVersionTable.PSEdition -eq "Desktop") -or $IsWindows   # Windows PowerShell 5.1 has no $IsWindows

function Invoke-Step([string]$what, [string]$exe, [string[]]$arguments) {
    Write-Host "== $what" -ForegroundColor Cyan
    & $exe @arguments
    if ($LASTEXITCODE -ne 0) { throw "$what failed (exit code $LASTEXITCODE)" }
}

# The first of these paths that exists.
function Find-Built([string[]]$candidates) {
    foreach ($c in $candidates) { if (Test-Path -LiteralPath $c) { return $c } }
    throw "built, but none of these exists: $($candidates -join ', ')"
}

# CMake and Git: on the PATH, else the ones Visual Studio installs, else the usual places;
# each only if $usable takes it.
function Add-Tool([string]$name, [string[]]$folders, [scriptblock]$usable = { $true }) {
    $onPath = Get-Command $name -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($onPath -and (& $usable $onPath.Source)) { return $true }
    foreach ($f in $folders) {
        $candidate = if ($f) { Join-Path $f "$name.exe" } else { "" }
        if ($candidate -and (Test-Path -LiteralPath $candidate) -and (& $usable $candidate)) {
            $env:PATH = "$f;$env:PATH"
            return $true
        }
    }
    return $false
}
# CMake 3.25 or newer, CMakeLists.txt's minimum: an older one first on the PATH (another
# program's) stopped the configure with "CMake 3.25 or higher is required" while Visual
# Studio's own, new enough, was installed; it is passed over for that one.
$cmakeMinimum = [version]"3.25"
function Test-CmakeVersion([string]$exe) {
    $line = & $exe --version 2>$null | Select-Object -First 1
    return ($line -match '(\d+)\.(\d+)') -and ([version]"$($Matches[1]).$($Matches[2])" -ge $cmakeMinimum)
}
if ($onWindows) {
    $vs = ""
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    $vsVersion = ""
    if (Test-Path -LiteralPath $vswhere) {
        # The newest Visual Studio with the C++ tools (2022 or later).
        $vsArgs = @("-latest", "-products", "*", "-version", "[17.10,", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64")
        $vs = & $vswhere @vsArgs -property installationPath | Select-Object -First 1
        $vsVersion = & $vswhere @vsArgs -property catalog_productLineVersion | Select-Object -First 1
    }
    $ide = if ($vs) { Join-Path $vs "Common7\IDE\CommonExtensions\Microsoft" } else { "" }
    $haveCmake = Add-Tool "cmake" @($(if ($ide) { Join-Path $ide "CMake\CMake\bin" }), (Join-Path $env:ProgramFiles "CMake\bin")) ${function:Test-CmakeVersion}
    $haveGit = Add-Tool "git" @((Join-Path $env:ProgramFiles "Git\cmd"), $(if ($ide) { Join-Path $ide "TeamFoundation\Team Explorer\Git\cmd" }))
    if (-not $vs) { throw "Visual Studio 2022 (17.10) or newer with the C++ tools wasn't found. Install it (the free Community edition) with 'Desktop development with C++'." }
    if (-not $haveCmake) { throw "CMake $cmakeMinimum or newer wasn't found. In the Visual Studio Installer, add 'C++ CMake tools for Windows' (or update Visual Studio)." }
    if (-not $haveGit) { throw "Git wasn't found. Install Git for Windows (git-scm.com), or add 'Git for Windows' in the Visual Studio Installer." }
} elseif (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
    throw "CMake isn't installed."
} elseif (-not (Test-CmakeVersion "cmake")) {
    throw "CMake $cmakeMinimum or newer is needed: $(& cmake --version | Select-Object -First 1)"
}

if ($Pull) {
    Write-Host "== Getting the latest code" -ForegroundColor Cyan
    # Each reason a pull can't be done, said as it is (not "you changed files" for all of them).
    & git -C $root rev-parse --is-inside-work-tree 2>$null | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "this folder isn't a git clone (a downloaded .zip, say), so it can't update itself: get the project with 'git clone https://github.com/Qilin1066/ApbArcade--QilinRecomp', or download the latest again." }
    & git -C $root rev-parse --abbrev-ref --symbolic-full-name "@{u}" 2>$null | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "this clone's branch follows no branch on GitHub, so there's nothing to pull: 'git checkout main' first." }
    $before = & git -C $root rev-parse HEAD
    & git -C $root pull --ff-only
    if ($LASTEXITCODE -ne 0) { throw "git pull failed (exit code $LASTEXITCODE). If you changed files in the project folder, that's why ('git status' lists them)." }
    $after = & git -C $root rev-parse HEAD
    if ($before -ne $after) {
        # This copy of the script was read before the pull: the new one builds the new code.
        $again = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", $PSCommandPath)
        if ($RomDir) { $again += @("-RomDir", $RomDir) }
        if ($Run) { $again += "-Run" }
        & (Get-Process -Id $PID).Path @again
        exit $LASTEXITCODE
    }
}

if (-not $RomDir) {
    # The game's data folder (qilin\apb under the local application data; up to
    # v0.21.0 Qilin\apb under the roaming one, which the game moves across the
    # first time it runs).
    if ($onWindows) {
        $ini = Join-Path $env:LOCALAPPDATA "qilin\apb\apb.ini"
        if (-not (Test-Path -LiteralPath $ini)) { $ini = Join-Path $env:APPDATA "Qilin\apb\apb.ini" }
    } else {
        $data = $env:XDG_DATA_HOME
        if (-not $data) { $data = Join-Path $HOME ".local/share" }
        $ini = Join-Path $data "qilin/apb/apb.ini"
        if (-not (Test-Path -LiteralPath $ini)) { $ini = Join-Path $data "Qilin/apb/apb.ini" }
    }
    if (Test-Path -LiteralPath $ini) {
        # As UTF-8, as apb writes it (Windows PowerShell would read the system's code page: a folder
        # with an accented letter wouldn't be found), and as apb reads it (any spacing, any case).
        # (The last of two, as apb takes it.)
        $line = Select-String -LiteralPath $ini -Encoding UTF8 -Pattern '^\s*rom_dir\s*=\s*(.+)$' | Select-Object -Last 1
        if ($line) { $RomDir = $line.Matches[0].Groups[1].Value.Trim() }
    }
}
if (-not $RomDir -and $onWindows) {
    Add-Type -AssemblyName System.Windows.Forms
    $dialog = New-Object System.Windows.Forms.FolderBrowserDialog
    $dialog.Description = "Choose the folder that holds your APB ROMs (the rev 7 set, 36 files)"
    $dialog.ShowNewFolderButton = $false
    $owner = New-Object System.Windows.Forms.Form -Property @{ TopMost = $true }   # else the dialog can open behind the console
    $answer = $dialog.ShowDialog($owner)
    $owner.Dispose()
    if ($answer -eq [System.Windows.Forms.DialogResult]::OK) { $RomDir = $dialog.SelectedPath }
    else { throw "no ROM folder chosen" }
}
if (-not $RomDir) { $RomDir = Read-Host "The folder with your APB ROMs" }
if (-not (Test-Path -LiteralPath $RomDir -PathType Container)) { throw "no such folder: $RomDir (choose another with -RomDir <folder>)" }
# A whole path: -Run starts the game in its own folder, where a relative one would name another.
$RomDir = (Resolve-Path -LiteralPath $RomDir).ProviderPath
# No backslash at the end (tab completion adds one): Windows PowerShell would pass "D:\APB ROMs\" to
# qilin with the closing quote escaped, gluing the next arguments onto the folder. A drive's root keeps it.
if ($RomDir.Length -gt 3) { $RomDir = $RomDir.TrimEnd('\', '/') }

$build = Join-Path $root "build-apb"
$gen = (Join-Path $root "gen") -replace '\\', '/'
$genSound = (Join-Path $root "gen-sound") -replace '\\', '/'
$configure = @("-S", $root, "-B", $build)
if ($onWindows -and -not (Test-Path -LiteralPath (Join-Path $build "CMakeCache.txt"))) {
    $generator = switch ($vsVersion) { "2022" { "Visual Studio 17 2022" } "2026" { "Visual Studio 18 2026" } default { "" } }
    if ($generator) { $configure += @("-G", $generator) }   # else CMake picks the newest Visual Studio itself
    $configure += @("-A", "x64")
}
if (-not $onWindows) { $configure += "-DCMAKE_BUILD_TYPE=Release" }

Invoke-Step "Configuring" "cmake" $configure
Invoke-Step "Building the recompiler" "cmake" @("--build", $build, "--config", "Release", "--target", "qilin", "--parallel")
$exe = if ($onWindows) { ".exe" } else { "" }
$qilin = Find-Built @((Join-Path $build "Release/qilin$exe"), (Join-Path $build "qilin$exe"))
Write-Host "== Checking the ROMs" -ForegroundColor Cyan
& $qilin verify $RomDir
if ($LASTEXITCODE -ne 0) { throw "the ROMs in $RomDir aren't a complete rev 7 set (36 files, as MAME's apb, unzipped). Choose another folder with -RomDir <folder>." }
Invoke-Step "Lifting the main CPU (T-11)" $qilin @("lift", $RomDir, "--out", $gen)
Invoke-Step "Lifting the sound CPU (6502)" $qilin @("lift", $RomDir, "--cpu", "sound", "--out", $genSound)
# A copy of this build running (Update APB.bat while playing): its program can't be replaced, and the
# link failed with "cannot open file apb.exe" after the whole compile.
if ($onWindows) {
    $built = [IO.Path]::GetFullPath((Join-Path $build "Release/apb.exe"))
    $running = Get-Process -Name "apb" -ErrorAction SilentlyContinue |
        Where-Object { try { $_.Path -and [string]::Equals([IO.Path]::GetFullPath($_.Path), $built, [StringComparison]::OrdinalIgnoreCase) } catch { $false } }
    if ($running) { throw "APB is running, so it can't be rebuilt: close it, then start this again." }
}
Invoke-Step "Configuring with the lifted code" "cmake" @("-S", $root, "-B", $build, "-DQILIN_GEN_DIR=$gen", "-DQILIN_SOUND_GEN_DIR=$genSound")
Invoke-Step "Building apb (the first time takes a while)" "cmake" @("--build", $build, "--config", "Release", "--target", "apb", "--parallel")
$apb = Find-Built @((Join-Path $build "Release/apb$exe"), (Join-Path $build "apb$exe"))

Write-Host "Built: $apb" -ForegroundColor Green
if ($Run) {
    Write-Host "Starting APB..."
    # A trailing backslash would escape the closing quote ("E:\" reads as E:"): double it.
    # Through .NET, not Start-Process: Windows PowerShell reads -WorkingDirectory as a wildcard,
    # so a project folder with [ or ] in its path built the game and then never started it.
    $start = New-Object System.Diagnostics.ProcessStartInfo
    $start.FileName = $apb
    $start.Arguments = "`"$RomDir$(if ($RomDir.EndsWith('\')) { '\' })`""
    $start.WorkingDirectory = Split-Path -Parent $apb
    $start.UseShellExecute = $onWindows   # (its own window, as Start-Process; elsewhere a plain child)
    [System.Diagnostics.Process]::Start($start) | Out-Null
} else {
    Write-Host "Run it with:  & `"$apb`"   (it remembers the ROM folder)"
}
