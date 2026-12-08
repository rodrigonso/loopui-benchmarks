<#
.SYNOPSIS
Renders three 16:9 publication-ready PNG charts from results\raw.jsonl using headless Edge (2x retina):
  - results\chart-scaling.png      (Hover CPU scaling curve + 120 Hz scroll FPS)
  - results\chart-interactions.png (Dense UI interactions @ 3,000 rows / 33k elements)
  - results\chart-footprint.png    (Binary size, startup, RAM, and 1M-row virtual list)
#>
param(
    [string]$OutDir = (Join-Path $PSScriptRoot 'results')
)

$ErrorActionPreference = 'Stop'
$OutDir = (Resolve-Path $OutDir).Path
$rawPath = Join-Path $OutDir 'raw.jsonl'
if (-not (Test-Path $rawPath)) { throw "Missing $rawPath" }

$rows = Get-Content $rawPath | Where-Object { $_.Trim() -ne '' } | ForEach-Object { $_ | ConvertFrom-Json }

function Cell($fw, $sc, $n) {
    $rows | Where-Object { $_.framework -eq $fw -and $_.scenario -eq $sc -and $_.rows -eq $n } | Select-Object -First 1
}

$meta = @{
    'loopui'         = @{ Name = 'LoopUI';         Color = '#2563eb' }
    'zgui'           = @{ Name = 'zgui';           Color = '#0d9488' }
    'iced'           = @{ Name = 'iced';           Color = '#7c3aed' }
    'iced-tuned'     = @{ Name = 'iced-tuned';     Color = '#c084fc' }
    'egui'           = @{ Name = 'egui';           Color = '#d97706' }
    'gpui-kit'       = @{ Name = 'gpui-kit';       Color = '#94a3b8' }
    'gpui-kit-tuned' = @{ Name = 'gpui-kit-tuned'; Color = '#db2777' }
    'gpui-kit-fast'  = @{ Name = 'gpui-kit-fast';  Color = '#475569' }
}
$order = @('loopui', 'zgui', 'iced', 'iced-tuned', 'egui', 'gpui-kit', 'gpui-kit-tuned', 'gpui-kit-fast') |
    Where-Object { $fw = $_; $rows | Where-Object framework -eq $fw }

$edge = @(
    "${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe",
    "$env:ProgramFiles\Microsoft\Edge\Application\msedge.exe"
) | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $edge) { throw 'Microsoft Edge is required to render PNG charts' }

function Render-HtmlToPng([string]$html, [string]$outPng) {
    $tmpHtml = Join-Path $env:TEMP ("guibench_" + [IO.Path]::GetFileNameWithoutExtension($outPng) + '.html')
    $profileDir = Join-Path $env:TEMP 'guibench-charts-edge'
    $html | Set-Content $tmpHtml -Encoding utf8
    Remove-Item $outPng -ErrorAction SilentlyContinue
    & $edge --headless=new --disable-gpu --hide-scrollbars --force-device-scale-factor=2 "--user-data-dir=$profileDir" --window-size=1600,900 "--screenshot=$outPng" ([Uri]$tmpHtml).AbsoluteUri 2>$null | Out-Null
    for ($i = 0; $i -lt 100 -and -not (Test-Path $outPng); $i++) { Start-Sleep -Milliseconds 100 }
    if (-not (Test-Path $outPng)) { throw "Edge failed to write $outPng" }
    Remove-Item $tmpHtml -ErrorAction SilentlyContinue
}

