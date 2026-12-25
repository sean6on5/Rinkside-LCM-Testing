// Commentary Team: a row on the game's Audio Settings page that picks who calls the game, and the swap of the
// announcers between two matches. See documentation/game/legacy-classic.md.
//
// A mod ships the extra teams side by side, in the game's own file names:
//   commentary/<thorne|cole>/audio/speech/pbp_eng_*    commentary/<thorne|cole>/audio/context/pbp_eng_*
// and commentary/commentary.ini, the teams per decade ("1 = emrick, cole": one of them is picked for each match).
// Without such a folder nothing here does anything.
//
// The game loads the play-by-play speech module (sample index, event definitions, sentences) once, at boot
// (sub_82D8BB40), and the context files at every match load (sub_82D8BCD0), all through one file loader:
// sub_82D8D030(loader, entry) loads the file named at entry +0x1C and hands it over with sub_824AF1D8,
// sub_82D6BE50(loader, data) frees it. The boot runs as in the game; after that our hook hands the entry the chosen
// team's bytes in memory of our own, so a bigger team never needs more of the game's audio heap. The swap
// removes the module and its files with the game's own unloaders and runs the boot's loaders again.
#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <vector>

#include <rex/hook.h>
#include <rex/logging.h>

#include "generated/default/nhllegacy_init.h"
#include "offline/lcm/lcm.h"
#include "offline/mods/mods.h"
#include "shared/runtime/guest_memory.h"

