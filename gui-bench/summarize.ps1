<#
.SYNOPSIS
Generates results/results.md from results/raw.jsonl produced by run.ps1.
#>
param(
    [string]$OutDir = (Join-Path $PSScriptRoot 'results')
)

$ErrorActionPreference = 'Stop'
$rawPath = Join-Path $OutDir 'raw.jsonl'
if (-not (Test-Path $rawPath)) { throw "Missing $rawPath" }

$rows = Get-Content $rawPath | Where-Object { $_.Trim() -ne '' } | ForEach-Object { $_ | ConvertFrom-Json }
$frameworks = @('loopui', 'zgui', 'iced', 'iced-tuned', 'egui', 'gpui-kit', 'gpui-kit-tuned', 'gpui-kit-fast') | Where-Object { $fw = $_; $rows | Where-Object framework -eq $fw }

function Cell($fw, $sc, $n) {
    return $rows | Where-Object { $_.framework -eq $fw -and $_.scenario -eq $sc -and $_.rows -eq $n } | Select-Object -First 1
}

function FmtProbe($c, $name, $field = 'p50_ms') {
    if (-not $c -or -not $c.probes.$name) { return '—' }
    $p = $c.probes.$name
    if (-not $p.ok) { return 'timeout' }
    return ('{0:N1}' -f $p.$field)
}

function FmtDual($c, $name) {
    if (-not $c -or -not $c.probes.$name) { return '—' }
    $p = $c.probes.$name
    if (-not $p.ok) { return '—' }
    return ('{0:N1} ({1:N1})' -f $p.p50_ms, $p.cpu_ms)
}

function FmtPacing($c, $name) {
    if (-not $c -or -not $c.pacing.$name) { return '—' }
    $p = $c.pacing.$name
    if (-not $p.ok) { return '—' }
    return ('{0:N0} fps ({1:N1}% miss, {2:N2} ms)' -f $p.fps, $p.missed_pct, $p.cpu_ms_per_frame)
}

$cpu = (Get-CimInstance Win32_Processor | Select-Object -First 1).Name.Trim()
$gpu = (Get-CimInstance Win32_VideoController | Select-Object -First 1)
$os = (Get-CimInstance Win32_OperatingSystem)
$first = $rows | Select-Object -First 1

$sb = [System.Text.StringBuilder]::new()
[void]$sb.AppendLine('# Windows Head-to-Head: LoopUI vs `zortax/gui-bench`')
[void]$sb.AppendLine('')
[void]$sb.AppendLine("Host: **$cpu**, **$($gpu.Name)**, $($os.Caption) (build $($os.BuildNumber)), $($gpu.CurrentHorizontalResolution)x$($gpu.CurrentVerticalResolution) @ **$($first.display_hz) Hz**, window **$($first.client_w)x$($first.client_h)** physical px (1280x800 logical @ $($first.scale)x).")
[void]$sb.AppendLine('')
[void]$sb.AppendLine('All apps run **unmodified** and are measured externally via real Win32 `SendInput` + free-threaded 120 Hz Windows Graphics Capture (`IGraphicsCaptureSession5::MinUpdateInterval = 0`) + `QueryProcessCycleTime`. `iced-tuned` and `gpui-kit-tuned` are upstream''s `tuned` feature builds (`lazy` rows / cached views); `gpui-kit-fast` is upstream''s GPUI Fast edition.')
[void]$sb.AppendLine('Latency cells show **WGC end-to-end p50 ms** (includes ~4.2 ms average DWM vblank wait at 120 Hz) and **(process CPU ms)** in parentheses (unquantized work per interaction).')
[void]$sb.AppendLine('')
[void]$sb.AppendLine("Every value is the **median of $($first.runs) full passes**. **Resize** is the time to the first frame whose pixels match the fully painted window at the new size; **Resize 1st** is the time to the first captured frame at the new size, which may still show unpainted edges.")
[void]$sb.AppendLine('')

# 1. Baseline at 30 rows (558 elements)
[void]$sb.AppendLine('## 1. Baseline (`app`, 30 rows / 558 elements)')
[void]$sb.AppendLine('')
[void]$sb.AppendLine('| Framework | Layout | Startup (ms) | Working Set (MB) | Private (MB) | Idle CPU (ms/s) | Idle FPS | Binary (MB) |')
[void]$sb.AppendLine('|---|---|---:|---:|---:|---:|---:|---:|')
foreach ($fw in $frameworks) {
    $c = Cell $fw 'app' 30
    if (-not $c) { continue }
    [void]$sb.AppendLine(("| {0} | {1}/{2} | {3:N0} | {4:N1} | {5:N1} | {6:N2} | {7:N1} | {8:N2} |" -f `
        $fw, $c.layout_passed, $c.layout_total, $c.startup_ms, $c.working_set_mb, $c.private_mb, `
        $c.idle_cpu_ms_per_s, $c.idle_fps, ($c.exe_kb / 1024.0)))
}
[void]$sb.AppendLine('')

