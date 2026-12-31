// ui.inc — lets Lua scripts build real, interactive ImGui windows (menus, toggles, sliders), not just the
// static draw.* ESP overlay. Same reason as draw.inc, and same threading split, with one extra wrinkle ImGui
// widgets need that shapes don't: a RESULT (was the button clicked? what's the slider's new value?).
//
// Threading: Lua only ever runs on the game thread (see luahost.inc's header comment — this project is
// deliberate about that, and its own "Threads" debug tab exists specifically to verify FrameStageNotify and
// D3D9 Present are not silently assumed to be the same thread). So a script's ui.* calls, made from its
// on("frame", ...) callback, cannot synchronously get back "was this clicked" — the real ImGui::Button()
// call only happens later, on the render thread, inside the existing Present hook.
//
// The fix: a game-thread-only BUILD buffer plus a mutex-guarded COMMITTED queue, not (as a first version of
// this file had it) a single shared queue each ui.* call locked and pushed into individually. That first
// version had a real race: ImGui::Begin/End must always come in matched pairs in the SAME render pass — if
// the render thread's Present hook happened to grab the queue between, say, ui.begin() and ui.finish() (both
// separate locked pushes, with other widget calls possibly in between), it would see an unbalanced Begin
// with no matching End and ImGui asserts ("Missing End()!") — reproduced live, see Volt/docs/L4D2-references.md.
// Fix: ui.* calls append to g_uiBuild (no lock — only the game thread ever touches it, since Lua only runs
// there). Once per game-thread tick, after the "frame" event fires, CommitUiFrame() (called from LuaTick in
// luahost.inc) atomically replaces g_uiQ with the now-complete g_uiBuild under one lock — so the render
// thread only ever sees a fully-built, balanced command list for that tick, never a partial one.
//   - g_uiQ / g_uiMx: the committed queue the render thread reads (DrawQueuedUi(), every Present).
//   - g_uiResults: per-widget-id results from the LAST actual render pass (written by the render thread,
//     read by Lua). A script passes a stable string id for each widget (like ui.button("esp_toggle", "..."))
//     and gets back **last frame's** result — one frame of latency, same tradeoff `draw.*` doesn't have
//     because shapes don't need a result, only interactive widgets do. In practice, at 60+ fps this is not
//     perceptible for a checkbox or button; it would matter for something latency-sensitive, which this
//     isn't meant for.
//
// Nothing here reads or writes game memory — purely a UI/rendering feature. lua_State itself is never
// touched from the render thread: it only reads/writes the small POD queue and results map, both guarded by
// their own mutex.
#include <map>
#include "lua.h"
#include "lauxlib.h"

static const size_t kMaxUiCmds = 4096;
static const size_t kMaxUiWidgets = 512;   // distinct ids tracked in g_uiResults at once

struct UiCmd {
    enum Kind { Begin, End, Text, Separator, SameLine, Button, Checkbox, SliderFloat, SliderInt, InputText, Combo, Color, TextColored } kind;
    std::string id, label;
    float x = 0, y = 0, w = 0, h = 0;      // Begin: optional initial pos/size (0 = let ImGui decide)
    bool bvalue = false;                   // Checkbox: value to display this frame
    float fvalue = 0, fmin = 0, fmax = 1;  // SliderFloat
    int ivalue = 0, imin = 0, imax = 100;  // SliderInt (also the chosen item of a Combo)
    std::string sval, items;               // InputText: the text; Combo: items joined with '|'
    float col[3] = { 1, 1, 1 };            // Color / TextColored: 0..1
};
struct UiResult { std::string sval; bool schanged = false; float col[3] = { 1, 1, 1 }; bool cchanged = false; bool clicked = false; bool bvalue = false; bool bchanged = false; float fvalue = 0; bool fchanged = false; int ivalue = 0; bool ichanged = false; };

static std::mutex g_uiMx; static std::vector<UiCmd> g_uiQ; static std::map<std::string, UiResult> g_uiResults;
static std::vector<UiCmd> g_uiBuild;   // game-thread-only: no lock needed, only Lua (always the game thread) appends here
static int g_uiDepth = 0;              // open ui.begin()s not yet closed by ui.finish(), this tick

static bool PushUi(UiCmd&& c) { if (g_uiBuild.size() >= kMaxUiCmds) return false; g_uiBuild.push_back(std::move(c)); return true; }
static UiResult TakeResult(const std::string& id) {   // reads+clears the "changed" flags (edge-triggered: a click/change is consumed once)
    std::lock_guard<std::mutex> l(g_uiMx);
    auto it = g_uiResults.find(id); if (it == g_uiResults.end()) return {};
    UiResult r = it->second; it->second.clicked = false; it->second.schanged = false; it->second.cchanged = false; it->second.bchanged = false; it->second.fchanged = false; it->second.ichanged = false; return r;
}

