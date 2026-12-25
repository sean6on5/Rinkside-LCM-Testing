# Legacy Classic Mod features E2E (documentation/game/legacy-classic.md): a CPU-vs-CPU match on a light copy of a game
# root with a mod that ships every by-decade file, and checks from the game log that each one reached the match.
#
#   powershell -ExecutionPolicy Bypass -File tools\e2e\lcm_check.ps1 -Exe <nhllegacy.exe> -GameRoot <game>
#
#   -Commentary <dir>  a folder with thorne\ and / or cole\ in it (Xbox 360 speech files): the announcers are tested too
#   -Mod <dir>         a mod folder to test in place of the rig's own; its own files decide what is checked
#   -Look <name>       the rig mod's TV picture: 70s (default), 80s, 00s
#
# The ways this can go wrong, and what catches each:
#   - a file is not found or has a line the game does not read      -> "line(s)" / "line skipped" in the log
#   - the home team is not known yet when an overlay is opened       -> the overlay's line names a league and the theme
#   - a served overlay is cut or refused and the match never starts  -> live play reached
#   - the rules are asked before a match has teams, or crash a tick  -> live play reached, game still running at the end
#   - the TV shader does not compile on the player's driver          -> no "TV picture" warning; the shots show it
#   - the speech module does not come back after a swap              -> "module 00000000" or "a file failed"
#   - a changed instruction hangs or crashes the match               -> the run's end mark in the log, no crash dump
# Artifacts: out\lcm-check\<tag>\ (report.txt with PASS/FAIL per check, bench.log, the shots, the mod as tested).
param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [Parameter(Mandatory = $true)][string]$GameRoot,
    [string]$Commentary = "",
    [string]$Mod = "",
    [ValidateSet("70s", "80s", "00s")][string]$Look = "70s",
    [int]$Seconds = 30,
    [string]$Tag = ""
)
$ErrorActionPreference = "Stop"
$repo = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$Exe = (Resolve-Path $Exe).Path
$GameRoot = (Resolve-Path $GameRoot).Path
if (-not $Tag) { $Tag = "lcm-" + (Get-Date -Format "yyyyMMdd-HHmmss") }
$out = Join-Path $repo "out\lcm-check\$Tag"
if (Test-Path $out) { throw "$out exists: another -Tag" }
New-Item -ItemType Directory -Force $out | Out-Null
$report = Join-Path $out "report.txt"
function Say([string]$s) { Write-Host "[lcm] $s"; Add-Content -Path $report -Value $s }

# --- A light game root: the real one's folders as junctions, its files as hard links, and our own mods folder.
$game = Join-Path $out "game"
New-Item -ItemType Directory -Force $game | Out-Null
foreach ($e in Get-ChildItem -Force $GameRoot) {
    if ($e.Name -eq "mods") { continue }
    $to = Join-Path $game $e.Name
    if ($e.PSIsContainer) { New-Item -ItemType Junction -Path $to -Target $e.FullName | Out-Null }
    else { New-Item -ItemType HardLink -Path $to -Target $e.FullName | Out-Null }
}
$files = Join-Path $game "mods\rig-lcm\files"
function Ini([string]$rel, [string[]]$lines) {
    $to = Join-Path $files $rel
    New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null
    Set-Content -Path $to -Value $lines -Encoding ascii
}
if ($Mod) {
    Copy-Item -Recurse (Resolve-Path $Mod).Path (Join-Path $game "mods\rig-lcm")
} else {
    # Every league, so any home team of the profile's matchup has a line.
    function Leagues([string]$value) { @("[leagues]") + @(0..40 | ForEach-Object { "$_ = $value" }) }
    Ini "rules\rules.ini" (Leagues "two_line on, trapezoid off, offside on, icing on")
    Ini "intros\intros.ini" (Leagues "anthem")
    Ini "look\look.ini" (Leagues $Look)
    Ini "broadcast\broadcast.ini" ((Leagues "rig") + @("[scorebug]", "rig = off"))   # one bad line: must be skipped
    Ini "anthems\anthems.ini" @("[anthems]", "a = Canada", "e = Canada", "utah mammoth = Sweden")
    $overlay = Join-Path $files "broadcast\rig\fe\ion\game\overlays\overlay_0.big"
    New-Item -ItemType Directory -Force (Split-Path $overlay) | Out-Null
    Copy-Item (Join-Path $GameRoot "_compiled\fe\ion\game\overlays\overlay_0.big") $overlay
    if ($Commentary) {
        Copy-Item -Recurse (Resolve-Path $Commentary).Path (Join-Path $files "commentary")
        $team = @("thorne", "cole") | Where-Object { Test-Path (Join-Path $files "commentary\$_") } | Select-Object -First 1
        Ini "commentary\commentary.ini" (Leagues $team)
    }
}

# --- The match.
$bench = "lcm-check-$Tag"
$crashes = @(Get-ChildItem (Split-Path $Exe) -Filter "*.dmp" -ErrorAction SilentlyContinue).Count
& powershell -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "bench_playnow.ps1") -GameRoot $game -Exe $Exe `
    -Seconds $Seconds -Tag $bench -Shots 4 -PauseMenu -CpuVsCpu -FpsCap 60
$run = Join-Path $repo "out\bench\$bench"
$log = Join-Path $out "bench.log"
Copy-Item (Join-Path $run "bench.log") $log
Get-ChildItem $run -Filter "*.png" | Copy-Item -Destination $out

# --- Checks.
$fail = @()
function Check([bool]$ok, [string]$what) { Say ("{0}: {1}" -f $(if ($ok) { "PASS" } else { "FAIL" }), $what); if (-not $ok) { $script:fail += $what } }
function Has([string]$pattern) { [bool](Select-String -Path $log -Pattern $pattern -Quiet) }
Check ((Has "\[dev-pad\] mark ingame") -and (Has "\[dev-pad\] mark done")) "live play reached and played to the end of the run"
Check (@(Get-ChildItem (Split-Path $Exe) -Filter "*.dmp" -ErrorAction SilentlyContinue).Count -eq $crashes) "no crash dump"
Check (Has "\[mods\] mod 'rig-lcm' on") "the mod is on"
Check (-not (Has "TV picture")) "the TV shaders compiled"
foreach ($f in "rules/rules.ini", "intros/intros.ini", "look/look.ini", "broadcast/broadcast.ini", "anthems/anthems.ini") {
    if (Test-Path (Join-Path $files ($f -replace "/", "\"))) {
        Check (Has ("\[lcm\] " + [regex]::Escape($f) + ": [1-9]\d* line\(s\)")) "$f read"
    }
}
if ($Mod) {
    Check (-not (Has "\[lcm\] .*line skipped")) "every line of the mod's files read"
} else {
    Check (Has "broadcast/broadcast.ini: line skipped: rig = off") "a bad line is skipped and named"
    Check (Has "overlay_0\.big: home team \d+, league \d+ -> rig") "the theme's scorebug served for the home team's league"
    Check (Has "\[look\] $Look") "Broadcast Look $Look in the match (see play_*.png)"
}
if ($Commentary) {
    Check (Has "\[commentary\] .* installed") "announcers installed"
    Check (Has "\[commentary\] match: .* -> .*, module (?!00000000)") "announcers changed for the match"
    Check (-not (Has "\[commentary\].*(a file failed|cannot be read)")) "every speech file loaded"
}
Say "look at: play_*.png (scorebug, TV picture), 06_pause.png (the same picture under the pause menu)"
Say ("RESULT: {0}" -f $(if ($fail) { "FAIL (" + ($fail -join "; ") + ")" } else { "PASS" }))
if ($fail) { exit 1 }
