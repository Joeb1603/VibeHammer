# Builds the client in Release and packs it into VibeHammer.zip (repo root, gitignored) for sending to
# someone to play. The zip holds the exe, the VC++ runtime DLLs, data/ and the example replays; the exe
# finds data/ next to itself (app.hpp find_data_root).
#
# Usage (from the repo root):  powershell -ExecutionPolicy Bypass -File tools\package.ps1
# M52 (D-063), for the release workflow only: -Generator "Visual Studio 17 2022" configures build/default with
# that generator instead of the preset (CI runners may not have VS 2026), and -SkipSmokeTests skips launching
# the exe (CI runners have no OpenGL 3.3; the workflow runs ctest instead).
param([string]$Generator, [switch]$SkipSmokeTests)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

if ($Generator) {
    cmake -S $root -B "$root\build\default" -G $Generator -A x64 | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "Configure failed" }
    cmake --build "$root\build\default" --config Release --target wh40k_client_2d
} else {
    cmake --preset default | Out-Null
    cmake --build --preset release --target wh40k_client_2d
}
if ($LASTEXITCODE -ne 0) { throw "Release build failed" }

# The VC++ runtime from the newest installed Visual Studio redist (app-local deployment).
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
$crt = Get-ChildItem "$vs\VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT" -Directory |
    Sort-Object FullName | Select-Object -Last 1
if (-not $crt) { throw "VC++ redist DLLs not found under $vs\VC\Redist\MSVC" }

$stage = Join-Path ([System.IO.Path]::GetTempPath()) "VibeHammer_package\VibeHammer"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage -Confirm:$false }
New-Item -ItemType Directory -Force "$stage\data", "$stage\data\scenarios", "$stage\data\armies", "$stage\data\deployments", "$stage\data\missions", "$stage\data\layouts", "$stage\tests\replays" | Out-Null

Copy-Item "$root\build\default\src\client_2d\Release\wh40k_client_2d.exe" "$stage\VibeHammer.exe"
Copy-Item -Recurse "$root\data\units" "$stage\data"            # M135: one folder per catalogue (D-137)
Copy-Item -Recurse "$root\data\catalogues" "$stage\data"       # M135: what each catalogue offers (D-137)
if (Test-Path "$root\data\frozen") { Copy-Item -Recurse "$root\data\frozen" "$stage\data" }  # M143: frozen copies (D-145)
Copy-Item "$root\data\scenarios\*.json" "$stage\data\scenarios"
Copy-Item "$root\data\armies\*.json" "$stage\data\armies"   # M72: the stock army lists (D-079)
Copy-Item "$root\data\deployments\*.json" "$stage\data\deployments"   # M118: the deployment maps (D-120)
Copy-Item "$root\data\missions\*.json" "$stage\data\missions"         # M118: the mission files (D-120)
Copy-Item -Recurse "$root\data\missions\primaries" "$stage\data\missions"  # M123: the primary cards (D-125)
Copy-Item -Recurse "$root\data\missions\secondaries" "$stage\data\missions"  # M128: the secondary cards (D-130)
Copy-Item "$root\data\layouts\*.json" "$stage\data\layouts"         # M130-M132: the 45 layouts (D-132)
Copy-Item "$root\data\factions.json" "$stage\data"
Copy-Item -Recurse "$root\data\rules" "$stage\data"       # D-183: the army rules' records (D-148)
Copy-Item -Recurse "$root\data\summaries" "$stage\data"   # D-181: the one-sentence summaries shown on hover
Copy-Item -Recurse "$root\data\fonts" "$stage\data"       # D-190: the client's fonts (SIL OFL 1.1, licences inside)
Copy-Item "$root\tests\replays\*.json" "$stage\tests\replays"
# The test-only scenarios, missions, layouts, lists and stand-in datasheets some replays start from (our own fixtures,
# no GW text), so every example replay loads in the replay viewer.
Copy-Item -Recurse "$root\tests\data" "$stage\tests"
# D-183: every file of every data folder must be in the package (data\bsdata is the fetch tool's alone, data\bot_scenarios
# the bot's test scenarios', which the game never reads, D-294): without
# data\rules a game starts but plays almost no army rules.
$missing = @(Get-ChildItem "$root\data" -Directory | Where-Object Name -notin 'bsdata', 'bot_scenarios' | ForEach-Object {
    Get-ChildItem $_.FullName -Recurse -File -Filter *.json } | ForEach-Object {
    $rel = $_.FullName.Substring($root.Length)
    if (-not (Test-Path -LiteralPath "$stage$rel")) { $rel } })
