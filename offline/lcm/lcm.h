#pragma once
// The Legacy Classic Mod's features, for any mod whose leagues are decades (documentation/game/legacy-classic.md).
//
// A mod ships small text files that map the home team's league (and, over that, the home team) to what a match
// gets: rules, scorebug, intro, anthem, broadcast look, announcers. They are the PS3 port's files (PS3 NHL Legacy
// Recomp, sean6on5), at the same paths, so one mod serves both games. Nothing here does anything without a mod on
// (nhl::mods::Active()), and online play is off then, so lockstep never sees it.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>


#include "offline/mods/mods.h"

struct PPCContext;

namespace nhl::lcm {

// Where the choices made in the game's menus are kept (the user folder). At startup.
void Initialize(const std::filesystem::path& user_root);

// The game's text lookup (sub_8296B2A8) asks here first: our menu rows' texts. nullptr: not ours.
const char* Text(const char* key);

// The file served for `path` (a _compiled-relative path): a broadcast theme's overlay for the home team's league.
// nullptr: the game's own.
std::shared_ptr<const std::vector<uint8_t>> ThemeOverlay(std::string_view path);

// The TV picture the frame gets now: 0 plain, 1 the 70s', 2 the 80s' and 90s', 3 the 00s'. Asked once per frame.
int Look();

// --- shared by the features -----------------------------------------------------------------------

struct Team {
  uint32_t id, league;
};
// The match's home team, from the time its teams are set up. nullopt: no match.
std::optional<Team> HomeTeam(uint8_t* base);
// A match's play-by-play is loaded (its pause menu too).
bool InMatch(uint8_t* base);
uint8_t* GuestBase();

// A mod's `[leagues]` / `[teams]` file: id -> value, a team's own line over its league's.
template <typename T>
struct ByDecade {
  std::map<uint32_t, T> leagues, teams;
  bool empty() const { return leagues.empty() && teams.empty(); }
  const T* For(const Team& t) const {
    if (const auto i = teams.find(t.id); i != teams.end()) return &i->second;
    if (const auto i = leagues.find(t.league); i != leagues.end()) return &i->second;
    return nullptr;
  }
};
// Every "key = value" line of a mod's file, lower case, comments (; #) off, with its [section]. False from `line`
// (or a file that has text outside a section): the line is logged as skipped.
using Line = std::function<bool(const std::string& section, const std::string& key, const std::string& value)>;
bool ReadIni(std::string_view rel, const Line& line);
template <typename T>
ByDecade<T> ReadByDecade(std::string_view rel, const std::function<std::optional<T>(const std::string&)>& parse) {
  ByDecade<T> out;
  ReadIni(rel, [&](const std::string& section, const std::string& key, const std::string& value) {
    if (section != "leagues" && section != "teams") return false;
    if (key.empty() || key.size() > 5 || key.find_first_not_of("0123456789") != std::string::npos) return false;
    const auto v = parse(value);
    if (v) (section == "leagues" ? out.leagues : out.teams)[uint32_t(std::stoul(key))] = *v;
    return v.has_value();
  });
  return out;
}

// --- the game's settings pages --------------------------------------------------------------------
// A setting is a 0x20-byte descriptor in the table at 0x82050FB0: +0 id, +4 name's text key (help text: key +
// "_Desc"), +8 type (3 = a list of options), +0xC min, +0x10 max, +0x14 default, +0x18 option count, +0x1C option
// text keys. A page's rows come from the table at 0x83BD3E50: per page 47 game modes x {list, count}, lists of
// descriptor indices.
namespace settings {
enum Page : uint32_t { kRules = 2, kVisual = 4, kAudio = 5 };
constexpr uint32_t kTable = 0x82050FB0;
uint32_t Field(uint8_t* base, uint32_t row, uint32_t offset);
// A guest copy of a text key.
uint32_t Key(uint8_t* base, const std::string& key);
// Makes a descriptor a list of options. False: the table could not be written.
bool Describe(uint8_t* base, uint32_t row, uint32_t id, uint32_t name, const std::vector<uint32_t>& options,
              uint32_t initial);
// Puts `rows` under `after` in every list of the page that has it and none of `unless`. The game fills the table
// whenever its settings screen is made, so this runs before each read of a page.
void Insert(uint8_t* base, Page page, uint32_t after, const std::vector<uint32_t>& rows,
            const std::vector<uint32_t>& unless);
}  // namespace settings

// Broadcast Look (look.cpp) and Commentary Team (commentary.cpp): the row on its page, and the get / set of its id.
struct Setting {
  uint32_t id;
  void (*rows)(uint8_t* base, uint32_t page);
  uint32_t (*get)();
  void (*set)(uint32_t value);
  const char* (*text)(const char* key);
};
extern const Setting kLook, kCommentary;

// The choice of a menu row, kept as a word in <user folder>/<name>.txt.
std::string LoadChoice(const char* name);
void SaveChoice(const char* name, const std::string& value);

}  // namespace nhl::lcm

// Called from the changed copies of the game's functions (tools/codegen/lcm_sites.py, pwhl_sites.py).
extern "C" {
// The game forces gear by league (NHL visors; AHL, CHL and Norway gear; the CHL goalie mask).
bool nhl_lcm_equipment_rules();
// The league whose ice ads and centre logo a match gets: 0 (NHL: the home team's own logo) for all of the game's.
uint32_t nhl_lcm_ice_league(uint32_t league);
// The match's rules 5, 3 and 4 as the game knows them (two-line pass 0/1; offside 0 off, 1 on, 2 delayed; icing
// 0 off, 1 on, 2 no-touch, 3 hybrid) from the Rules page's choice.
uint32_t nhl_lcm_two_line(uint8_t* base, uint32_t choice);
uint32_t nhl_lcm_offside(uint8_t* base, uint32_t choice);
uint32_t nhl_lcm_icing(uint8_t* base, uint32_t choice);
// The league the "anthem or run out" lists look at.
uint32_t nhl_lcm_intro_league(uint8_t* base, uint32_t league);
// A match loads its play-by-play (speech): the announcers the menu row asks for.
void nhl_lcm_commentary_match(PPCContext& ctx, uint8_t* base, uint32_t speech);
// After the scorebug's score texts are written: shots on goal added for a theme that shows them.
void nhl_lcm_scores(uint8_t* base, uint32_t scorebug);
}
