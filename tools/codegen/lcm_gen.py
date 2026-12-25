"""Legacy Classic Mod features: builds offline/lcm/lcm_patched.gen.cpp from the recompiled game code.

Like tools/codegen/pwhl_gen.py, which does the work: each function with a change in tools/codegen/lcm_sites.py is
copied out of generated/default/*.cpp with that change in it. A change that does not find the instruction it expects
stops the script.

    python tools/codegen/lcm_gen.py [--generated generated/default] [--out offline/lcm/lcm_patched.gen.cpp]
"""
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import lcm_sites  # noqa: E402
import pwhl_gen  # noqa: E402

if __name__ == "__main__":
    pwhl_gen.build("lcm", lcm_sites, "Legacy Classic Mod features: the changed functions (documentation/game/legacy-classic.md).",
                   "offline/lcm/lcm.h", "offline/lcm/lcm_patched.gen.cpp", __doc__)
