// Goalie gear sets the game's colour tables lack, drawn all black: the ones title update 1 added (85-88), older sets
// EA left in the files but took off the gear lists (a roster editor can still equip them), and any a mod adds. Also
// title update 1's skater glove 84.
//
// When the game builds a gear texture (shared/media/composite_readback.cpp) it asks sub_829F4698(kind, set) how many
// colour zones that set has, from tables inside the disc's executable. A set that is not in the table has 0 zones, so
// it gets no colours. Each zone mask (<piece>_<set>_<n>_tm.rx2) holds three zones, so the art tells the answer: 9 for a
// set with three masks, 6 for one with two (above 6 the game reads the third).
//
// The title update's own art is in its patch.big; a mod has to bring it as loose files. A set the tables know keeps
// their answer.

#include <algorithm>
#include <cstdint>
#include <iterator>

#include <rex/hook.h>
#include <rex/types.h>

#include "generated/default/nhllegacy_init.h"

REX_EXTERN(__imp__sub_829F4698);  // colour zones of a gear set (r3: kind, r4: set)

namespace {

enum Kind : uint32_t { kTrapper = 0, kBlocker = 1, kPads = 2, kGlove = 4 };

// The disc's sets with only two masks that are missing from its tables, by piece.
constexpr uint32_t kTwoMaskTrappers[] = {12, 14, 15, 17, 23, 27};
constexpr uint32_t kTwoMaskBlockers[] = {12, 14, 15, 17, 18, 21, 23, 27, 35};
constexpr uint32_t kTwoMaskPads[] = {12, 14, 15, 17, 18, 23, 27, 35};

template <size_t N>
uint32_t ZonesFromMasks(const uint32_t (&two_masks)[N], uint32_t set) {
  return std::find(std::begin(two_masks), std::end(two_masks), set) != std::end(two_masks) ? 6 : 9;
}

uint32_t UnlistedZones(uint32_t kind, uint32_t set) {
  if (set == 0) return 0;  // no gear
  switch (kind) {
    case kTrapper:
      return ZonesFromMasks(kTwoMaskTrappers, set);
    case kBlocker:
      return ZonesFromMasks(kTwoMaskBlockers, set);
    case kPads:
      return ZonesFromMasks(kTwoMaskPads, set);
    case kGlove:
      return set == 84 ? 9 : 0;
    default:
      return 0;
  }
}

}  // namespace

extern "C" REX_FUNC(sub_829F4698) {
  const uint32_t kind = ctx.r3.u32, set = ctx.r4.u32;
  __imp__sub_829F4698(ctx, base);
  if (ctx.r3.u32 == 0) ctx.r3.u64 = UnlistedZones(kind, set);
}