$baseCss = @'
* { box-sizing: border-box; }
body { margin: 0; width: 1600px; height: 900px; overflow: hidden; background: #ffffff; color: #0f172a; font-family: 'Segoe UI', system-ui, sans-serif; -webkit-font-smoothing: antialiased; }
main { position: absolute; inset: 0; padding: 48px 60px 36px; display: flex; flex-direction: column; }
.hdr { display: flex; flex-direction: column; align-items: flex-start; gap: 12px; }
h1 { margin: 0; font-size: 36px; font-weight: 700; letter-spacing: -0.02em; color: #0f172a; }
.sub { margin: 6px 0 0; font-size: 17px; color: #475569; }
.legend { display: flex; gap: 20px; align-items: center; font-size: 15px; color: #334155; font-weight: 500; }
.legend span { display: inline-flex; align-items: center; gap: 7px; }
.swatch { width: 13px; height: 13px; border-radius: 3px; display: inline-block; }
.divider { height: 1px; background: #e2e8f0; margin: 16px 0 18px; }
footer { display: flex; justify-content: space-between; font-size: 13.5px; color: #64748b; margin-top: auto; padding-top: 16px; border-top: 1px solid #f1f5f9; }
.num { font-variant-numeric: tabular-nums; }
'@

$legendHtml = ($order | ForEach-Object {
    $m = $meta[$_]
    "<span><i class='swatch' style='background:$($m.Color)'></i>$($m.Name)</span>"
}) -join ''

$footerLeft = 'Windows 11 · Ryzen 7 5800X3D · RTX 4080 · 120 Hz · External Win32 SendInput + 120 Hz WGC (unmodified apps, zortax/gui-bench spec)'
$footerRight = 'github.com/rodrigonso/loopui'

# ==============================================================================================
# CHART 1: Hover CPU Scaling Curve + 120 Hz Scroll Frame Rate
# ==============================================================================================

# Symlog Y axis so the 0.5-13 ms range and the slowest framework (~200+ ms at 33k) both stay readable.
$svgW = 780; $svgH = 490
$padL = 62; $padR = 172; $padT = 28; $padB = 56
$plotW = $svgW - $padL - $padR
$plotH = $svgH - $padT - $padB

$xElems = @(558, 3528, 11228, 33228)
$xLabels = @('558 (30r)', '3.5k (300r)', '11.2k (1k)', '33.2k (3k)')
$rowList = @(30, 300, 1000, 3000)

function MapX([int]$idx) {
    return $padL + ($plotW * $idx / 3.0)
}
# Smooth symlog Y scale: y(v) = ln(1 + v / 2.5) / ln(1 + 220 / 2.5)
$hoverMax = ($order | ForEach-Object { [double](Cell $_ 'app' 3000).probes.hover_row.cpu_ms } | Measure-Object -Maximum).Maximum
$yMaxVal = [math]::Max(230.0, $hoverMax * 1.1)
$yMaxLog = [math]::Log(1.0 + $yMaxVal / 2.5)
function MapY([double]$v) {
    $norm = [math]::Log(1.0 + [math]::Max(0.0, $v) / 2.5) / $yMaxLog
    return $padT + $plotH * (1.0 - $norm)
}

$yTicks = @(0, 1, 3, 8.3, 20, 60, 200) + $(if ($yMaxVal -gt 550) { @(500) } else { @() })
$svgGrid = ''
# Subtle shaded band for typical native desktop app scale (~500 to ~5,000 live elements)
$typX0 = MapX 0
$typX1 = $padL + ($plotW * 1.22 / 3.0)
$typW = $typX1 - $typX0
$typMid = $typX0 + $typW / 2.0
$svgGrid += "<rect x='$($typX0.ToString('F1'))' y='$padT' width='$($typW.ToString('F1'))' height='$plotH' fill='#2563eb' fill-opacity='0.055'/>"
$svgGrid += "<line x1='$($typX1.ToString('F1'))' y1='$padT' x2='$($typX1.ToString('F1'))' y2='$($padT + $plotH)' stroke='#93c5fd' stroke-width='1.2' stroke-dasharray='4 4'/>"
$svgGrid += "<text x='$($typMid.ToString('F1'))' y='$($padT + 18)' text-anchor='middle' fill='#3b82f6' font-size='12' font-weight='600'>Typical desktop app</text>"
$svgGrid += "<text x='$($typMid.ToString('F1'))' y='$($padT + 33)' text-anchor='middle' fill='#64748b' font-size='11'>~500–5k elements</text>"
foreach ($t in $yTicks) {
    $y = MapY $t
    $isBudget = ($t -eq 8.3)
    if ($isBudget) {
        $svgGrid += "<line x1='$padL' y1='$($y.ToString('F1'))' x2='$($padL + $plotW)' y2='$($y.ToString('F1'))' stroke='#ef4444' stroke-width='1.5' stroke-dasharray='6 5'/>"
        $svgGrid += "<text x='$(($padL + $plotW * 0.44).ToString('F1'))' y='$(($y - 7).ToString('F1'))' text-anchor='start' fill='#dc2626' font-size='12' font-weight='600'>120 Hz budget (8.3 ms)</text>"
        $svgGrid += "<text x='$($padL - 10)' y='$(($y + 4).ToString('F1'))' text-anchor='end' fill='#dc2626' font-size='12.5' font-weight='600'>8.3</text>"
    } else {
        $svgGrid += "<line x1='$padL' y1='$($y.ToString('F1'))' x2='$($padL + $plotW)' y2='$($y.ToString('F1'))' stroke='#e2e8f0' stroke-width='1'/>"
        $lbl = if ($t -eq 0) { '0' } else { "$t" }
        $svgGrid += "<text x='$($padL - 10)' y='$(($y + 4).ToString('F1'))' text-anchor='end' fill='#64748b' font-size='12.5'>$lbl</text>"
    }
}
for ($i = 0; $i -lt 4; $i++) {
    $x = MapX $i
    $svgGrid += "<line x1='$($x.ToString('F1'))' y1='$padT' x2='$($x.ToString('F1'))' y2='$($padT + $plotH)' stroke='#f1f5f9' stroke-width='1'/>"
    $svgGrid += "<text x='$($x.ToString('F1'))' y='$($padT + $plotH + 24)' text-anchor='middle' fill='#475569' font-size='13' font-weight='500'>$($xLabels[$i])</text>"
}
$svgGrid += "<text x='$($padL + $plotW / 2)' y='$($svgH - 6)' text-anchor='middle' fill='#64748b' font-size='13'>Live unvirtualized elements (table rows)</text>"
$svgGrid += "<text x='18' y='$($padT + $plotH / 2)' text-anchor='middle' fill='#64748b' font-size='13' transform='rotate(-90 18 $($padT + $plotH / 2))'>Hover CPU per interaction (ms, symlog)</text>"

$svgLines = ''
$endLabels = @()
foreach ($fw in @(@($order | Where-Object { $_ -ne 'loopui' }) + 'loopui')) {
    $m = $meta[$fw]
    $pts = @()
    $vals = @()
    for ($i = 0; $i -lt 4; $i++) {
        $c = Cell $fw 'app' $rowList[$i]
        $v = [double]$c.probes.hover_row.cpu_ms
        $vals += $v
        $pts += ("{0:F1},{1:F1}" -f (MapX $i), (MapY $v))
    }
    $isWin = ($fw -eq 'loopui')
    $sw = if ($isWin) { '3.2' } else { '2.4' }
    $r = if ($isWin) { '5' } else { '4' }
    $svgLines += "<polyline fill='none' stroke='$($m.Color)' stroke-width='$sw' stroke-linejoin='round' stroke-linecap='round' points='$($pts -join ' ')'/>"
    for ($i = 0; $i -lt 4; $i++) {
        $cx = MapX $i; $cy = MapY $vals[$i]
        $svgLines += "<circle cx='$($cx.ToString('F1'))' cy='$($cy.ToString('F1'))' r='$r' fill='$($m.Color)' stroke='#ffffff' stroke-width='1.5'/>"
    }
    $endY = MapY $vals[3]
    $slope = ($vals[3] - $vals[0]) / 32.67
    if ([math]::Abs($slope) -lt 0.005) { $slope = 0.0 }
    $slopeTxt = if ($slope -ge 0) { "+$('{0:F2}' -f $slope) ms / 1k" } else { "$('{0:F2}' -f $slope) ms / 1k" }
    $fwWeight = if ($isWin) { '700' } else { '600' }
    $valStr = if ($vals[3] -ge 100) { '{0:F0}' -f $vals[3] } else { '{0:F1}' -f $vals[3] }
    $winTag = ''
    $endLabels += [PSCustomObject]@{
        OrigY  = $endY
        Y      = $endY
        Color  = $m.Color
        Weight = $fwWeight
        Title  = "$($m.Name): $valStr ms$winTag"
        Slope  = $slopeTxt
    }
}
$endLabels = $endLabels | Sort-Object OrigY
$minGap = 31.0
for ($i = 1; $i -lt $endLabels.Count; $i++) {
    if ($endLabels[$i].Y - $endLabels[$i - 1].Y -lt $minGap) {
        $endLabels[$i].Y = $endLabels[$i - 1].Y + $minGap
    }
}
$maxLabelY = $padT + $plotH - 16.0
if ($endLabels[-1].Y -gt $maxLabelY) {
    $shift = $endLabels[-1].Y - $maxLabelY
    $endLabels[-1].Y = $maxLabelY
    for ($i = $endLabels.Count - 2; $i -ge 0; $i--) {
        if ($endLabels[$i + 1].Y - $endLabels[$i].Y -lt $minGap) {
            $endLabels[$i].Y = $endLabels[$i + 1].Y - $minGap
        }
    }
}
foreach ($lb in $endLabels) {
    $svgLines += "<text x='$($padL + $plotW + 10)' y='$(($lb.Y + 4).ToString('F1'))' fill='$($lb.Color)' font-size='13' font-weight='$($lb.Weight)'>$($lb.Title)</text>"
    $svgLines += "<text x='$($padL + $plotW + 10)' y='$(($lb.Y + 19).ToString('F1'))' fill='#64748b' font-size='11.5'>$($lb.Slope)</text>"
}

# Right panel: 120 Hz scroll FPS grouped bars for 300 / 1,000 / 3,000 rows
$scrollGroups = @(
    @{ Title = '300 rows (3.5k elements)';  Rows = 300 },
    @{ Title = '1,000 rows (11.2k elements)'; Rows = 1000 },
    @{ Title = '3,000 rows (33.2k elements)'; Rows = 3000 }
)
$scrollHtml = ''
foreach ($g in $scrollGroups) {
    $groupItems = $order | ForEach-Object {
        $c = Cell $_ 'app' $g.Rows
        [PSCustomObject]@{ Fw = $_; Fps = [double]$c.pacing.scroll.fps; Cpu = [double]$c.pacing.scroll.cpu_ms_per_frame }
    } | Sort-Object -Property @{ Expression = { [math]::Round($_.Fps) }; Descending = $true }, @{ Expression = { $_.Fw -ne 'loopui' } }, @{ Expression = 'Cpu'; Descending = $false }
    $bars = ''
    foreach ($it in $groupItems) {
        $m = $meta[$it.Fw]
        $fps = $it.Fps
        $isWin = ($it.Fw -eq 'loopui')
        $pct = [math]::Min(100.0, [math]::Max(2.0, 100.0 * $fps / 120.0))
        $cls = if ($isWin) { 'row win' } else { 'row' }
        $bars += "<div class='$cls'><span class='fw'>$($m.Name)</span><div class='trk'><div class='fill' style='width:$($pct.ToString('F1'))%;background:$($m.Color)'></div></div><span class='val num'>$('{0:F0}' -f $fps) fps</span></div>"
    }
    $scrollHtml += "<div class='sgroup'><div class='stitle'>$($g.Title)</div>$bars</div>"
}

$html1 = @"
<!doctype html><html><head><meta charset=utf-8><style>
$baseCss
.grid { flex: 1; display: grid; grid-template-columns: 780px 1fr; gap: 44px; min-height: 0; }
.panel h2 { margin: 0 0 10px; font-size: 19px; font-weight: 600; color: #1e293b; }
.panel .hint { font-weight: 400; font-size: 14px; color: #64748b; margin-left: 8px; }
.sgroup { margin-bottom: 12px; }
.stitle { font-size: 14.5px; font-weight: 600; color: #334155; margin-bottom: 4px; }
.row { display: grid; grid-template-columns: 110px 1fr 64px; align-items: center; gap: 10px; height: 19px; }
.row .fw { font-size: 13px; color: #64748b; text-align: right; }
.row.win .fw, .row.win .val { font-weight: 700; color: #0f172a; }
.row:not(.win) .fill { opacity: 0.55; }
.trk { height: 11px; background: #f1f5f9; border-radius: 4px; overflow: hidden; position: relative; }
.fill { height: 100%; border-radius: 4px; }
.val { font-size: 13px; color: #64748b; text-align: right; }
</style></head><body><main>
<div class=hdr>
  <div>
    <h1>LoopUI vs Rust GUI Frameworks: Scaling &amp; 120 Hz Scroll</h1>
    <p class=sub>Unvirtualized analytics dashboard (zortax/gui-bench spec) · Bars sorted best to worst · LoopUI in bold</p>
  </div>
  <div class=legend>$legendHtml</div>
</div>
<div class=divider></div>
<div class=grid>
  <div class=panel>
    <h2>Hover Row CPU vs. Tree Size <span class=hint>(lower is better)</span></h2>
    <svg width='$svgW' height='$svgH' viewBox='0 0 $svgW $svgH'>$svgGrid$svgLines</svg>
  </div>
  <div class=panel>
    <h2>120 Hz Scroll Throughput <span class=hint>(higher is better)</span></h2>
    $scrollHtml
  </div>
</div>
<footer><span>$footerLeft</span><span>$footerRight</span></footer>
</main></body></html>
"@
Render-HtmlToPng $html1 (Join-Path $OutDir 'chart-scaling.png')

# ==============================================================================================
# CHART 2: Dense UI Interactions @ 3,000 rows (33,228 elements)
# ==============================================================================================
$metrics2 = @(
    @{ Title = 'Filter Table (toggle status)'; Key = 'click_filter' },
    @{ Title = 'Page Switch: Overview &rarr; Messages'; Key = 'page_messages' },
    @{ Title = 'Page Switch: Messages &rarr; Overview'; Key = 'page_overview' },
    @{ Title = 'Sort 3,000 Rows by Amount'; Key = 'click_sort' },
    @{ Title = 'Window Resize to Fully Painted (640&times;480 &rarr; 1200&times;800)'; Key = 'resize' },
    @{ Title = 'Open Export Menu (localized)'; Key = 'click_menu' }
)

$cards2 = ''
foreach ($met in $metrics2) {
    $cardItems = $order | ForEach-Object {
        $p = (Cell $_ 'app' 3000).probes.($met.Key)
        [PSCustomObject]@{ Fw = $_; Val = [double]$p.p50_ms; Cpu = [double]$p.cpu_ms }
    } | Sort-Object -Property @{ Expression = { if ($_.Val -ge 100) { [math]::Round($_.Val) } else { [math]::Round($_.Val, 1) } } }, @{ Expression = { $_.Fw -ne 'loopui' } }, Cpu
    $maxV = [math]::Max(1.0, $cardItems[-1].Val)
    $bars = ''
    foreach ($it in $cardItems) {
        $m = $meta[$it.Fw]
        $v = $it.Val
        $cpu = $it.Cpu
        $isWin = ($it.Fw -eq 'loopui')
        $pct = [math]::Max(2.0, 100.0 * $v / $maxV)
        $cls = if ($isWin) { 'row win' } else { 'row' }
        $vTxt = if ($v -ge 100) { '{0:F0} ms' -f $v } else { '{0:F1} ms' -f $v }
        $cTxt = if ($cpu -ge 100) { '{0:F0}' -f $cpu } else { '{0:F1}' -f $cpu }
        $bars += "<div class='$cls'><span class='fw'>$($m.Name)</span><div class='trk'><div class='fill' style='width:$($pct.ToString('F1'))%;background:$($m.Color)'></div></div><span class='val num'>$vTxt <small>($cTxt cpu)</small></span></div>"
    }
    $cards2 += "<div class='card'><h3>$($met.Title)</h3>$bars</div>"
}

$html2 = @"
<!doctype html><html><head><meta charset=utf-8><style>
$baseCss
.cards { flex: 1; display: grid; grid-template-columns: repeat(2, 1fr); grid-template-rows: repeat(3, 1fr); gap: 10px 44px; min-height: 0; }
.card { display: flex; flex-direction: column; justify-content: center; }
.card h3 { margin: 0 0 4px; font-size: 15.5px; font-weight: 600; color: #1e293b; }
.row { display: grid; grid-template-columns: 110px 1fr 144px; align-items: center; gap: 10px; height: 19px; }
.row .fw { font-size: 12.5px; color: #64748b; text-align: right; }
.row.win .fw, .row.win .val { font-weight: 700; color: #0f172a; }
.row:not(.win) .fill { opacity: 0.55; }
.trk { height: 11px; background: #f1f5f9; border-radius: 4px; overflow: hidden; }
.fill { height: 100%; border-radius: 4px; }
.val { font-size: 12.5px; color: #64748b; text-align: right; white-space: nowrap; }
.val small { font-size: 11px; color: #94a3b8; font-weight: 400; }
.row.win .val small { color: #475569; }
</style></head><body><main>
<div class=hdr>
  <div>
    <h1>Dense UI Interactions @ 3,000 Rows (33,228 Live Elements)</h1>
    <p class=sub>End-to-end WGC p50 latency &amp; process CPU (lower is better) · Bars sorted fastest to slowest · LoopUI in bold</p>
  </div>
  <div class=legend>$legendHtml</div>
</div>
<div class=divider></div>
<div class=cards>$cards2</div>
<footer><span>$footerLeft</span><span>$footerRight</span></footer>
</main></body></html>
"@
Render-HtmlToPng $html2 (Join-Path $OutDir 'chart-interactions.png')

# ==============================================================================================
# CHART 3: Footprint, Startup & 1M-Row Virtual List
# ==============================================================================================
function Make-BarCard([string]$title, [string]$subtitle, [hashtable[]]$items, [int]$digits) {
    # Rank on the value as displayed, and put LoopUI first among equal values.
    foreach ($it in $items) { $it.Key = [math]::Round([double]$it.Val, $digits) }
    $sorted = $items | Sort-Object -Property @{ Expression = { $_.Key } }, @{ Expression = { $_.Fw -ne 'loopui' } }
    $maxV = ($items | ForEach-Object { $_.Val } | Measure-Object -Maximum).Maximum
    if ($maxV -le 0) { $maxV = 1.0 }
    $bars = ''
    foreach ($it in $sorted) {
        $m = $meta[$it.Fw]
        $isWin = ($it.Fw -eq 'loopui')
        $pct = [math]::Max(1.8, 100.0 * $it.Val / $maxV)
        $cls = if ($isWin) { 'row win' } else { 'row' }
        $bars += "<div class='$cls'><span class='fw'>$($m.Name)</span><div class='trk'><div class='fill' style='width:$($pct.ToString('F1'))%;background:$($m.Color)'></div></div><span class='val num'>$($it.Label)</span></div>"
    }
    return "<div class='card'><h3>$title <span class='subt'>$subtitle</span></h3>$bars</div>"
}

$binItems = $order | ForEach-Object { $c = Cell $_ 'app' 30; $mb = $c.exe_kb / 1024.0; @{ Fw = $_; Val = $mb; Label = ('{0:F2} MB' -f $mb) } }
$startItems = $order | ForEach-Object { $c = Cell $_ 'app' 30; @{ Fw = $_; Val = [double]$c.startup_ms; Label = ('{0:N0} ms' -f $c.startup_ms) } }
$ram3kItems = $order | ForEach-Object { $c = Cell $_ 'app' 3000; $c30 = Cell $_ 'app' 30; @{ Fw = $_; Val = [double]$c.working_set_mb; Label = ('{0:F1} MB <small>({1:F1} @ 30r)</small>' -f $c.working_set_mb, $c30.working_set_mb) } }
$vlistItems = $order | ForEach-Object { $c = Cell $_ 'list' 1000000; $cpu = [double]$c.pacing.scroll.cpu_ms_per_frame; $fps = [double]$c.pacing.scroll.fps; @{ Fw = $_; Val = $cpu; Label = ('{0:F2} ms/f <small>({1:F0} fps)</small>' -f $cpu, $fps) } }

$cards3 = (Make-BarCard 'Release Binary Size' '(lower is better)' $binItems 2) +
          (Make-BarCard 'Startup to First Spec Frame' '(30 rows, lower is better)' $startItems 0) +
          (Make-BarCard 'Memory — Working Set @ 3,000 Rows' '(lower is better)' $ram3kItems 1) +
          (Make-BarCard '1,000,000-Row Virtual List Scroll CPU' '(120 Hz glide, lower is better)' $vlistItems 2)

$html3 = @"
<!doctype html><html><head><meta charset=utf-8><style>
$baseCss
.cards { flex: 1; display: grid; grid-template-columns: repeat(2, 1fr); grid-template-rows: repeat(2, 1fr); gap: 20px 52px; min-height: 0; }
.card { display: flex; flex-direction: column; justify-content: center; background: #f8fafc; border: 1px solid #e2e8f0; border-radius: 12px; padding: 14px 28px; }
.card h3 { margin: 0 0 8px; font-size: 17px; font-weight: 700; color: #0f172a; }
.card h3 .subt { font-size: 13px; font-weight: 400; color: #64748b; margin-left: 6px; }
.row { display: grid; grid-template-columns: 116px 1fr 175px; align-items: center; gap: 12px; height: 24px; }
.row .fw { font-size: 13.5px; color: #64748b; text-align: right; }
.row.win .fw, .row.win .val { font-weight: 700; color: #0f172a; }
.row:not(.win) .fill { opacity: 0.55; }
.trk { height: 14px; background: #e2e8f0; border-radius: 5px; overflow: hidden; }
.fill { height: 100%; border-radius: 5px; }
.val { font-size: 13.5px; color: #64748b; text-align: right; white-space: nowrap; }
.val small { font-size: 12px; color: #94a3b8; font-weight: 400; }
.row.win .val small { color: #475569; }
</style></head><body><main>
<div class=hdr>
  <div>
    <h1>Footprint, Startup &amp; 1M-Row Virtual List</h1>
    <p class=sub>Binary size, cold startup, memory usage, and 1,000,000-row virtual list scroll · Bars sorted best to worst · LoopUI in bold</p>
  </div>
  <div class=legend>$legendHtml</div>
</div>
<div class=divider></div>
<div class=cards>$cards3</div>
<footer><span>$footerLeft</span><span>$footerRight</span></footer>
</main></body></html>
"@
Render-HtmlToPng $html3 (Join-Path $OutDir 'chart-footprint.png')

Write-Host "Generated:"
Get-Item (Join-Path $OutDir 'chart-*.png') | Select-Object FullName, Length | Format-Table -AutoSize
