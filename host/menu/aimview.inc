// aimview.inc — view.set_angles, the aimbot primitive.
//
// CORRECTED 2026-12-29: an earlier version of this file wrote to an offset inside CInput's internal struct
// (client.dll, found by walking CCSInput's vtable). Reading CHLClient::CreateMove in full (client.dll,
// vtable slot 3 of CCSInput, ~6.7k-character decompile) showed that offset is NOT what CreateMove actually
// uses to build the outgoing usercmd's viewangles. CreateMove instead calls straight into
// `engine->GetViewAngles()` (the same global engine interface object everything else in this codebase calls
// g_eng, vtable slot 19 — the exact call view.angles() already makes, see luahost.inc's L_angles) and copies
// that result into both the usercmd and a CInput-side cache. So the real lever is SetViewAngles, sitting
// right next to GetViewAngles at vtable slot 20 (offset 80) on the SAME g_eng object.
//
// This is a MUCH higher-confidence primitive than the old one:
//   - g_eng is already resolved and used throughout this codebase (ServerCmd, IsInGame, GetViewAngles...),
//     via the versioned interface "VEngineClient013" — CreateInterface already refused to start the menu at
//     all if that version didn't match (see Abort(2, "interface missing") in menu.cpp), so vtable slots are
//     pinned by the interface's own versioning contract, not by a raw RVA guessed from one analysed build.
//   - engine.dll (L4D2Lua/work/engine.dll) was opened in IDA and CEngineClient::SetViewAngles was read in
//     full: it validates (rejects NaN/Inf with a warning, same intent as the checks below), normalizes each
//     component, and writes to the exact same struct field GetViewAngles reads from. It is Valve's own
//     public setter, not a guessed offset.
//   - CreateMove was traced calling engine->GetViewAngles() (vtable slot 19, offset 76) for the exact same
//     object — confirming this is really the value that ends up in the usercmd sent to the server.
//
// Still not run against a live game from this session — "read in IDA" is not "tested". What's unverified:
// timing (does a write from the Lua/FrameStageNotify thread land before the next CreateMove call? see the
// existing "Threads" debug tab / g_tidFSN vs g_tidCM) and the obvious practical one — does the camera
// actually move the way the numbers suggest. Test with something harmless first, e.g.
// view.set_angles(90, (view.angles())) to look straight up.
//
// Included BEFORE luahost.inc (see menu.cpp); lua.h/lauxlib.h included directly here for the same reason as
// entsv.inc/draw.inc (they have their own include guards, so this is safe even if already included).
#include "lua.h"
#include "lauxlib.h"

typedef void(__thiscall* SetViewAngles_t)(void*, const float*);

static int L_view_set_angles(lua_State* s) {
    float p = (float)luaL_checknumber(s, 1), y = (float)luaL_checknumber(s, 2), r = (float)luaL_optnumber(s, 3, 0.0);
    if (!std::isfinite(p) || !std::isfinite(y) || !std::isfinite(r) || fabsf(p) > 89.f || fabsf(y) > 360.f || fabsf(r) > 180.f)
        return luaL_error(s, "pitch must be within +-89, yaw within +-360, roll within +-180");
    if (!((B_t)VT(g_eng)[26])(g_eng)) { lua_pushboolean(s, 0); return 1; }   // IVEngineClient::IsInGame, same call EngIn() makes (defined later, in luahost.inc)
    float cur[3] = {}; ((VF_t)VT(g_eng)[19])(g_eng, cur);   // GetViewAngles, same call view.angles() makes
    if (!std::isfinite(cur[0]) || !std::isfinite(cur[1]) || fabsf(cur[0]) > 360.f || fabsf(cur[1]) > 360.f) { lua_pushboolean(s, 0); return 1; }   // refuse unless the current value looks like a real angle, same check view.set_punch uses
    float v[3] = { p, y, r };
    bool ok = true; __try { ((SetViewAngles_t)VT(g_eng)[20])(g_eng, v); } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    lua_pushboolean(s, ok); return 1;
}
