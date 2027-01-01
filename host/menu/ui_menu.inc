// ui_menu.inc — the Volt menu (included by menu.cpp right before DrawMenu). Only presentation: every number it shows comes from the same snapshots the old test bench used.
// Look = the Volt app's own theme (src/styles.css): flat #0f0f0f panel, ALL text rgb(100,100,100) except what is active, hairlines rgba(255,255,255,.07), fills rgba(255,255,255,.05),
// 6-8 px radii, the bolt with its bottom half white and its top half grey. No accent colours, no boxed cards, no decorative icons. The whole game frame behind it is blurred.
//   * a blurred copy of the game frame behind the panel (the backbuffer is copied into three render targets at 1/4, 1/8 and 1/16 size with bilinear StretchRect, the smallest one is
//     stretched back over the panel: a cheap but real blur), a dark tint, rounded corners and a thin border
//   * the Volt bolt (the two paths of the app's title-bar SVG) drawn as vector shapes, no image file needed
//   * a sidebar (CHECKS: Status, Game, Threads / LEVELS: Levels / COMMON: Log, About), a search box that filters rows, cards with rows, PASS/FAIL pills, animated toggles
// The default ImGui style is also rounded here, so the windows scripts open with ui.* match.

// ---------------- blur ----------------
// A real blur, not a shrink-and-stretch: the backbuffer is copied to 1/4 size, then 1/8 size, and four Kawase passes run on the 1/8 targets (each pass draws the previous
// image four times, shifted diagonally by a growing number of texels, each with alpha 0.25 and additive blending, which averages 4 bilinear taps = 16 texels). The result is stretched
// over the whole screen with bilinear filtering, so there are no blocks. All device state the passes touch is captured in a state block first and restored after.
static IDirect3DTexture9* g_blurTex[3]; static IDirect3DSurface9* g_blurSurf[3]; static int g_blurW, g_blurH; static IDirect3DTexture9* g_blurFinal = nullptr;
static void BlurRelease() { for (int i = 0; i < 3; i++) { if (g_blurSurf[i]) { g_blurSurf[i]->Release(); g_blurSurf[i] = nullptr; } if (g_blurTex[i]) { g_blurTex[i]->Release(); g_blurTex[i] = nullptr; } } g_blurW = g_blurH = 0; g_blurFinal = nullptr; }
static bool BlurEnsure(IDirect3DDevice9* dev, int w, int h, D3DFORMAT fmt) {
    if (g_blurTex[2] && g_blurW == w && g_blurH == h) return true;
    BlurRelease(); static const int div[3] = { 2, 2, 2 };   // blur passes run at 1/4 size (1/8 was too soft: shapes vanished)
    for (int i = 0; i < 3; i++) {
        int tw = w / div[i] > 8 ? w / div[i] : 8, th = h / div[i] > 8 ? h / div[i] : 8;
        if (FAILED(dev->CreateTexture(tw, th, 1, D3DUSAGE_RENDERTARGET, fmt, D3DPOOL_DEFAULT, &g_blurTex[i], nullptr)) || !g_blurTex[i] || FAILED(g_blurTex[i]->GetSurfaceLevel(0, &g_blurSurf[i]))) { BlurRelease(); return false; }
    }
    g_blurW = w; g_blurH = h; Log("blur targets created for %dx%d", w, h); return true;
}
struct BlurVtx { float x, y, z, rhw, u, v; };
static void BlurPass(IDirect3DDevice9* dev, IDirect3DTexture9* src, IDirect3DSurface9* dst, int sw, int sh, int dw, int dh, float off, bool bright) {
    dev->SetRenderTarget(0, dst); D3DVIEWPORT9 vp = { 0, 0, (DWORD)dw, (DWORD)dh, 0.f, 1.f }; dev->SetViewport(&vp); dev->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_ARGB(255, 0, 0, 0), 1.f, 0);
    if (bright) { dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE2X); dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE); dev->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_TFACTOR); dev->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(64, 255, 255, 255)); }   // last pass: tex * 1.0 * 2 = 2x brighter, a dark scene stays readable
    else { dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); dev->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(64, 255, 255, 255)); }
    dev->SetTexture(0, src); static const float dx[4] = { -1, 1, -1, 1 }, dy[4] = { -1, -1, 1, 1 };
    for (int k = 0; k < 4; k++) {
        float ou = dx[k] * off / (float)sw, ov = dy[k] * off / (float)sh;
        BlurVtx v[4] = { { -0.5f, -0.5f, 0, 1, 0 + ou, 0 + ov }, { dw - 0.5f, -0.5f, 0, 1, 1 + ou, 0 + ov }, { -0.5f, dh - 0.5f, 0, 1, 0 + ou, 1 + ov }, { dw - 0.5f, dh - 0.5f, 0, 1, 1 + ou, 1 + ov } };
        dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, sizeof(BlurVtx));
    }
}
static void BlurCapture(IDirect3DDevice9* dev, IDirect3DSurface9* bb, const D3DSURFACE_DESC& bd) {
    if (!g_blurEnabled) { g_blurFinal = nullptr; return; }
    if (!bb || bd.Width < 100 || !BlurEnsure(dev, (int)bd.Width, (int)bd.Height, bd.Format)) return;
    HRESULT h1 = dev->StretchRect(bb, nullptr, g_blurSurf[0], nullptr, D3DTEXF_LINEAR);
    if (FAILED(h1)) { static int n; if (n++ < 3) Log("blur: StretchRect from the backbuffer failed %#lx", (unsigned long)h1); BlurRelease(); return; }
    dev->StretchRect(g_blurSurf[0], nullptr, g_blurSurf[1], nullptr, D3DTEXF_LINEAR);
    IDirect3DStateBlock9* sb = nullptr; if (FAILED(dev->CreateStateBlock(D3DSBT_ALL, &sb)) || !sb) return; if (FAILED(sb->Capture())) { sb->Release(); return; }   // Capture() after CreateStateBlock: without it Apply() restores stale values (ImGui's own backend does the same, see its #3857)     // everything the passes change, put back afterwards
    IDirect3DSurface9* rt0 = nullptr; dev->GetRenderTarget(0, &rt0);
    if (SUCCEEDED(dev->BeginScene())) {
        dev->SetPixelShader(nullptr); dev->SetVertexShader(nullptr); dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
        dev->SetRenderState(D3DRS_ZENABLE, FALSE); dev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE); dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); dev->SetRenderState(D3DRS_LIGHTING, FALSE);
        dev->SetRenderState(D3DRS_FOGENABLE, FALSE); dev->SetRenderState(D3DRS_STENCILENABLE, FALSE); dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE); dev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
        dev->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF); dev->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE); dev->SetRenderState(D3DRS_CLIPPING, TRUE); dev->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); dev->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD); dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
        dev->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(64, 255, 255, 255));                              // alpha 0.25: four taps sum to 1
        dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TFACTOR);
        dev->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE); dev->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0); dev->SetTextureStageState(0, D3DTSS_RESULTARG, D3DTA_CURRENT);
        dev->SetRenderState(D3DRS_CLIPPLANEENABLE, 0); dev->SetRenderState(D3DRS_SHADEMODE, D3DSHADE_GOURAUD); dev->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID); dev->SetRenderState(D3DRS_SPECULARENABLE, FALSE);
        dev->SetRenderState(D3DRS_DEPTHBIAS, 0); dev->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS, 0); dev->SetRenderState(D3DRS_MULTISAMPLEANTIALIAS, FALSE); dev->SetRenderState(D3DRS_COLORWRITEENABLE1, 0xF);
        dev->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE); dev->SetSamplerState(0, D3DSAMP_MAXMIPLEVEL, 0); dev->SetSamplerState(0, D3DSAMP_MIPMAPLODBIAS, 0);
        for (int st = 1; st < 8; st++) { dev->SetTexture(st, nullptr); dev->SetTextureStageState(st, D3DTSS_COLOROP, D3DTOP_DISABLE); dev->SetTextureStageState(st, D3DTSS_ALPHAOP, D3DTOP_DISABLE); }
        dev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR); dev->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR); dev->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        dev->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); dev->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        D3DSURFACE_DESC cd = {}; g_blurSurf[1]->GetDesc(&cd); int cw = (int)cd.Width, ch = (int)cd.Height;
        const float offs[4] = { g_blurAmount, 2 * g_blurAmount, 3 * g_blurAmount, 4 * g_blurAmount };                                                 // Kawase: growing diagonal offsets (small: shapes stay recognisable)
        IDirect3DTexture9* tex[2] = { g_blurTex[1], g_blurTex[2] }; IDirect3DSurface9* sf[2] = { g_blurSurf[1], g_blurSurf[2] }; int cur = 0;
        for (int i = 0; i < 4; i++) { BlurPass(dev, tex[cur], sf[cur ^ 1], cw, ch, cw, ch, offs[i], false); cur ^= 1; }
        g_blurFinal = tex[cur]; dev->SetTexture(0, nullptr); dev->EndScene();
    }
    if (rt0) { dev->SetRenderTarget(0, rt0); rt0->Release(); }
    sb->Apply(); sb->Release();
}

