// Goalie gear from title update 1 (blocker, trapper and pad sets 85-88) and its glove 84 drawn all black.
//
// The game is recompiled from the disc's executable. When it builds a gear texture (shared/media/composite_readback.cpp)
// it asks sub_829F4698(kind, set) how many colour zones that set has, from tables inside the executable. The disc's
// tables stop at goalie set 84 and have no glove 84; title update 1's executable has these entries too. A set that is
// not in the table has 0 zones, so its third zone mask (<piece>_<set>_2_tm.rx2) is never read and it gets no colours.
//
// The art itself is in the title update's patch.big; a mod has to bring it as loose files. A set the disc's tables
// know keeps their answer.

#include <cstdint>

#include <rex/hook.h>
#include <rex/types.h>

#include "generated/default/nhllegacy_init.h"

REX_EXTERN(__imp__sub_829F4698);  // colour zones of a gear set (r3: kind, r4: set)

namespace {

// Zones in title update 1's tables (its own lookup is at 0x829F44C0): 9 for each set it added.
uint32_t TitleUpdateZones(uint32_t kind, uint32_t set) {
  switch (kind) {
    case 0:  // the three goalie tables: blocker is 1, trapper and pads are 0 and 2
    case 1:
    case 2:
      return set >= 85 && set <= 88 ? 9 : 0;
    case 4:  // skater gloves
      return set == 84 ? 9 : 0;
    default:
      return 0;
  }
}

}  // namespace

extern "C" REX_FUNC(sub_829F4698) {
  const uint32_t kind = ctx.r3.u32, set = ctx.r4.u32;
  __imp__sub_829F4698(ctx, base);
  if (ctx.r3.u32 == 0) {
    if (const uint32_t zones = TitleUpdateZones(kind, set)) ctx.r3.u64 = zones;
  }
}
