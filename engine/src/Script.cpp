#include "engine/Script.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

namespace engine {

struct ScriptEngine::Impl {
    lua_State* L = nullptr;
    Scene* scene = nullptr;
    LogFn log;
    double time = 0.0;
    const std::set<std::string>* down = nullptr;
    const std::set<std::string>* pressed = nullptr;
    struct Instance { EntityId id; std::string name; int env = LUA_NOREF; bool failed = false; };
    std::vector<Instance> instances;
};

namespace {

ScriptEngine::Impl* g = nullptr;      // the running engine (there is only ever one)
int g_budget = 0;

void hook(lua_State* L, lua_Debug*) {
    if (++g_budget > 300) luaL_error(L, "the script ran for too long (is there an endless loop?)");
}

EntityId idArg(lua_State* L, int i) {
    luaL_checktype(L, i, LUA_TTABLE);
    lua_getfield(L, i, "id");
    const EntityId id = (EntityId)luaL_optinteger(L, -1, 0);
    lua_pop(L, 1);
    return id;
}
Entity* entArg(lua_State* L, int i) { return g->scene->get(idArg(L, i)); }

void pushHandle(lua_State* L, EntityId id) {
    lua_newtable(L);
    lua_pushinteger(L, (lua_Integer)id);
    lua_setfield(L, -2, "id");
    luaL_setmetatable(L, "ForgeEntity");
}

glm::vec3 vec3Args(lua_State* L, int i) {
    return glm::vec3((float)luaL_checknumber(L, i), (float)luaL_checknumber(L, i + 1), (float)luaL_checknumber(L, i + 2));
}
int pushVec3(lua_State* L, const glm::vec3& v) {
    lua_pushnumber(L, v.x); lua_pushnumber(L, v.y); lua_pushnumber(L, v.z);
    return 3;
}

// ---- object methods:  self:getPosition()  self:setColor(r, g, b) ... ---------------------------------
int e_getPosition(lua_State* L) { Entity* e = entArg(L, 1); return e ? pushVec3(L, e->position) : 0; }
int e_setPosition(lua_State* L) { if (Entity* e = entArg(L, 1)) e->position = vec3Args(L, 2); return 0; }
int e_getRotation(lua_State* L) { Entity* e = entArg(L, 1); return e ? pushVec3(L, e->rotation) : 0; }
int e_setRotation(lua_State* L) { if (Entity* e = entArg(L, 1)) e->rotation = vec3Args(L, 2); return 0; }
int e_getScale(lua_State* L) { Entity* e = entArg(L, 1); return e ? pushVec3(L, e->scale) : 0; }
int e_setScale(lua_State* L) { if (Entity* e = entArg(L, 1)) e->scale = vec3Args(L, 2); return 0; }
int e_move(lua_State* L) { if (Entity* e = entArg(L, 1)) e->position += vec3Args(L, 2); return 0; }
int e_rotate(lua_State* L) { if (Entity* e = entArg(L, 1)) e->rotation += vec3Args(L, 2); return 0; }
int e_getWorldPosition(lua_State* L) {
    const EntityId id = idArg(L, 1);
    if (!g->scene->get(id)) return 0;
    return pushVec3(L, glm::vec3(g->scene->worldMatrix(id)[3]));
}
int e_distanceTo(lua_State* L) {
    const EntityId a = idArg(L, 1), b = idArg(L, 2);
    if (!g->scene->get(a) || !g->scene->get(b)) return 0;
    lua_pushnumber(L, glm::length(glm::vec3(g->scene->worldMatrix(a)[3]) - glm::vec3(g->scene->worldMatrix(b)[3])));
    return 1;
}
int e_setColor(lua_State* L) {
    if (Entity* e = entArg(L, 1)) { e->color = vec3Args(L, 2); e->material = 0; }
    return 0;
}
int e_setTransparency(lua_State* L) { if (Entity* e = entArg(L, 1)) e->transparency = (float)luaL_checknumber(L, 2); return 0; }
int e_setMetallic(lua_State* L) { if (Entity* e = entArg(L, 1)) e->metallic = (float)luaL_checknumber(L, 2); return 0; }
int e_setRoughness(lua_State* L) { if (Entity* e = entArg(L, 1)) e->roughness = (float)luaL_checknumber(L, 2); return 0; }
int e_setEmissive(lua_State* L) { if (Entity* e = entArg(L, 1)) e->emissive = (float)luaL_checknumber(L, 2); return 0; }
int e_setVisible(lua_State* L) { if (Entity* e = entArg(L, 1)) e->visible = lua_toboolean(L, 2) != 0; return 0; }
int e_setAnchored(lua_State* L) { if (Entity* e = entArg(L, 1)) e->anchored = lua_toboolean(L, 2) != 0; return 0; }
int e_setLight(lua_State* L) {     // self:setLight(r, g, b, brightness)
    if (Entity* e = entArg(L, 1)) {
        e->lightColor = vec3Args(L, 2);
        if (lua_isnumber(L, 5)) e->lightIntensity = (float)lua_tonumber(L, 5);
    }
    return 0;
}
int e_getName(lua_State* L) { Entity* e = entArg(L, 1); if (!e) return 0; lua_pushstring(L, e->name.c_str()); return 1; }
int e_setName(lua_State* L) { if (Entity* e = entArg(L, 1)) e->name = luaL_checkstring(L, 2); return 0; }
int e_child(lua_State* L) {
    const EntityId c = g->scene->findByName(idArg(L, 1), luaL_checkstring(L, 2));
    if (c == kNoEntity) { lua_pushnil(L); return 1; }
    pushHandle(L, c);
    return 1;
}
int e_exists(lua_State* L) { lua_pushboolean(L, entArg(L, 1) != nullptr); return 1; }

const luaL_Reg kEntityMethods[] = {
    {"getPosition", e_getPosition}, {"setPosition", e_setPosition}, {"getRotation", e_getRotation},
    {"setRotation", e_setRotation}, {"getScale", e_getScale}, {"setScale", e_setScale}, {"move", e_move},
    {"rotate", e_rotate}, {"getWorldPosition", e_getWorldPosition}, {"distanceTo", e_distanceTo},
    {"setColor", e_setColor}, {"setTransparency", e_setTransparency}, {"setMetallic", e_setMetallic},
    {"setRoughness", e_setRoughness}, {"setEmissive", e_setEmissive}, {"setVisible", e_setVisible},
    {"setAnchored", e_setAnchored}, {"setLight", e_setLight}, {"getName", e_getName}, {"setName", e_setName},
    {"child", e_child}, {"exists", e_exists}, {nullptr, nullptr}};

// ---- global functions ---------------------------------------------------------------------------------
int g_print(lua_State* L) {
    std::string out;
    const int n = lua_gettop(L);
    for (int i = 1; i <= n; ++i) {
        size_t len = 0;
        const char* s = luaL_tolstring(L, i, &len);
        if (i > 1) out += "\t";
        out.append(s, len);
        lua_pop(L, 1);
    }
    if (g && g->log) g->log(false, out);
    return 0;
}
int g_find(lua_State* L) {
    const EntityId id = g->scene->findByName(g->scene->root(), luaL_checkstring(L, 1));
    if (id == kNoEntity) { lua_pushnil(L); return 1; }
    pushHandle(L, id);
    return 1;
}
int g_spawn(lua_State* L) {      // spawn("cube", x, y, z [, name])
    std::string shape = luaL_checkstring(L, 1);
    std::transform(shape.begin(), shape.end(), shape.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    static const std::map<std::string, Shape> shapes = {
        {"cube", Shape::Cube}, {"sphere", Shape::Sphere}, {"cylinder", Shape::Cylinder}, {"cone", Shape::Cone},
        {"torus", Shape::Torus}, {"wedge", Shape::Wedge}, {"plane", Shape::Plane}, {"water", Shape::Water}, {"folder", Shape::None}};
    auto it = shapes.find(shape);
    if (it == shapes.end()) return luaL_error(L, "spawn: unknown shape '%s' (try cube, sphere, cylinder, cone, torus, wedge, plane)", shape.c_str());
    const std::string name = luaL_optstring(L, 5, it->second == Shape::None ? "Folder" : shapeName(it->second));
    const EntityId id = g->scene->create(name, it->second, g->scene->root());
    Entity* e = g->scene->get(id);
    e->position = vec3Args(L, 2);
    e->scale = glm::vec3(2.f);
    e->color = glm::vec3(0.8f, 0.8f, 0.82f);
    pushHandle(L, id);
    return 1;
}
int g_destroy(lua_State* L) { g->scene->destroy(idArg(L, 1)); return 0; }
int g_time(lua_State* L) { lua_pushnumber(L, g->time); return 1; }

// Environment settings by name
float* envField(const std::string& k) {
    Environment& e = g->scene->environment;
    static const std::map<std::string, float Environment::*> fields = {
        {"timeOfDay", &Environment::timeOfDay}, {"sunIntensity", &Environment::sunIntensity}, {"cloudCoverage", &Environment::cloudCoverage},
        {"cloudDensity", &Environment::cloudDensity}, {"cloudWind", &Environment::cloudWind}, {"fogDensity", &Environment::fogDensity},
        {"exposure", &Environment::exposure}, {"ambient", &Environment::ambient}, {"saturation", &Environment::saturation},
        {"contrast", &Environment::contrast}, {"bloomIntensity", &Environment::bloomIntensity}, {"vignette", &Environment::vignette},
        {"filmGrain", &Environment::filmGrain}, {"warmth", &Environment::warmth}, {"sunAzimuth", &Environment::sunAzimuth},
        {"starBrightness", &Environment::starBrightness}};
    auto it = fields.find(k);
    return it == fields.end() ? nullptr : &(e.*(it->second));
}
int g_setEnvironment(lua_State* L) {
    float* f = envField(luaL_checkstring(L, 1));
    if (!f) return luaL_error(L, "setEnvironment: unknown setting '%s'", lua_tostring(L, 1));
    *f = (float)luaL_checknumber(L, 2);
    return 0;
}
int g_getEnvironment(lua_State* L) {
    float* f = envField(luaL_checkstring(L, 1));
    if (!f) return luaL_error(L, "getEnvironment: unknown setting '%s'", lua_tostring(L, 1));
    lua_pushnumber(L, *f);
    return 1;
}
int in_down(lua_State* L) {
    std::string k = luaL_checkstring(L, 1);
    std::transform(k.begin(), k.end(), k.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    lua_pushboolean(L, g->down && g->down->count(k));
    return 1;
}
int in_pressed(lua_State* L) {
    std::string k = luaL_checkstring(L, 1);
    std::transform(k.begin(), k.end(), k.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    lua_pushboolean(L, g->pressed && g->pressed->count(k));
    return 1;
}

void openSandbox(lua_State* L) {
    luaL_requiref(L, "_G", luaopen_base, 1); lua_pop(L, 1);
    luaL_requiref(L, "table", luaopen_table, 1); lua_pop(L, 1);
    luaL_requiref(L, "string", luaopen_string, 1); lua_pop(L, 1);
    luaL_requiref(L, "math", luaopen_math, 1); lua_pop(L, 1);
    luaL_requiref(L, "utf8", luaopen_utf8, 1); lua_pop(L, 1);
    luaL_requiref(L, "coroutine", luaopen_coroutine, 1); lua_pop(L, 1);
    for (const char* name : {"dofile", "loadfile", "require", "collectgarbage"}) { lua_pushnil(L); lua_setglobal(L, name); }
}

std::string errorText(lua_State* L) {
    const char* m = lua_tostring(L, -1);
    std::string s = m ? m : "(unknown error)";
    lua_pop(L, 1);
    return s;
}

// Calls the function on top of the stack (with 'nargs' arguments already pushed) under the loop guard.
bool guardedCall(lua_State* L, int nargs, std::string& error) {
    g_budget = 0;
    if (lua_pcall(L, nargs, 0, 0) != LUA_OK) { error = errorText(L); return false; }
    return true;
}

} // namespace

ScriptEngine::ScriptEngine() : m_impl(new Impl) {}
ScriptEngine::~ScriptEngine() { stop(); delete m_impl; }
bool ScriptEngine::running() const { return m_impl->L != nullptr; }

bool ScriptEngine::check(const std::string& source, std::string& error) {
    lua_State* L = luaL_newstate();
    const int r = luaL_loadbufferx(L, source.data(), source.size(), "script", "t");
    if (r != LUA_OK) { const char* m = lua_tostring(L, -1); error = m ? m : "syntax error"; }
    lua_close(L);
    return r == LUA_OK;
}

void ScriptEngine::start(Scene& scene, LogFn log) {
    stop();
    Impl& I = *m_impl;
    I.scene = &scene;
    I.log = std::move(log);
    I.time = 0.0;
    I.L = luaL_newstate();
    lua_State* L = I.L;
    g = m_impl;
    openSandbox(L);
    lua_sethook(L, hook, LUA_MASKCOUNT, 100000);

    // object type
    luaL_newmetatable(L, "ForgeEntity");
    lua_newtable(L);
    luaL_setfuncs(L, kEntityMethods, 0);
    lua_setfield(L, -2, "__index");
    lua_pop(L, 1);

    // globals
    lua_register(L, "print", g_print);
    lua_register(L, "log", g_print);
    lua_register(L, "find", g_find);
    lua_register(L, "spawn", g_spawn);
    lua_register(L, "destroy", g_destroy);
    lua_register(L, "time", g_time);
    lua_register(L, "setEnvironment", g_setEnvironment);
    lua_register(L, "getEnvironment", g_getEnvironment);
    lua_newtable(L);
    lua_pushcfunction(L, in_down); lua_setfield(L, -2, "down");
    lua_pushcfunction(L, in_pressed); lua_setfield(L, -2, "pressed");
    lua_setglobal(L, "Input");

    // one environment per script instance, so scripts do not trample each other's variables
    std::vector<std::pair<EntityId, std::string>> attached;
    scene.forEach([&](const Entity& e) { if (e.script != 0) attached.push_back({e.id, e.name}); });
    for (const auto& [id, ename] : attached) {
        const Entity* e = scene.get(id);
        const ScriptAsset* asset = e ? scene.findScript(e->script) : nullptr;
        if (!asset) continue;
        const std::string label = asset->name + " on " + ename;
        Impl::Instance inst{id, label};

        lua_newtable(L);                                  // env
        lua_newtable(L);                                  // metatable { __index = _G }
        lua_pushglobaltable(L);
        lua_setfield(L, -2, "__index");
        lua_setmetatable(L, -2);
        pushHandle(L, id);
        lua_setfield(L, -2, "self");
        lua_pushvalue(L, -1);
        inst.env = luaL_ref(L, LUA_REGISTRYINDEX);        // keep it alive (pops the copy)

        if (luaL_loadbufferx(L, asset->source.data(), asset->source.size(), asset->name.c_str(), "t") != LUA_OK) {
            I.log(true, "Script '" + label + "': " + errorText(L));
            lua_pop(L, 1);                                // env
            inst.failed = true;
            I.instances.push_back(inst);
            continue;
        }
        lua_pushvalue(L, -2);                             // env as the chunk's _ENV
        lua_setupvalue(L, -2, 1);
        std::string err;
        if (!guardedCall(L, 0, err)) { I.log(true, "Script '" + label + "': " + err); inst.failed = true; }
        lua_pop(L, 1);                                    // env
        I.instances.push_back(inst);
    }

    // onStart
    for (Impl::Instance& inst : I.instances) {
        if (inst.failed) continue;
        lua_rawgeti(L, LUA_REGISTRYINDEX, inst.env);
        lua_getfield(L, -1, "onStart");
        if (lua_isfunction(L, -1)) {
            std::string err;
            if (!guardedCall(L, 0, err)) { I.log(true, "Script '" + inst.name + "': " + err); inst.failed = true; }
        } else {
            lua_pop(L, 1);
        }
        lua_pop(L, 1);                                    // env
    }
}

void ScriptEngine::update(float dt, const std::set<std::string>& keysDown, const std::set<std::string>& keysPressed) {
    Impl& I = *m_impl;
    if (!I.L) return;
    g = m_impl;
    I.time += dt;
    I.down = &keysDown;
    I.pressed = &keysPressed;
    lua_State* L = I.L;
    for (Impl::Instance& inst : I.instances) {
        if (inst.failed) continue;
        if (!I.scene->get(inst.id)) continue;             // the object was deleted
        lua_rawgeti(L, LUA_REGISTRYINDEX, inst.env);
        lua_getfield(L, -1, "onUpdate");
        if (lua_isfunction(L, -1)) {
            lua_pushnumber(L, dt);
            std::string err;
            if (!guardedCall(L, 1, err)) { I.log(true, "Script '" + inst.name + "': " + err + "  (script stopped)"); inst.failed = true; }
        } else {
            lua_pop(L, 1);
        }
        lua_pop(L, 1);                                    // env
    }
    I.down = nullptr;
    I.pressed = nullptr;
}

void ScriptEngine::stop() {
    Impl& I = *m_impl;
    if (I.L) { lua_close(I.L); I.L = nullptr; }
    I.instances.clear();
    I.scene = nullptr;
    if (g == m_impl) g = nullptr;
}

bool ScriptEngine::runGuiClick(Scene& scene, const std::string& source,
                               std::string& text, bool& visible, glm::vec3& color, int& clicks,
                               std::string& error) {
    if (source.empty()) return true;
    Impl tmp;
    tmp.scene = &scene;
    tmp.log = [&](bool isErr, const std::string& msg) { if (isErr) error = msg; };
    Impl* prevG = g;
    g = &tmp;

    lua_State* L = luaL_newstate();
    if (!L) { g = prevG; error = "Out of memory"; return false; }
    luaL_requiref(L, "_G", luaopen_base, 1); lua_pop(L, 1);
    luaL_requiref(L, "math", luaopen_math, 1); lua_pop(L, 1);
    luaL_requiref(L, "string", luaopen_string, 1); lua_pop(L, 1);
    luaL_requiref(L, "table", luaopen_table, 1); lua_pop(L, 1);

    luaL_newmetatable(L, "ForgeEntity");
    luaL_newlib(L, kEntityMethods);
    lua_setfield(L, -2, "__index");
    lua_pop(L, 1);

    lua_register(L, "find", g_find);
    lua_register(L, "spawn", g_spawn);
    lua_register(L, "print", g_print);

    lua_newtable(L);
    lua_pushstring(L, text.c_str()); lua_setfield(L, -2, "text");
    lua_pushboolean(L, visible ? 1 : 0); lua_setfield(L, -2, "visible");
    lua_pushinteger(L, (lua_Integer)clicks); lua_setfield(L, -2, "clicks");
    lua_pushnumber(L, color.r); lua_setfield(L, -2, "r");
    lua_pushnumber(L, color.g); lua_setfield(L, -2, "g");
    lua_pushnumber(L, color.b); lua_setfield(L, -2, "b");
    lua_setglobal(L, "gui");

    g_budget = 0;
    lua_sethook(L, hook, LUA_MASKCOUNT, 5000);
    bool ok = (luaL_loadbuffer(L, source.c_str(), source.size(), "gui_script") == LUA_OK) &&
              (lua_pcall(L, 0, 0, 0) == LUA_OK);
    if (ok) {
        lua_getglobal(L, "onClick");
        if (lua_isfunction(L, -1)) ok = (lua_pcall(L, 0, 0, 0) == LUA_OK);
        else lua_pop(L, 1);
    }
    if (!ok) {
        error = lua_tostring(L, -1) ? lua_tostring(L, -1) : "Lua error";
    } else {
        lua_getglobal(L, "gui");
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "text");    if (lua_isstring(L, -1)) text = lua_tostring(L, -1); lua_pop(L, 1);
            lua_getfield(L, -1, "visible"); if (lua_isboolean(L, -1)) visible = lua_toboolean(L, -1) != 0; lua_pop(L, 1);
            lua_getfield(L, -1, "clicks");  if (lua_isinteger(L, -1)) clicks = (int)lua_tointeger(L, -1); lua_pop(L, 1);
            lua_getfield(L, -1, "r");       if (lua_isnumber(L, -1)) color.r = (float)lua_tonumber(L, -1); lua_pop(L, 1);
            lua_getfield(L, -1, "g");       if (lua_isnumber(L, -1)) color.g = (float)lua_tonumber(L, -1); lua_pop(L, 1);
            lua_getfield(L, -1, "b");       if (lua_isnumber(L, -1)) color.b = (float)lua_tonumber(L, -1); lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }
    lua_close(L);
    g = prevG;
    return ok;
}

} // namespace engine