// Called once per game-thread tick, after the "frame" event fires (see LuaTick in luahost.inc) — never from
// Lua directly. This is the only place g_uiQ (the committed, render-thread-visible queue) is written.
//
// Self-healing: a script that errors between ui.begin() and ui.finish() (a Lua runtime error aborts the rest
// of that callback, same as any other on("frame", ...) error — see LuaFire in luahost.inc) would otherwise
// leave g_uiBuild with an unmatched Begin. ImGui requires every Begin to have a matching End in the SAME
// render pass or it asserts ("Missing End()!"), exactly like the thread-race this file's header comment
// describes — just triggered by a script bug instead of a race. So: if g_uiDepth is still > 0 here, this
// tick's build was left unbalanced; auto-close it (push the missing End()s) rather than ever publish an
// unbalanced queue to the render thread.
static void CommitUiFrame() {
    if (g_uiDepth > 0) { Log("ui: %d window(s) left open (script error before ui.finish()?) — auto-closing", g_uiDepth); while (g_uiDepth > 0) { PushUi({ UiCmd::End, "", "" }); g_uiDepth--; } }
    g_uiDepth = 0;
    std::lock_guard<std::mutex> l(g_uiMx); g_uiQ = g_uiBuild;
}

static int L_ui_clear(lua_State*) { g_uiBuild.clear(); g_uiDepth = 0; return 0; }
static int L_ui_begin(lua_State* s) {
    size_t n; const char* id = luaL_checklstring(s, 1, &n); if (n == 0 || n > 64) return luaL_error(s, "id must be 1..64 characters");
    const char* title = luaL_checkstring(s, 2);
    UiCmd c; c.kind = UiCmd::Begin; c.id = id; c.label = title;
    c.x = (float)luaL_optnumber(s, 3, 0); c.y = (float)luaL_optnumber(s, 4, 0); c.w = (float)luaL_optnumber(s, 5, 0); c.h = (float)luaL_optnumber(s, 6, 0);
    PushUi(std::move(c)); g_uiDepth++; return 0;
}
static int L_ui_end(lua_State* s) {
    if (g_uiDepth <= 0) return luaL_error(s, "ui.finish() called without a matching ui.begin()");
    PushUi({ UiCmd::End, "", "" }); g_uiDepth--; return 0;
}
static int L_ui_text(lua_State* s) { size_t n; const char* t = luaL_checklstring(s, 1, &n); if (n > 512) return luaL_error(s, "text must be at most 512 characters"); UiCmd c; c.kind = UiCmd::Text; c.label = std::string(t, n); PushUi(std::move(c)); return 0; }
static int L_ui_separator(lua_State*) { PushUi({ UiCmd::Separator, "", "" }); return 0; }
static int L_ui_same_line(lua_State*) { PushUi({ UiCmd::SameLine, "", "" }); return 0; }

static int L_ui_button(lua_State* s) {
    size_t n; const char* id = luaL_checklstring(s, 1, &n); if (n == 0 || n > 64) return luaL_error(s, "id must be 1..64 characters");
    const char* label = luaL_checkstring(s, 2);
    UiCmd c; c.kind = UiCmd::Button; c.id = id; c.label = label; PushUi(std::move(c));
    lua_pushboolean(s, TakeResult(id).clicked); return 1;
}
static int L_ui_checkbox(lua_State* s) {
    size_t n; const char* id = luaL_checklstring(s, 1, &n); if (n == 0 || n > 64) return luaL_error(s, "id must be 1..64 characters");
    const char* label = luaL_checkstring(s, 2); bool cur = lua_toboolean(s, 3) != 0;
    UiResult r = TakeResult(id); bool eff = r.bchanged ? r.bvalue : cur;
    UiCmd c; c.kind = UiCmd::Checkbox; c.id = id; c.label = label; c.bvalue = eff; PushUi(std::move(c));
    lua_pushboolean(s, eff); return 1;
}
static int L_ui_slider_float(lua_State* s) {
    size_t n; const char* id = luaL_checklstring(s, 1, &n); if (n == 0 || n > 64) return luaL_error(s, "id must be 1..64 characters");
    const char* label = luaL_checkstring(s, 2); float cur = (float)luaL_checknumber(s, 3), mn = (float)luaL_checknumber(s, 4), mx = (float)luaL_checknumber(s, 5);
    if (!std::isfinite(cur) || !std::isfinite(mn) || !std::isfinite(mx) || mn >= mx) return luaL_error(s, "min must be < max, and all values finite");
    UiResult r = TakeResult(id); float eff = r.fchanged ? r.fvalue : cur; if (eff < mn) eff = mn; if (eff > mx) eff = mx;
    UiCmd c; c.kind = UiCmd::SliderFloat; c.id = id; c.label = label; c.fvalue = eff; c.fmin = mn; c.fmax = mx; PushUi(std::move(c));
    lua_pushnumber(s, eff); return 1;
}
static int L_ui_slider_int(lua_State* s) {
    size_t n; const char* id = luaL_checklstring(s, 1, &n); if (n == 0 || n > 64) return luaL_error(s, "id must be 1..64 characters");
    const char* label = luaL_checkstring(s, 2); int cur = (int)luaL_checkinteger(s, 3), mn = (int)luaL_checkinteger(s, 4), mx = (int)luaL_checkinteger(s, 5);
    if (mn >= mx) return luaL_error(s, "min must be < max");
    UiResult r = TakeResult(id); int eff = r.ichanged ? r.ivalue : cur; if (eff < mn) eff = mn; if (eff > mx) eff = mx;
    UiCmd c; c.kind = UiCmd::SliderInt; c.id = id; c.label = label; c.ivalue = eff; c.imin = mn; c.imax = mx; PushUi(std::move(c));
    lua_pushinteger(s, eff); return 1;
}

