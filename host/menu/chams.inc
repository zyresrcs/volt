typedef void(__thiscall* ChDme_t)(void*, void*, void*, void*);
typedef void(__thiscall* ChForced_t)(void*, void*, int);
typedef void*(__thiscall* ChFind_t)(void*, const char*, const char*, bool, const char*);
typedef void(__thiscall* ChColor_t)(void*, float, float, float);
typedef void(__thiscall* ChAlpha_t)(void*, float);
typedef void(__thiscall* ChFlag_t)(void*, int, bool);
typedef void(__thiscall* ChRef_t)(void*);
typedef const char*(__thiscall* ChName_t)(void*);

struct ChamsEntry
{
    DWORD stamp;
    float vr, vg, vb, va;
    float hr, hg, hb, ha;
    bool hidden;
    bool active;
    uptr entity;
};

static const int kChMaxEntities = 2048;
static const int kChDmeSlot = 19;
static const int kChForcedSlot = 1;
static const int kChFindSlot = 71;
static const int kChNameSlot = 0;
static const int kChRefSlot = 12;
static const int kChAlphaSlot = 27;
static const int kChColorSlot = 28;
static const int kChFlagSlot = 29;
static const int kChIgnoreZ = 1 << 15;
static const DWORD kChStaleMs = 400;

static ChamsEntry g_chEntries[kChMaxEntities];
struct ChamsRule
{
    char prefix[64];
    ChamsEntry color;
};

struct ChamsModelSeen
{
    char name[72];
    volatile LONG count;
};

struct ChamsUnreadable
{
    uptr model;
    uint8_t bytes[64];
    volatile LONG count;
};

static const int kChMaxRules = 16;
static const int kChMaxModels = 128;
static const int kChMaxUnreadable = 8;
static ChamsRule g_chRules[kChMaxRules];
static volatile LONG g_chRuleCount = 0;
static ChamsModelSeen g_chModels[kChMaxModels];
static volatile LONG g_chModelCount = 0;
static ChamsUnreadable g_chUnreadable[kChMaxUnreadable];
static volatile LONG g_chUnreadableCount = 0;
static volatile LONG g_chUnreadableTotal = 0;
static volatile LONG g_chUnreadableByIndex[kChMaxEntities + 2];
static volatile LONG g_chListCount = 0;
static int g_chList[512];
static volatile LONG g_chSeen[kChMaxEntities + 2];
static bool g_chOn = false;
static bool g_chHooked = false;
static int g_chVisibleKind = 1;
static void* g_chOrig = nullptr;
static void** g_chSlot = nullptr;
static void* g_chModelRender = nullptr;
static void* g_chMatLit = nullptr;
static void* g_chMatFlat = nullptr;
static void* g_chMatHidden = nullptr;

static bool ChInModule(const char* module, uptr address)
{
    HMODULE handle = GetModuleHandleA(module);
    MODULEINFO info;
    if (!handle || !GetModuleInformation(GetCurrentProcess(), handle, &info, sizeof info))
    {
        return false;
    }
    return address >= (uptr)info.lpBaseOfDll && address < (uptr)info.lpBaseOfDll + info.SizeOfImage;
}

static void* ChSlotFunction(void* object, int slot)
{
    uptr vtable = 0;
    uptr function = 0;
    if (!object || !RdSafe((uptr)object, &vtable, 4) || !vtable || !RdSafe(vtable + slot * 4, &function, 4))
    {
        return nullptr;
    }
    return (void*)function;
}