// ---------------- the Volt bolt (title-bar SVG of the app, viewBox 88 54 224 292) ----------------
struct VPath { std::vector<ImVec2> p; ImVec2 cur; float ox, oy, s;
    ImVec2 T(float x, float y) const { return ImVec2(ox + (x - 88.f) * s, oy + (y - 54.f) * s); }
    void M(float x, float y) { p.clear(); cur = ImVec2(x, y); p.push_back(T(x, y)); }
    void L(float x, float y) { cur = ImVec2(x, y); p.push_back(T(x, y)); }
    void C(float x1, float y1, float x2, float y2, float x, float y) { for (int i = 1; i <= 6; i++) { float t = i / 6.f, u = 1 - t;
            float bx = u * u * u * cur.x + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t * x, by = u * u * u * cur.y + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t * y; p.push_back(T(bx, by)); } cur = ImVec2(x, y); } };
static void DrawVoltIcon(ImDrawList* dl, ImVec2 pos, float height, ImU32 colBottom, ImU32 colTop) {
    VPath v; v.ox = pos.x; v.oy = pos.y; v.s = height / 292.f;
    v.M(220.22f, 262.801f); v.C(221.805f, 266.569f, 217.385f, 270.008f, 214.123f, 267.545f); v.L(173.837f, 237.126f); v.C(172.018f, 235.753f, 169.422f, 236.174f, 168.13f, 238.052f);
    v.L(98.1015f, 339.881f); v.C(95.4433f, 343.746f, 89.4502f, 340.668f, 91.0435f, 336.256f); v.L(161.505f, 141.132f); v.C(162.742f, 137.706f, 167.542f, 137.582f, 168.954f, 140.939f);
    dl->AddConcavePolyFilled(v.p.data(), (int)v.p.size(), colBottom);
    v.M(175.952f, 138.528f); v.C(174.32f, 134.791f, 178.672f, 131.294f, 181.97f, 133.693f); v.L(223.448f, 163.859f); v.C(225.254f, 165.172f, 227.785f, 164.752f, 229.071f, 162.927f);
    v.L(302.095f, 59.2377f); v.C(304.787f, 55.4157f, 310.728f, 58.525f, 309.122f, 62.9151f); v.L(236.786f, 260.652f); v.C(235.546f, 264.041f, 230.807f, 264.185f, 229.364f, 260.878f);
    dl->AddConcavePolyFilled(v.p.data(), (int)v.p.size(), colTop);
}

