# Network play on the simulated network board (gamerun --netboard sim; docs/sim-board.md): separate gamerun processes
# on this machine joined over the network code, every board on each, every player a bot, at the arcade's speed. Each
# board's RAM is compared between all the machines, every frame. Exit code 1 if any differs or a run goes wrong.
#   tools/sim-net-tests.ps1 [-Only two,two-far,four-far,poweron] [-Netboard sim|real] [-Exe PATH]
# two: a LAN game, no rollback. two-far, four-far: rollback 12, each machine's datagrams held 40 ms (80 there and back).
# poweron: two cabinets from power-on with rollback. One case at a time: a game on the LAN is seen by every other.
param([string[]]$Only, [ValidateSet('sim', 'real')][string]$Netboard = 'sim', [string]$Exe = "$PSScriptRoot\..\build\gamerun.exe",
      [string]$Data = 'Z:\Emu\spikeout-recomp\build', [string]$Out = "$PSScriptRoot\..\build\simnet")
$env:Path = [Environment]::GetEnvironmentVariable('Path','Machine') + ';' + [Environment]::GetEnvironmentVariable('Path','User')
New-Item -ItemType Directory -Force $Out | Out-Null
$rb = @('--net-rollback', '12', '--input-delay', 'auto')
$two = @('--load-state', "$Data\onepc\mash-10890.state"); $four = @('--load-state', "$Data\onepc\four\four-8300.state")
$on = @('--poke', '0:10019E=1@0:5000', '--poke', '1:10019E=2@0:5000')
# Name, seats, frames (the run's end), latency ms, options
$cases = @(@('two', 2, 12400, 0, ($two + @('--input-delay', '2'))), @('two-far', 2, 12400, 40, ($two + $rb)),
           @('four-far', 4, 9600, 40, ($four + $rb)), @('poweron', 2, 1700, 40, ($on + $rb)))
$bad = 0
foreach ($c in $cases) {
    $name, $seats, $frames, $latency, $more = $c
    if ($Only -and $Only -notcontains $name) { continue }
    $game = "simnet-$name-$PID"; $t = [Diagnostics.Stopwatch]::StartNew(); $f = "$Out\$Netboard-$name"
    if ($latency) { $env:SPIKEOUT_TEST_LATENCY = "$latency" }
    $common = @("$Data\roms\spikeofe", '--no-sound', '--no-2d', '--pace', '--netboard', $Netboard, '--blocks', '900000000000', '--frame-hashes', '--frames', "$frames") + $more
    $procs = @()
    for ($k = 0; $k -lt $seats; ++$k) {
        $role = if ($k) { @('--net-join', $game) } else { @('--net-host', $game, '--seats', "$seats") }
        $procs += Start-Process $Exe -ArgumentList ($common + @('--bot', "$($k + 1)") + $role) -RedirectStandardOutput "$f-$k.txt" -RedirectStandardError "$f-$k.err" -NoNewWindow -PassThru
        Start-Sleep -Milliseconds 700
    }
    $env:SPIKEOUT_TEST_LATENCY = $null
    $late = $false; foreach ($p in $procs) { if (-not $p.WaitForExit([Math]::Max(1000, 150000 - $t.ElapsedMilliseconds))) { $late = $true; Stop-Process -Id $p.Id } }
    $seen = @{}; $compared = 0; $differ = 0; $first = $null; $rows = @()
    for ($k = 0; $k -lt $seats; ++$k) {
        $n = 0; $mine = @{} # (with rollback a frame run on a guess is printed, then again as it was: the last counts)
        foreach ($l in [IO.File]::ReadLines("$f-$k.txt")) {
            if ($l -match '^board (\d+) frame (\d+): RAM (\w+)') { ++$n; $mine[$Matches[1] + ":" + $Matches[2]] = $Matches[3] }
        }
        $settled = if ($more -contains "--net-rollback") { $frames - 20 } else { $frames } # (the last frames may still be guesses as the run ends)
        foreach ($key in $mine.Keys) {
            if ([int]($key -split ":")[1] -gt $settled) { continue }
            if (-not $seen.ContainsKey($key)) { $seen[$key] = $mine[$key]; continue }
            ++$compared
            if ($seen[$key] -ne $mine[$key]) { ++$differ; if (-not $first -or [int]($key -split ":")[1] -lt [int]($first -split ":")[1]) { $first = $key } }
        }
        $rows += $n
    }
    $wrong = @(Select-String -Path "$f-*.txt", "$f-*.err" -Pattern 'out of step|state error|^Faults: [1-9]|Communication error|differ from' | Select-Object -First 3 | ForEach-Object { $_.Line })
    $ok = -not $late -and $compared -gt 0 -and -not $differ -and -not $wrong
    if (-not $ok) { ++$bad }
    "{0} {1}: {2}; {3} hashes compared, {4} differ{5}; each machine's {6}; {7:N0} s{8}{9}" -f $Netboard, $name, $(if ($ok) { 'OK' } else { 'FAILED' }), $compared, $differ,
        $(if ($first) { " (first board:frame $first)" }), ($rows -join ' '), $t.Elapsed.TotalSeconds, $(if ($late) { '; STOPPED, too long' }), $(if ($wrong) { "; said: $($wrong -join ' | ')" })
}
exit [int]($bad -gt 0)
