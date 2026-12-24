"""The instructions tools/codegen/lcm_gen.py changes for the Legacy Classic Mod's features, at this build's addresses.

documentation/game/legacy-classic.md says what each one is for. The helpers (nhl_lcm_*) are in offline/lcm, declared in
offline/lcm/lcm.h; every one of them gives the game's own value back while no mod is on. The change kinds are
tools/codegen/pwhl_sites.py's. The scorebug's change is in that file: its function already has a changed copy there.
"""
from pwhl_sites import after, before, replace

# --- 1. Gear and ice by league: a mod's leagues are not the game's -------------------------------------------------------
LEAGUES = [
    before(0x82A2C300, "lbz r11,143(r25)", "if (!nhl_lcm_equipment_rules()) goto loc_82A2C5B4;",
           "skaters: past the NHL visor and the AHL, CHL and Norway gear"),
    before(0x82A2C728, "lbz r3,143(r23)", "if (!nhl_lcm_equipment_rules()) goto loc_82A2C77C;",
           "goalies: past the CHL mask"),
    before(0x82A283F8, "cmplwi cr6,r29,15", "ctx.r29.u64 = nhl_lcm_ice_league(ctx.r29.u32);",
           "ice ads and centre logo: the NHL's case, which keeps the team's own logo"),
    replace(0x836A1B90, "cmpwi cr6,r29,30",
            "ctx.cr6.compare<int32_t>(ctx.r29.s32, nhl_crowd_cap(ctx.r29.s32), ctx.xer);",
            "hats on the ice: the team's own, from the same textures as its crowd (offline/mods/mods.h)"),
]


# --- 2. Rules by decade: every read of a match's rules 3 (offside), 4 (icing) and 5 (two-line pass) ----------------------
def rule(addr, asm, which, why):
    return after(addr, asm, f"ctx.r11.u64 = nhl_lcm_{which}(base, ctx.r11.u32);", why)


RULES = [
    rule(0x834851B4, "lwz r11,20(r11)", "two_line", "the call"),
    rule(0x83415A2C, "lwz r11,20(r31)", "two_line", "the AI's pass choice"),
    rule(0x8353AD08, "lwz r11,20(r11)", "two_line", "the AI's TwoLineRuleIsOn"),
    rule(0x834877F8, "lwz r11,12(r11)", "offside", "the call"),
    rule(0x83487A54, "lwz r11,12(r11)", "offside", "the call: delayed or not"),
    rule(0x83501548, "lwz r11,12(r11)", "offside", "skating back over the line in a delayed offside"),
    rule(0x834159E4, "lwz r11,12(r31)", "offside", "the AI's pass choice"),
    rule(0x8333FFE0, "lwz r11,12(r11)", "offside", "the AI's per-tick state"),
    rule(0x82DDD138, "lwz r11,12(r11)", "offside", "an audio event"),
    rule(0x83487504, "lwz r11,16(r11)", "icing", "the call"),
    rule(0x83487784, "lwz r11,16(r10)", "icing", "the call: which kind"),
    rule(0x834753C0, "lwz r11,16(r11)", "icing", "icing pending"),
    rule(0x834D3CF4, "lwz r11,16(r11)", "icing", "the faceoff after it"),
    rule(0x83416B34, "lwz r11,16(r11)", "icing", "AI"),
    rule(0x83416F80, "lwz r11,16(r11)", "icing", "AI"),
    rule(0x83423A10, "lwz r11,16(r11)", "icing", "AI"),
    rule(0x82DDB9BC, "lwz r11,16(r11)", "icing", "an audio event"),
]

# --- 3. Intros by decade: the two copies of the "anthem or run out" list ---------------------------------------------
INTROS = [
    after(0x83455F00, "lhz r11,90(r11)", "ctx.r11.u64 = nhl_lcm_intro_league(base, ctx.r11.u32);", "the scenes"),
    after(0x82DD19DC, "lhz r10,90(r10)", "ctx.r10.u64 = nhl_lcm_intro_league(base, ctx.r10.u32);", "the sound"),
]

# --- 4. Commentary teams -------------------------------------------------------------------------------------------------
COMMENTARY = [
    before(0x82D8BD3C, "bl 0x82dc7a58", "nhl_lcm_commentary_match(ctx, base, ctx.r26.u32);",
           "a match loads its play-by-play: the swap"),
]

STAGES = {"leagues": LEAGUES, "rules": RULES, "intros": INTROS, "commentary": COMMENTARY}


def changes():
    out = []
    for stage in STAGES.values():
        out += stage
    return out
