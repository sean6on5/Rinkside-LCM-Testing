# Legacy Classic Mod features

Summary
- What: the features the Legacy Classic Mod needs from the engine, ported from the PS3 recompilation: gear and ice
  without league rules, rules, scorebug, intro, anthem, TV picture and announcers by the home team's decade, and their
  rows on the game's settings pages.
- Any mod can use them: a mod turns them on by shipping the small text files below. The files are the PS3 port's, at the
  same paths, so one mod serves both games (textures, overlays and sound must be each console's own).
- Off unless a mod is on (`nhl::mods::Active()`, [mods.md](mods.md)). Online play is off then, so lockstep never sees them.
- Code: `offline/lcm/lcm.h`, `lcm.cpp` (all but the next two), `look.cpp` (Broadcast Look), `commentary.cpp`
  (announcers). Changed instructions: `tools/codegen/lcm_sites.py` -> `lcm_gen.py` -> `offline/lcm/lcm_patched.gen.cpp`
  (committed, do not edit). The scorebug's change is in `tools/codegen/pwhl_sites.py`: PWHL already has that function.
- Test: `tools/e2e/lcm_check.ps1` (below).

## The files a mod ships

The home team decides, by its league id (`leagueteams` league) and, over that, its team id. Lines are
`id = value` under `[leagues]` and `[teams]`; `;` and `#` start a comment. A line that cannot be read is logged as
skipped (`[lcm] <file>: line skipped: ...`) and the rest counts.

| File (in the mod, like `fe\` or `db\`) | Values | Without it |
|---|---|---|
| `rules/rules.ini` | `two_line on, trapezoid off, offside on\|delayed\|off, icing on\|no_touch\|hybrid\|off`; a rule left out keeps the setting's stock meaning | the game's rules, plus the Two Line Pass and Trapezoid rows |
| `broadcast/broadcast.ini` | a theme's folder name; `[scorebug]` `<theme> = shots` for a scorebug that shows shots on goal | the game's overlays |
| `broadcast/<theme>/fe/ion/game/overlays/overlay_<n>.big` | that theme's overlays; one it does not have is the game's | |
| `intros/intros.ini` | `anthem` or `runout` | anthem for leagues 2-8, run out for the others |
| `anthems/anthems.ini` | `[anthems]` `<part of a team's name> = <country>`; the longest match wins | the game's choice, by art id |
| `look/look.ini` | `off`, `70s`, `80s`, `00s` | the row starts at Off and has no By Decade |
| `commentary/commentary.ini` | `emrick`, `thorne`, `cole`, or several (one is picked per match) | the row has no By Decade |
| `commentary/<thorne\|cole>/audio/{speech,context}/pbp_eng_*` | a team's 14 speech files and its `pbp_eng_samples.sbs`; the PS3 bank works, its index files need converting | no Commentary Team row |

## The rows

| Page | Row | Choices | Kept in |
|---|---|---|---|
| Rules | Two Line Pass | (By Decade,) On, Off | the profile and the Season, as rule 5 |
| Rules | Trapezoid | By Decade or By Rink, On, Off | the same, as rule 11 ("hero"), which nothing else reads |
| Rules | Offsides, Icing | one more choice, By Decade, in the default's place, when `rules.ini` gives the rule | the same |
| Visual | Broadcast Look | (By Decade,) Off, 70s and Earlier, 80s and 90s, 00s | `<user>\broadcast_look.txt`, counts at once |
| Audio | Commentary Team | (By Decade,) the installed teams, Random | `<user>\commentary_team.txt`, counts from the next match |

A setting is a 0x20-byte descriptor (table `0x82050FB0`) and a page is lists of descriptor indices (table `0x83BD3E50`,
filled each time the settings screen is made). `sub_82A05580` answers a page's rows: our hook first puts the rows in
(`settings::Insert`). The new rows reuse descriptors the game has on no page: 13 `TWOLINESOFFSIDE` (complete in the
game), 94 `BRIGHTNESS`, 97 `SHOOTING_CONTROL_TOGGLE`, 98 `SCREEN_ANGLE`. Their texts are ours: the text lookup
`sub_8296B2A8` (hooked in `gmc_period.cpp`) asks `nhl::lcm::Text` first.

By Decade sits at the value every profile already has by default (offside 2, icing 3), so nobody has to set it; the
fixed choice that had that value moved to a new last one (offside 3 = Delayed, icing 4 = Hybrid). The match's rules
hold the choice, and each place that reads a rule asks `nhl_lcm_offside` / `_icing` / `_two_line` what it means: 6 + 8
+ 3 reads, all of them (`lcm_sites.py`). The trapezoid has one reader, `sub_83476F30`.

## What is always on with a mod

- **Gear**: the game forces NHL visors, AHL, CHL and Norway gear and the CHL goalie mask by league id, which are decades
  in the mod. Skipped. `NHL_EQUIPMENT_RULES=1` brings it back.
- **Ice**: ads and centre logo by league (`sub_82A28338`) always take the NHL's case, the home team's own logo.
  `NHL_LEAGUE_ICE=1` brings the league's ice back.
- **Hats on the ice** follow the crowd: a team over 30 with its own crowd textures gets its own hats
  (`nhl_crowd_cap`, [mods.md](mods.md)). Crowds and the team lists' order for more than 30 teams were there already.

## Scorebugs

The game opens its overlays while a match loads, after the home team is known. `LooseTreeEntry::Open` asks
`nhl::lcm::ThemeOverlay` first, and an entry then has the served file's size. RinkSide's startup patches (PWHL and spectating
additions to the overlays) are not in a theme's files. `NHL_BROADCAST_THEME=<theme>` forces one, `off` turns themes off.

For a theme with `shots`, `nhl_lcm_scores` adds the shots on goal to the score texts the scorebug sends its overlay,
`2|14`; the live score (`live_score.cpp`) reads only the part before the bar.

A PS3 mod's overlays and menus are converted with `tools/content/ps3_big_to_x360.py <PS3 USRDIR> <new mod folder>` (needs numpy);
only their pictures differ.

## Broadcast Look

`nhl::lcm::Look()` says what the frame gets: only while a match is loaded (its pause menu too). `NhlVkCommandProcessor::IssueSwap`
sets it as the frame's swap effect, in FXAA's place, and puts the usual one back after. The picture is
a compute shader in the SDK, `tools/sdk/rexglue-vk-broadcast-look.patch` (`SwapPostEffect::kTv70s`, `kTv80s`,
`kTv00s`): the shader of the PS3 port. It works at the game's internal resolution, the scorebug included; the window's
scaling and RinkSide's own overlay come after it. Vulkan only: on macOS the row is there and the picture stays plain.

## Announcers

The game loads the play-by-play speech module once, at boot (`sub_82D8BB40`), and its context files at each match load
(`sub_82D8BCD0`, or a step at a time in `sub_82D8BED0`). At a match load the hook picks the team, and if it is another:
stops the stream (`sub_82D88FD8`), removes the module and its files (`sub_82D6ABE8`, `sub_824AFAA8`, `sub_82D6AAB0`), and runs
the boot's loaders again (`sub_82D6AA38`, `sub_82D6AB40`, `sub_82D6AC58`). The files come through one loader,
`sub_82D8D030`, whose hook hands out the team's bytes from memory of our own (the game's audio heap has no room for a
bigger team). The boot's own loads are left alone and only copied, for a swap back to the game's announcers; a version that freed
them and put copies in their place stuck the title screen after START. The module definition gets the team's own stream path, and the stream pools are made only once. The step-by-step load
asks for its files another way, so with another team they are loaded there at once.

The sound bank (`pbp_eng_samples.sbs`) is the same on both consoles, so a PS3 one is used as it is. The index files beside it
differ (a platform tag, and smaller blank space in the event records) and are converted with
`tools/content/commentary_ps3_to_x360.py`; on the stock PS3 set it gives the stock Xbox 360 files. Stream codecs: stock play-by-play 5,
Thorne 9 (the Xbox 360 arena announcer's too), Cole 4 (EA-XAS, in no Xbox 360 speech or music bank looked at).

## Logs

`[lcm]` files read, the overlay and anthem of each match; `[look]` the picture when it changes; `[commentary]` installed
teams and each match's.

## Test: `tools/e2e/lcm_check.ps1`

```powershell
powershell -ExecutionPolicy Bypass -File tools\e2e\lcm_check.ps1 -Exe <nhllegacy.exe> -GameRoot <game> [-Commentary <folder>] [-Mod <folder>]
```

A light copy of the game root gets a mod with every file above for every league, then `bench_playnow.ps1` plays a
CPU-vs-CPU match on it. PASS/FAIL per feature from the log, shots of the match and the pause menu in
`out\lcm-check\<tag>\`. `-Commentary` is a folder with `thorne\` or `cole\` in it, to test the announcers. `-Mod` tests a real mod
folder in place of the rig's.

Status (2026-12-24): `lcm_check.ps1` PASS on Windows (six ~30 s CPU-vs-CPU matches, PHI @ ANA, stock roster): the files read,
a theme's scorebug served by league, the 70s, 80s and 00s pictures on screen, a two-line pass called. Not looked at yet: a mod's own
scorebugs, the announcer swap, older decades with the mod's roster, the settings rows,
intros and anthems, gear and hats.