// ---------------- look ----------------
static const ImU32 C_BG = IM_COL32(15, 15, 15, 255), C_LABEL = IM_COL32(100, 100, 100, 255), C_VALUE = IM_COL32(190, 190, 190, 255), C_ACTIVE = IM_COL32(235, 235, 235, 255);
static const ImU32 C_LINE = IM_COL32(255, 255, 255, 18), C_FILL = IM_COL32(255, 255, 255, 13), C_FILL2 = IM_COL32(255, 255, 255, 23);
static const ImU32 C_BLUE = IM_COL32(90, 160, 255, 255), C_GREEN = IM_COL32(80, 200, 120, 255), C_RED = IM_COL32(235, 95, 95, 255), C_AMBER = IM_COL32(230, 170, 70, 255);
static ImFont* g_fontBold = nullptr; static char g_search[64];
static bool Match(const char* s) { if (!g_search[0]) return true; if (!s) return false; std::string a = s, b = g_search; for (auto& c : a) c = (char)tolower((unsigned char)c); for (auto& c : b) c = (char)tolower((unsigned char)c); return a.find(b) != std::string::npos; }
static ImU32 Alpha(ImU32 c, int a) { return (c & 0x00FFFFFF) | ((ImU32)a << 24); }
static ImU32 Lerp32(ImU32 a, ImU32 b, float t) { auto ch = [&](int s) { float x = (float)((a >> s) & 255), y = (float)((b >> s) & 255); return (ImU32)(x + (y - x) * t) << s; }; return ch(0) | ch(8) | ch(16) | ch(24); }

