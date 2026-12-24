// Broadcast Look: matches shown as a TV of their time would have shown them, and its row on the game's Visual
// Settings page. See documentation/game/legacy-classic.md. The picture itself is a pass in the SDK's present path
// (tools/sdk/rexglue-vk-broadcast-look.patch); shared/renderer/core/nhl_vk_backend.cpp asks here for every frame.
#include <algorithm>
#include <atomic>
#include <cstring>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include <rex/hook.h>
#include <rex/logging.h>

#include "generated/default/nhllegacy_init.h"
#include "offline/lcm/lcm.h"
#include "offline/mods/mods.h"

namespace nhl::lcm {
namespace {

enum { kOff, kLooks = 4, kDecade = kLooks, kChoices };
struct Choice {
  const char *name, *key, *text;
};
constexpr Choice kChoice[kChoices] = {  // the looks are nhl::lcm::Look()'s values
    {"off", "RSL_LOOK_OFF", "Off"},
    {"70s", "RSL_LOOK_70S", "70s and Earlier"},
    {"80s", "RSL_LOOK_80S", "80s and 90s"},
    {"00s", "RSL_LOOK_00S", "00s"},
    {"decade", "RSL_BY_DECADE", "By Decade"},
};
constexpr uint32_t kClockRow = 49, kRow = 94, kRowId = 134;

const ByDecade<int>& Eras() {
  static const auto eras = ReadByDecade<int>("look/look.ini", [](const std::string& value) {
    for (int i = 0; i < kLooks; ++i)
      if (value == kChoice[i].name) return std::optional(i);
    return std::optional<int>();
  });
  return eras;
}

std::atomic<int>& Saved() {
  static std::atomic<int> saved = [] {
    const auto name = LoadChoice("broadcast_look");
    const auto at = std::find_if(std::begin(kChoice), std::end(kChoice), [&](const Choice& c) { return name == c.name; });
    return at == std::end(kChoice) ? int(kDecade) : int(at - std::begin(kChoice));
  }();
  return saved;
}
// By Decade is only a choice with a look.ini, and then the default.
int Set() {
  const int saved = Saved().load(std::memory_order_relaxed);
  return saved == kDecade && Eras().empty() ? kOff : saved;
}
// The row's options: By Decade first when there is one.
int Options() { return Eras().empty() ? kLooks : kChoices; }
int OptionChoice(int i) { return Eras().empty() ? i : i ? i - 1 : int(kDecade); }

void Rows(uint8_t* base, uint32_t page) {
  if (page != settings::kVisual) return;
  static const bool ok = [base] {
    using namespace settings;
    if (Field(base, kRow, 0) != kRowId || Field(base, kClockRow, 0) != 115) return false;
    std::vector<uint32_t> names;
    for (int i = 0; i < Options(); ++i) names.push_back(Key(base, kChoice[OptionChoice(i)].key));
    return Describe(base, kRow, kRowId, Key(base, "RSL_LOOK"), names, 0);
  }();
  if (ok) settings::Insert(base, settings::kVisual, kClockRow, {kRow}, {});
}

uint32_t Get() {
  uint32_t i = 0;
  while (OptionChoice(int(i)) != Set()) ++i;
  return i;
}
void SetOption(uint32_t value) {
  if (value >= uint32_t(Options())) return;
  const int choice = OptionChoice(int(value));
  if (Saved().exchange(choice) == choice) return;
  SaveChoice("broadcast_look", kChoice[choice].name);
  REXLOG_INFO("[look] Broadcast Look = {}", kChoice[choice].name);
}

const char* RowText(const char* key) {
  for (const Choice& c : kChoice)
    if (std::strcmp(key, c.key) == 0) return c.text;
  if (std::strcmp(key, "RSL_LOOK") == 0) return "Broadcast Look";
  if (std::strcmp(key, "RSL_LOOK_Desc") != 0) return nullptr;
  return Eras().empty() ? "Shows your games the way a TV of the time would have. Menus outside of a game are not changed."
                        : "Shows your games the way a TV of the time would have. By Decade: the TV of the home team's era. "
                          "Menus outside of a game are not changed.";
}

}  // namespace

const Setting kLook = {kRowId, Rows, Get, SetOption, RowText};

int Look() {
  if (!mods::Active()) return kOff;
  // Only the thread that hands frames over asks. The home team is read once per match, while it is loaded.
  static int last = kOff;
  static std::optional<int> home;
  const int set = Set();
  uint8_t* base = set ? GuestBase() : nullptr;
  int now = kOff;
  if (!base || !InMatch(base)) {
    home.reset();
  } else if (set != kDecade) {
    now = set;
  } else {
    if (!home)
      if (const auto team = HomeTeam(base)) {
        const int* look = Eras().For(*team);
        home = look ? *look : int(kOff);
      }
    now = home.value_or(kOff);
  }
  if (now != last) REXLOG_INFO("[look] {}", now ? kChoice[now].name : "plain picture");
  return last = now;
}

}  // namespace nhl::lcm