static int L_ui_input_text(lua_State* s) {   // ui.input_text(id, label, value[, maxlen]) -> string
    size_t n; const char* id = luaL_checklstring(s, 1, &n); if (n == 0 || n > 64) return luaL_error(s, "id must be 1..64 characters");
    const char* label = luaL_checkstring(s, 2); size_t vl; const char* v = luaL_checklstring(s, 3, &vl); int mx = (int)luaL_optinteger(s, 4, 128); if (mx < 1) mx = 1; if (mx > 256) mx = 256;
    std::string cur(v, vl); if ((int)cur.size() > mx) cur.resize(mx);
    UiResult r = TakeResult(id); std::string eff = r.schanged ? r.sval : cur;
    UiCmd c; c.kind = UiCmd::InputText; c.id = id; c.label = label; c.sval = eff; c.imax = mx; PushUi(std::move(c));
    lua_pushlstring(s, eff.data(), eff.size()); return 1;
}
static int L_ui_combo(lua_State* s) {   // ui.combo(id, label, index, "a|b|c") -> index (1-based)
    size_t n; const char* id = luaL_checklstring(s, 1, &n); if (n == 0 || n > 64) return luaL_error(s, "id must be 1..64 characters");
    const char* label = luaL_checkstring(s, 2); int cur = (int)luaL_checkinteger(s, 3); const char* items = luaL_checkstring(s, 4);
    UiResult r = TakeResult(id); int eff = r.ichanged ? r.ivalue : cur;
    UiCmd c; c.kind = UiCmd::Combo; c.id = id; c.label = label; c.items = items; c.ivalue = eff; PushUi(std::move(c));
    lua_pushinteger(s, eff); return 1;
}
static int L_ui_color(lua_State* s) {   // ui.color(id, label, r, g, b) (0..255) -> r, g, b
    size_t n; const char* id = luaL_checklstring(s, 1, &n); if (n == 0 || n > 64) return luaL_error(s, "id must be 1..64 characters");
    const char* label = luaL_checkstring(s, 2); float cur[3]; for (int i = 0; i < 3; i++) { cur[i] = (float)luaL_checknumber(s, 3 + i); if (!std::isfinite(cur[i])) cur[i] = 0; if (cur[i] < 0) cur[i] = 0; if (cur[i] > 255) cur[i] = 255; cur[i] /= 255.f; }
    UiResult r = TakeResult(id); UiCmd c; c.kind = UiCmd::Color; c.id = id; c.label = label;
    for (int i = 0; i < 3; i++) c.col[i] = r.cchanged ? r.col[i] : cur[i];
    for (int i = 0; i < 3; i++) lua_pushinteger(s, (lua_Integer)(c.col[i] * 255.f + 0.5f));
    PushUi(std::move(c)); return 3;
}
static int L_ui_text_colored(lua_State* s) {   // ui.text_colored(text, r, g, b)
    size_t n; const char* t = luaL_checklstring(s, 1, &n); if (n > 512) return luaL_error(s, "text must be at most 512 characters");
    UiCmd c; c.kind = UiCmd::TextColored; c.label = std::string(t, n); for (int i = 0; i < 3; i++) c.col[i] = (float)luaL_optnumber(s, 2 + i, 255) / 255.f; PushUi(std::move(c)); return 0;
}