static bool ChCallForced(void* material)
{
    void* function = ChSlotFunction(g_chModelRender, kChForcedSlot);
    if (!function)
    {
        return false;
    }
    __try
    {
        ((ChForced_t)function)(g_chModelRender, material, 0);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

static bool ChModulate(void* material, float r, float g, float b, float a)
{
    void* colorFn = ChSlotFunction(material, kChColorSlot);
    void* alphaFn = ChSlotFunction(material, kChAlphaSlot);
    if (!colorFn || !alphaFn)
    {
        return false;
    }
    __try
    {
        ((ChColor_t)colorFn)(material, r, g, b);
        ((ChAlpha_t)alphaFn)(material, a);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

static bool ChDrawOriginal(void* self, void* state, void* info, void* bones)
{
    __try
    {
        ((ChDme_t)g_chOrig)(self, state, info, bones);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

static bool ChModelName(void* info, char* out, int size)
{
    uptr model = 0;
    if (!info || !RdSafe((uptr)info + 0x1C, &model, 4) || !model)
    {
        return false;
    }
    static const int offsets[3] = { 4, 0, 8 };
    for (int i = 0; i < 3; i++)
    {
        char buffer[72] = {};
        if (RdSafe(model + offsets[i], buffer, 64) && _strnicmp(buffer, "models/", 7) == 0)
        {
            buffer[63] = 0;
            strncpy_s(out, size, buffer, _TRUNCATE);
            return true;
        }
    }
    return false;
}

static void ChRecordModel(const char* name)
{
    LONG count = g_chModelCount;
    for (LONG i = 0; i < count && i < kChMaxModels; i++)
    {
        if (_stricmp(g_chModels[i].name, name) == 0)
        {
            InterlockedIncrement(&g_chModels[i].count);
            return;
        }
    }
    if (count < kChMaxModels)
    {
        strncpy_s(g_chModels[count].name, sizeof g_chModels[count].name, name, _TRUNCATE);
        g_chModels[count].count = 1;
        g_chModelCount = count + 1;
    }
}

static void ChRecordUnreadable(void* info)
{
    int index = 0;
    RdSafe((uptr)info + 0x30, &index, 4);
    InterlockedIncrement(&g_chUnreadableTotal);
    InterlockedIncrement(&g_chUnreadableByIndex[index < 0 ? kChMaxEntities : index >= kChMaxEntities ? kChMaxEntities + 1 : index]);

    uptr model = 0;
    if (!RdSafe((uptr)info + 0x1C, &model, 4) || !model)
    {
        return;
    }
    LONG count = g_chUnreadableCount;
    for (LONG i = 0; i < count && i < kChMaxUnreadable; i++)
    {
        if (g_chUnreadable[i].model == model)
        {
            InterlockedIncrement(&g_chUnreadable[i].count);
            return;
        }
    }
    if (count < kChMaxUnreadable)
    {
        g_chUnreadable[count].model = model;
        memset(g_chUnreadable[count].bytes, 0, sizeof g_chUnreadable[count].bytes);
        RdSafe(model, g_chUnreadable[count].bytes, sizeof g_chUnreadable[count].bytes);
        g_chUnreadable[count].count = 1;
        g_chUnreadableCount = count + 1;
    }
}

static bool ChMatchRule(void* info, ChamsEntry* out)
{
    LONG count = g_chRuleCount;
    char name[72] = {};
    if (count <= 0)
    {
        return false;
    }
    if (!ChModelName(info, name, sizeof name))
    {
        ChRecordUnreadable(info);
        return false;
    }
    ChRecordModel(name);
    for (LONG i = 0; i < count && i < kChMaxRules; i++)
    {
        size_t length = strlen(g_chRules[i].prefix);
        if (length > 0 && _strnicmp(name, g_chRules[i].prefix, length) == 0)
        {
            *out = g_chRules[i].color;
            out->stamp = GetTickCount();
            return true;
        }
    }
    return false;
}

static void __fastcall hkDrawModelExecute(void* self, void*, void* state, void* info, void* bones)
{
    Guard guard;
    int index = 0;
    bool handled = false;

    if (g_chOn && info)
    {
        RdSafe((uptr)info + 0x30, &index, 4);
        InterlockedIncrement(&g_chSeen[index < 0 ? kChMaxEntities : index >= kChMaxEntities ? kChMaxEntities + 1 : index]);

        ChamsEntry entry = {};
        bool found = false;
        DWORD now = GetTickCount();

        if (index > 0 && index < kChMaxEntities && g_chEntries[index].active)
        {
            entry = g_chEntries[index];
            found = true;
        }
        else
        {
            uptr renderable = 0;
            if (RdSafe((uptr)info + 0x18, &renderable, 4) && renderable > 4)
            {
                LONG count = g_chListCount;
                for (LONG n = 0; n < count && n < 512; n++)
                {
                    const ChamsEntry& candidate = g_chEntries[g_chList[n]];
                    if (candidate.active && candidate.entity == renderable - 4)
                    {
                        entry = candidate;
                        found = true;
                        break;
                    }
                }
            }
        }

        if (!found && ChMatchRule(info, &entry))
        {
            found = true;
        }

        void* visible = g_chVisibleKind == 2 ? g_chMatFlat : g_chMatLit;

        if (found && now - entry.stamp <= kChStaleMs && visible && g_chMatHidden)
        {
            if (entry.hidden && ChModulate(g_chMatHidden, entry.hr, entry.hg, entry.hb, entry.ha) && ChCallForced(g_chMatHidden))
            {
                ChDrawOriginal(self, state, info, bones);
            }
            if (ChModulate(visible, entry.vr, entry.vg, entry.vb, entry.va) && ChCallForced(visible))
            {
                handled = ChDrawOriginal(self, state, info, bones);
            }
            ChCallForced(nullptr);
        }
    }

    if (!handled)
    {
        ((ChDme_t)g_chOrig)(self, state, info, bones);
    }
}

static void* ChFindMaterial(void* materialSystem, const char* name)
{
    void* findFn = ChSlotFunction(materialSystem, kChFindSlot);
    if (!findFn)
    {
        return nullptr;
    }
    void* material = nullptr;
    __try
    {
        material = ((ChFind_t)findFn)(materialSystem, name, "Model textures", false, nullptr);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return nullptr;
    }
    if (!material)
    {
        return nullptr;
    }

    void* nameFn = ChSlotFunction(material, kChNameSlot);
    void* refFn = ChSlotFunction(material, kChRefSlot);
    if (!nameFn || !refFn)
    {
        return nullptr;
    }

    __try
    {
        const char* got = ((ChName_t)nameFn)(material);
        if (!got || _stricmp(got, name) != 0)
        {
            return nullptr;
        }
        ((ChRef_t)refFn)(material);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return nullptr;
    }
    return material;
}

static bool ChSetIgnoreZ(void* material)
{
    void* flagFn = ChSlotFunction(material, kChFlagSlot);
    if (!flagFn)
    {
        return false;
    }
    __try
    {
        ((ChFlag_t)flagFn)(material, kChIgnoreZ, true);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

static bool ChInstall(const char** why)
{
    if (g_chHooked)
    {
        return true;
    }

    HMODULE engine = GetModuleHandleA("engine.dll");
    HMODULE materials = GetModuleHandleA("materialsystem.dll");
    if (!engine || !materials)
    {
        *why = "engine.dll or materialsystem.dll is not loaded";
        return false;
    }

    auto engineFactory = (CreateInterfaceFn)GetProcAddress(engine, "CreateInterface");
    auto materialFactory = (CreateInterfaceFn)GetProcAddress(materials, "CreateInterface");
    if (!engineFactory || !materialFactory)
    {
        *why = "CreateInterface is missing";
        return false;
    }

    void* modelRender = engineFactory("VEngineModel016", nullptr);
    void* materialSystem = materialFactory("VMaterialSystem080", nullptr);
    if (!modelRender || !materialSystem)
    {
        *why = "VEngineModel016 or VMaterialSystem080 was not found";
        return false;
    }

    uptr vtable = 0;
    uptr target = 0;
    if (!RdSafe((uptr)modelRender, &vtable, 4) || !RdSafe(vtable + kChDmeSlot * 4, &target, 4) || !ChInModule("engine.dll", target))
    {
        *why = "DrawModelExecute is not inside engine.dll";
        return false;
    }

    static const uint8_t prologue[9] = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x8C, 0x02, 0x00, 0x00 };
    uint8_t current[9] = {};
    if (!RdSafe(target, current, 9) || memcmp(current, prologue, 9) != 0)
    {
        *why = "DrawModelExecute prologue differs (other engine.dll build)";
        return false;
    }

    g_chModelRender = modelRender;
    g_chMatLit = ChFindMaterial(materialSystem, "debug/debugambientcube");
    g_chMatFlat = ChFindMaterial(materialSystem, "debug/debugdrawflat");
    g_chMatHidden = ChFindMaterial(materialSystem, "debug/debugtranslucentsinglecolor");

    if (!g_chMatLit || !g_chMatHidden)
    {
        *why = "the debug materials were not found";
        return false;
    }
    if (!g_chMatFlat)
    {
        g_chMatFlat = g_chMatLit;
    }
    if (!ChSetIgnoreZ(g_chMatHidden))
    {
        *why = "could not set the ignore-z flag on the hidden material";
        return false;
    }

    if (!Hook((void**)vtable, kChDmeSlot, (void*)hkDrawModelExecute, &g_chOrig, &g_chSlot))
    {
        *why = "could not hook the vtable slot";
        return false;
    }

    g_chHooked = true;
    Log("chams: DrawModelExecute %p hooked, lit=%p flat=%p hidden=%p", (void*)target, g_chMatLit, g_chMatFlat, g_chMatHidden);
    return true;
}

static int L_chams_enable(lua_State* s)
{
    bool on = lua_toboolean(s, 1) != 0;
    const char* why = "";
    if (on && !ChInstall(&why))
    {
        lua_pushnil(s);
        lua_pushstring(s, why);
        return 2;
    }
    g_chOn = on;
    lua_pushboolean(s, on);
    return 1;
}

static int L_chams_material(lua_State* s)
{
    int kind = (int)luaL_checkinteger(s, 1);
    g_chVisibleKind = kind == 2 ? 2 : 1;
    lua_pushinteger(s, g_chVisibleKind);
    return 1;
}

static float ChClamp01(double value)
{
    return value < 0.0 ? 0.0f : value > 1.0 ? 1.0f : (float)value;
}

static int L_chams_set(lua_State* s)
{
    int index = (int)luaL_checkinteger(s, 1);
    if (index <= 0 || index >= kChMaxEntities)
    {
        lua_pushboolean(s, 0);
        return 1;
    }

    ChamsEntry entry = {};
    entry.vr = ChClamp01(luaL_checknumber(s, 2) / 255.0);
    entry.vg = ChClamp01(luaL_checknumber(s, 3) / 255.0);
    entry.vb = ChClamp01(luaL_checknumber(s, 4) / 255.0);
    entry.va = ChClamp01(luaL_optnumber(s, 8, 1.0));
    entry.hr = ChClamp01(luaL_optnumber(s, 5, 0.0) / 255.0);
    entry.hg = ChClamp01(luaL_optnumber(s, 6, 0.0) / 255.0);
    entry.hb = ChClamp01(luaL_optnumber(s, 7, 0.0) / 255.0);
    entry.ha = ChClamp01(luaL_optnumber(s, 9, 1.0));
    entry.hidden = lua_gettop(s) >= 7 && (lua_gettop(s) < 10 || lua_toboolean(s, 10) != 0);
    entry.stamp = GetTickCount();
    entry.active = true;
    entry.entity = EntOf(index);
    g_chEntries[index] = entry;
    LONG slot = g_chListCount;
    if (slot < 512)
    {
        g_chList[slot] = index;
        g_chListCount = slot + 1;
    }

    lua_pushboolean(s, 1);
    return 1;
}

static int L_chams_rule(lua_State* s)
{
    const char* prefix = luaL_checkstring(s, 1);
    LONG slot = g_chRuleCount;
    if (slot >= kChMaxRules)
    {
        lua_pushboolean(s, 0);
        return 1;
    }

    ChamsRule rule = {};
    strncpy_s(rule.prefix, sizeof rule.prefix, prefix, _TRUNCATE);
    rule.color.vr = ChClamp01(luaL_checknumber(s, 2) / 255.0);
    rule.color.vg = ChClamp01(luaL_checknumber(s, 3) / 255.0);
    rule.color.vb = ChClamp01(luaL_checknumber(s, 4) / 255.0);
    rule.color.hr = ChClamp01(luaL_optnumber(s, 5, 0.0) / 255.0);
    rule.color.hg = ChClamp01(luaL_optnumber(s, 6, 0.0) / 255.0);
    rule.color.hb = ChClamp01(luaL_optnumber(s, 7, 0.0) / 255.0);
    rule.color.va = ChClamp01(luaL_optnumber(s, 8, 1.0));
    rule.color.ha = ChClamp01(luaL_optnumber(s, 9, 1.0));
    rule.color.hidden = lua_gettop(s) >= 7 && (lua_gettop(s) < 10 || lua_toboolean(s, 10) != 0);
    rule.color.active = true;
    g_chRules[slot] = rule;
    g_chRuleCount = slot + 1;
    lua_pushboolean(s, 1);
    return 1;
}

static int L_chams_rules_clear(lua_State* s)
{
    g_chRuleCount = 0;
    return 0;
}

static int L_chams_models(lua_State* s)
{
    lua_newtable(s);
    LONG count = g_chModelCount;
    for (LONG i = 0; i < count && i < kChMaxModels; i++)
    {
        lua_pushinteger(s, g_chModels[i].count);
        lua_setfield(s, -2, g_chModels[i].name);
    }
    g_chModelCount = 0;
    return 1;
}

static int L_chams_clear(lua_State* s)
{
    g_chListCount = 0;
    for (int i = 0; i < kChMaxEntities; i++)
    {
        g_chEntries[i].active = false;
    }
    return 0;
}

static int L_chams_seen(lua_State* s)
{
    lua_newtable(s);
    for (int i = 0; i < kChMaxEntities + 2; i++)
    {
        LONG count = InterlockedExchange(&g_chSeen[i], 0);
        if (count > 0)
        {
            lua_pushinteger(s, count);
            lua_rawseti(s, -2, i);
        }
    }
    return 1;
}

static int L_chams_state(lua_State* s)
{
    lua_pushboolean(s, g_chOn);
    lua_pushboolean(s, g_chHooked);
    return 2;
}

static int L_chams_unreadable(lua_State* s)
{
    lua_pushinteger(s, g_chUnreadableTotal);

    lua_newtable(s);
    for (int i = 0; i < kChMaxEntities + 2; i++)
    {
        LONG count = InterlockedExchange(&g_chUnreadableByIndex[i], 0);
        if (count > 0)
        {
            lua_pushinteger(s, count);
            lua_rawseti(s, -2, i);
        }
    }

    lua_newtable(s);
    LONG samples = g_chUnreadableCount;
    for (LONG i = 0; i < samples && i < kChMaxUnreadable; i++)
    {
        char hex[129] = {};
        char text[65] = {};
        for (int b = 0; b < 64; b++)
        {
            uint8_t value = g_chUnreadable[i].bytes[b];
            snprintf(hex + b * 2, 3, "%02x", value);
            text[b] = (value >= 32 && value < 127) ? (char)value : '.';
        }
        lua_newtable(s);
        lua_pushinteger(s, (lua_Integer)g_chUnreadable[i].model);
        lua_setfield(s, -2, "model");
        lua_pushinteger(s, g_chUnreadable[i].count);
        lua_setfield(s, -2, "count");
        lua_pushstring(s, hex);
        lua_setfield(s, -2, "hex");
        lua_pushstring(s, text);
        lua_setfield(s, -2, "text");
        lua_rawseti(s, -2, (lua_Integer)i + 1);
    }

    g_chUnreadableCount = 0;
    g_chUnreadableTotal = 0;
    return 3;
}

static const luaL_Reg g_chamsFns[] = {
    { "enable", L_chams_enable },
    { "material", L_chams_material },
    { "set", L_chams_set },
    { "clear", L_chams_clear },
    { "state", L_chams_state },
    { "seen", L_chams_seen },
    { "rule", L_chams_rule },
    { "rules_clear", L_chams_rules_clear },
    { "models", L_chams_models },
    { "unreadable", L_chams_unreadable },
    { nullptr, nullptr }
};

static void ChamsRegister(lua_State* s)
{
    Reg(s, "chams", g_chamsFns);
}

static void ChamsRemove()
{
    g_chOn = false;
    if (!g_chHooked)
    {
        return;
    }
    Restore(g_chSlot, g_chOrig);
    for (int i = 0; i < kChMaxEntities; i++)
    {
        g_chEntries[i].active = false;
    }
    g_chHooked = false;
    Log("chams: DrawModelExecute restored");
}

// source by l8z4