if ($missing.Count -gt 0) { throw "The package lacks $($missing.Count) data files, first: $($missing[0])" }
foreach ($dll in 'vcruntime140.dll', 'vcruntime140_1.dll', 'msvcp140.dll') {
    Copy-Item (Join-Path $crt.FullName $dll) $stage
}

@'
VibeHammer - Warhammer 40,000 (11th edition) skirmish, hotseat or against the bot
=================================================================================

How to play
  1. Unzip this whole folder somewhere (don't run the exe from inside the zip).
  2. Double-click VibeHammer.exe. It opens on the start screen:
     - New battle: two armies, a mission and the play options, then "Start battle". At the top,
       pick the battle size and who plays: "vs Bot" (the bot plays the other side), "Hotseat"
       (two players share the computer) or "Bot vs bot". "Change" on an army's card picks a list,
       a faction or the side you play. In any game with a bot, the sidebar has "Pause the bots"
       (key P); the bar above the board has Step (one action, or the bot's next dice roll) and
       the bot speed (keys N, + and -).
     - Army builder: build an army for each side (any faction, at Incursion (1000 points)
       or Strike Force (2000 points), with its detachments, Warlord, enhancements, the datasheets'
       points, unit sizes, wargear options and limits), or Import... a roster exported by New
       Recruit or BattleScribe (.rosz, .ros or New Recruit's JSON: put it in a "rosters" folder
       next to VibeHammer.exe to pick it from the list, or type its path). Save and Lists...
       keep your lists in an "armies" folder created next to the exe. "Use this list" goes back
       to the New battle page.
     - New battle's Mission card picks the objective mission, points destroyed, or the Mission
       pack (see below), and the set-up: "Placed for you", or "By hand", which
       has the sides set up one unit at a time (drag a unit, Shift-drag one model, Q / E
       turn an oval; the bot sets its own units up). With "Army rules" on, the armies' own rules
       are played (all of them for Chaos Space Marines, Tyranids, Space Marines with every
       chapter, and Astra Militarum, most of them for Necrons and the Knights, so far; the notice
       before a game lists any that aren't). The battlefield is 44" x 60" outside the pack.
     - Scenarios: ready-made battles (below), against the bot, hotseat or bot vs bot.
     - Continue (when there is a saved game), Watch a replay, Settings, Quit.
  3. Follow the decision panel at the top; click the board to pick units, targets and moves.
     The start screen's Scenarios page has two battles (hover one for its file):
     - incursion_terrain_44x60.json (the default): incursion_objectives_44x60.json (below)
       fought over terrain: a ruin of two 5" walls in the Centre, ruins, barricades and craters
       elsewhere. No model ends a move on a wall or barricade; only infantry moves through
       dense walls; areas with walls block sight through them; infantry in an area (or targets
       partly hidden by terrain) have cover, the shooter's BS worsened by 1; infantry in a ruin
       that didn't shoot this turn or last can only be seen from within 15". Hover an area on
       the board for its rules. A new battle uses the same terrain;
     - incursion_objectives_44x60.json: Chaos Space Marines (a Chaos Lord, two squads of
       Legionaries, Chaos Terminators, Havocs) against Tyranids (a Hive Tyrant, Termagants,
       Genestealers, Tyrant Guard, Screamer-killers, a Tyrannofex) on a 44" x 60" portrait
       battlefield with three objective areas, a 12" Centre and a 6" home per side. At the
       end of every phase and turn the side with more OC in an area controls it. From battle
       round 2, each side scores in its own Command phase: the Centre 1 VP, its own home 4 VP,
       the enemy's home 8 VP. After battle round 5, 1 VP per 25 points destroyed. A side that
       wipes the other out wins; otherwise the most VP wins (points destroyed settle a tie).
       A new battle plays the same mission unless you pick another.
     The older test scenarios stay in data\scenarios for the example replays that start from
     them, but are no longer on the list.
     While dragging a model on an oval base (the Tyrannofex), Q / E turn it 15 degrees and
     Shift+mouse wheel 5 degrees; let go without moving to turn it where it stands.

The mission pack
  On the New battle page, press "Change" on the Mission card and choose "Mission pack", a force
  disposition for each side (Take and Hold, Purge the Foe, Reconnaissance, Priority Assets,
  Disruption) and one of the matchup's three layouts. Each side gets its primary mission card
  from the matrix; the layout sets the battlefield, the deployment zones, the objectives and the terrain. The game
  starts with a roll-off for Attacker and Defender, each player chooses Tactical or two Fixed
  secondary missions (kept secret until both have chosen), the Defender sets up first, a
  roll-off decides the first turn, and all five battle rounds are played: most VP wins. The
  sidebar's Mission panel shows both primaries and the secondaries with their VP per battle
  round; operation markers and tags are drawn on the board.

The bot
  Speed: Slow, Normal, Fast or Instant; it can be changed during the game. The bot's dice
  pop-ups roll and continue by
  themselves, with no Roll button (pause the bots, key P, to roll them yourself). The log (Events tab) shows what the bot did
  and why; hover a bot line for its full reasoning.

Settings
  The options (the start screen's Settings page) are saved in vibehammer_settings.json next to VibeHammer.exe.
  Delete that file to go back to the defaults.

Keep the "data" folder next to VibeHammer.exe - the game loads its units, scenarios, factions,
stock army lists (data\armies), missions and layouts from it.
"tests/replays" holds example games you can load in the replay viewer.
Saved games go in a "saves" folder created next to the exe.

If Windows SmartScreen warns about an unknown app, click "More info" -> "Run anyway".
'@ | Out-File -Encoding utf8 "$stage\README.txt"

if ($SkipSmokeTests) {
    Write-Host "Smoke tests skipped (-SkipSmokeTests)"
} else {
    # Smoke test 1: run the staged exe from another folder and check it renders a game.
    $shot = Join-Path (Split-Path $stage) "smoke.png"
    if (Test-Path $shot) { Remove-Item -Force $shot -Confirm:$false }
    $p = Start-Process "$stage\VibeHammer.exe" -ArgumentList "--screenshot", $shot, "--steps", "3", "--seed", "1" `
        -WorkingDirectory $env:TEMP -PassThru -Wait
    if ($p.ExitCode -ne 0 -or -not (Test-Path $shot)) { throw "Smoke test failed (exit $($p.ExitCode))" }
    Write-Host "Smoke test 1 passed: $shot"

    # Smoke test 2 (M45): the bot plays side B. --steps passes side A's turn (it stops at the bot's first
    # decision), then --bot-steps makes 5 bot decisions; the exe prints how many it took, and all 5 must run.
    $botShot = Join-Path (Split-Path $stage) "smoke_bot.png"
    $botOut = Join-Path (Split-Path $stage) "smoke_bot.txt"
    foreach ($f in $botShot, $botOut) { if (Test-Path $f) { Remove-Item -Force $f -Confirm:$false } }
    $p = Start-Process "$stage\VibeHammer.exe" `
        -ArgumentList "--seed", "1", "--bot", "B", "--steps", "40", "--bot-steps", "5", "--screenshot", $botShot `
        -WorkingDirectory $env:TEMP -RedirectStandardOutput $botOut -PassThru -Wait
    if ($p.ExitCode -ne 0 -or -not (Test-Path $botShot)) { throw "Bot smoke test failed (exit $($p.ExitCode))" }
    $taken = Select-String -Path $botOut -Pattern "bot-steps: (\d+) of 5 bot actions taken"
    if (-not $taken -or $taken.Matches[0].Groups[1].Value -ne "5") {
        throw "Bot smoke test failed: the bot did not take 5 actions ($(if ($taken) { $taken.Line } else { 'no bot-steps line' }))"
    }
    Write-Host "Smoke test 2 passed: $($taken.Line) ($botShot)"
}

Compress-Archive -Path $stage -DestinationPath "$root\VibeHammer.zip" -Force
if ($SkipSmokeTests) { Write-Host "Wrote $root\VibeHammer.zip" } else { Write-Host "Wrote $root\VibeHammer.zip (smoke screenshots: $shot, $botShot)" }
