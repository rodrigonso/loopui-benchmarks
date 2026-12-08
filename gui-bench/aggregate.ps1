<#
.SYNOPSIS
Combines results/runN/raw.jsonl passes into results/raw.jsonl: the median of the passes for every
cell, probe and pacing result, with each probe's min/max across passes so close results can be
called ties.
#>
param(
    [string]$OutDir = (Join-Path $PSScriptRoot 'results'),
    [int]$Runs = 3
)

$ErrorActionPreference = 'Stop'

function Median([double[]]$values) {
    if (-not $values -or $values.Count -eq 0) { return 0.0 }
    $sorted = @($values | Sort-Object)
    $mid = [int][math]::Floor($sorted.Count / 2)
    if ($sorted.Count % 2) { return $sorted[$mid] }
    return ($sorted[$mid - 1] + $sorted[$mid]) / 2.0
}

function Round3([double]$v) { return [math]::Round($v, 3) }

$cells = [ordered]@{}
for ($run = 1; $run -le $Runs; $run++) {
    $path = Join-Path $OutDir "run$run\raw.jsonl"
    if (-not (Test-Path $path)) { Write-Warning "Missing $path"; continue }
    foreach ($line in Get-Content $path) {
        if (-not $line.Trim()) { continue }
        $c = $line | ConvertFrom-Json
        $key = "$($c.framework)|$($c.scenario)|$($c.rows)"
        if (-not $cells.Contains($key)) { $cells[$key] = [System.Collections.Generic.List[object]]::new() }
        $cells[$key].Add($c)
    }
}

$out = foreach ($key in $cells.Keys) {
    $passes = $cells[$key]
    $first = $passes[0]
    $cell = [ordered]@{
        framework = $first.framework; scenario = $first.scenario; rows = $first.rows
        runs = $passes.Count
        display_hz = $first.display_hz; client_w = $first.client_w; client_h = $first.client_h; scale = $first.scale
        exe_kb = $first.exe_kb
        layout_passed = ($passes | Measure-Object -Property layout_passed -Minimum).Minimum
        layout_total = $first.layout_total
    }
    foreach ($field in 'startup_ms', 'working_set_mb', 'private_mb', 'idle_cpu_ms_per_s', 'idle_fps') {
        $cell[$field] = Round3 (Median @($passes | ForEach-Object { [double]$_.$field }))
    }

    $probes = [ordered]@{}
    $names = $passes | ForEach-Object { $_.probes.PSObject.Properties.Name } | Select-Object -Unique
    foreach ($name in $names) {
        $all = @($passes | ForEach-Object { $_.probes.$name } | Where-Object { $_ })
        $ok = @($all | Where-Object { $_.ok })
        $p = [ordered]@{
            ok = $ok.Count -gt 0
            runs_ok = $ok.Count
            samples = [int](($all | Measure-Object -Property samples -Sum).Sum)
            timeouts = [int](($all | Measure-Object -Property timeouts -Sum).Sum)
        }
        foreach ($field in 'p50_ms', 'p95_ms', 'cpu_ms') {
            $vals = @($ok | ForEach-Object { [double]$_.$field })
            $p[$field] = Round3 (Median $vals)
            if ($field -ne 'p95_ms' -and $vals.Count) {
                $p["$($field)_min"] = Round3 (($vals | Measure-Object -Minimum).Minimum)
                $p["$($field)_max"] = Round3 (($vals | Measure-Object -Maximum).Maximum)
            }
        }
        $probes[$name] = $p
    }
    $cell['probes'] = $probes

    $pacing = [ordered]@{}
    $names = $passes | ForEach-Object { $_.pacing.PSObject.Properties.Name } | Select-Object -Unique
    foreach ($name in $names) {
        $ok = @($passes | ForEach-Object { $_.pacing.$name } | Where-Object { $_ -and $_.ok })
        $p = [ordered]@{ ok = $ok.Count -gt 0; runs_ok = $ok.Count }
        foreach ($field in 'fps', 'missed_pct', 'cpu_ms_per_frame') {
            $vals = @($ok | ForEach-Object { [double]$_.$field })
            $p[$field] = Round3 (Median $vals)
            if ($vals.Count) {
                $p["$($field)_min"] = Round3 (($vals | Measure-Object -Minimum).Minimum)
                $p["$($field)_max"] = Round3 (($vals | Measure-Object -Maximum).Maximum)
            }
        }
        $pacing[$name] = $p
    }
    $cell['pacing'] = $pacing
    [pscustomobject]$cell | ConvertTo-Json -Compress -Depth 6
}

$rawPath = Join-Path $OutDir 'raw.jsonl'
Set-Content $rawPath $out -Encoding UTF8
Write-Host "Wrote $rawPath ($(@($out).Count) cells, median of up to $Runs runs)"
