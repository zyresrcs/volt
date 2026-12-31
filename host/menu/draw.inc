// draw.inc — lets Lua scripts queue 2D screen-space drawing (ESP boxes/lines/text/circles), rendered every
// frame through the menu's EXISTING ImGui + D3D9 Present hook (see DrawMenu()'s GetBackgroundDrawList() use
// for the W2S debug markers — this reuses that same call, just fed by a Lua-filled queue instead of a fixed
// C++ struct). Nothing here reads or writes game memory; it only draws, using coordinates the script already
// computed (typically via ent.origin + view.w2s). Pure client-side, works against any server.
//
// Threading: scripts fill a game-thread-only BUILD buffer (no lock — only Lua, always on the game thread,
// touches it); once per tick, after "frame" fires, CommitDrawFrame() (called from LuaTick in luahost.inc)
// atomically publishes it to the committed queue the render thread reads every Present. This is the same
// fix ui.inc needed after a live crash: an earlier version of this file had each draw.* call lock and push
// straight into the shared queue, which meant the render thread could grab a half-built frame's worth of
// shapes (cosmetic flicker here, not a crash — shapes have no pairing invariant — but inconsistent with
// ui.inc's fix and worth matching). A script is expected to call draw.clear() once at the top of its
// on("frame", ...) callback and then push this frame's shapes — the queue is NOT auto-cleared, so a script
// that forgets draw.clear() will pile up shapes forever (capped at kMaxDrawCmds to bound memory/draw cost
// either way).
//
// Included BEFORE luahost.inc (see menu.cpp), same reason as entsv.inc: its L_draw_* functions must exist
// when luahost.inc's LuaInit() registers them. Lua headers included directly here for the same reason.
#include "lua.h"
#include "lauxlib.h"

struct DrawCmd {
    // Esp / WLine / WText / WCircle are WORLD-anchored: they are projected on the render thread with the view matrix of the frame being presented, so they stay glued
    // to the world while the camera turns (view.w2s read in a frame callback is one frame old and makes shapes trail the camera).
    enum Kind { Box, BoxFilled, Line, Circle, Text, Esp, WLine, WText, WCircle } kind;
    float x1, y1, x2, y2; // circle: x1,y1=center, x2=radius.  World kinds: x1,y1,z = position; WLine: x2,y2,h = second point; WText: x2,y2 = pixel offset; WCircle: x2 = radius
    unsigned col;          // 0xAABBGGRR (ImGui's packed order, see IM_COL32)
    std::string text;      // Text, WText; Esp: the name
    float z = 0, h = 0, f = 0; int flags = 0; std::string text2;   // Esp: z = feet, h = height, f = health fraction 0..1, flags 1 box 2 health bar 4 name 8 text2 under the box 16 snapline; text2 = the line under the box
};
static std::mutex g_drawMx; static std::vector<DrawCmd> g_drawQ;
static std::vector<DrawCmd> g_drawBuild;   // game-thread-only: no lock needed, only Lua appends here
static const size_t kMaxDrawCmds = 8192;

static unsigned PackColor(lua_State* s, int base) {
    auto chan = [&](int i) -> int { int v = (int)luaL_checkinteger(s, base + i); return v < 0 ? 0 : v > 255 ? 255 : v; };
    int r = chan(0), g = chan(1), b = chan(2), a = (int)luaL_optinteger(s, base + 3, 255); if (a < 0) a = 0; if (a > 255) a = 255;
    return IM_COL32(r, g, b, a);
}
static bool PushCmd(DrawCmd&& c) {
    if (g_drawBuild.size() >= kMaxDrawCmds) return false;
    g_drawBuild.push_back(std::move(c)); return true;
}
static bool FiniteXY(float a, float b) { return std::isfinite(a) && std::isfinite(b); }

// Called once per game-thread tick, after "frame" fires (see LuaTick in luahost.inc) — never from Lua.
static void CommitDrawFrame() { std::lock_guard<std::mutex> l(g_drawMx); g_drawQ = g_drawBuild; }