// Called from the render thread (DrawMenu(), alongside DrawQueuedShapes()) — never from Lua. Actually calls
// ImGui, so real interaction (hover/click/drag) happens here; results are written back for Lua to pick up
// next game-thread frame via TakeResult() above.
static void DrawQueuedUi() {
    std::vector<UiCmd> q; { std::lock_guard<std::mutex> l(g_uiMx); q = g_uiQ; }
    if (q.empty()) return;
    std::map<std::string, UiResult> results;   // built fresh each frame; ids a script stopped sending just age out
    bool open = true;
    for (auto& c : q) {
        switch (c.kind) {
            case UiCmd::Begin: {
                if (c.w > 0 && c.h > 0) ImGui::SetNextWindowSize(ImVec2(c.w, c.h), ImGuiCond_FirstUseEver);
                if (c.x != 0 || c.y != 0) ImGui::SetNextWindowPos(ImVec2(c.x, c.y), ImGuiCond_FirstUseEver);
                open = ImGui::Begin((c.label + "##" + c.id).c_str());
                break;
            }
            case UiCmd::End: ImGui::End(); open = true; break;
            case UiCmd::Text: if (open) ImGui::TextWrapped("%s", c.label.c_str()); break;
            case UiCmd::Separator: if (open) ImGui::Separator(); break;
            case UiCmd::SameLine: if (open) ImGui::SameLine(); break;
            case UiCmd::Button: if (open) { bool clicked = ImGui::Button((c.label + "##" + c.id).c_str()); if (clicked) results[c.id].clicked = true; } break;
            case UiCmd::Checkbox: if (open) { bool v = c.bvalue; if (ImGui::Checkbox((c.label + "##" + c.id).c_str(), &v)) { results[c.id].bvalue = v; results[c.id].bchanged = true; } } break;
            case UiCmd::SliderFloat: if (open) { float v = c.fvalue; if (ImGui::SliderFloat((c.label + "##" + c.id).c_str(), &v, c.fmin, c.fmax)) { results[c.id].fvalue = v; results[c.id].fchanged = true; } } break;
            case UiCmd::SliderInt: if (open) { int v = c.ivalue; if (ImGui::SliderInt((c.label + "##" + c.id).c_str(), &v, c.imin, c.imax)) { results[c.id].ivalue = v; results[c.id].ichanged = true; } } break;
            case UiCmd::InputText: if (open) {
                static std::map<std::string, std::string> store; static std::map<std::string, bool> active;
                std::string& buf = store[c.id]; if (!active[c.id]) buf = c.sval; buf.resize(c.imax + 1); buf.resize(strlen(buf.c_str()));   // while the box is being edited the render thread keeps its own text (the Lua value lags a frame)
                char tmp[260]; strncpy_s(tmp, buf.c_str(), _TRUNCATE);
                ImGui::TextUnformatted(c.label.c_str()); ImGui::SetNextItemWidth(-1);
                bool ch = ImGui::InputText(("##" + c.id).c_str(), tmp, c.imax + 1); active[c.id] = ImGui::IsItemActive(); buf = tmp;
                if (ch) { results[c.id].sval = buf; results[c.id].schanged = true; }
            } break;
            case UiCmd::Combo: if (open) {
                std::vector<std::string> it; { size_t a = 0; while (true) { size_t b = c.items.find('|', a); it.push_back(c.items.substr(a, b == std::string::npos ? b : b - a)); if (b == std::string::npos) break; a = b + 1; } }
                int cur = c.ivalue; if (cur < 1) cur = 1; if (cur > (int)it.size()) cur = (int)it.size();
                ImGui::SetNextItemWidth(160.f);
                if (ImGui::BeginCombo((c.label + "##" + c.id).c_str(), it[cur - 1].c_str())) {
                    for (int i = 0; i < (int)it.size(); i++) { bool sel = i + 1 == cur; if (ImGui::Selectable((it[i] + "##" + c.id + std::to_string(i)).c_str(), sel)) { results[c.id].ivalue = i + 1; results[c.id].ichanged = true; } if (sel) ImGui::SetItemDefaultFocus(); }
                    ImGui::EndCombo();
                }
            } break;
            case UiCmd::Color: if (open) { float v[3] = { c.col[0], c.col[1], c.col[2] }; if (ImGui::ColorEdit3((c.label + "##" + c.id).c_str(), v, ImGuiColorEditFlags_NoInputs)) { for (int i = 0; i < 3; i++) results[c.id].col[i] = v[i]; results[c.id].cchanged = true; } } break;
            case UiCmd::TextColored: if (open) ImGui::TextColored(ImVec4(c.col[0], c.col[1], c.col[2], 1), "%s", c.label.c_str()); break;
        }
    }
    std::lock_guard<std::mutex> l(g_uiMx);
    if (g_uiResults.size() > kMaxUiWidgets) g_uiResults.clear();   // a script cycling unique ids every frame would otherwise grow this forever
    for (auto& kv : results) g_uiResults[kv.first] = kv.second;    // merge in: a widget not drawn this frame keeps its last known result until read
}