// the whole game frame, blurred, behind everything (called first in DrawMenu so scripts' shapes stay on top of it)
static void DrawBlurBackdrop(ImGuiIO& io) {
    ImDrawList* bg = ImGui::GetBackgroundDrawList(); if (io.DisplaySize.x < 2) return;
    if (g_blurFinal) bg->AddImage(ImTextureRef((ImTextureID)(intptr_t)g_blurFinal), ImVec2(0, 0), io.DisplaySize, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 255));
    bg->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, g_blurFinal ? 0 : 190));
}
static bool Toggle(const char* id, bool* v) {
    ImGui::PushID(id); ImVec2 p = ImGui::GetCursorScreenPos(); const float w = 32, h = 16; ImGui::InvisibleButton("t", ImVec2(w, h)); bool clicked = ImGui::IsItemClicked(); if (clicked) *v = !*v;
    ImGuiStorage* st = ImGui::GetStateStorage(); ImGuiID key = ImGui::GetID("anim"); float t = st->GetFloat(key, *v ? 1.f : 0.f), target = *v ? 1.f : 0.f;
    float k = ImGui::GetIO().DeltaTime * 16.f; t += (target - t) * (k > 1.f ? 1.f : k); st->SetFloat(key, t);
    ImDrawList* dl = ImGui::GetWindowDrawList(); dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), Lerp32(IM_COL32(48, 48, 48, 255), C_BLUE, t), 2.f);
    float kx = p.x + 8 + t * (w - 16), ky = p.y + h * 0.5f; dl->AddRectFilled(ImVec2(kx - 5.f, ky - 5.f), ImVec2(kx + 5.f, ky + 5.f), IM_COL32(235, 235, 235, 255), 1.f); ImGui::PopID(); return clicked;
}
static void Section(const char* title) {   // small grey title and a hairline, no box
    ImGui::Dummy(ImVec2(0, 4)); ImVec2 p = ImGui::GetCursorScreenPos(); float avail = ImGui::GetContentRegionAvail().x; ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(p, C_LABEL, title); dl->AddLine(ImVec2(p.x, p.y + ImGui::GetTextLineHeight() + 5), ImVec2(p.x + avail, p.y + ImGui::GetTextLineHeight() + 5), C_LINE); ImGui::Dummy(ImVec2(avail, ImGui::GetTextLineHeight() + 9));
}
static void RowText(const char* label, const char* value, ImU32 col = C_VALUE) {   // grey label left, value right
    if (!Match(label) && !Match(value)) return;
    ImVec2 p = ImGui::GetCursorScreenPos(); float avail = ImGui::GetContentRegionAvail().x, rh = ImGui::GetTextLineHeight() + 9; ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(ImVec2(p.x, p.y + 4), C_LABEL, label); ImVec2 ts = ImGui::CalcTextSize(value); dl->AddText(ImVec2(p.x + avail - ts.x, p.y + 4), col, value); ImGui::Dummy(ImVec2(avail, rh));
}
static void RowPill(const char* label, const char* value, ImU32 tint, const char* detail = nullptr) {   // like the app's .status-pill: tinted fill, plain text
    if (!Match(label) && !Match(value) && !Match(detail)) return;
    ImVec2 p = ImGui::GetCursorScreenPos(); float avail = ImGui::GetContentRegionAvail().x, lh = ImGui::GetTextLineHeight(), rh = lh + 9; ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 ts = ImGui::CalcTextSize(value), ls = ImGui::CalcTextSize(label); float pw = ts.x + 18, ph = lh + 4;
    bool two = false; ImVec2 ds(0, 0); if (detail && *detail) { ds = ImGui::CalcTextSize(detail); two = ls.x + ds.x + pw + 36 > avail; if (two) rh += lh + 1; }
    dl->AddText(ImVec2(p.x, p.y + 4), C_LABEL, label);
    ImVec2 a(p.x + avail - pw, p.y + 2), b(p.x + avail, p.y + 2 + ph); dl->AddRectFilled(a, b, Alpha(tint, 46), 2.f); dl->AddText(ImVec2(a.x + 9, a.y + (ph - ts.y) * 0.5f), C_ACTIVE, value);
    if (detail && *detail) { if (two) dl->AddText(ImVec2(p.x, p.y + 4 + lh + 1), Alpha(C_LABEL, 200), detail); else dl->AddText(ImVec2(a.x - 10 - ds.x, p.y + 4), Alpha(C_LABEL, 200), detail); }
    ImGui::Dummy(ImVec2(avail, rh));
}
static bool Button(const char* label, bool danger = false, float w = 0.f) {
    ImGui::PushStyleColor(ImGuiCol_Button, C_FILL); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, C_FILL2); ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(255, 255, 255, 36));
    ImGui::PushStyleColor(ImGuiCol_Text, danger ? C_RED : C_VALUE); ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 2.f); ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14, 7));
    bool r = ImGui::Button(label, ImVec2(w, 0)); ImGui::PopStyleVar(2); ImGui::PopStyleColor(4); return r;
}
static void CheckRows(std::vector<Row>& v) {
    std::lock_guard<std::mutex> l(g_rowMx); if (v.empty()) { ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(C_LABEL)); ImGui::TextUnformatted("nothing run yet"); ImGui::PopStyleColor(); return; }
    for (auto& r : v) RowPill(r.name.c_str(), r.pass ? "PASS" : "FAIL", r.pass ? C_GREEN : C_RED, r.detail.c_str());
}

static void StyleVolt() {
    ImGuiStyle& s = ImGui::GetStyle(); s.WindowRounding = 3; s.ChildRounding = 2; s.FrameRounding = 2; s.PopupRounding = 2; s.GrabRounding = 1; s.ScrollbarRounding = 0; s.TabRounding = 2;
    s.GrabMinSize = 9; s.WindowBorderSize = 1; s.FrameBorderSize = 0; s.ItemSpacing = ImVec2(8, 6); s.FramePadding = ImVec2(10, 6); s.WindowPadding = ImVec2(12, 10); s.ScrollbarSize = 6;
    ImVec4* c = s.Colors; auto V = [](int r, int g, int b, int a) { return ImVec4(r / 255.f, g / 255.f, b / 255.f, a / 255.f); };
    c[ImGuiCol_WindowBg] = V(15, 15, 15, 250); c[ImGuiCol_ChildBg] = V(0, 0, 0, 0); c[ImGuiCol_PopupBg] = V(20, 20, 20, 250); c[ImGuiCol_Border] = V(255, 255, 255, 18); c[ImGuiCol_Text] = V(190, 190, 190, 255); c[ImGuiCol_TextDisabled] = V(100, 100, 100, 255);
    c[ImGuiCol_FrameBg] = V(255, 255, 255, 13); c[ImGuiCol_FrameBgHovered] = V(255, 255, 255, 20); c[ImGuiCol_FrameBgActive] = V(255, 255, 255, 28); c[ImGuiCol_TitleBg] = V(15, 15, 15, 255); c[ImGuiCol_TitleBgActive] = V(22, 22, 22, 255);
    c[ImGuiCol_CheckMark] = V(90, 160, 255, 255); c[ImGuiCol_SliderGrab] = V(90, 160, 255, 255); c[ImGuiCol_SliderGrabActive] = V(120, 180, 255, 255);
    c[ImGuiCol_Button] = V(255, 255, 255, 13); c[ImGuiCol_ButtonHovered] = V(255, 255, 255, 23); c[ImGuiCol_ButtonActive] = V(255, 255, 255, 36);
    c[ImGuiCol_Header] = V(255, 255, 255, 13); c[ImGuiCol_HeaderHovered] = V(255, 255, 255, 23); c[ImGuiCol_HeaderActive] = V(255, 255, 255, 36);
    c[ImGuiCol_Tab] = V(255, 255, 255, 8); c[ImGuiCol_TabHovered] = V(255, 255, 255, 23); c[ImGuiCol_TabSelected] = V(255, 255, 255, 18);
    c[ImGuiCol_ScrollbarBg] = V(0, 0, 0, 0); c[ImGuiCol_ScrollbarGrab] = V(255, 255, 255, 36); c[ImGuiCol_Separator] = V(255, 255, 255, 18);
}
static void LoadFonts() {
    ImGuiIO& io = ImGui::GetIO(); ImFont* body = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 15.f);
    g_fontBold = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\seguisb.ttf", 15.f);
    if (!body) { body = io.Fonts->AddFontDefault(); Log("segoeui.ttf not found: default font"); } if (!g_fontBold) g_fontBold = body; io.FontDefault = body;
}