static int L_draw_clear(lua_State*) { g_drawBuild.clear(); return 0; }
static int L_draw_box(lua_State* s) {
    float x1 = (float)luaL_checknumber(s, 1), y1 = (float)luaL_checknumber(s, 2), x2 = (float)luaL_checknumber(s, 3), y2 = (float)luaL_checknumber(s, 4);
    if (!FiniteXY(x1, y1) || !FiniteXY(x2, y2)) return luaL_error(s, "coordinates must be finite");
    lua_pushboolean(s, PushCmd({ DrawCmd::Box, x1, y1, x2, y2, PackColor(s, 5), "" })); return 1;
}
static int L_draw_box_filled(lua_State* s) {
    float x1 = (float)luaL_checknumber(s, 1), y1 = (float)luaL_checknumber(s, 2), x2 = (float)luaL_checknumber(s, 3), y2 = (float)luaL_checknumber(s, 4);
    if (!FiniteXY(x1, y1) || !FiniteXY(x2, y2)) return luaL_error(s, "coordinates must be finite");
    lua_pushboolean(s, PushCmd({ DrawCmd::BoxFilled, x1, y1, x2, y2, PackColor(s, 5), "" })); return 1;
}
static int L_draw_line(lua_State* s) {
    float x1 = (float)luaL_checknumber(s, 1), y1 = (float)luaL_checknumber(s, 2), x2 = (float)luaL_checknumber(s, 3), y2 = (float)luaL_checknumber(s, 4);
    if (!FiniteXY(x1, y1) || !FiniteXY(x2, y2)) return luaL_error(s, "coordinates must be finite");
    lua_pushboolean(s, PushCmd({ DrawCmd::Line, x1, y1, x2, y2, PackColor(s, 5), "" })); return 1;
}
static int L_draw_circle(lua_State* s) {
    float x = (float)luaL_checknumber(s, 1), y = (float)luaL_checknumber(s, 2), r = (float)luaL_checknumber(s, 3);
    if (!FiniteXY(x, y) || !std::isfinite(r) || r < 0.f || r > 4000.f) return luaL_error(s, "center must be finite and radius within 0..4000");
    lua_pushboolean(s, PushCmd({ DrawCmd::Circle, x, y, r, 0, PackColor(s, 4), "" })); return 1;
}
static int L_draw_text(lua_State* s) {
    float x = (float)luaL_checknumber(s, 1), y = (float)luaL_checknumber(s, 2);
    if (!FiniteXY(x, y)) return luaL_error(s, "coordinates must be finite");
    size_t n; const char* t = luaL_checklstring(s, 3, &n); if (n > 256) return luaL_error(s, "text must be at most 256 characters");
    lua_pushboolean(s, PushCmd({ DrawCmd::Text, x, y, 0, 0, PackColor(s, 4), std::string(t, n) })); return 1;
}


static int L_draw_esp(lua_State* s) {   // draw.esp(x, y, z, height, r, g, b, flags[, name[, health 0..1[, under_text[, a]]]]) — a box + bar + labels anchored to the world position of the feet
    float x = (float)luaL_checknumber(s, 1), y = (float)luaL_checknumber(s, 2), z = (float)luaL_checknumber(s, 3), h = (float)luaL_checknumber(s, 4);
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || !std::isfinite(h) || h <= 0.f || h > 1000.f) return luaL_error(s, "position must be finite and height within 0..1000");
    int fl = (int)luaL_checkinteger(s, 8); size_t n1 = 0, n2 = 0; const char* name = luaL_optlstring(s, 9, "", &n1); float hp = (float)luaL_optnumber(s, 10, 1.0); const char* under = luaL_optlstring(s, 11, "", &n2);
    if (n1 > 80 || n2 > 80) return luaL_error(s, "labels must be at most 80 characters");
    int r = (int)luaL_checkinteger(s, 5), g = (int)luaL_checkinteger(s, 6), b = (int)luaL_checkinteger(s, 7), a = (int)luaL_optinteger(s, 12, 255);
    auto cl = [](int v) { return v < 0 ? 0 : v > 255 ? 255 : v; };
    DrawCmd c{ DrawCmd::Esp, x, y, 0, 0, IM_COL32(cl(r), cl(g), cl(b), cl(a)), std::string(name, n1) }; c.z = z; c.h = h; c.f = hp < 0 ? 0 : hp > 1 ? 1 : hp; c.flags = fl; c.text2 = std::string(under, n2);
    lua_pushboolean(s, PushCmd(std::move(c))); return 1;
}
static int L_draw_world_line(lua_State* s) {   // draw.world_line(x1,y1,z1, x2,y2,z2, r,g,b[,a])
    float v[6]; for (int i = 0; i < 6; i++) { v[i] = (float)luaL_checknumber(s, 1 + i); if (!std::isfinite(v[i])) return luaL_error(s, "coordinates must be finite"); }
    DrawCmd c{ DrawCmd::WLine, v[0], v[1], v[3], v[4], PackColor(s, 7), "" }; c.z = v[2]; c.h = v[5]; lua_pushboolean(s, PushCmd(std::move(c))); return 1;
}
static int L_draw_world_text(lua_State* s) {   // draw.world_text(x,y,z, text, r,g,b[,a [, dx, dy]]) — dx, dy = pixel offset from the projected point
    float x = (float)luaL_checknumber(s, 1), y = (float)luaL_checknumber(s, 2), z = (float)luaL_checknumber(s, 3); size_t n; const char* t = luaL_checklstring(s, 4, &n);
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || n > 256) return luaL_error(s, "finite position and text of at most 256 characters");
    DrawCmd c{ DrawCmd::WText, x, y, (float)luaL_optnumber(s, 9, 0), (float)luaL_optnumber(s, 10, 0), PackColor(s, 5), std::string(t, n) }; c.z = z; lua_pushboolean(s, PushCmd(std::move(c))); return 1;
}
static int L_draw_world_circle(lua_State* s) {   // draw.world_circle(x,y,z, radius_px, r,g,b[,a])
    float x = (float)luaL_checknumber(s, 1), y = (float)luaL_checknumber(s, 2), z = (float)luaL_checknumber(s, 3), rad = (float)luaL_checknumber(s, 4);
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || !std::isfinite(rad) || rad < 0 || rad > 4000) return luaL_error(s, "finite position and radius within 0..4000");
    DrawCmd c{ DrawCmd::WCircle, x, y, rad, 0, PackColor(s, 5), "" }; c.z = z; lua_pushboolean(s, PushCmd(std::move(c))); return 1;
}

