# The recorded games run on the real network board with the simulated one compared beside it (gamerun --netboard compare,
# tools/net_compare.hpp; docs/sim-board.md): one GAME.txt each in -Out, then a table. Games done already are skipped, so
# it can be stopped and run again. -Games: a folder of GAME\GAME.inputs and .state (net_record.hpp's).
param([string]$Games = 'Z:\Emu\spikeout-reports\replay', [string]$Out = 'Z:\Emu\tmp\simcmp\games', [string]$Exe = "$PSScriptRoot\..\build\gamerun.exe",
      [string]$Roms = 'Z:\Emu\spikeout-recomp\build\roms\spikeofe', [int]$Parallel = 4, [int]$First = 0, [int]$Skip = 0, [string[]]$Extra = @(), [switch]$TableOnly, [switch]$LongestFirst)
$env:Path = [Environment]::GetEnvironmentVariable('Path','Machine') + ';' + [Environment]::GetEnvironmentVariable('Path','User')
New-Item -ItemType Directory -Force $Out | Out-Null
$list = Get-ChildItem $Games -Directory | Where-Object { (Test-Path "$($_.FullName)\$($_.Name).inputs") -and (Test-Path "$($_.FullName)\$($_.Name).state") } |
    Sort-Object { (Get-Item "$($_.FullName)\$($_.Name).inputs").Length } | Select-Object -Skip $Skip
if ($LongestFirst) { $list = @($list); [array]::Reverse($list) }
if ($First) { $list = $list | Select-Object -First $First }
if (-not $TableOnly) {
    $copy = "$Out\gamerun-compare.exe"
    if (-not (Test-Path $copy)) { Copy-Item $Exe $copy }
    $running = @()
    foreach ($g in $list) {
        if ((Test-Path "$Out\$($g.Name).txt") -and (Select-String -CaseSensitive -Quiet -Path "$Out\$($g.Name).txt" -Pattern '^Net compare')) { continue }
        while (@($running | Where-Object { -not $_.HasExited }).Count -ge $Parallel) { Start-Sleep -Milliseconds 500 }
        $a = @($Roms, '--net-replay', "$($g.FullName)\$($g.Name).inputs", '--no-sound', '--no-2d', '--no-frame-hashes', '--netboard', 'compare') + $Extra
        $running += Start-Process $copy -ArgumentList $a -RedirectStandardOutput "$Out\$($g.Name).txt" -RedirectStandardError "$Out\$($g.Name).err" -NoNewWindow -PassThru
    }
    $running | ForEach-Object { $_.WaitForExit() }
}
# (the lines that say the game was shown something else)
$bad = 'DIFFERENT|PLAYER STATE|WAIT RULE|RECORD the game|header of another|header, same count|area state'
$rows = foreach ($g in $list) {
    $f = "$Out\$($g.Name).txt"
    if (-not (Test-Path $f)) { continue }
    $sum = Select-String -CaseSensitive -Path $f -Pattern '^Net compare: board \d+: (\d+)'
    $tally = Select-String -CaseSensitive -Path $f -Pattern '^  board (\d+)  (.+?)\s+(\d+)$'
    $count = { param($p) $n = 0; foreach ($t in $tally) { if ($t.Matches[0].Groups[2].Value -cmatch $p) { $n += [long]$t.Matches[0].Groups[3].Value } }; $n }
    [pscustomobject]@{ Game = $g.Name -replace '^net-game-', ''; Boards = @($sum).Count; Reads = ($sum | ForEach-Object { [long]$_.Matches[0].Groups[1].Value } | Measure-Object -Sum).Sum
        Parts = (& $count "a node's part read"); InGame = (& $count "^in one game: a node's part read"); BadInGame = (& $count "^in one game: .*($bad)"); BadApart = (& $count "^apart: .*($bad)")
        BadOther = (& $count "^(I/O|comm RAM|net RAM).*DIFFERENT"); Resets = @(Select-String -Path $f -Pattern 'run register written').Count
        Ended = @(Select-String -Path $f -Pattern 'simulated link ended').Count; Done = [bool](Select-String -CaseSensitive -Quiet -Path $f -Pattern '^Frames ') }
}
$rows | Format-Table -AutoSize | Out-String -Width 220
"{0} games: {1} parts compared, {2} in one game; games with a difference: {3}; not finished: {4}" -f @($rows).Count, ($rows | Measure-Object Parts -Sum).Sum,
    ($rows | Measure-Object InGame -Sum).Sum, @($rows | Where-Object { $_.BadInGame -or $_.BadApart -or $_.BadOther }).Count, @($rows | Where-Object { -not $_.Done -or -not $_.Reads }).Count