// ---- name effects (the same two tricks as scripts/namefx.lua): yellow chat line = carriage returns before the name, vertical = one character per line ----
static std::vector<std::string> Utf8Chars(const std::string& t) { std::vector<std::string> v; for (size_t i = 0; i < t.size();) { size_t l = 1; unsigned char c = (unsigned char)t[i]; if (c >= 0xF0) l = 4; else if (c >= 0xE0) l = 3; else if (c >= 0xC0) l = 2; if (i + l > t.size()) l = t.size() - i; v.push_back(t.substr(i, l)); i += l; } return v; }
static std::string BuildYellow(const std::string& text, int n) {   // n x CR then the text, shortened to the game's 31 bytes
    for (; n >= 0; n--) { std::string s = std::string((size_t)n, '\r') + text; if (s.size() <= 31) return s; } std::string t = text; while (!t.empty() && t.size() > 31) t.pop_back(); return t;
}
static std::string BuildVertical(const std::string& text, int n) {   // every character followed by n x CR
    auto ch = Utf8Chars(text);
    for (; n >= 0; n--) { std::string s; for (auto& c : ch) { s += c; s += std::string((size_t)n, '\r'); } if (s.size() <= 31) return s; }
    std::string s; for (auto& c : ch) { if (s.size() + c.size() > 31) break; s += c; } return s;
}
// ---- name styles: plain text transforms (ASCII letters only; the game's chat font decides whether the glyphs show, boxes mean it has none) ----
static std::string Utf8Enc(unsigned cp) { std::string o; if (cp < 0x80) o += (char)cp; else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 63)); } else if (cp < 0x10000) { o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 63)); o += (char)(0x80 | (cp & 63)); } else { o += (char)(0xF0 | (cp >> 18)); o += (char)(0x80 | ((cp >> 12) & 63)); o += (char)(0x80 | ((cp >> 6) & 63)); o += (char)(0x80 | (cp & 63)); } return o; }
static std::string Fit31(const std::vector<std::string>& parts) { std::string s; for (auto& p : parts) { if (s.size() + p.size() > 31) break; s += p; } return s; }
static std::string StyleName(const std::string& t, int kind) {
    auto ch = Utf8Chars(t); std::vector<std::string> out;
    switch (kind) {
        case 0: for (size_t i = 0; i < ch.size(); i++) { out.push_back(ch[i]); if (i + 1 < ch.size()) out.push_back(" "); } break;                 // spaced
        case 1: for (size_t i = 0; i < ch.size(); i++) { out.push_back(ch[i]); if (i + 1 < ch.size()) out.push_back("."); } break;                 // dotted
        case 2: for (auto& c : ch) { unsigned char b = (unsigned char)c[0]; out.push_back(c.size() == 1 && b > 0x20 && b < 0x7F ? Utf8Enc(0xFF01 + (b - 0x21)) : c); } break;   // fullwidth
        case 3: for (auto& c : ch) { unsigned char b = (unsigned char)c[0]; out.push_back(c.size() == 1 && b >= 'A' && b <= 'Z' ? Utf8Enc(0x24B6 + (b - 'A')) : c.size() == 1 && b >= 'a' && b <= 'z' ? Utf8Enc(0x24D0 + (b - 'a')) : c); } break;   // circled
        case 4: out.push_back(Utf8Enc(0x202E)); for (auto& c : ch) out.push_back(c); break;                                                              // right-to-left override: the text reads backwards
        default: out.push_back(Utf8Enc(0x3164)); out.push_back(Utf8Enc(0x3164)); break;                                                                // invisible (hangul filler)
    }
    return Fit31(out);
}
static char g_nameText[32] = "Zyre"; static int g_nameLines = 1;