// Called from the render thread (DrawMenu(), alongside the existing W2S marker drawing) — never from Lua.
static void DrawQueuedShapes() {
    std::vector<DrawCmd> q; { std::lock_guard<std::mutex> l(g_drawMx); q = g_drawQ; }
    if (q.empty()) return;
    auto* dl = ImGui::GetBackgroundDrawList();
    ImVec2 ds = ImGui::GetIO().DisplaySize; float M[16]; bool haveM = false;
    for (auto& c : q) if (c.kind >= DrawCmd::Esp) { haveM = SafeRead((void*)(g_en + 0x601F9C), M, sizeof M); break; }   // the matrix of the frame that is being presented
    auto proj = [&](float x, float y, float z, ImVec2* o) { float p[3] = { x, y, z }; return haveM && Project(M, p, ds.x, ds.y, o); };
    for (auto& c : q) {
        switch (c.kind) {
            case DrawCmd::Esp: {
                ImVec2 f, hd; if (!proj(c.x1, c.y1, c.z, &f) || !proj(c.x1, c.y1, c.z + c.h, &hd)) break;
                float top = f.y < hd.y ? f.y : hd.y, bot = f.y < hd.y ? hd.y : f.y, hw = (bot - top) * 0.28f, cx = hd.x;
                unsigned col = c.col, back = IM_COL32(0, 0, 0, 160);
                if (c.flags & 1) { dl->AddRect(ImVec2(cx - hw, top), ImVec2(cx + hw, bot), col); }
                if (c.flags & 2) { float fr = c.f, hgt = bot - top; dl->AddRectFilled(ImVec2(cx - hw - 5, top), ImVec2(cx - hw - 2, bot), back);
                    dl->AddRectFilled(ImVec2(cx - hw - 5, bot - hgt * fr), ImVec2(cx - hw - 2, bot), IM_COL32((int)(255 * (1 - fr)), (int)(255 * fr), 0, 255)); }
                if ((c.flags & 4) && !c.text.empty()) dl->AddText(ImVec2(cx - hw, top - 14), col, c.text.c_str());
                if ((c.flags & 8) && !c.text2.empty()) dl->AddText(ImVec2(cx - hw, bot + 2), col, c.text2.c_str());
                if (c.flags & 16) dl->AddLine(ImVec2(ds.x * 0.5f, ds.y), ImVec2(cx, bot), (col & 0x00FFFFFF) | 0x78000000);
                break; }
            case DrawCmd::WLine: { ImVec2 a, b; if (proj(c.x1, c.y1, c.z, &a) && proj(c.x2, c.y2, c.h, &b)) dl->AddLine(a, b, c.col); break; }
            case DrawCmd::WText: { ImVec2 a; if (proj(c.x1, c.y1, c.z, &a)) dl->AddText(ImVec2(a.x + c.x2, a.y + c.y2), c.col, c.text.c_str()); break; }
            case DrawCmd::WCircle: { ImVec2 a; if (proj(c.x1, c.y1, c.z, &a)) dl->AddCircle(a, c.x2, c.col); break; }
            case DrawCmd::Box:       dl->AddRect(ImVec2(c.x1, c.y1), ImVec2(c.x2, c.y2), c.col); break;
            case DrawCmd::BoxFilled: dl->AddRectFilled(ImVec2(c.x1, c.y1), ImVec2(c.x2, c.y2), c.col); break;
            case DrawCmd::Line:      dl->AddLine(ImVec2(c.x1, c.y1), ImVec2(c.x2, c.y2), c.col); break;
            case DrawCmd::Circle:    dl->AddCircle(ImVec2(c.x1, c.y1), c.x2, c.col); break;
            case DrawCmd::Text:      dl->AddText(ImVec2(c.x1, c.y1), c.col, c.text.c_str()); break;
        }
    }
}
