// The Legacy Classic Mod's features: see offline/lcm/lcm.h and documentation/game/legacy-classic.md.
#include "offline/lcm/lcm.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <set>
#include <unordered_map>
#include <utility>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

#include "generated/default/nhllegacy_init.h"
#include "offline/mods/mods.h"
#include "shared/runtime/guest_memory.h"

namespace nhl::lcm {
namespace {

// The match object: +0x7C the home team's record, +0x80 the away team's, +0x90 / +0x94 their stats. A team record
// has its id (u16 +4) and its league (u16 +0x5A), filled by sub_82A2F470.
constexpr uint32_t kMatch = 0x83BFE99C;
constexpr uint32_t kRules = 0x83C1D218;  // -> the match's rules, one word each

constexpr uint32_t kSpeech = 0x83BE3AA8;  // -> the play-by-play: +0xC the match's context module

std::filesystem::path g_user;

std::string Trim(const std::string& s) {
  const auto a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
  return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
std::string Lower(std::string s) {
  for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
bool Env(const char* name) {
  const char* v = std::getenv(name);
  return v && std::strcmp(v, "1") == 0;
}
bool GuestPointer(uint32_t a) { return a >= 0x10000 && a < 0xF0000000; }

std::string GuestText(uint8_t* base, uint32_t address, size_t room) {
  const char* p = reinterpret_cast<const char*>(base + address);
  return std::string(p, strnlen(p, room));
}

}  // namespace

void Initialize(const std::filesystem::path& user_root) { g_user = user_root; }

uint8_t* GuestBase() {
  auto* state = REX_KERNEL_STATE();
  return state && state->memory() ? state->memory()->virtual_membase() : nullptr;
}

std::optional<Team> HomeTeam(uint8_t* base) {
  const uint32_t match = base ? REX_LOAD_U32(kMatch) : 0;
  const uint32_t home = GuestPointer(match) ? REX_LOAD_U32(match + 0x7C) : 0;
  if (!GuestPointer(home)) return std::nullopt;
  return Team{REX_LOAD_U16(home + 4), REX_LOAD_U16(home + 0x5A)};
}

bool InMatch(uint8_t* base) {
  const uint32_t speech = REX_LOAD_U32(kSpeech);
  return GuestPointer(speech) && REX_LOAD_U32(speech + 0xC) != 0;
}

bool ReadIni(std::string_view rel, const Line& line) {
  const auto file = mods::Active() ? mods::FindAny(rel) : std::nullopt;
  if (!file) return false;
  std::ifstream in(*file, std::ios::binary);
  std::string text, section;
  int taken = 0;
  for (bool first = true; std::getline(in, text); first = false) {
    if (first && text.rfind("\xEF\xBB\xBF", 0) == 0) text.erase(0, 3);
    text = Lower(Trim(text.substr(0, text.find_first_of(";#"))));
    if (text.empty()) continue;
    if (text[0] == '[') {
      section = Trim(text.substr(1, text.find(']') - 1));
      continue;
    }
    const size_t eq = text.find('=');
    if (eq != std::string::npos && line(section, Trim(text.substr(0, eq)), Trim(text.substr(eq + 1))))
      ++taken;
    else
      REXLOG_WARN("[lcm] {}: line skipped: {}", rel, text);
  }
  REXLOG_INFO("[lcm] {}: {} line(s)", rel, taken);
  return true;
}

std::string LoadChoice(const char* name) {
  std::string value;
  std::ifstream(g_user / (std::string(name) + ".txt")) >> value;
  return value;
}
void SaveChoice(const char* name, const std::string& value) {
  const auto file = g_user / (std::string(name) + ".txt");
  if (!(std::ofstream(file, std::ios::trunc) << value << "\n"))
    REXLOG_WARN("[lcm] {}.txt cannot be written: the choice lasts until the game closes", name);
}

// --- settings pages -------------------------------------------------------------------------------

namespace settings {
namespace {
constexpr uint32_t kPages = 0x83BD3E50, kModes = 47, kMaxRows = 64;
}

uint32_t Field(uint8_t* base, uint32_t row, uint32_t offset) { return REX_LOAD_U32(kTable + row * 0x20 + offset); }

uint32_t Key(uint8_t* base, const std::string& key) {
  static std::map<std::string, uint32_t> made;
  uint32_t& at = made[key];
  if (!at && (at = guest::GuestAlloc(uint32_t(key.size() + 1)))) std::memcpy(base + at, key.c_str(), key.size() + 1);
  return at;
}

bool Describe(uint8_t* base, uint32_t row, uint32_t id, uint32_t name, const std::vector<uint32_t>& options,
              uint32_t initial) {
  const auto count = uint32_t(options.size());
  const uint32_t list = guest::GuestAlloc(count * 4);
  if (!list || !name) return false;
  for (uint32_t i = 0; i < count; ++i) REX_STORE_U32(list + i * 4, options[i]);
  uint8_t bytes[0x20];
  const uint32_t words[8] = {id, name, 3, 0, count - 1, initial, count, list};
  for (int i = 0; i < 8; ++i) guest::StoreBE32(bytes + i * 4, words[i]);
  return mods::WriteData(base + kTable + row * 0x20, bytes, sizeof bytes);  // the table is in read-only data
}

void Insert(uint8_t* base, Page page, uint32_t after, const std::vector<uint32_t>& rows,
            const std::vector<uint32_t>& unless) {
  static std::map<std::pair<uint32_t, uint32_t>, uint32_t> made;  // (page, the game's list) -> ours
  for (uint32_t mode = 0; mode < kModes; ++mode) {
    const uint32_t slot = kPages + (page * kModes + mode) * 8;
    const uint32_t list = REX_LOAD_U32(slot), count = REX_LOAD_U32(slot + 4);
    if (!list || !count || count > kMaxRows) continue;
    std::vector<uint32_t> now;
    bool skip = false;
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t row = REX_LOAD_U32(list + i * 4);
      skip |= std::count(unless.begin(), unless.end(), row) || std::count(rows.begin(), rows.end(), row);
      now.push_back(row);
      if (row == after) now.insert(now.end(), rows.begin(), rows.end());
    }
    if (skip || now.size() == count) continue;
    uint32_t& ours = made[{page, list}];
    if (!ours && !(ours = guest::GuestAlloc(uint32_t(now.size() * 4)))) return;
    for (size_t i = 0; i < now.size(); ++i) REX_STORE_U32(ours + uint32_t(i) * 4, now[i]);
    REX_STORE_U32(slot, ours);
    REX_STORE_U32(slot + 4, uint32_t(now.size()));
  }
}
}  // namespace settings

namespace {

// --- rules by decade ------------------------------------------------------------------------------
// The match rules are 19 values: settings 9..27, bytes in the profile, words in a match and a Season. Rule 5 (the
// two-line pass) is complete in the game but on no page. Rule 11 ("hero") is kept with the others and nothing
// reads it: it holds the Trapezoid choice (0 = by decade, or the game's own check by rink; 1 on; 2 off).
// With a mod's rules/rules.ini both rows, and Offsides and Icing if it gives them, have a By Decade choice, at the
// value every profile and Season already holds by default (offside 2, icing 3); the fixed choice that had that
// value moves to a new one (offside 3 = delayed, icing 4 = hybrid).

constexpr uint32_t kOffsideRow = 11, kIcingRow = 12, kTwoLineRow = 13, kTrapezoidRow = 97, kOnlineOnlyRow = 206;
constexpr uint32_t kTrapezoidRule = 11, kFirstRuleId = 9;

struct Era {
  std::optional<uint32_t> two_line, trapezoid, offside, icing;
};
using Rule = std::optional<uint32_t> Era::*;

std::optional<Era> ParseEra(const std::string& value) {
  Era e;
  std::string list = value + ",";
  for (size_t at = 0, end; (end = list.find(',', at)) != std::string::npos; at = end + 1) {
    const std::string part = Trim(list.substr(at, end - at));
    if (part.empty()) continue;
    const size_t space = part.find_first_of(" \t");
    const std::string name = part.substr(0, space), v = space == std::string::npos ? "" : Trim(part.substr(space));
    std::optional<uint32_t> n = v == "off" ? std::optional(0u) : v == "on" ? std::optional(1u) : std::nullopt;
    if (name == "offside" && v == "delayed") n = 2;
    if (name == "icing" && v == "no_touch") n = 2;
    if (name == "icing" && v == "hybrid") n = 3;
    if (!n) return std::nullopt;
    if (name == "two_line") e.two_line = n;
    else if (name == "trapezoid") e.trapezoid = n;
    else if (name == "offside") e.offside = n;
    else if (name == "icing") e.icing = n;
    else return std::nullopt;
  }
  return e;
}

const ByDecade<Era>& Eras() {
  static const auto eras = ReadByDecade<Era>("rules/rules.ini", ParseEra);
  return eras;
}
bool Gives(Rule rule) {
  for (const auto* m : {&Eras().leagues, &Eras().teams})
    for (const auto& [id, era] : *m)
      if (era.*rule) return true;
  return false;
}
// The home team's own line first, rule by rule.
std::optional<uint32_t> HomeRule(uint8_t* base, Rule rule) {
  if (Eras().empty()) return std::nullopt;
  const auto home = HomeTeam(base);
  if (!home) return std::nullopt;
  const auto& eras = Eras();
  if (const auto t = eras.teams.find(home->id); t != eras.teams.end() && t->second.*rule) return t->second.*rule;
  if (const auto l = eras.leagues.find(home->league); l != eras.leagues.end()) return l->second.*rule;
  return std::nullopt;
}

// A row of the game's whose option `at` becomes By Decade; that option's own name moves to a new last value.
bool DecadeOption(uint8_t* base, uint32_t row, uint32_t at, uint32_t count) {
  using namespace settings;
  if (Field(base, row, 0x18) != count) return false;
  const uint32_t keys = Field(base, row, 0x1C);
  std::vector<uint32_t> options;
  for (uint32_t i = 0; i < count; ++i) options.push_back(REX_LOAD_U32(keys + i * 4));
  options.push_back(std::exchange(options[at], Key(base, "RSL_BY_DECADE")));
  return Describe(base, row, Field(base, row, 0), Field(base, row, 4), options, at);
}

bool RuleRows(uint8_t* base) {
  using namespace settings;
  const uint32_t on_off = Field(base, kTwoLineRow, 0x1C);
  if (GuestText(base, Field(base, kTwoLineRow, 4), 32) != "TWOLINESOFFSIDE" ||
      GuestText(base, Field(base, kTrapezoidRow, 4), 32) != "SHOOTING_CONTROL_TOGGLE" || !GuestPointer(on_off)) {
    REXLOG_WARN("[lcm] the settings table is not this build's: no Two Line Pass and Trapezoid rows");
    return false;
  }
  const uint32_t off = REX_LOAD_U32(on_off), on = REX_LOAD_U32(on_off + 4);
  const bool decade = !Eras().empty();
  const uint32_t first = Key(base, decade ? "RSL_BY_DECADE" : "RSL_BY_RINK");
  bool ok = Describe(base, kTrapezoidRow, kFirstRuleId + kTrapezoidRule, Key(base, "RSL_TRAPEZOID"), {first, on, off}, 0);
  if (decade) ok &= Describe(base, kTwoLineRow, Field(base, kTwoLineRow, 0), Field(base, kTwoLineRow, 4), {first, on, off}, 0);
  if (Gives(&Era::offside)) ok &= DecadeOption(base, kOffsideRow, 2, 3);
  if (Gives(&Era::icing)) ok &= DecadeOption(base, kIcingRow, 3, 4);
  REXLOG_INFO("[lcm] Two Line Pass and Trapezoid on the Rules page{}", decade ? ", by decade" : "");
  return ok;
}

struct TextOf {
  const char *key, *plain, *decade;  // decade: with a rules.ini; nullptr: the same
};
constexpr TextOf kRuleTexts[] = {
    {"TWOLINESOFFSIDE", "Two Line Pass", nullptr},
    {"TWOLINESOFFSIDE_Desc",
     "Stop play when a pass from behind the blue line crosses the center red line. The NHL dropped this rule in 2005.",
     "Stop play when a pass from behind the blue line crosses the center red line. By Decade: the rule of the home "
     "team's era."},
    {"RSL_TRAPEZOID", "Trapezoid", nullptr},
    {"RSL_TRAPEZOID_Desc",
     "Penalize goalies who play the puck behind the goal line outside the trapezoid. By Rink: on for NHL rinks, off for "
     "international rinks.",
     "Penalize goalies who play the puck behind the goal line outside the trapezoid. By Decade: the rule of the home "
     "team's era."},
    {"RSL_BY_RINK", "By Rink", nullptr},
    {"RSL_BY_DECADE", "By Decade", nullptr},
};

// --- broadcast themes -----------------------------------------------------------------------------
// broadcast/broadcast.ini maps leagues and teams to a theme; broadcast/<theme>/fe/ion/game/overlays/ has its
// files. The game opens the overlays while a match loads, when the home team is known. [scorebug] <theme> = shots:
// that theme's overlay_0 splits a score text "2|14" into goals and shots.

struct Themes {
  ByDecade<std::string> map;
  std::set<std::string> shots;
  std::string always;  // NHL_BROADCAST_THEME: this theme for every match
};
const Themes& BroadcastThemes() {
  static const Themes themes = [] {
    Themes t;
    const char* env = std::getenv("NHL_BROADCAST_THEME");
    const std::string set = Lower(env ? env : "");
    if (set == "off") return t;
    if (set != "auto") t.always = set;
    ReadIni("broadcast/broadcast.ini", [&](const std::string& section, const std::string& key, const std::string& value) {
      if (section == "scorebug") return value == "shots" && t.shots.insert(key).second;
      if ((section != "leagues" && section != "teams") || key.empty() || key.size() > 5 || value.empty() ||
          value.find("..") != std::string::npos || key.find_first_not_of("0123456789") != std::string::npos)
        return false;
      (section == "leagues" ? t.map.leagues : t.map.teams)[uint32_t(std::stoul(key))] = value;
      return true;
    });
    return t;
  }();
  return themes;
}
std::atomic<bool> g_send_shots{false};  // the scorebug loaded last takes them

// --- anthems --------------------------------------------------------------------------------------
// anthems/anthems.ini [anthems]: text in a team's name = the country whose anthem it gets. The game goes by art id
// (sub_82A20C58), which is another club's in a roster with new teams.

constexpr const char* kCountries[] = {  // the game's order (music_eventsubscr.bin)
    "austria", "belarus", "canada", "czechrepublic", "denmark", "finland", "france", "germany", "italy", "japan",
    "kazakhstan", "latvia", "norway", "poland", "russia", "slovakia", "sweden", "switzerland", "unitedkingdom",
    "ukraine", "unitedstates"};

using Anthems = std::vector<std::pair<std::string, uint32_t>>;
const Anthems& AnthemList() {
  static const Anthems list = [] {
    Anthems out;
    ReadIni("anthems/anthems.ini", [&](const std::string& section, const std::string& key, const std::string& value) {
      std::string name;
      std::copy_if(value.begin(), value.end(), std::back_inserter(name), [](char c) { return c != ' ' && c != '\t'; });
      if (name == "usa") name = "unitedstates";
      const auto c = std::find(std::begin(kCountries), std::end(kCountries), name);
      if (section != "anthems" || key.empty() || c == std::end(kCountries)) return false;
      out.emplace_back(key, uint32_t(c - std::begin(kCountries)));
      return true;
    });
    return out;
  }();
  return list;
}

bool InWord(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (c & 0x80); }
bool HasWords(const std::string& name, const std::string& words) {
  for (size_t at = name.find(words); at != std::string::npos; at = name.find(words, at + 1)) {
    const size_t end = at + words.size();
    if ((at == 0 || !InWord(name[at - 1]) || !InWord(words.front())) &&
        (end == name.size() || !InWord(name[end]) || !InWord(words.back())))
      return true;
  }
  return false;
}

// The longest name of the list in the team's full name, else in its short one. Team data: char[0x32] +0x12 full
// name, char[0x28] +0x5C short name, u8 +0xA0 a created team (they have their own table).
std::optional<uint32_t> AnthemCountry(uint8_t* base, uint32_t team) {
  if (AnthemList().empty() || REX_LOAD_U8(team + 0xA0)) return std::nullopt;
  const std::string full = Lower(GuestText(base, team + 0x12, 0x32));
  for (const std::string& name : {full, Lower(GuestText(base, team + 0x5C, 0x28))}) {
    const std::pair<std::string, uint32_t>* best = nullptr;
    for (const auto& entry : AnthemList())
      if ((!best || entry.first.size() > best->first.size()) && HasWords(name, entry.first)) best = &entry;
    if (best) {
      REXLOG_INFO("[lcm] anthem of {}: {}", full, kCountries[best->second]);
      return best->second;
    }
  }
  REXLOG_INFO("[lcm] anthem of {}: not in anthems.ini, the game's own choice", full);
  return std::nullopt;
}

}  // namespace

const char* Text(const char* key) {
  if (!key || !mods::Active()) return nullptr;
  const auto is = [key](const char* k) { return std::strcmp(key, k) == 0; };
  for (const auto& t : kRuleTexts)
    if (is(t.key)) return t.decade && !Eras().empty() ? t.decade : t.plain;
  if (is("Offsides_Desc") && Gives(&Era::offside))
    return "Stop play when an attacker enters the zone before the puck. Delayed: play goes on if the attackers leave the "
           "zone. By Decade: the rule of the home team's era.";
  if (is("Icing_Desc") && Gives(&Era::icing))
    return "Stop play when the puck is shot from behind the center red line past the other team's goal line. By Decade: "
           "the rule of the home team's era.";
  for (const Setting* s : {&kLook, &kCommentary})
    if (const char* text = s->text(key)) return text;
  return nullptr;
}

std::shared_ptr<const std::vector<uint8_t>> ThemeOverlay(std::string_view path) {
  if (!mods::Active()) return nullptr;
  std::string rel = Lower(std::string(path));
  std::replace(rel.begin(), rel.end(), '\\', '/');
  if (rel.rfind("fe/ion/game/overlays/", 0) != 0) return nullptr;
  const Themes& themes = BroadcastThemes();
  if (themes.map.empty() && themes.always.empty()) return nullptr;
  const bool scorebug = rel.ends_with("/overlay_0.big");
  const auto home = HomeTeam(GuestBase());
  std::string theme = themes.always;
  if (theme.empty() && home)
    if (const auto* t = themes.map.For(*home)) theme = *t;
  std::shared_ptr<std::vector<uint8_t>> data;
  if (!theme.empty()) {
    if (const auto file = mods::FindAny("broadcast/" + theme + "/" + rel)) {
      std::ifstream in(*file, std::ios::binary);
      data = std::make_shared<std::vector<uint8_t>>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
      if (data->empty()) data = nullptr;
    }
  }
  if (scorebug) g_send_shots = data && themes.shots.count(theme);
  if (data || scorebug)
    REXLOG_INFO("[lcm] {}: home team {}, league {} -> {}", rel, home ? int(home->id) : -1, home ? int(home->league) : -1,
                data ? theme : "the game's own");
  return data;
}

}  // namespace nhl::lcm

using namespace nhl::lcm;

extern "C" bool nhl_lcm_equipment_rules() {
  static const bool on = Env("NHL_EQUIPMENT_RULES");
  return on || !nhl::mods::Active();
}

extern "C" uint32_t nhl_lcm_ice_league(uint32_t league) {
  static const bool on = Env("NHL_LEAGUE_ICE");
  return league >= 16 || on || !nhl::mods::Active() ? league : 0;
}

extern "C" uint32_t nhl_lcm_two_line(uint8_t* base, uint32_t choice) {
  if (!nhl::mods::Active() || Eras().empty()) return choice;
  return choice == 1 || (choice == 0 && HomeRule(base, &Era::two_line) == 1u);
}
extern "C" uint32_t nhl_lcm_offside(uint8_t* base, uint32_t choice) {
  if (choice < 2 || !nhl::mods::Active()) return choice;
  return choice == 2 ? HomeRule(base, &Era::offside).value_or(2) : 2;
}
extern "C" uint32_t nhl_lcm_icing(uint8_t* base, uint32_t choice) {
  if (choice < 3 || !nhl::mods::Active()) return choice;
  return choice == 3 ? HomeRule(base, &Era::icing).value_or(3) : 3;
}

// intros/intros.ini: anthem or runout. The game plays the anthem intro for leagues 2..8 and the team run out for
// the others, except in the modes that force one.
extern "C" uint32_t nhl_lcm_intro_league(uint8_t* base, uint32_t league) {
  if (!nhl::mods::Active()) return league;
  static const auto intros = ReadByDecade<bool>("intros/intros.ini", [](const std::string& v) {
    return v == "anthem" ? std::optional(true) : v == "runout" ? std::optional(false) : std::nullopt;
  });
  const auto home = intros.empty() ? std::nullopt : HomeTeam(base);
  const bool* anthem = home ? intros.For(*home) : nullptr;
  return !anthem ? league : *anthem ? 2 : 0;
}

// The scorebug object has the home score's text at +0x76 and the away score's at +0xB6 (64 bytes each); the game
// sends them to the overlay when they change. Shots on goal: the teams' stats, u16 +0x1E.
extern "C" void nhl_lcm_scores(uint8_t* base, uint32_t scorebug) {
  if (!g_send_shots.load(std::memory_order_relaxed)) return;
  const uint32_t match = REX_LOAD_U32(kMatch);
  if (!GuestPointer(match)) return;
  for (uint32_t side = 0; side < 2; ++side) {
    const uint32_t stats = REX_LOAD_U32(match + 0x90 + 4 * side);
    if (!GuestPointer(stats)) continue;
    char* text = reinterpret_cast<char*>(base + scorebug + (side ? 0xB6 : 0x76));
    const size_t n = strnlen(text, 64);
    if (!n || n > 16 || std::memchr(text, '|', n)) continue;
    std::snprintf(text + n, 64 - n, "|%u", unsigned(REX_LOAD_U16(stats + 0x1E)));
  }
}

// Whether the goalie's restricted area is in force (its call, and the goalie AI): the game wants NHL referees, an
// NHL rink and penalties on. A fixed choice or an era that has it still needs what the call needs: penalties, and
// the tunable that turns the zone on.
REX_EXTERN(__imp__sub_83476F30);
REX_HOOK_RAW(sub_83476F30) {
  const uint32_t rules = nhl::mods::Active() ? REX_LOAD_U32(kRules) : 0;
  if (!rules) return __imp__sub_83476F30(ctx, base);
  const uint32_t choice = REX_LOAD_U32(rules + kTrapezoidRule * 4);
  const auto on = choice == 1 ? std::optional(1u) : choice == 2 ? std::optional(0u) : HomeRule(base, &Era::trapezoid);
  if (!on) return __imp__sub_83476F30(ctx, base);
  ctx.r3.u64 = *on && REX_LOAD_U8(0x83C95C14 + 0x1D) && REX_LOAD_U32(rules + 4);
}

// The default rules of a profile, which leave rule 11 as it was in memory: it is the Trapezoid choice.
REX_EXTERN(__imp__sub_829FC060);
REX_HOOK_RAW(sub_829FC060) {
  if (nhl::mods::Active()) REX_STORE_U8(ctx.r3.u32 + 0x32 + kTrapezoidRule, 0);
  __imp__sub_829FC060(ctx, base);
}

// A settings page's rows (r4 = the game mode, r5 = the page).
REX_EXTERN(__imp__sub_82A05580);
REX_HOOK_RAW(sub_82A05580) {
  if (nhl::mods::Active()) {
    const uint32_t page = ctx.r5.u32;
    if (page == settings::kRules) {
      static const bool ok = RuleRows(base);
      if (ok) settings::Insert(base, settings::kRules, kIcingRow, {kTwoLineRow, kTrapezoidRow}, {kOnlineOnlyRow});
    }
    kLook.rows(base, page);
    kCommentary.rows(base, page);
  }
  __imp__sub_82A05580(ctx, base);
}

// A setting's value (r5 = its id), and its change (r6 = the value).
REX_EXTERN(__imp__sub_829FF518);
REX_HOOK_RAW(sub_829FF518) {
  const uint32_t id = ctx.r5.u32;
  if (nhl::mods::Active()) {
    for (const Setting* s : {&kLook, &kCommentary})
      if (id == s->id) {
        ctx.r3.u64 = s->get();
        return;
      }
  }
  __imp__sub_829FF518(ctx, base);
  if (nhl::mods::Active() && id == kFirstRuleId + kTrapezoidRule && ctx.r3.u32 > 2) ctx.r3.u64 = 0;  // an old profile's
}
REX_EXTERN(__imp__sub_829FC5E8);
REX_HOOK_RAW(sub_829FC5E8) {
  if (nhl::mods::Active()) {
    for (const Setting* s : {&kLook, &kCommentary})
      if (ctx.r5.u32 == s->id) return s->set(ctx.r6.u32);
  }
  __imp__sub_829FC5E8(ctx, base);
}

// A team's anthem country (r4 = the team's data).
REX_EXTERN(__imp__sub_82A20C58);
REX_HOOK_RAW(sub_82A20C58) {
  if (nhl::mods::Active())
    if (const auto country = AnthemCountry(base, ctx.r4.u32)) {
      ctx.r3.u64 = *country;
      return;
    }
  __imp__sub_82A20C58(ctx, base);
}