namespace nhl::lcm {
namespace {

using Bytes = std::vector<uint8_t>;

struct Announcers {
  const char *name, *key, *text;
};
constexpr Announcers kTeams[] = {  // 0 = the game's own
    {"emrick", "RSL_EMRICK", "Doc Emrick, Ed Olczyk, & Ray Ferraro"},
    {"thorne", "RSL_THORNE", "Gary Thorne & Bill Clement"},
    {"cole", "RSL_COLE", "Bob Cole & Harry Neale"},
};
constexpr int kTeamCount = int(std::size(kTeams));
enum { kRandom = kTeamCount, kDecade, kChoices };
constexpr const char* kChoiceName[kChoices] = {"emrick", "thorne", "cole", "random", "decade"};

struct File {
  const char* path;
  bool boot;         // loaded once, at boot
  bool definitions;  // event definitions: handles still point at the removed ones, so two buffers take turns
};
constexpr File kFiles[] = {
    {"audio/speech/pbp_eng_samples.sbr", true, false},
    {"audio/speech/pbp_eng_graffitidata.bin", true, false},
    {"audio/speech/pbp_eng_sentencedata.bin", true, false},
    {"audio/speech/pbp_eng_keywords.bin", true, false},
    {"audio/speech/pbp_eng_speecheventsubscr.bin", true, false},
    {"audio/speech/pbp_eng_repetitionpools.bin", true, false},
    {"audio/speech/pbp_eng_speechmoduledef.xml", true, false},
    {"audio/speech/pbp_eng_speecheventdef.csi", true, true},
    {"audio/context/pbp_eng_contexteventdef.csi", true, true},
    {"audio/context/pbp_eng_contexts.bin", false, false},
    {"audio/context/pbp_eng_contextgasscript.gas", false, false},
    {"audio/context/pbp_eng_contexteventsubscr.bin", false, false},
    {"audio/speech/pbp_eng_acmevents.bin", false, false},
    {"audio/speech/pbp_eng_acmedata.bin", false, false},
};
constexpr size_t kModuleDefinition = 6;
constexpr char kStream[] = "audio/speech/pbp_eng_samples.sbs";

constexpr uint32_t kVolumeRow = 60, kRow = 98, kRowId = 136;
constexpr uint32_t kSpeechFailed = 0x83BE3AAC;  // u8, set when a speech file could not be loaded
// The speech module's files: sample index, event subscription, graffiti, keywords, sentences, repetition pools.
constexpr uint32_t kModuleFiles[] = {0x820B8CD4, 0x820B8CBC, 0x820B8CA4, 0x820B8C8C, 0x820B8C70};

int g_team = 0;           // whose files are loaded
bool g_pools = false;     // the stream pools exist (made by the first module definition)
std::array<Bytes, std::size(kFiles)> g_stock;  // the game's own boot files, as they were before it used them

struct Buffer {
  uint32_t address = 0, room = 0;
};
std::array<std::array<Buffer, 2>, std::size(kFiles)> g_buffers;
std::array<bool, std::size(kFiles)> g_turn{};
std::mutex g_ours_mutex;
std::set<uint32_t> g_ours;  // addresses the game must not free

std::string PathOf(int team, const char* file) { return "commentary/" + std::string(kTeams[team].name) + "/" + file; }

// The installed teams: every file is there.
const std::array<bool, kTeamCount>& Installed() {
  static const auto have = [] {
    std::array<bool, kTeamCount> out{true};
    for (int t = 1; t < kTeamCount; ++t) {
      const auto there = [t](const char* f) { return mods::FindAny(PathOf(t, f)).has_value(); };
      const auto missing = std::find_if_not(std::begin(kFiles), std::end(kFiles), [&](const File& f) { return there(f.path); });
      out[t] = missing == std::end(kFiles) && there(kStream);
      if (out[t]) REXLOG_INFO("[commentary] {} installed", kTeams[t].text);
      else if (there(kFiles[0].path)) REXLOG_WARN("[commentary] {} left out: {} is missing", kTeams[t].name, missing == std::end(kFiles) ? kStream : missing->path);
    }
    return out;
  }();
  return have;
}
bool On() {
  static const bool on = mods::Active() && std::count(Installed().begin(), Installed().end(), true) > 1;
  return on;
}

const ByDecade<std::vector<int>>& Eras() {
  static const auto eras = ReadByDecade<std::vector<int>>("commentary/commentary.ini", [](const std::string& value) {
    std::vector<int> teams;
    const std::string list = value + ",";
    for (size_t at = 0, end; (end = list.find(',', at)) != std::string::npos; at = end + 1) {
      const std::string word = list.substr(at, end - at);
      const size_t a = word.find_first_not_of(' '), b = word.find_last_not_of(' ');
      const std::string name = a == std::string::npos ? "" : word.substr(a, b - a + 1);
      int t = 0;
      while (t < kTeamCount && name != kTeams[t].name) ++t;
      if (t == kTeamCount) return std::optional<std::vector<int>>();
      teams.push_back(t);
    }
    return std::optional(teams);
  });
  return eras;
}

int& Saved() {
  static int choice = [] {
    const auto name = LoadChoice("commentary_team");
    const auto at = std::find(std::begin(kChoiceName), std::end(kChoiceName), name);
    return at == std::end(kChoiceName) ? int(kDecade) : int(at - std::begin(kChoiceName));
  }();
  return choice;
}
// By Decade is only a choice with a commentary.ini, and then the default.
int Choice() { return Saved() == kDecade && Eras().empty() ? 0 : Saved(); }

const std::vector<int>& Options() {
  static const auto options = [] {
    std::vector<int> out;
    if (!Eras().empty()) out.push_back(kDecade);
    for (int t = 0; t < kTeamCount; ++t)
      if (Installed()[t]) out.push_back(t);
    out.push_back(kRandom);
    return out;
  }();
  return options;
}

int OneOf(const std::vector<int>& teams) {
  static std::mt19937 rng{std::random_device{}()};
  std::vector<int> have;
  std::copy_if(teams.begin(), teams.end(), std::back_inserter(have), [](int t) { return Installed()[t]; });
  return have.empty() ? 0 : have[std::uniform_int_distribution<size_t>(0, have.size() - 1)(rng)];
}

int Pick(uint8_t* base) {
  const int choice = Choice();
  if (choice == kRandom) return OneOf({0, 1, 2});
  if (choice != kDecade) return Installed()[choice] ? choice : 0;
  const auto home = HomeTeam(base);
  if (!home) return g_team;
  const auto* teams = Eras().For(*home);
  const int pick = teams ? OneOf(*teams) : 0;
  REXLOG_INFO("[commentary] by decade: home team {}, league {} -> {}", home->id, home->league, kTeams[pick].name);
  return pick;
}

// The module's definition names the stream file (a team's own path is another file to the game, so a stream still
// open on the last team's is never taken for it) and makes the stream pools, which are the whole game's: a second
// definition that has them would make them again under streams in use.
Bytes ModuleDefinition(const Bytes& in, int team) {
  std::string s(in.begin(), in.end());
  constexpr char kEnd[] = "</StreamPoolsConfig>";
  const size_t a = s.find("<StreamPoolsConfig"), b = s.find(kEnd);
  if (g_pools && a != std::string::npos && b != std::string::npos && b > a) s.erase(a, b + sizeof kEnd - 1 - a);
  if (team) {
    if (const size_t p = s.find(kStream); p != std::string::npos)
      s.replace(p, sizeof kStream - 1, PathOf(team, kStream));
    else
      REXLOG_WARN("[commentary] the module definition of {} names no {}", kTeams[team].name, kStream);
  }
  g_pools = true;
  return Bytes(s.begin(), s.end());
}

Bytes ReadTeamFile(int team, const char* path) {
  const auto file = mods::FindAny(PathOf(team, path));
  if (!file) return {};
  std::ifstream in(*file, std::ios::binary);
  return Bytes(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// Memory of ours for a file's bytes (0: none). A buffer that is too small stays allocated: something may still read it.
uint32_t Place(uint8_t* base, size_t file, const Bytes& bytes) {
  bool& turn = g_turn[file];
  Buffer& buffer = g_buffers[file][turn];
  if (kFiles[file].definitions) turn = !turn;
  if (buffer.room <= bytes.size()) {
    const auto room = uint32_t(bytes.size() + 1 + bytes.size() / 8);
    const uint32_t address = guest::GuestAlloc(room);
    if (!address) return 0;
    buffer = {address, room};
    std::lock_guard lock(g_ours_mutex);
    g_ours.insert(address);
  }
  std::memcpy(base + buffer.address, bytes.data(), bytes.size());
  base[buffer.address + bytes.size()] = 0;
  return buffer.address;
}

int FileAt(uint8_t* base, uint32_t name) {
  if (!name) return -1;
  std::string path(reinterpret_cast<const char*>(base + name), strnlen(reinterpret_cast<const char*>(base + name), 260));
  for (auto& c : path) c = c == '\\' ? '/' : char(std::tolower(static_cast<unsigned char>(c)));
  for (size_t i = 0; i < std::size(kFiles); ++i)
    if (path == kFiles[i].path) return int(i);
  return -1;
}

// The match that loads now gets its announcers: `speech` is the play-by-play object (+4 its stream).
void Swap(PPCContext& ctx, uint8_t* base, uint32_t speech) {
  const int want = Pick(base);
  if (want == g_team || REX_LOAD_U8(kSpeechFailed)) {
    REXLOG_INFO("[commentary] match: {} ({})", kTeams[g_team].name, kChoiceName[Choice()]);
    return;
  }
  rex::CallFrame call(ctx);
  call.ctx.r1.u32 -= 0x100;
  const auto run = [&](void (*function)(PPCContext&, uint8_t*), uint32_t r3) {
    call.ctx.r3.u64 = r3;
    function(call.ctx, base);
    return call.ctx.r3.u32;
  };
  if (const uint32_t stream = REX_LOAD_U32(speech + 4)) {
    call.ctx.f1.f64 = 0.0;
    run(sub_82D88FD8, stream);  // stop talking
  }
  run(sub_82D6ABE8, speech);  // the module and its sample index
  for (const uint32_t file : kModuleFiles)
    if (run(sub_824AFA68, file) & 0xFF) run(sub_824AFAA8, file);
  run(sub_82D6AAB0, speech);  // the event definitions
  const int was = g_team;
  g_team = want;
  run(sub_82D6AA38, speech);  // the boot's loaders: event definitions, sample index and module, the module's data
  run(sub_82D6AB40, speech);
  run(sub_82D6AC58, speech);
  run(sub_824B1AB8, run(sub_824B10D0, 0));
  REXLOG_INFO("[commentary] match: {} -> {} ({}), module {:08X}{}", kTeams[was].name, kTeams[g_team].name,
              kChoiceName[Choice()], REX_LOAD_U32(speech + 8), REX_LOAD_U8(kSpeechFailed) ? ", a file failed" : "");
}

void Rows(uint8_t* base, uint32_t page) {
  if (page != settings::kAudio || !On()) return;
  static const bool ok = [base] {
    using namespace settings;
    if (Field(base, kRow, 0) != kRowId || Field(base, kVolumeRow, 0) != 128) return false;
    std::vector<uint32_t> names;
    for (const int c : Options())
      names.push_back(Key(base, c < kTeamCount ? kTeams[c].key : c == kRandom ? "RSL_RANDOM" : "RSL_BY_DECADE"));
    return Describe(base, kRow, kRowId, Key(base, "RSL_COMMENTARY"), names, 0);
  }();
  if (ok) settings::Insert(base, settings::kAudio, kVolumeRow, {kRow}, {});
}

uint32_t Get() {
  const auto at = std::find(Options().begin(), Options().end(), Choice());
  return at == Options().end() ? 0 : uint32_t(at - Options().begin());
}
void Set(uint32_t value) {
  if (value >= Options().size() || Options()[value] == Choice()) return;
  Saved() = Options()[value];
  SaveChoice("commentary_team", kChoiceName[Saved()]);
  REXLOG_INFO("[commentary] Commentary Team = {}, from the next match", kChoiceName[Saved()]);
}

const char* RowText(const char* key) {
  const auto is = [key](const char* k) { return std::strcmp(key, k) == 0; };
  for (const auto& t : kTeams)
    if (is(t.key)) return t.text;
  if (is("RSL_RANDOM")) return "Random";
  if (is("RSL_COMMENTARY")) return "Commentary Team";
  if (!is("RSL_COMMENTARY_Desc")) return nullptr;
  return Eras().empty() ? "Choose who calls your games. Random picks a team for every game. Counts from the next game."
                        : "Choose who calls your games. By Decade: announcers of the home team's era. Random picks a team "
                          "for every game. Counts from the next game.";
}

}  // namespace

const Setting kCommentary = {kRowId, Rows, Get, Set, RowText};

}  // namespace nhl::lcm

using namespace nhl::lcm;

// In sub_82D8BCD0 (a match loads its play-by-play), once the last match's references are gone and before the context
// files load.
extern "C" void nhl_lcm_commentary_match(PPCContext& ctx, uint8_t* base, uint32_t speech) {
  if (On()) Swap(ctx, base, speech);
}

// The same load a step at a time while something else runs: +0x10 is its step (3 first, 7 when all files are in). It
// asks for its files another way, so with other announcers they are loaded here at once.
REX_EXTERN(__imp__sub_82D8BED0);
REX_HOOK_RAW(sub_82D8BED0) {
  const uint32_t speech = ctx.r3.u32;
  if (On() && !REX_LOAD_U8(speech + 0x52) && REX_LOAD_U32(speech + 0x10) == 3 && !REX_LOAD_U32(speech + 0x2C)) {
    Swap(ctx, base, speech);
    if (g_team) {
      for (const auto load : {sub_82D6ADE8, sub_82D6AF48, sub_82D6AEB8, sub_82D6B038}) {
        rex::CallFrame call(ctx);
        call.ctx.r1.u32 -= 0x100;
        call.ctx.r3.u64 = speech;
        load(call.ctx, base);
      }
      REX_STORE_U32(speech + 0x10, 7);
    }
  }
  __imp__sub_82D8BED0(ctx, base);
}

REX_EXTERN(__imp__sub_82D8D030);
REX_HOOK_RAW(sub_82D8D030) {
  const uint32_t entry = ctx.r4.u32;
  const int f = On() ? FileAt(base, REX_LOAD_U32(entry + 0x1C)) : -1;
  if (f < 0) return __imp__sub_82D8D030(ctx, base);
  Bytes bytes;
  if (g_team) {
    bytes = ReadTeamFile(g_team, kFiles[f].path);
    if (bytes.empty()) REXLOG_WARN("[commentary] {} of {} cannot be read, the game's own is used", kFiles[f].path, kTeams[g_team].name);
  } else if (kFiles[f].boot) {
    if (g_stock[f].empty()) {
      // Boot: the game's own load, left alone, and a copy of it (before the game turns its offsets into addresses).
      // Loading it, freeing it and handing over a buffer of ours instead stuck the title screen after START.
      __imp__sub_82D8D030(ctx, base);
      const uint32_t data = ctx.r3.u32, size = REX_LOAD_U32(entry + 0x14);
      if (!data || !size) return;
      g_stock[f].assign(base + data, base + data + size);
      if (size_t(f) == kModuleDefinition) {
        g_pools = true;  // this one makes them; the game frees it itself once it is read
      } else {
        std::lock_guard lock(g_ours_mutex);
        g_ours.insert(data);  // stays when a swap unloads it: something may still read it
      }
      return;
    }
    bytes = g_stock[f];
  }
  if (bytes.empty()) return __imp__sub_82D8D030(ctx, base);
  if (size_t(f) == kModuleDefinition) bytes = ModuleDefinition(bytes, g_team);
  const uint32_t at = Place(base, size_t(f), bytes);
  if (!at) return __imp__sub_82D8D030(ctx, base);
  rex::CallFrame call(ctx);
  call.ctx.r1.u32 -= 0x100;
  call.ctx.r3.u64 = entry;
  call.ctx.r4.u64 = at;
  call.ctx.r5.u64 = uint32_t(bytes.size());
  sub_824AF1D8(call.ctx, base);
  ctx.r3.u64 = at;
}

REX_EXTERN(__imp__sub_82D6BE50);
REX_HOOK_RAW(sub_82D6BE50) {
  {
    std::lock_guard lock(g_ours_mutex);
    if (g_ours.count(ctx.r4.u32)) return;
  }
  __imp__sub_82D6BE50(ctx, base);
}
