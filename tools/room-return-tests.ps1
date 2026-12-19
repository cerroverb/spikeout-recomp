# A player who loses every other player at once, with no goodbye (issue 52; docs/netplay.md, "Losing everyone at once"):
# the game held, the room looked for on the lobby, back into it or on here. A private room on the real lobby, every
# machine on this PC (a bot each); the way between them and to the lobby cut by the tests' switches
# (SPIKEOUT_TEST_LINE cut=, SPIKEOUT_TEST_LOBBY_DOWN), nothing done to this PC's own network. One case at a time, and
# never beside another network test.
#
#   tools/room-return-tests.ps1 [-Only r1,w2,...] [-Modes e,o]
#
#   r1/w1   our own internet gone 12 s (the way to everyone and to the lobby): held, "no internet", back in the room
#   r2/w2   only the way between the two dead, 8 s: the lobby answers at once, back in as soon as the host does
#   r3/w3   the host really gone (killed): the room gone from the lobby, the game goes on here, hosted under its code
#   w4      the host listed but silent for good: given up after ~10 s, the game goes on here (gamerun only looks whether
#           the room is there)
#   r5/w5   our internet gone for good, the player goes on alone (gamerun --net-go-on; the window's button held 2 s)
#   r6      three players, one cut off 12 s: the other two play on, never held; the third comes back
#   w7      the room full meanwhile (another player in our seat): ours goes on here (a gamerun host tells the lobby of no
#           seat taken, so its own refusal says it)
#   r8      the host leaves with a goodbye: never held, hosted here at once
# r: gamerun; w: the window (opens on the screen: leave it alone). Outputs in build/room-return.
param([string[]]$Only, [string[]]$Modes = @('e'), [int]$Frames = 5400)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
Set-Location $root
$out = (New-Item -ItemType Directory -Force 'build/room-return').FullName
$roms = if (Test-Path 'build/roms/spikeofe') { (Resolve-Path 'build/roms/spikeofe').Path } else { 'Z:\Emu\spikeout-recomp\build\roms\spikeofe' }
$gamerun = (Resolve-Path 'build/gamerun.exe').Path
$window = (Resolve-Path 'build/spikeout.exe').Path
$lobby = 'wss://spikeout-lobby.spikeout-lobby.workers.dev/v1/lobby'
# (times in seconds from the player's own start; hostcut: from the host's, 8 s before)
$cases = [ordered]@{
    'r1' = @{ cut = @(30, 42); lobbydown = @(30, 42); want = @('every other player lost', 'the room is still there', 'joined in progress|in progress'); back = $true }
    'r2' = @{ cut = @(30, 38); want = @('every other player lost', 'the room is still there'); back = $true }
    'r3' = @{ killhost = 30; want = @('every other player lost', 'the room is gone', 'the game goes on from frame', 'taken over') }
    'r5' = @{ cut = @(30, 9999); lobbydown = @(30, 9999); opts = @('--net-go-on', '6'); want = @('every other player lost', 'going on without them', 'the game goes on from frame') }
    'r6' = @{ cut = @(30, 42); lobbydown = @(30, 42); third = 12; want = @('every other player lost', 'the room is still there'); back = $true }
    'r8' = @{ hostopts = @('--net-leave-at', '2400'); want = @('this machine hosts the room now'); never = @('every other player lost') }
    'w1' = @{ w = $true; cut = @(40, 52); lobbydown = @(40, 52); want = @('every other player lost', 'lost screen: .*internet connection seems to be down', 'net: back in the room', 'notice: BACK IN THE ROOM'); back = $true }
    'w2' = @{ w = $true; cut = @(40, 48); want = @('every other player lost', 'lost screen: .*The room is still there', 'net: back in the room', 'notice: BACK IN THE ROOM'); back = $true }
    'w3' = @{ w = $true; killhost = 40; want = @('every other player lost', 'the room is gone', 'the game goes on from frame', 'notice: THE ROOM IS GONE: YOU HOST IT NOW, CODE') }
    'w4' = @{ w = $true; hostcut = @(48, 9999); want = @('every other player lost', "the room's host doesn't answer", 'the game goes on from frame') }
    'w5' = @{ w = $true; cut = @(40, 9999); lobbydown = @(40, 9999); env = @{ SPIKEOUT_TEST_LOST_HOLD = '4' }; want = @('every other player lost', "the player's choice", 'the game goes on from frame', 'notice: PLAYING WITHOUT') }
    'w7' = @{ w = $true; cut = @(40, 64); lobbydown = @(40, 64); seats = 2; late = 56; want = @('every other player lost', 'lost screen: .*The room is full', 'the room is full after', 'the game goes on from frame', 'notice: PLAYING WITHOUT') }
}
$failed = @()
foreach ($case in $cases.Keys) {
    $c = $cases[$case]
    foreach ($mode in $Modes) {
        $tag = "$case$mode"
        if ($Only -and $Only -notcontains $case -and $Only -notcontains $tag) { continue }
        if ($c.w -and $mode -eq 'o' -and $Modes -contains 'e') { continue } # (the window's board mode is its own, Auto)
        Remove-Item "$out\$tag-*" -Recurse -Force -ErrorAction SilentlyContinue
        $env:GAMERUN_FLUSH = '1'
        $seats = if ($c.seats) { $c.seats } else { 3 }
        $common = @($roms, '--no-sound', '--no-2d', '--pace', '--net-rollback', '12', '--input-delay', 'auto', '--blocks', '999999999999', '--lobby', $lobby)
        if ($mode -eq 'o') { $common += @('--net-one-board', '1', '--one-board-auto', '--one-board-held') }
        function Run($who, $opts, [hashtable]$e = @{}) {
            $saved = @{}
            foreach ($k in $e.Keys) { $saved[$k] = [Environment]::GetEnvironmentVariable($k); Set-Item "Env:$k" $e[$k] }
            $p = Start-Process $gamerun -ArgumentList ($common + $opts) -RedirectStandardOutput "$out\$tag-$who.txt" -RedirectStandardError "$out\$tag-$who.err" -NoNewWindow -PassThru
            foreach ($k in $e.Keys) { if ($null -eq $saved[$k]) { Remove-Item "Env:$k" -ErrorAction SilentlyContinue } else { Set-Item "Env:$k" $saved[$k] } }
            $p
        }
        # (one machine's line cut, never both: their clocks start at different moments, so two cuts came one after the
        # other, and the player was lost twice)
        $gap = 8
        $hostenv = @{}
        if ($c.hostcut) { $hostenv.SPIKEOUT_TEST_LINE = "cut=0@$($c.hostcut[0])-$($c.hostcut[1])" }
        $t0 = Get-Date
        $hostp = Run 'host' (@('--net-host', "rr-$tag", '--private', '--seats', "$seats", '--net-start-alone', '--bot', '501', '--frames', "$($Frames + 900)") + $(if ($c.hostopts) { $c.hostopts } else { @() })) $hostenv
        $code = $null
        for ($i = 0; $i -lt 150 -and -not $code -and -not $hostp.HasExited; $i++) {
            Start-Sleep -Milliseconds 100
            $m = Select-String -Path "$out\$tag-host.txt" -Pattern 'on the lobby as (\w+)' -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($m) { $code = $m.Matches[0].Groups[1].Value }
        }
        if (-not $code) { "$tag : FAILED"; '    the host got no room code'; $failed += $tag; Stop-Process -Id $hostp.Id -Force -ErrorAction SilentlyContinue; continue }
        $rest = $gap - ((Get-Date) - $t0).TotalSeconds
        if ($rest -gt 0) { Start-Sleep -Milliseconds ([int]($rest * 1000)) }
        $env1 = @{}
        if ($c.cut) { $env1.SPIKEOUT_TEST_LINE = "cut=0@$($c.cut[0])-$($c.cut[1])" }
        if ($c.lobbydown) { $env1.SPIKEOUT_TEST_LOBBY_DOWN = "$($c.lobbydown[0])-$($c.lobbydown[1])" }
        if ($c.env) { foreach ($k in $c.env.Keys) { $env1[$k] = $c.env[$k] } }
        $t1 = Get-Date
        if ($c.w) {
            $d = "$out\$tag-window"
            New-Item -ItemType Directory -Force $d | Out-Null
            Copy-Item $window "$d\spikeout.exe" -Force
            Set-Content "$d\portable.txt" ''
            "player_name = WINDOW
show_fps = 1
show_net = 1
check_updates = 0" | Set-Content "$d\settings.ini"
            $env1.SPIKEOUT_TEST_JOIN = $code
            $env1.SPIKEOUT_TEST_BOT = '502'
            foreach ($k in $env1.Keys) { Set-Item "Env:$k" $env1[$k] }
            $player = Start-Process "$d\spikeout.exe" -ArgumentList @($roms, '--frames', "$Frames") -WorkingDirectory $d `
                -RedirectStandardOutput "$out\$tag-player.txt" -RedirectStandardError "$out\$tag-player.err" -PassThru
            foreach ($k in $env1.Keys) { Remove-Item "Env:$k" -ErrorAction SilentlyContinue }
        } else {
            $player = Run 'player' (@('--net-join', $code, '--net-catch-up', '--bot', '502', '--frames', "$Frames") + $(if ($c.opts) { $c.opts } else { @() })) $env1
        }
        $others = @()
        foreach ($k in 'third', 'late') {
            if (-not $c[$k]) { continue }
            $rest = $c[$k] - ((Get-Date) - $t1).TotalSeconds
            if ($rest -gt 0) { Start-Sleep -Milliseconds ([int]($rest * 1000)) }
            $others += @{ name = $k; p = (Run $k @('--net-join', $code, '--net-catch-up', '--bot', '503', '--frames', "$($Frames + 300)")) }
        }
        if ($c.killhost) {
            $rest = $c.killhost - ((Get-Date) - $t1).TotalSeconds
            if ($rest -gt 0) { Start-Sleep -Milliseconds ([int]($rest * 1000)) }
            Stop-Process -Id $hostp.Id -Force
        }
        $limit = $t0.AddSeconds(($Frames + 900) / 57.52 + 100)
        $why = @()
        foreach ($p in @(@{ name = 'player'; p = $player }) + $others + @(@{ name = 'host'; p = $hostp })) {
            $left = [Math]::Max(1, ($limit - (Get-Date)).TotalMilliseconds)
            if (-not $p.p.WaitForExit([int]$left)) { Stop-Process -Id $p.p.Id -Force -ErrorAction SilentlyContinue; $why += "$($p.name): still running at the end: stood still" }
        }
        # The checks
        $text = Get-Content "$out\$tag-player.txt" -ErrorAction SilentlyContinue
        foreach ($w in $c.want) { if (-not ($text | Select-String $w -Quiet)) { $why += "player: no '$w'" } }
        foreach ($w in $c.never) { if ($text | Select-String $w -Quiet) { $why += "player: '$w' (not wanted here)" } }
        if ($text | Select-String 'differs from seat' -Quiet) { $why += 'player: out of step' }
        # (hostcut: only what the host sends is lost; it hears the player still, whose sending is held to a trickle: up to
        # ~2 s for its inputs, until it goes silent)
        $most = if ($c.hostcut) { 2500 } else { 1000 }
        $names = @($others | ForEach-Object { $_.name })
        if (-not $c.killhost -and -not $c.hostopts) { $names += 'host' }
        if (-not $c.w) { $names += 'player' }
        foreach ($n in $names) {
            $lines = Get-Content "$out\$tag-$n.txt" -ErrorAction SilentlyContinue
            $h = $lines | Select-String 'Network: (\d+) hash checks differed' | Select-Object -Last 1
            if (-not $h) { $why += "${n}: never finished" } elseif ([int]$h.Matches[0].Groups[1].Value -ne 0) { $why += "${n}: $($h.Line.Trim())" }
            if ($n -ne 'player' -and ($lines | Select-String 'every other player lost' -Quiet)) { $why += "${n}: held (only the player cut off is)" }
            $wait = $lines | Select-String 'the longest a frame waited for inputs: (\d+) ms' | Select-Object -Last 1
            if ($wait -and $n -ne 'player' -and [int]$wait.Matches[0].Groups[1].Value -gt $most) { $why += "${n}: waited $($wait.Matches[0].Groups[1].Value) ms for inputs" }
        }
        # (gone on alone: never back at the old host's door; the tries of its 10 s of looking are a few joins)
        if (-not $c.back -and $c.w -and @(Get-Content "$out\$tag-host.txt" | Select-String 'WINDOW joined').Count -gt 4) { $why += 'host: the player gone on alone kept coming back' }
        # (back: the host let the player in a second time)
        if ($c.back -and @(Get-Content "$out\$tag-host.txt" | Select-String 'joined, seat 2').Count -lt 2) { $why += 'host: the player never came back to its seat' }
        $why += @(& "$PSScriptRoot/faults-check.ps1" -Files (Get-ChildItem "$out\$tag-*.txt" | ForEach-Object FullName))
        $why = @($why | Where-Object { $_ })
        if ($why) { "$tag : FAILED"; $why | ForEach-Object { "    $_" }; $failed += $tag } else { "$tag : passed" }
    }
}
Remove-Item Env:GAMERUN_FLUSH -ErrorAction SilentlyContinue
if ($failed) { "FAILED: $($failed -join ', ')"; exit 1 }
'all passed'
exit 0
