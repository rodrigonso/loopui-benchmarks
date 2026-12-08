<#
.SYNOPSIS
Runs the Windows head-to-head gui-bench suite across LoopUI and the upstream zortax/gui-bench apps
(zgui, iced, iced-tuned, egui, gpui-kit, gpui-kit-tuned, gpui-kit-fast).
Builds any missing binaries, runs the full app (30/300/1000/3000) and list (10k/1M) matrix
-Runs times under win_bench.exe (external Win32 SendInput + 120 Hz Windows Graphics Capture),
writes each pass to results/runN/raw.jsonl, and the median of the passes to results/raw.jsonl
and results/results.md.
#>
param(
    [string[]]$Frameworks = @('loopui', 'zgui', 'iced', 'iced-tuned', 'egui', 'gpui-kit', 'gpui-kit-tuned', 'gpui-kit-fast'),
    [int[]]$AppRows = @(30, 300, 1000, 3000),
    [int[]]$ListRows = @(10000, 1000000),
    [int]$Samples = 20,
    [int]$StartupRuns = 3,
    # Full passes over the matrix. Results are the median of the passes.
    [int]$Runs = 3,
    [switch]$NoBuild,
    [string]$LoopUIRoot = '',
    [string]$OutDir = (Join-Path $PSScriptRoot 'results')
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$env:PATH = "$env:USERPROFILE\.cargo\bin;$env:PATH"

$upstream = Join-Path $root 'upstream'
$runnerDir = Join-Path $root 'runner'
$runnerExe = Join-Path $runnerDir 'win_bench.exe'
$loopuiDir = Join-Path $root 'loopui_app'

$loopuiCli = $null
if ($LoopUIRoot) {
    $loopuiCli = Join-Path $LoopUIRoot 'build\cmake\windows-x64\harness\Debug\loopui.exe'
} else {
    $sibling = Join-Path $root '..\..\loopui\build\cmake\windows-x64\harness\Debug\loopui.exe'
    if (Test-Path $sibling) {
        $loopuiCli = (Resolve-Path $sibling).Path
    } else {
        $cmd = Get-Command loopui -ErrorAction SilentlyContinue
        if ($cmd) { $loopuiCli = $cmd.Source }
    }
}
if (-not $NoBuild -and (-not $loopuiCli -or -not (Test-Path $loopuiCli))) {
    throw 'Could not find loopui CLI. Build LoopUI beside this repo (..\loopui), pass -LoopUIRoot, or put loopui on PATH.'
}

if (-not $NoBuild) {
    # The zortax/gui-bench commit these results were measured against.
    $upstreamCommit = '09e4a1f269d30d9da650fa128af787999839e935'
    if (-not (Test-Path $upstream)) {
        Write-Host "Cloning zortax/gui-bench at $($upstreamCommit.Substring(0, 7))..."
        git init --quiet $upstream
        git -C $upstream remote add origin https://github.com/zortax/gui-bench.git
        git -C $upstream fetch --quiet --depth 1 origin $upstreamCommit
        if ($LASTEXITCODE) { throw 'git fetch of zortax/gui-bench failed' }
        git -C $upstream checkout --quiet FETCH_HEAD
        if ($LASTEXITCODE) { throw 'git checkout of zortax/gui-bench failed' }
    }
    $upstreamHead = git -C $upstream rev-parse HEAD
    if ($upstreamHead -ne $upstreamCommit) {
        throw "upstream/ is at $upstreamHead, not the pinned $upstreamCommit. Delete gui-bench\upstream and run again."
    }

    # Patch iced's Linux-only application_id field if needed for Windows compilation.
    $icedMod = Join-Path $upstream 'apps\iced\src\dashboard\mod.rs'
    if (Test-Path $icedMod) {
        $src = Get-Content $icedMod -Raw
        if ($src -match 'application_id: app_id\.to_owned\(\),' -and $src -notmatch '#\[cfg\(target_os = "linux"\)\]') {
            $src = $src -replace '(\s+)(application_id: app_id\.to_owned\(\),)', "`$1#[cfg(target_os = `"linux`")]`r`n`$1`$2"
            $src = $src -replace 'fn window\(app_id: &str\) -> window::Settings \{', "fn window(app_id: &str) -> window::Settings {`r`n    let _ = app_id;"
            Set-Content $icedMod $src -NoNewline
        }
    }

    # gpui-kit-fast shares gpui-kit's sources through a `src` symlink, which Git checks out on
    # Windows as a text file unless symlinks are enabled. Point it at the sources with a junction.
    $fastSrc = Join-Path $upstream 'apps\gpui-kit-fast\src'
    if (Test-Path $fastSrc -PathType Leaf) {
        Remove-Item $fastSrc -Force
        New-Item -ItemType Junction -Path $fastSrc -Target (Join-Path $upstream 'apps\gpui-kit\src') | Out-Null
        git -C (Split-Path $fastSrc) update-index --assume-unchanged src
    }

    Write-Host 'Building LoopUIGuiBench (Release)...'
    Push-Location $loopuiDir
    & $loopuiCli build --config Release | Out-Host
    if ($LASTEXITCODE) { Pop-Location; throw 'LoopUIGuiBench build failed' }
    Pop-Location

    Write-Host 'Building Rust competitors (Release: opt-level=3, lto=fat, codegen-units=1, panic=abort, strip=symbols)...'
    $env:CARGO_PROFILE_RELEASE_OPT_LEVEL = '3'
    $env:CARGO_PROFILE_RELEASE_LTO = 'fat'
    $env:CARGO_PROFILE_RELEASE_CODEGEN_UNITS = '1'
    $env:CARGO_PROFILE_RELEASE_PANIC = 'abort'
    $env:CARGO_PROFILE_RELEASE_STRIP = 'symbols'
    $env:CARGO_PROFILE_RELEASE_DEBUG = 'false'
    # Editions are feature builds of an upstream app, in their own target directory.
    $editions = @{
        'iced-tuned'     = @{ App = 'iced'; Args = @('--features', 'tuned', '--target-dir', 'target/tuned') }
        'gpui-kit-tuned' = @{ App = 'gpui-kit'; Args = @('--features', 'tuned', '--target-dir', 'target/tuned') }
    }
    foreach ($fw in $Frameworks) {
        if ($fw -eq 'loopui') { continue }
        $edition = $editions[$fw]
        $appDir = Join-Path $upstream ("apps\" + $(if ($edition) { $edition.App } else { $fw }))
        $cargoArgs = if ($edition) { $edition.Args } else { @() }
        Write-Host "Building $fw (Release, fat LTO, stripped)..."
        Push-Location $appDir
        cargo build --release --quiet @cargoArgs
        if ($LASTEXITCODE) { Pop-Location; throw "$fw build failed" }
        Pop-Location
    }
    Remove-Item env:CARGO_PROFILE_RELEASE_OPT_LEVEL, env:CARGO_PROFILE_RELEASE_LTO, env:CARGO_PROFILE_RELEASE_CODEGEN_UNITS, env:CARGO_PROFILE_RELEASE_PANIC, env:CARGO_PROFILE_RELEASE_STRIP, env:CARGO_PROFILE_RELEASE_DEBUG -ErrorAction SilentlyContinue

    Write-Host 'Building win_bench.exe...'
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = & $vswhere -latest -property installationPath
    $vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    & $env:ComSpec /c "call `"$vcvars`" >nul && cd /d `"$runnerDir`" && `"C:\Program Files\LLVM\bin\clang-cl.exe`" /nologo /O2 /EHsc /std:c++20 /W3 win_bench.cpp /Fe:win_bench.exe user32.lib d3d11.lib dxgi.lib dwmapi.lib runtimeobject.lib psapi.lib ole32.lib winmm.lib"
    if ($LASTEXITCODE) { throw 'win_bench.exe build failed' }
}

$exeMap = @{
    'loopui'         = Join-Path $loopuiDir 'build\cmake\windows-x64\Release\LoopUIGuiBench.exe'
    'zgui'           = Join-Path $upstream 'apps\zgui\target\release\zgui-bench.exe'
    'iced'           = Join-Path $upstream 'apps\iced\target\release\iced-bench.exe'
    'iced-tuned'     = Join-Path $upstream 'apps\iced\target\tuned\release\iced-bench.exe'
    'egui'           = Join-Path $upstream 'apps\egui\target\release\egui-bench.exe'
    'gpui-kit'       = Join-Path $upstream 'apps\gpui-kit\target\release\gpui-kit-bench.exe'
    'gpui-kit-tuned' = Join-Path $upstream 'apps\gpui-kit\target\tuned\release\gpui-kit-bench.exe'
    'gpui-kit-fast'  = Join-Path $upstream 'apps\gpui-kit-fast\target\release\gpui-kit-fast-bench.exe'
}
foreach ($fw in $Frameworks) {
    if (-not $exeMap[$fw] -or -not (Test-Path $exeMap[$fw])) { throw "Missing binary for $fw" }
}

New-Item -ItemType Directory -Force $OutDir | Out-Null

function Invoke-Cell([string]$fw, [string]$scenario, [int]$rows, [string]$rawPath) {
    Write-Host "Running $scenario rows=$rows framework=$fw ..."
    $json = & $runnerExe --framework $fw --exe $exeMap[$fw] --scenario $scenario --rows $rows --samples $Samples --startup-runs $StartupRuns --out $rawPath
    if ($LASTEXITCODE -ne 0) {
        Write-Warning "Cell failed: $scenario rows=$rows framework=$fw (exit $LASTEXITCODE)"
    } else {
        $parsed = $json | Select-Object -Last 1 | ConvertFrom-Json
        $hr = $parsed.probes.hover_row
        $sc = $parsed.pacing.scroll
        Write-Host ("  layout={0}/{1} startup={2}ms mem={3}MB hover_row={4}ms(cpu {5}ms) scroll={6}fps({7}% miss)" -f `
            $parsed.layout_passed, $parsed.layout_total, $parsed.startup_ms, $parsed.working_set_mb, `
            $hr.p50_ms, $hr.cpu_ms, $sc.fps, $sc.missed_pct)
    }
    Start-Sleep -Milliseconds 500
}

for ($run = 1; $run -le $Runs; $run++) {
    $runDir = Join-Path $OutDir "run$run"
    New-Item -ItemType Directory -Force $runDir | Out-Null
    $rawPath = Join-Path $runDir 'raw.jsonl'
    Remove-Item $rawPath -ErrorAction SilentlyContinue
    Write-Host "===== Run $run of $Runs ====="
    # Smallest sizes first across all frameworks
    foreach ($rows in $AppRows) { foreach ($fw in $Frameworks) { Invoke-Cell $fw 'app' $rows $rawPath } }
    foreach ($rows in $ListRows) { foreach ($fw in $Frameworks) { Invoke-Cell $fw 'list' $rows $rawPath } }
}

& (Join-Path $root 'aggregate.ps1') -OutDir $OutDir -Runs $Runs
& (Join-Path $root 'summarize.ps1') -OutDir $OutDir