# 2. Hover & Scroll scaling across 30 / 300 / 1,000 / 3,000 rows
[void]$sb.AppendLine('## 2. Hover & Scroll Scaling (`app`: 30 / 300 / 1,000 / 3,000 rows)')
[void]$sb.AppendLine('')
[void]$sb.AppendLine('| Framework | Hover Row @ 30 | Hover Row @ 300 (3.5k) | Hover Row @ 1k (11k) | Hover Row @ 3k (33k) | CPU Slope / 1k elems | Scroll 120 Hz (300 / 1k / 3k rows) |')
[void]$sb.AppendLine('|---|---|---|---|---|---:|---|')
foreach ($fw in $frameworks) {
    $c30 = Cell $fw 'app' 30
    $c300 = Cell $fw 'app' 300
    $c1k = Cell $fw 'app' 1000
    $c3k = Cell $fw 'app' 3000
    $slope = '—'
    if ($c30 -and $c3k -and $c30.probes.hover_row.ok -and $c3k.probes.hover_row.ok) {
        $s = ($c3k.probes.hover_row.cpu_ms - $c30.probes.hover_row.cpu_ms) / 32.67
        if ([math]::Abs($s) -lt 0.005) { $s = 0.0 }
        $slope = ('{0:N2} ms' -f $s)
    }
    $scStr = @(300, 1000, 3000) | ForEach-Object {
        $c = Cell $fw 'app' $_
        if ($c -and $c.pacing.scroll -and $c.pacing.scroll.ok) {
            '{0:N0}fps ({1:N0}% miss)' -f $c.pacing.scroll.fps, $c.pacing.scroll.missed_pct
        } else { '—' }
    }
    [void]$sb.AppendLine(("| {0} | {1} | {2} | {3} | {4} | {5} | {6} |" -f `
        $fw, (FmtDual $c30 'hover_row'), (FmtDual $c300 'hover_row'), (FmtDual $c1k 'hover_row'), (FmtDual $c3k 'hover_row'), `
        $slope, ($scStr -join ' / ')))
}
[void]$sb.AppendLine('')

# 3. Realistic desktop size: 300 rows (3,528 elements)
[void]$sb.AppendLine('## 3. All Interactions @ 300 rows (3,528 elements) — WGC p50 ms (CPU ms)')
[void]$sb.AppendLine('')
[void]$sb.AppendLine('| Framework | Hover Nav | Hover Row | Compare | Filter | Sort | Menu | Search Hide | Search Restore | Page->Msgs | Page->Over | Resize | Resize 1st | Live 120 Hz | RAM (MB) |')
[void]$sb.AppendLine('|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---:|')
foreach ($fw in $frameworks) {
    $c = Cell $fw 'app' 300
    if (-not $c) { continue }
    [void]$sb.AppendLine(("| {0} | {1} | {2} | {3} | {4} | {5} | {6} | {7} | {8} | {9} | {10} | {11} | {12} | {13} | {14:N1} |" -f `
        $fw, (FmtDual $c 'hover_nav'), (FmtDual $c 'hover_row'), (FmtDual $c 'click_compare'), (FmtDual $c 'click_filter'), `
        (FmtDual $c 'click_sort'), (FmtDual $c 'click_menu'), (FmtDual $c 'key_search_hide'), (FmtDual $c 'key_search_restore'), `
        (FmtDual $c 'page_messages'), (FmtDual $c 'page_overview'), (FmtDual $c 'resize'), (FmtProbe $c 'resize_first'), (FmtPacing $c 'live'), $c.working_set_mb))
}
[void]$sb.AppendLine('')

# 4. Dense UI stress: 3,000 rows (33,228 elements)
[void]$sb.AppendLine('## 4. All Interactions @ 3,000 rows (33,228 elements) — WGC p50 ms (CPU ms)')
[void]$sb.AppendLine('')
[void]$sb.AppendLine('| Framework | Hover Nav | Hover Row | Compare | Filter | Sort | Menu | Search Hide | Search Restore | Page->Msgs | Page->Over | Resize | Resize 1st | Live 120 Hz | RAM (MB) |')
[void]$sb.AppendLine('|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---:|')
foreach ($fw in $frameworks) {
    $c = Cell $fw 'app' 3000
    if (-not $c) { continue }
    [void]$sb.AppendLine(("| {0} | {1} | {2} | {3} | {4} | {5} | {6} | {7} | {8} | {9} | {10} | {11} | {12} | {13} | {14:N1} |" -f `
        $fw, (FmtDual $c 'hover_nav'), (FmtDual $c 'hover_row'), (FmtDual $c 'click_compare'), (FmtDual $c 'click_filter'), `
        (FmtDual $c 'click_sort'), (FmtDual $c 'click_menu'), (FmtDual $c 'key_search_hide'), (FmtDual $c 'key_search_restore'), `
        (FmtDual $c 'page_messages'), (FmtDual $c 'page_overview'), (FmtDual $c 'resize'), (FmtProbe $c 'resize_first'), (FmtPacing $c 'live'), $c.working_set_mb))
}
[void]$sb.AppendLine('')

# 5. Virtual List: 10k and 1M rows
[void]$sb.AppendLine('## 5. Virtual List (`list`: 10,000 and 1,000,000 rows)')
[void]$sb.AppendLine('')
[void]$sb.AppendLine('| Framework | Rows | Layout | Startup (ms) | Working Set (MB) | Hover Row | Sort | Scroll 120 Hz |')
[void]$sb.AppendLine('|---|---:|---|---:|---:|---|---|---|')
foreach ($n in @(10000, 1000000)) {
    foreach ($fw in $frameworks) {
        $c = Cell $fw 'list' $n
        if (-not $c) { continue }
        [void]$sb.AppendLine(("| {0} | {1:N0} | {2}/{3} | {4:N0} | {5:N1} | {6} | {7} | {8} |" -f `
            $fw, $n, $c.layout_passed, $c.layout_total, $c.startup_ms, $c.working_set_mb, `
            (FmtDual $c 'hover_row'), (FmtDual $c 'click_sort'), (FmtPacing $c 'scroll')))
    }
}

$outMd = Join-Path $OutDir 'results.md'
Set-Content $outMd $sb.ToString() -Encoding UTF8
Write-Host "Wrote $outMd"