// ---------------- the menu ----------------
static int g_tab = 0;
static void DrawVoltMenu(const Live& L, ImGuiIO& io) {
    float W = io.DisplaySize.x - 40.f < 540.f ? io.DisplaySize.x - 40.f : 540.f, H = io.DisplaySize.y - 40.f < 380.f ? io.DisplaySize.y - 40.f : 380.f, SIDE = W < 520.f ? 112.f : 130.f;   // small on purpose: the blurred game around it is part of the look
    ImGui::SetNextWindowSize(ImVec2(W, H), ImGuiCond_Always); ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f - W * 0.5f, io.DisplaySize.y * 0.5f - H * 0.5f), ImGuiCond_Appearing);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 3.f); ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0)); ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f); ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
    bool shown = ImGui::Begin("##volt", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoResize);
    ImGui::PopStyleColor(); ImGui::PopStyleVar(3);
    if (!shown) { ImGui::End(); return; }
    ImDrawList* dl = ImGui::GetWindowDrawList(); ImVec2 p = ImGui::GetWindowPos(), sz = ImGui::GetWindowSize();
    dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), g_blurFinal ? IM_COL32(15, 15, 15, 236) : C_BG, 3.f); dl->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), C_LINE, 3.f);
    dl->AddLine(ImVec2(p.x + SIDE, p.y + 1), ImVec2(p.x + SIDE, p.y + sz.y - 1), C_LINE);

    // sidebar: the app's bolt (bottom half white, top half grey), the name, then a plain list
    DrawVoltIcon(dl, ImVec2(p.x + 16, p.y + 14), 22.f, IM_COL32(255, 255, 255, 255), C_LABEL);
    dl->AddText(ImVec2(p.x + 44, p.y + 15), C_LABEL, "Volt");
    static const char* names[] = { "Checks", "Game", "Names", "Autoload", "Threads", "Levels", "Log", "About" };
    float y = 54;
    for (int i = 0; i < 8; i++) {
        ImGui::SetCursorPos(ImVec2(8, y)); ImGui::PushID(i); ImVec2 a = ImGui::GetCursorScreenPos(); bool sel = g_tab == i;
        if (ImGui::InvisibleButton("nav", ImVec2(SIDE - 16, 30))) g_tab = i; bool hov = ImGui::IsItemHovered();
        if (sel) dl->AddRectFilled(a, ImVec2(a.x + SIDE - 16, a.y + 30), C_FILL2, 2.f); else if (hov) dl->AddRectFilled(a, ImVec2(a.x + SIDE - 16, a.y + 30), C_FILL, 2.f);
        dl->AddText(ImVec2(a.x + 12, a.y + 15 - ImGui::GetTextLineHeight() * 0.5f), sel ? C_ACTIVE : (hov ? C_VALUE : C_LABEL), names[i]); ImGui::PopID(); y += 32;
    }
    dl->AddText(ImVec2(p.x + 16, p.y + sz.y - 28), Alpha(C_LABEL, 170), SIDE < 130.f ? "Insert" : "Insert to close");

    // header: search
    ImGui::SetCursorPos(ImVec2(SIDE + 14, 12)); ImGui::SetNextItemWidth(sz.x - SIDE - 28); ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 7)); ImGui::PushStyleColor(ImGuiCol_Text, C_VALUE);
    ImGui::InputTextWithHint("##search", "search", g_search, sizeof g_search); ImGui::PopStyleColor(); ImGui::PopStyleVar();

    // content
    ImGui::SetCursorPos(ImVec2(SIDE + 14, 54)); ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild("##content", ImVec2(sz.x - SIDE - 28, sz.y - 54 - 10), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    char b[160]; auto onoff = [](bool v) { return v ? "ON" : "OFF"; };
    if (g_tab == 0) {
        Section("hooks");
        snprintf(b, sizeof b, "%ld frames", g_fsnCalls); RowPill("FrameStageNotify", onoff(g_slotFSN != nullptr), g_slotFSN ? C_GREEN : C_RED, b);
        snprintf(b, sizeof b, "%ld commands", g_cmCalls); RowPill("CreateMove", onoff(g_slotCM != nullptr), g_slotCM ? C_GREEN : C_RED, b);
        snprintf(b, sizeof b, "%ld frames", g_presentCalls); RowPill("Present", onoff(g_slotPresent != nullptr), g_slotPresent ? C_GREEN : C_RED, b);
        RowPill("Reset", onoff(g_slotReset != nullptr), g_slotReset ? C_GREEN : C_RED);
        RowPill("Mouse release", g_mouseVerified ? "VERIFIED" : "KEYBOARD ONLY", g_mouseVerified ? C_GREEN : C_AMBER);
        Section("volt bridge");
        snprintf(b, sizeof b, "127.0.0.1:%d", (int)g_port); RowText("Port", b);
        RowPill("Client", g_clientUp ? "CONNECTED" : "NONE", g_clientUp ? C_BLUE : C_AMBER);
        snprintf(b, sizeof b, "%ld", (long)g_luaRuns); RowText("Lua runs", b); snprintf(b, sizeof b, "%ld", (long)g_luaErrors); RowPill("Lua errors", b, g_luaErrors ? C_RED : C_GREEN);
        snprintf(b, sizeof b, "%zu KB", (size_t)g_luaMem / 1024); RowText("Lua memory", b);
        Section("resolver checks");
        if (Button(g_resolverBusy ? "running..." : "Run checks") && !g_resolverBusy.exchange(true)) CloseHandle(CreateThread(nullptr, 0, ResolverWorker, nullptr, 0, nullptr));
        ImGui::Dummy(ImVec2(0, 2)); CheckRows(g_resolverRows);
    } else if (g_tab == 1) {
        Section("live");
        RowPill("In game", L.inGame ? "YES" : "NO", L.inGame ? C_GREEN : C_LABEL); RowPill("Connected", L.connected ? "YES" : "NO", L.connected ? C_GREEN : C_LABEL);
        snprintf(b, sizeof b, "%d", L.local); RowText("Local player", b); snprintf(b, sizeof b, "%d", L.maxcl); RowText("Max clients", b);
        snprintf(b, sizeof b, "%d", L.hp); RowText("Health", b); snprintf(b, sizeof b, "%d", L.team); RowText("Team", b);
        snprintf(b, sizeof b, "%.0f  %.0f  %.0f", L.org[0], L.org[1], L.org[2]); RowText("Origin", b);
        snprintf(b, sizeof b, "%.1f  %.1f  %.1f", L.ang[0], L.ang[1], L.ang[2]); RowText("View angles", b);
        ImVec2 s2; if (L.inGame && L.matOk) { bool ok = Project(L.m, L.org, io.DisplaySize.x, io.DisplaySize.y, &s2); bool inside = ok && s2.x >= 0 && s2.y >= 0 && s2.x < io.DisplaySize.x && s2.y < io.DisplaySize.y;
            snprintf(b, sizeof b, "%.0fx%.0f", io.DisplaySize.x, io.DisplaySize.y); RowText("Display", b); RowPill("Own feet on screen", !ok ? "BEHIND" : inside ? "ON-SCREEN" : "OFF-SCREEN", inside ? C_GREEN : C_AMBER); }
        Section("options");
        { ImVec2 pp = ImGui::GetCursorScreenPos(); float av = ImGui::GetContentRegionAvail().x; ImGui::GetWindowDrawList()->AddText(ImVec2(pp.x, pp.y + 1), C_LABEL, "W2S markers on other players");
          ImGui::SetCursorScreenPos(ImVec2(pp.x + av - 32, pp.y)); Toggle("w2s", &g_w2s); ImGui::SetCursorScreenPos(ImVec2(pp.x, pp.y + 26)); }
        if (Button("Run game checks")) g_reqGame = true; ImGui::Dummy(ImVec2(0, 2));
        Section("game checks"); CheckRows(g_gameRows);
    } else if (g_tab == 2) {
        Section("name effects");
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(C_LABEL)); ImGui::TextWrapped("Yellow: the chat line is drawn in the plain yellow instead of your team colour (carriage returns before the name). Vertical: your name is stacked one letter per line. The game keeps 31 bytes, so long text is shortened."); ImGui::PopStyleColor(); ImGui::Dummy(ImVec2(0, 4));
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(C_VALUE)); ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x); ImGui::InputTextWithHint("##nametext", "name text", g_nameText, sizeof g_nameText); ImGui::PopStyleColor();
        ImGui::SetNextItemWidth(190.f); ImGui::SliderInt("##namelines", &g_nameLines, 1, 6, "blank lines: %d");
        ImGui::Dummy(ImVec2(0, 2));
        if (Button("Yellow")) NameRequest(BuildYellow(g_nameText, g_nameLines)); ImGui::SameLine(); if (Button("Vertical")) NameRequest(BuildVertical(g_nameText, g_nameLines));
        ImGui::SameLine(); if (Button("Plain")) NameRequest(g_nameText); ImGui::SameLine(); if (Button("Restore my name")) NameRequest("", true);
        Section("styles");
        static const char* sty[] = { "Spaced", "Dotted", "Fullwidth", "Circled", "Reversed", "Invisible" };
        { float right = ImGui::GetWindowContentRegionMax().x;   // wrap to a new line when the next button does not fit
          for (int k = 0; k < 6; k++) { float w = ImGui::CalcTextSize(sty[k]).x + 28.f; if (k && ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + 8 + w < right + ImGui::GetScrollX() + 4) ImGui::SameLine(); if (Button(sty[k])) NameRequest(StyleName(g_nameText, k)); } }
        ImGui::Dummy(ImVec2(0, 2)); ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(Alpha(C_LABEL, 200))); ImGui::TextWrapped("Whether a style shows depends on the game's chat font: boxes mean it has no glyph for it."); ImGui::PopStyleColor();
        ImGui::Dummy(ImVec2(0, 6)); ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(Alpha(C_LABEL, 200))); ImGui::TextWrapped("Offline, on a map you host. The change takes effect in the game within a frame; the chat shows it the next time you say something."); ImGui::PopStyleColor();
    } else if (g_tab == 3) {
        static std::vector<std::string> scripts; static double lastScan = -10;
        if (ImGui::GetTime() - lastScan > 2.0) { scripts = AutoloadScripts(); lastScan = ImGui::GetTime(); }
        Section("load these scripts by themselves");
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(C_LABEL)); ImGui::TextWrapped("The switched-on scripts run on their own once you inject and are inside a map (and again after Reset Lua). The list is saved in %LOCALAPPDATA%\\L4D2Lua\\autoload.txt. 'run' starts one now."); ImGui::PopStyleColor(); ImGui::Dummy(ImVec2(0, 4));
        if (scripts.empty()) { ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(C_LABEL)); ImGui::TextUnformatted("no scripts found in the scripts folder"); ImGui::PopStyleColor(); }
        for (size_t i = 0; i < scripts.size(); i++) {
            if (!Match(scripts[i].c_str())) continue;
            ImGui::PushID((int)i); ImVec2 p0 = ImGui::GetCursorScreenPos(); float av = ImGui::GetContentRegionAvail().x; ImDrawList* d2 = ImGui::GetWindowDrawList(); bool on = AutoloadIsOn(scripts[i]);
            d2->AddText(ImVec2(p0.x, p0.y + 4), on ? C_ACTIVE : C_LABEL, scripts[i].c_str());
            ImGui::SetCursorScreenPos(ImVec2(p0.x + av - 32, p0.y + 3)); if (Toggle("on", &on)) AutoloadSet(scripts[i], on);
            ImGui::SetCursorScreenPos(ImVec2(p0.x + av - 32 - 56, p0.y - 3)); ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 2)); if (Button("run")) AutoloadRunNow(scripts[i]); ImGui::PopStyleVar();
            ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + 26)); d2->AddLine(ImVec2(p0.x, p0.y + 25), ImVec2(p0.x + av, p0.y + 25), C_LINE); ImGui::PopID();
        }
    } else if (g_tab == 4) {
        Section("threads");
        snprintf(b, sizeof b, "%lu", g_tidInit); RowText("init", b); snprintf(b, sizeof b, "%lu", g_tidFSN); RowText("FrameStageNotify", b); snprintf(b, sizeof b, "%lu", g_tidCM); RowText("CreateMove", b);
        snprintf(b, sizeof b, "%lu", g_tidPresent); RowText("Present", b); snprintf(b, sizeof b, "%lu", g_tidWnd); RowText("WndProc", b); snprintf(b, sizeof b, "%lu", g_tidCmd); RowText("ConCommand", b);
        snprintf(b, sizeof b, "%ld", g_presentOffThread); RowText("Present calls skipped (other thread)", b);
        bool same = g_tidPresent && g_tidFSN && g_tidPresent == g_tidFSN;
        RowPill("Verdict", same ? "SAME THREAD" : "CHECK", same ? C_GREEN : C_AMBER, !g_tidPresent || !g_tidFSN ? "need both" : same ? "Present runs on the game thread" : "Present is on a different thread");
    } else if (g_tab == 5) {
        Section("level transitions");
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(C_LABEL)); ImGui::TextWrapped("Load a map, go back to the menu, load another. Every in-game / menu change is recorded: are the CHLClient vtable and our two hooks still in place?"); ImGui::PopStyleColor(); ImGui::Dummy(ImVec2(0, 4));
        std::vector<Transition> tr; { std::lock_guard<std::mutex> l(g_liveMx); tr = g_trans; }
        if (tr.empty()) { ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(C_LABEL)); ImGui::TextUnformatted("no transitions yet"); ImGui::PopStyleColor(); }
        for (auto it = tr.rbegin(); it != tr.rend(); ++it) {
            snprintf(b, sizeof b, "frame %ld  %s", it->frame, it->inGame ? "entered a map" : "left to the menu"); bool all = it->vtSame && it->fsnHookIntact && it->cmHookIntact;
            std::string det = std::string("vtable ") + (it->vtSame ? "same" : "CHANGED") + "   FSN " + (it->fsnHookIntact ? "ok" : "LOST") + "   CM " + (it->cmHookIntact ? "ok" : "LOST") + "   local " + std::to_string(it->local);
            RowPill(b, all ? "INTACT" : "BROKEN", all ? C_GREEN : C_RED, det.c_str()); }
    } else if (g_tab == 6) {
        Section("log");
        ImGui::BeginChild("##logbody", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
        { std::lock_guard<std::mutex> l(g_logMx); for (auto& s : g_lines) if (Match(s.c_str())) { bool bad = s.find("FAIL") != std::string::npos || s.find("ABORT") != std::string::npos || s.find(" error") != std::string::npos || s.find("error:") != std::string::npos || s.find("failed") != std::string::npos;
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(bad ? C_RED : C_LABEL)); ImGui::TextUnformatted(s.c_str()); ImGui::PopStyleColor(); } }
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4) ImGui::SetScrollHereY(1.f); ImGui::EndChild();
    } else {
        Section("volt");
        ImVec2 ap = ImGui::GetCursorScreenPos(); DrawVoltIcon(ImGui::GetWindowDrawList(), ImVec2(ap.x, ap.y + 2), 46.f, IM_COL32(255, 255, 255, 255), C_LABEL);
        ImGui::SetCursorScreenPos(ImVec2(ap.x + 44, ap.y + 4)); ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(C_ACTIVE)); ImGui::TextUnformatted("Volt"); ImGui::PopStyleColor();
        ImGui::SetCursorScreenPos(ImVec2(ap.x + 44, ap.y + 24)); ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(C_LABEL)); ImGui::TextUnformatted("Lua host for Left 4 Dead 2 (offline)"); ImGui::PopStyleColor();
        ImGui::SetCursorScreenPos(ImVec2(ap.x, ap.y + 62));
        RowText("Toggle the menu", "Insert"); RowText("Unload from the console", "l4d2menu unload"); RowText("Editor, console and docs", "the Volt app");
        ImGui::Dummy(ImVec2(0, 8)); if (Button("Unload host", true)) g_unload = true;
    }
    ImGui::EndChild(); ImGui::PopStyleVar();
    ImGui::End();
}
