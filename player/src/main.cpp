#include <SDL3/SDL.h>
#include <glad/gl.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>
#include <nlohmann/json.hpp>
#include <stb_image.h>

#include "AppIcon.h"
#include "NetClientServer.h"
#include "engine/Animation.h"
#include "engine/Camera.h"
#include "engine/Character.h"
#include "engine/GameLoop.h"
#include "engine/Physics.h"
#include "engine/Picking.h"
#include "engine/Renderer.h"
#include "engine/Scene.h"
#include "engine/Script.h"
#include "engine/Serialization.h"
#include "engine/Water.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace engine;
using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {

struct DialogResult {
    std::mutex mutex;
    std::string tag;
    std::string path;
    bool ready = false;
};
DialogResult g_dialog;
std::string g_pendingTag;

void SDLCALL onFilePicked(void*, const char* const* files, int) {
    if (!files || !files[0]) return;
    std::lock_guard<std::mutex> lock(g_dialog.mutex);
    g_dialog.tag = g_pendingTag;
    g_dialog.path = files[0];
    g_dialog.ready = true;
}

void browseFile(SDL_Window* win, const std::string& tag, bool isImage) {
    static const SDL_DialogFileFilter forgeFilters[] = {{"Forge Place Files (.forge)", "forge"}, {"All files", "*"}};
    static const SDL_DialogFileFilter imgFilters[]   = {{"Images (PNG, JPG, BMP)", "png;jpg;jpeg;bmp;tga"}, {"All files", "*"}};
    g_pendingTag = tag;
    SDL_ShowOpenFileDialog(onFilePicked, nullptr, win, isImage ? imgFilters : forgeFilters, 2, nullptr, false);
}

GLuint loadTexture2D(const std::string& path) {
    if (path.empty() || !fs::exists(path)) return 0;
    int w = 0, h = 0, ch = 0;
    unsigned char* data = stbi_load(path.c_str(), &w, &h, &ch, 4);
    if (!data) return 0;
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    glBindTexture(GL_TEXTURE_2D, 0);
    stbi_image_free(data);
    return tex;
}

    std::string username;
    std::string status = "Online";
    glm::vec3 skin{0.93f, 0.74f, 0.56f};
    glm::vec3 shirt{0.20f, 0.45f, 0.85f};
};

struct UserAccount {
    bool isAdmin = false;
    std::string username;
    std::string password;
    std::string bio = "Building & playing in Forge!";
    glm::vec3 skin{0.93f, 0.74f, 0.56f};
    glm::vec3 shirt{0.20f, 0.45f, 0.85f};
    glm::vec3 pants{0.20f, 0.22f, 0.30f};
    std::vector<std::string> recentGameIds;
};

struct PublishedGame {
    std::string id;
    std::string title;
    std::string creator;
    std::string description;
    std::string forgePath;
    std::string thumbPath;
    std::string bannerPath;
    glm::vec3 accentColor{0.18f, 0.55f, 0.85f};
    int plays = 128;
    int likesPct = 94;
    GLuint thumbTex = 0;
    GLuint bannerTex = 0;
    bool texturesLoaded = false;
};

fs::path hubRootDir() {
    fs::path dir = fs::current_path() / "forge_hub";
    std::error_code ec;
    fs::create_directories(dir / "games", ec);
    fs::create_directories(dir / "media", ec);
    return dir;
}

void saveHubData(const std::vector<UserAccount>& accounts, const std::vector<PublishedGame>& games) {
    const fs::path dir = hubRootDir();
    json jAcc = json::array();
    for (const auto& a : accounts) {
        jAcc.push_back({
            {"username", a.username}, {"password", a.password}, {"bio", a.bio}, {"isAdmin", a.isAdmin},
            {"skin", {a.skin.r, a.skin.g, a.skin.b}},
            {"shirt", {a.shirt.r, a.shirt.g, a.shirt.b}},
            {"pants", {a.pants.r, a.pants.g, a.pants.b}},
             {"recent", a.recentGameIds}
        });
    }
    std::ofstream(dir / "accounts.json") << jAcc.dump(2);

    json jGames = json::array();
    for (const auto& g : games) {
        jGames.push_back({
            {"id", g.id}, {"title", g.title}, {"creator", g.creator}, {"description", g.description},
            {"forgePath", g.forgePath}, {"thumbPath", g.thumbPath}, {"bannerPath", g.bannerPath},
            {"accent", {g.accentColor.r, g.accentColor.g, g.accentColor.b}},
            {"plays", g.plays}, {"likesPct", g.likesPct}
        });
    }
    std::ofstream(dir / "games.json") << jGames.dump(2);
}

void loadHubData(std::vector<UserAccount>& accounts, std::vector<PublishedGame>& games) {
    accounts.clear();
    games.clear();
    const fs::path dir = hubRootDir();

    if (fs::exists(dir / "accounts.json")) {
        try {
            json jAcc = json::parse(std::ifstream(dir / "accounts.json"));
            for (const auto& item : jAcc) {
                UserAccount a;
                a.username = item.value("username", "Player");
                a.password = item.value("password", "");
                a.bio      = item.value("bio", "Playing in Forge!");
                a.isAdmin  = item.value("isAdmin", false);
                if (item.contains("skin") && item["skin"].size() == 3)
                    a.skin = {item["skin"][0], item["skin"][1], item["skin"][2]};
                if (item.contains("shirt") && item["shirt"].size() == 3)
                    a.shirt = {item["shirt"][0], item["shirt"][1], item["shirt"][2]};
                if (item.contains("pants") && item["pants"].size() == 3)
                    a.pants = {item["pants"][0], item["pants"][1], item["pants"][2]};
                if (item.contains("recent")) {
                    for (const auto& r : item["recent"]) a.recentGameIds.push_back(r.get<std::string>());
                }
                accounts.push_back(a);
            }
        } catch (...) {}
    }

    if (fs::exists(dir / "games.json")) {
        try {
            json jGames = json::parse(std::ifstream(dir / "games.json"));
            for (const auto& item : jGames) {
                PublishedGame g;
                g.id          = item.value("id", "game_1");
                g.title       = item.value("title", "Untitled Experience");
                g.creator     = item.value("creator", "ForgeOfficial");
                g.description = item.value("description", "");
                g.forgePath   = item.value("forgePath", "");
                g.thumbPath   = item.value("thumbPath", "");
                g.bannerPath  = item.value("bannerPath", "");
                if (item.contains("accent") && item["accent"].size() == 3)
                    g.accentColor = {item["accent"][0], item["accent"][1], item["accent"][2]};
                g.plays    = item.value("plays", 100);
                g.likesPct = item.value("likesPct", 95);
                games.push_back(g);
            }
        } catch (...) {}
    }

    if (games.empty()) {
        PublishedGame g1;
        g1.id = "builtin_island";
        g1.title = "Tropical Island Sandbox";
        g1.creator = "ForgeOfficial";
        g1.description = "Explore the sunlit island, swim in the dynamic ocean waves, push crates & beach balls, and invite friends via Multiplayer!";
        g1.accentColor = {0.14f, 0.58f, 0.42f};
        g1.plays = 1420;
        g1.likesPct = 97;
        games.push_back(g1);

        PublishedGame g2;
        g2.id = "builtin_obby";
        g2.title = "Sky Ring Obby & Physics Arena";
        g2.creator = "ForgeOfficial";
        g2.description = "Test your R6 parkour skills around the Gold Ring and push dynamic blocks with friends.";
        g2.accentColor = {0.72f, 0.34f, 0.16f};
        g2.plays = 864;
        g2.likesPct = 92;
        games.push_back(g2);
}
}
void buildDemoIsland(Scene& scene, bool obbyVariant = false) {
scene = Scene();
ensureDefaultAnimations(scene);
Material brick;
brick.name = "Red Brick"; brick.color = {0.62f, 0.25f, 0.18f}; brick.color2 = {0.75f, 0.72f, 0.66f};
brick.pattern = 3; brick.patternScale = 1.f; brick.roughness = 0.9f;
const AssetId brickId = scene.addMaterial(brick);
auto make = [&](const char* name, Shape shape, glm::vec3 pos, glm::vec3 scale, glm::vec3 color,
float metallic, float roughness) {
EntityId id = scene.create(name, shape);
Entity* e = scene.get(id);
e->position = pos; e->scale = scale; e->color = color;
e->metallic = metallic; e->roughness = roughness;
return id;
};
make("Island", Shape::Cube, {0.f, -1.f, 0.f}, {44.f, 2.f, 44.f}, {0.76f, 0.68f, 0.50f}, 0.f, 0.88f);
EntityId ocean = make("Ocean", Shape::Water, {0.f, -0.4f, 0.f}, {420.f, 8.f, 420.f}, {0.02f, 0.20f, 0.30f}, 0.f, 0.05f);
scene.get(ocean)->collidable = false;
make("Gold",     Shape::Sphere, {-6.f, 1.5f, -4.f}, {2.f, 2.f, 2.f}, {1.00f, 0.77f, 0.34f}, 1.0f, 0.22f);
make("Chrome",   Shape::Sphere, {-2.f, 1.5f, -4.f}, {2.f, 2.f, 2.f}, {0.90f, 0.90f, 0.92f}, 1.0f, 0.05f);
make("Plastic",  Shape::Sphere, { 2.f, 1.5f, -4.f}, {2.f, 2.f, 2.f}, {0.80f, 0.12f, 0.10f}, 0.0f, 0.30f);
make("Concrete", Shape::Sphere, { 6.f, 1.5f, -4.f}, {2.f, 2.f, 2.f}, {0.55f, 0.55f, 0.53f}, 0.0f, 0.92f);
EntityId pillar = make("Brick Pillar", Shape::Cylinder, {9.f, 3.5f, 3.f}, {2.5f, 6.f, 2.5f}, {1, 1, 1}, 0.f, 0.9f);
scene.get(pillar)->material = brickId;
EntityId ring = make("Gold Ring", Shape::Torus, {0.f, 3.f, -8.f}, {5.f, 5.f, 5.f}, {1.00f, 0.77f, 0.34f}, 1.0f, 0.2f);
scene.get(ring)->rotation = {90.f, 0.f, 0.f};
EntityId crate = make("Crate", Shape::Cube, {4.f, 2.f, 6.f}, {2.f, 2.f, 2.f}, {0.45f, 0.28f, 0.14f}, 0.f, 0.65f);
scene.get(crate)->anchored = false;
EntityId ball = make("Beach Ball", Shape::Sphere, {-4.f, 2.f, 6.f}, {2.f, 2.f, 2.f}, {0.95f, 0.45f, 0.12f}, 0.f, 0.35f);
scene.get(ball)->anchored = false;
if (obbyVariant) {
for (int i = 0; i < 6; ++i) {
make("Obby Step", Shape::Cube,
{-12.f + i * 4.5f, 1.5f + i * 1.3f, -12.f},
{3.2f, 0.6f, 3.2f},
{0.15f + 0.12f * i, 0.75f - 0.08f * i, 0.90f}, 0.f, 0.3f);
}
}
createPlayer(scene, {0.f, 4.f, 8.f}, scene.root());
}
void applyRobloxHubTheme(float scale) {
    ImGuiStyle& s = ImGui::GetStyle();
    s = ImGuiStyle();
    ImGui::StyleColorsDark();
    s.WindowRounding    = 12.f;
    s.ChildRounding     = 12.f;
    s.FrameRounding     = 8.f;
    s.PopupRounding     = 10.f;
    s.ScrollbarRounding = 8.f;
    s.GrabRounding      = 8.f;
    s.TabRounding       = 8.f;
    s.WindowPadding     = ImVec2(16.f, 14.f);
    s.FramePadding      = ImVec2(12.f, 8.f);
    s.ItemSpacing       = ImVec2(10.f, 9.f);
    s.ItemInnerSpacing  = ImVec2(8.f, 6.f);
    s.ScrollbarSize     = 10.f;
    s.WindowBorderSize  = 1.f;
    s.ChildBorderSize   = 1.f;
    s.FrameBorderSize   = 0.f;
    s.ScaleAllSizes(scale);

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text]                 = ImVec4(0.95f, 0.96f, 0.98f, 1.00f);
    c[ImGuiCol_TextDisabled]         = ImVec4(0.56f, 0.60f, 0.68f, 1.00f);
    c[ImGuiCol_WindowBg]             = ImVec4(0.067f, 0.075f, 0.094f, 1.00f);
    c[ImGuiCol_ChildBg]              = ImVec4(0.094f, 0.106f, 0.133f, 1.00f);
    c[ImGuiCol_PopupBg]              = ImVec4(0.090f, 0.102f, 0.129f, 0.98f);
    c[ImGuiCol_Border]               = ImVec4(0.180f, 0.200f, 0.245f, 0.80f);
    c[ImGuiCol_Separator]            = ImVec4(0.180f, 0.200f, 0.245f, 0.70f);
    c[ImGuiCol_FrameBg]              = ImVec4(0.122f, 0.137f, 0.173f, 1.00f);
    c[ImGuiCol_FrameBgHovered]       = ImVec4(0.165f, 0.184f, 0.231f, 1.00f);
    c[ImGuiCol_FrameBgActive]        = ImVec4(0.195f, 0.218f, 0.270f, 1.00f);
    c[ImGuiCol_Button]               = ImVec4(0.145f, 0.165f, 0.208f, 1.00f);
    c[ImGuiCol_ButtonHovered]        = ImVec4(0.205f, 0.230f, 0.285f, 1.00f);
    c[ImGuiCol_ButtonActive]         = ImVec4(0.000f, 0.720f, 0.435f, 1.00f);
    c[ImGuiCol_Header]               = ImVec4(0.155f, 0.175f, 0.220f, 1.00f);
    c[ImGuiCol_HeaderHovered]        = ImVec4(0.215f, 0.240f, 0.295f, 1.00f);
    c[ImGuiCol_HeaderActive]         = ImVec4(0.000f, 0.690f, 0.435f, 0.85f);
    c[ImGuiCol_ScrollbarBg]          = ImVec4(0.060f, 0.067f, 0.085f, 0.00f);
    c[ImGuiCol_ScrollbarGrab]        = ImVec4(0.220f, 0.245f, 0.300f, 0.85f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.300f, 0.335f, 0.405f, 1.00f);
    c[ImGuiCol_ScrollbarGrabActive]  = ImVec4(0.000f, 0.720f, 0.435f, 1.00f);
    c[ImGuiCol_SliderGrab]           = ImVec4(0.000f, 0.720f, 0.435f, 1.00f);
    c[ImGuiCol_CheckMark]            = ImVec4(0.000f, 0.820f, 0.500f, 1.00f);
}
std::string serializeSceneToString(const Scene& scene) {
const auto tmp = fs::temp_directory_path() / ("forge_player_net_" + std::to_string(SDL_GetTicks()) + ".forge");
std::string err;
if (!saveScene(scene, tmp.string(), err)) return {};
std::ifstream ifs(tmp, std::ios::binary);
std::ostringstream ss;
ss << ifs.rdbuf();
return ss.str();
}
bool loadSceneFromString(Scene& scene, const std::string& jsonStr, std::string& err) {
const auto tmp = fs::temp_directory_path() / ("forge_player_recv_" + std::to_string(SDL_GetTicks()) + ".forge");
{
std::ofstream ofs(tmp, std::ios::binary);
ofs.write(jsonStr.data(), (std::streamsize)jsonStr.size());
}
return loadScene(scene, tmp.string(), err);
}
bool containsIgnoreCase(const std::string& hay, const std::string& needle) {
if (needle.empty()) return true;
auto it = std::search(hay.begin(), hay.end(), needle.begin(), needle.end(),
[](char a, char b) { return std::tolower((unsigned char)a) == std::tolower((unsigned char)b); });
return it != hay.end();
}
void drawRoundedAvatarCircle(ImDrawList* dl, ImVec2 center, float radius, const glm::vec3& skinParam, const glm::vec3& shirtParam, const std::string& label, bool onlineBadge) {
const ImU32 bgCol    = IM_COL32(45, 49, 58, 255);
const ImU32 shirtCol = IM_COL32((int)(shirtParam.r * 255), (int)(shirtParam.g * 255), (int)(shirtParam.b * 255), 255);
const ImU32 skinCol  = IM_COL32((int)(skinParam.r * 255), (int)(skinParam.g * 255), (int)(skinParam.b * 255), 255);
dl->AddCircleFilled(center, radius, bgCol, 36);
dl->AddRectFilled(ImVec2(center.x - radius * 0.45f, center.y + radius * 0.08f),
ImVec2(center.x + radius * 0.45f, center.y + radius * 0.68f), shirtCol, radius * 0.22f);
dl->AddRectFilled(ImVec2(center.x - radius * 0.28f, center.y - radius * 0.46f),
ImVec2(center.x + radius * 0.28f, center.y + radius * 0.08f), skinCol, radius * 0.16f);
dl->AddCircleFilled(ImVec2(center.x - radius * 0.10f, center.y - radius * 0.22f), radius * 0.05f, IM_COL32(25, 25, 28, 255));
dl->AddCircleFilled(ImVec2(center.x + radius * 0.10f, center.y - radius * 0.22f), radius * 0.05f, IM_COL32(25, 25, 28, 255));
dl->AddCircle(center, radius, IM_COL32(70, 76, 88, 255), 36, 1.5f);
if (onlineBadge) {
const ImVec2 bPos(center.x + radius * 0.68f, center.y + radius * 0.68f);
dl->AddCircleFilled(bPos, radius * 0.24f, IM_COL32(25, 27, 31, 255), 20);
dl->AddCircleFilled(bPos, radius * 0.17f, IM_COL32(0, 195, 110, 255), 20);
}
if (!label.empty()) {
const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
dl->AddText(ImVec2(center.x - ts.x * 0.5f, center.y + radius + 5.f), IM_COL32(225, 228, 235, 255), label.c_str());
}
}
int main(int argc, char** argv) {
if (!SDL_Init(SDL_INIT_VIDEO)) return 1;
SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#ifdef __APPLE__
SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif
SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
SDL_Window* window = SDL_CreateWindow("Forge Player", 1520, 880,
SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
if (!window) return 1;
SDL_GLContext gl = SDL_GL_CreateContext(window);
if (!gl) return 1;
SDL_GL_MakeCurrent(window, gl);
{
int iw = 0, ih = 0, in = 0;
unsigned char* pixels = stbi_load_from_memory(kAppIconPng, (int)kAppIconPngSize, &iw, &ih, &in, 4);
if (pixels) {
if (SDL_Surface* icon = SDL_CreateSurfaceFrom(iw, ih, SDL_PIXELFORMAT_RGBA32, pixels, iw * 4)) {
SDL_SetWindowIcon(window, icon);
SDL_DestroySurface(icon);
}
stbi_image_free(pixels);
}
}
if (!gladLoadGL((GLADloadfunc)SDL_GL_GetProcAddress)) return 1;
SDL_GL_SetSwapInterval(1);
SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
SDL_ShowWindow(window);
IMGUI_CHECKVERSION();
ImGui::CreateContext();
ImGuiIO& io = ImGui::GetIO();
io.IniFilename = nullptr;
float uiScale = SDL_GetWindowDisplayScale(window) / SDL_GetWindowPixelDensity(window);
if (uiScale <= 0.f) uiScale = 1.f;
io.FontGlobalScale = uiScale;
applyRobloxHubTheme(uiScale);
ImGui_ImplSDL3_InitForOpenGL(window, gl);
ImGui_ImplOpenGL3_Init("#version 330 core");
std::vector<UserAccount> accounts;
std::vector<PublishedGame> games;
loadHubData(accounts, games);
int loggedInIdx = -1;
enum class HubPage { Home, Charts, Profile, Connect, Avatar, Create, Settings, GameDetails };
HubPage activePage = HubPage::Home;
int selectedGameIdx = 0;
bool escSettingsOpen = false;
float settingSensitivity = 0.15f;
float settingFov = 60.f;
bool settingVsync = true;
bool settingFullscreen = false;
bool settingShowPlayers = true;
int settingGraphicsQuality = 2;  // 0 Low, 1 Medium, 2 High, 3 Ultra
int settingGraphicsEngine = 0;   // 0 Standard (OpenGL 3.3), 1 Performance, 2 Compatibility / Mobile-Ready
float settingRenderScale = 1.0f; // 0.50 .. 1.00
Scene scene;
auto applyGraphicsSettings = [&](Scene& sc) {
Environment& env = sc.environment;
if (settingGraphicsEngine == 2) {
// Compatibility / Low-End / Mobile-Ready profile
env.shadows = false;
env.clouds = false;
env.reflections = 0;
env.caustics = false;
env.bloom = false;
env.waterInteraction = false;
return;
}
if (settingGraphicsEngine == 1) {
// High-FPS Performance profile
env.shadows = true;
env.shadowQuality = 0;
env.shadowDistance = 32.f;
env.clouds = true;
env.cloudQuality = 0;
env.reflections = 0;
env.caustics = false;
env.bloom = false;
env.waterInteraction = true;
return;
}
switch (settingGraphicsQuality) {
case 0: // Low
env.shadows = false;
env.clouds = false;
env.reflections = 0;
env.caustics = false;
env.bloom = false;
env.waterInteraction = false;
break;
case 1: // Medium
env.shadows = true;
env.shadowQuality = 0;
env.shadowDistance = 36.f;
env.clouds = true;
env.cloudQuality = 0;
env.reflections = 1;
env.caustics = true;
env.bloom = true;
env.waterInteraction = true;
break;
case 3: // Best (exact original Forge look & speed)
env.shadows = true;
env.shadowQuality = 1;
env.shadowDistance = 48.f;
env.clouds = true;
env.cloudQuality = 1;
env.reflections = 1;
env.caustics = true;
env.bloom = true;
env.waterInteraction = true;
break;
default: // High
env.shadows = true;
env.shadowQuality = 1;
env.shadowDistance = 48.f;
env.clouds = true;
env.cloudQuality = 1;
env.reflections = 1;
env.caustics = true;
env.bloom = true;
env.waterInteraction = true;
break;
}
};
auto loadSettings = [&]() {
std::ifstream ifs(hubRootDir() / "settings.json");
if (!ifs) return;
try {
json j = json::parse(ifs);
settingSensitivity = std::clamp(j.value("sensitivity", 0.15f), 0.05f, 0.50f);
settingFov = std::clamp(j.value("fov", 60.f), 50.f, 100.f);
settingVsync = j.value("vsync", true);
settingFullscreen = j.value("fullscreen", false);
settingShowPlayers = j.value("showPlayers", true);
settingGraphicsQuality = std::clamp(j.value("graphicsQuality", 2), 0, 3);
settingGraphicsEngine = std::clamp(j.value("graphicsEngine", 0), 0, 2);
settingRenderScale = std::clamp(j.value("renderScale", 1.0f), 0.5f, 1.0f);
} catch (...) {}
};
auto saveSettings = [&]() {
std::ofstream ofs(hubRootDir() / "settings.json");
if (!ofs) return;
json j = {
{"sensitivity", settingSensitivity},
{"fov", settingFov},
{"vsync", settingVsync},
{"fullscreen", settingFullscreen},
{"showPlayers", settingShowPlayers},
{"graphicsQuality", settingGraphicsQuality},
{"graphicsEngine", settingGraphicsEngine},
{"renderScale", settingRenderScale}
};
ofs << j.dump(2);
};
loadSettings();
SDL_GL_SetSwapInterval(settingVsync ? 1 : 0);
if (settingFullscreen) SDL_SetWindowFullscreen(window, true);
auto drawSettingsControls = [&]() {
bool changed = false;
ImGui::TextDisabled("GRAPHICS");
ImGui::Spacing();
static const char* kQualNames[4] = {"Low (Fast)", "Medium (Balanced)", "High (Smooth)", "Best (Original Default)"};
ImGui::SetNextItemWidth(-1.f);
if (ImGui::Combo("Graphics Quality", &settingGraphicsQuality, kQualNames, 4)) {
if (settingGraphicsQuality == 0) settingRenderScale = 0.65f;
else if (settingGraphicsQuality == 1) settingRenderScale = 0.85f;
else settingRenderScale = 1.0f;
applyGraphicsSettings(scene);
changed = true;
}
static const char* kEngNames[3] = {"OpenGL 3.3 (Standard)", "Performance (High FPS)", "Compatibility (Low-End / Mobile)"};
ImGui::SetNextItemWidth(-1.f);
if (ImGui::Combo("Graphics Engine", &settingGraphicsEngine, kEngNames, 3)) {
if (settingGraphicsEngine == 2) settingRenderScale = 0.70f;
else if (settingGraphicsEngine == 1) settingRenderScale = 0.80f;
else if (settingGraphicsQuality >= 2) settingRenderScale = 1.0f;
applyGraphicsSettings(scene);
changed = true;
}
if (settingGraphicsEngine == 2) {
ImGui::TextDisabled("Note: uses OpenGL 3.3 with heavy effects off for weak PCs (mobile/WebGL/Vulkan builds are separate).");
}
int resPct = (int)std::round(settingRenderScale * 100.f);
ImGui::SetNextItemWidth(-1.f);
if (ImGui::SliderInt("Resolution Scale", &resPct, 50, 100, "%d%%")) {
settingRenderScale = std::clamp((float)resPct / 100.f, 0.50f, 1.00f);
changed = true;
}
ImGui::Spacing();
ImGui::Separator();
ImGui::Spacing();
ImGui::TextDisabled("CAMERA & CONTROLS");
ImGui::Spacing();
ImGui::SetNextItemWidth(-1.f);
changed |= ImGui::SliderFloat("Mouse Sensitivity", &settingSensitivity, 0.05f, 0.50f, "%.2f");
ImGui::SetNextItemWidth(-1.f);
changed |= ImGui::SliderFloat("Field of View (FOV)", &settingFov, 50.f, 100.f, "%.0f deg");
ImGui::Spacing();
ImGui::Separator();
ImGui::Spacing();
ImGui::TextDisabled("DISPLAY & HUD");
ImGui::Spacing();
if (ImGui::Checkbox("VSync (Smooth Frame Pacing)", &settingVsync)) {
SDL_GL_SetSwapInterval(settingVsync ? 1 : 0);
changed = true;
}
if (ImGui::Checkbox("Fullscreen Window", &settingFullscreen)) {
SDL_SetWindowFullscreen(window, settingFullscreen);
changed = true;
}
changed |= ImGui::Checkbox("Show Player List by Default", &settingShowPlayers);
ImGui::Spacing();
if (ImGui::Button("Reset to Defaults", ImVec2(170.f * uiScale, 32.f * uiScale))) {
settingSensitivity = 0.15f;
settingFov = 60.f;
settingVsync = true;
settingFullscreen = false;
settingShowPlayers = true;
settingGraphicsQuality = 2;
settingGraphicsEngine = 0;
settingRenderScale = 1.0f;
SDL_GL_SetSwapInterval(1);
SDL_SetWindowFullscreen(window, false);
applyGraphicsSettings(scene);
changed = true;
}
if (changed) saveSettings();
};
char loginUserBuf[32] = "";
char loginPassBuf[32] = "";
bool isRegisterTab = false;
std::string authError;
char searchBuf[64] = "";
char pubTitleBuf[64] = "";
char pubDescBuf[256] = "";
std::string pubForgeFile;
std::string pubThumbFile;
std::string pubBannerFile;
GLuint pubThumbPreview = 0;
GLuint pubBannerPreview = 0;
std::string pubStatus;
char joinIpBuf[64] = "127.0.0.1";
std::string hubBannerMsg;
Renderer renderer;
renderer.init();
PhysicsWorld physics;
ScriptEngine scripts;
Camera camera;
player_net::MultiplayerSession net;
player_net::AvatarStyle activeAvatar;
bool inGame = false;
bool escMenuOpen = false;
bool chatFocused = false;
bool showPlayerList = true;
bool firstPerson = false;
float orbitDist = 16.f;
float waterTime = 0.f;
char chatInputBuf[160] = "";
EntityId localPlayerId = kNoEntity;
glm::vec3 prevLocalPlayerPos{0.f};
bool hasPrevLocalPlayerPos = false;
std::map<EntityId, CharacterState> chars;
std::map<EntityId, float> animTimes;
std::vector<WaterImpulse> impulses;
std::set<std::string> keysDown, keysPressed;
CharacterInput charInput;
auto syncAvatarFromAccount = [&]() {
if (loggedInIdx >= 0 && loggedInIdx < (int)accounts.size()) {
const UserAccount& acc = accounts[loggedInIdx];
activeAvatar.name  = acc.username;
activeAvatar.skin  = acc.skin;
activeAvatar.shirt = acc.shirt;
activeAvatar.pants = acc.pants;
}
};
auto ensureLocalPlayer = [&]() {
syncAvatarFromAccount();
localPlayerId = kNoEntity;
scene.forEach([&](const Entity& e) {
if (localPlayerId == kNoEntity && e.player) localPlayerId = e.id;
});
if (localPlayerId == kNoEntity) {
glm::vec3 spawnPos(0.f, 5.f, 0.f);
const EntityId below = pickEntity(scene, glm::vec3(0.f, 1000.f, 0.f), glm::vec3(0.f, -1.f, 0.f));
if (const Entity* floorEnt = scene.get(below)) spawnPos.y = entityAabb(scene, *floorEnt).mx.y + 3.1f;
localPlayerId = createPlayer(scene, spawnPos, scene.root());
}
if (Entity* pe = scene.get(localPlayerId)) {
pe->name = activeAvatar.name;
pe->skinColor = activeAvatar.skin;
pe->shirtColor = activeAvatar.shirt;
pe->pantsColor = activeAvatar.pants;
applyPlayerColors(scene, localPlayerId);
}
};
auto beginGameplay = [&]() {
ensureDefaultAnimations(scene);
ensureLocalPlayer();
physics.reset();
chars.clear();
animTimes.clear();
impulses.clear();
keysDown.clear();
keysPressed.clear();
firstPerson = false;
escMenuOpen = false;
applyGraphicsSettings(scene);
camera.yaw = 0.f;
camera.pitch = -14.f;
orbitDist = 16.f;
scripts.start(scene, [](bool, const std::string&) {});
inGame = true;
};
auto leaveGameplay = [&]() {
scripts.stop();
net.disconnect();
inGame = false;
escMenuOpen = false;
firstPerson = false;
};
auto loadGameIntoScene = [&](PublishedGame& g) -> bool {
if (!g.forgePath.empty() && fs::exists(g.forgePath)) {
std::string err;
Scene loaded;
if (!loadScene(loaded, g.forgePath, err)) {
hubBannerMsg = "Failed to load place file: " + err;
return false;
}
scene = std::move(loaded);
} else {
buildDemoIsland(scene, g.id == "builtin_obby");
}
g.plays++;
if (loggedInIdx >= 0 && loggedInIdx < (int)accounts.size()) {
auto& rec = accounts[loggedInIdx].recentGameIds;
rec.erase(std::remove(rec.begin(), rec.end(), g.id), rec.end());
rec.insert(rec.begin(), g.id);
if (rec.size() > 12) rec.resize(12);
}
return true;
};
if (argc > 1 && argv[1][0] != '\0' && fs::exists(argv[1])) {
if (accounts.empty()) {
UserAccount guest;
guest.username = "Player";
accounts.push_back(guest);
}
loggedInIdx = 0;
std::string err;
if (loadScene(scene, argv[1], err)) beginGameplay();
}
float savedMouseX = 0.f, savedMouseY = 0.f;
bool mouseCaptured = false;
float mouseDX = 0.f, mouseDY = 0.f;
bool rightLookHeld = false;
auto setCapture = [&](bool capture) {
if (capture == mouseCaptured) return;
if (capture) {
SDL_GetMouseState(&savedMouseX, &savedMouseY);
mouseCaptured = SDL_SetWindowRelativeMouseMode(window, true);
if (mouseCaptured) ImGui::GetIO().AddMousePosEvent(-1e6f, -1e6f);
} else {
mouseCaptured = false;
SDL_SetWindowRelativeMouseMode(window, false);
SDL_WarpMouseInWindow(window, savedMouseX, savedMouseY);
ImGui::GetIO().AddMousePosEvent(savedMouseX, savedMouseY);
}
};
GameLoop loop;
loop.onInput = [&] {
SDL_Event e;
while (SDL_PollEvent(&e)) {
ImGui_ImplSDL3_ProcessEvent(&e);
if (mouseCaptured && e.type == SDL_EVENT_MOUSE_MOTION) ImGui::GetIO().AddMousePosEvent(-1e6f, -1e6f);
if (e.type == SDL_EVENT_MOUSE_MOTION) { mouseDX += e.motion.xrel; mouseDY += e.motion.yrel; }
if (e.type == SDL_EVENT_DROP_FILE && e.drop.data) {
pubForgeFile = e.drop.data;
activePage = HubPage::Create;
}
if (e.type == SDL_EVENT_QUIT ||
(e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && e.window.windowID == SDL_GetWindowID(window)))
loop.stop();
}
std::string tag, path;
{
std::lock_guard<std::mutex> lock(g_dialog.mutex);
if (g_dialog.ready) { tag = g_dialog.tag; path = g_dialog.path; g_dialog.ready = false; }
}
if (!tag.empty()) {
if (tag == "pub_forge") {
pubForgeFile = path;
if (pubTitleBuf[0] == '\0') {
std::string stem = fs::path(path).stem().string();
std::snprintf(pubTitleBuf, sizeof(pubTitleBuf), "%s", stem.c_str());
}
} else if (tag == "pub_thumb") {
pubThumbFile = path;
if (pubThumbPreview) glDeleteTextures(1, &pubThumbPreview);
pubThumbPreview = loadTexture2D(path);
} else if (tag == "pub_banner") {
pubBannerFile = path;
if (pubBannerPreview) glDeleteTextures(1, &pubBannerPreview);
pubBannerPreview = loadTexture2D(path);
}
}
};
loop.onUpdate = [&](double dt) {
waterTime += (float)dt;
net.poll((float)dt);
if (net.mode() == player_net::NetMode::Client && net.isConnected() && !inGame) {
std::string err;
Scene netScene;
if (loadSceneFromString(netScene, net.downloadedSceneJson(), err)) {
scene = std::move(netScene);
beginGameplay();
} else {
hubBannerMsg = "Failed to load multiplayer world: " + err;
net.disconnect();
}
}
if (!inGame) return;
if (scene.environment.animateTime)
scene.environment.timeOfDay = std::fmod(scene.environment.timeOfDay + (float)dt * scene.environment.timeSpeed, 24.f);
scripts.update((float)dt, keysDown, keysPressed);
keysPressed.clear();
// Move character BEFORE physics.step so player velocity pushes balls/crates accurately!
if (localPlayerId != kNoEntity && scene.get(localPlayerId)) {
prevLocalPlayerPos = scene.get(localPlayerId)->position;
hasPrevLocalPlayerPos = true;
stepCharacter(scene, localPlayerId, chars[localPlayerId], charInput, (float)dt, waterTime, &impulses);
net.setLocalInWater(chars[localPlayerId].inWater);
}
net.setPhysicsWorld(&physics);
// Run physics locally on BOTH host and clients for zero-lag client-side prediction!
physics.step(scene, (float)dt, waterTime, &impulses);
// Relay local water splashes/wakes to everyone, and merge remote splashes into our ocean!
if (!impulses.empty()) net.sendWaterImpulses(impulses);
net.takeRemoteImpulses(impulses);
if (net.mode() == player_net::NetMode::Hosting) {
net.setSyncedWaterTime(waterTime);
} else {
float syncedWt = waterTime;
if (net.hasSyncedWaterTime(syncedWt)) {
// Smoothly nudge local ocean clock to match host waves
const float wDiff = syncedWt - waterTime;
if (std::abs(wDiff) > 0.5f) waterTime = syncedWt;
else waterTime += wDiff * std::min(1.f, (float)dt * 5.f);
}
}
scene.forEach([&](const Entity& e) {
if (!e.player && !e.animClip.empty()) {
float& t = animTimes[e.id];
t += (float)dt;
if (const AnimationClip* c = scene.findClip(e.animClip)) applyClip(scene, e.id, *c, t);
}
});
        // --- Multiplayer Dummy CSV recorder (F6) & looping replay (F7) ---
            // --- Multiplayer-only Dummy CSV recorder (F6) & animated replay (F7) ---
    struct GhostSample { float t, x, y, z; };
    static bool s_ghostRec = false, s_ghostPlay = false, s_f6Prev = false, s_f7Prev = false;
    static std::ofstream s_ghostOut;
    static double s_ghostRecStart = 0.0;
    static std::vector<GhostSample> s_ghostSamples;
    static double s_ghostPlayStart = 0.0;
    static std::string s_ghostName;
    static glm::vec3 s_prevDummyPos{0.f};
    static bool s_hasPrevDummy = false;
    constexpr uint32_t kDummyPeerId = 9999;

    const bool inMultiplayer = (net.mode() != player_net::NetMode::Offline);
    const double nowSec = SDL_GetTicks() / 1000.0;

    if (!inMultiplayer) {
        if (s_ghostRec) { s_ghostOut.close(); s_ghostRec = false; }
        if (s_ghostPlay) { s_ghostPlay = false; s_hasPrevDummy = false; net.clearDummyPeer(scene, kDummyPeerId); }
    } else {
        const bool* kbd = SDL_GetKeyboardState(nullptr);
        const bool f6Now = kbd && kbd[SDL_SCANCODE_F6];
        const bool f7Now = kbd && kbd[SDL_SCANCODE_F7];

        if (f6Now && !s_f6Prev) {
            if (!s_ghostRec) {
                s_ghostOut.open("ghost_take.csv", std::ios::out | std::ios::trunc);
                s_ghostRec = s_ghostOut.is_open();
                s_ghostRecStart = nowSec;
                s_ghostName = activeAvatar.name;
                if (localPlayerId != kNoEntity) {
                    if (const Entity* pe = scene.get(localPlayerId)) {
                        if (!pe->name.empty()) s_ghostName = pe->name;
                    }
                }
            } else {
                s_ghostOut.close();
                s_ghostRec = false;
            }
        }
        s_f6Prev = f6Now;

        if (s_ghostRec && localPlayerId != kNoEntity) {
            if (const Entity* pe = scene.get(localPlayerId)) {
                s_ghostOut << (nowSec - s_ghostRecStart) << "," << pe->position.x << "," << pe->position.y << "," << pe->position.z << "\n";
            }
        }

        if (f7Now && !s_f7Prev) {
            if (!s_ghostPlay) {
                s_ghostSamples.clear();
                std::ifstream in("ghost_take.csv");
                std::string line;
                while (std::getline(in, line)) {
                    std::stringstream ss(line);
                    GhostSample g{};
                    char c1, c2, c3;
                    if (ss >> g.t >> c1 >> g.x >> c2 >> g.y >> c3 >> g.z) s_ghostSamples.push_back(g);
                }
                if (!s_ghostSamples.empty()) {
                    s_ghostPlay = true;
                    s_ghostPlayStart = nowSec;
                    s_hasPrevDummy = false;
                }
            } else {
                s_ghostPlay = false;
                s_hasPrevDummy = false;
                net.clearDummyPeer(scene, kDummyPeerId);
            }
        }
        s_f7Prev = f7Now;

        if (s_ghostPlay && !s_ghostSamples.empty()) {
            const float dur = std::max(0.01f, s_ghostSamples.back().t);
            const float pt = std::fmod((float)(nowSec - s_ghostPlayStart), dur);
            size_t idx = 0;
            while (idx + 1 < s_ghostSamples.size() && s_ghostSamples[idx + 1].t < pt) ++idx;
            const auto& a = s_ghostSamples[idx];
            const auto& b = s_ghostSamples[std::min(idx + 1, s_ghostSamples.size() - 1)];
            const float span = std::max(0.0001f, b.t - a.t);
            const float alpha = std::clamp((pt - a.t) / span, 0.f, 1.f);
            glm::vec3 pos{
                a.x + (b.x - a.x) * alpha,
                a.y + (b.y - a.y) * alpha,
                a.z + (b.z - a.z) * alpha
            };
            glm::vec3 vel{0.f};
            glm::vec3 rot{0.f};
            if (s_hasPrevDummy && dt > 0.0001) {
                vel = (pos - s_prevDummyPos) / (float)dt;
                if (vel.x * vel.x + vel.z * vel.z > 0.04f) {
                    rot.y = std::atan2(vel.x, vel.z);
                }
            }
            s_prevDummyPos = pos;
            s_hasPrevDummy = true;

            player_net::AvatarStyle dummyStyle = activeAvatar;
            dummyStyle.name = s_ghostName.empty() ? activeAvatar.name : s_ghostName;
            net.setDummyPeer(scene, kDummyPeerId, dummyStyle, pos, rot, vel, nowSec);
        }
    }
    // --- End Multiplayer-only Dummy CSV ---
        net.update(scene, localPlayerId, activeAvatar, SDL_GetTicks() / 1000.0);
};
loop.onRender = [&](double alpha) {
{
if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) { SDL_Delay(10); return; }
for (auto& g : games) {
if (!g.texturesLoaded) {
g.texturesLoaded = true;
g.thumbTex  = loadTexture2D(g.thumbPath);
g.bannerTex = loadTexture2D(g.bannerPath);
}
}
ImGui_ImplOpenGL3_NewFrame();
ImGui_ImplSDL3_NewFrame();
ImGui::NewFrame();
bool hubMainBegan = false;
int winW = 0, winH = 0;
SDL_GetWindowSizeInPixels(window, &winW, &winH);
const ImVec2 dispSize = io.DisplaySize;
if (inGame) {
if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
if (chatFocused) chatFocused = false;
else {
escMenuOpen = !escMenuOpen;
if (escMenuOpen) { firstPerson = false; rightLookHeld = false; setCapture(false); }
}
}
if (!escMenuOpen && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_V, false)) {
firstPerson = !firstPerson;
if (!firstPerson) { setCapture(false); orbitDist = 8.f; }
}
if (!escMenuOpen) {
if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !io.WantCaptureMouse) rightLookHeld = true;
if (!ImGui::IsMouseDown(ImGuiMouseButton_Right)) rightLookHeld = false;
const bool lockMouse = firstPerson || rightLookHeld;
setCapture(lockMouse);
if (lockMouse) {
ImGui::SetMouseCursor(ImGuiMouseCursor_None);
camera.yaw   += mouseDX * settingSensitivity;
camera.pitch -= mouseDY * settingSensitivity;
camera.fov = settingFov;
camera.pitch = std::clamp(camera.pitch, firstPerson ? -89.f : -80.f, firstPerson ? 89.f : 65.f);
}
if (io.MouseWheel != 0.f && !io.WantCaptureMouse) {
if (firstPerson) {
if (io.MouseWheel < 0.f) { firstPerson = false; setCapture(false); orbitDist = 6.f; }
} else {
orbitDist -= io.MouseWheel * 1.5f;
if (orbitDist < 3.5f && io.MouseWheel > 0.f) firstPerson = true;
orbitDist = std::clamp(orbitDist, 4.f, 45.f);
}
}
} else {
rightLookHeld = false;
setCapture(false);
}
bool restorePlayerPos = false;
glm::vec3 savedPlayerPos{0.f};
if (Entity* pe = scene.get(localPlayerId)) {
savedPlayerPos = pe->position;
const glm::vec3 smoothRoot = (hasPrevLocalPlayerPos && glm::length(savedPlayerPos - prevLocalPlayerPos) < 6.f)
? glm::mix(prevLocalPlayerPos, savedPlayerPos, (float)std::clamp(alpha, 0.0, 1.0))
: savedPlayerPos;
pe->position = smoothRoot;
restorePlayerPos = true;
if (firstPerson) {
glm::vec3 f = camera.forward();
f.y = 0.f;
f = glm::length(f) > 1e-4f ? glm::normalize(f) : glm::vec3(0.f, 0.f, -1.f);
camera.position = smoothRoot + glm::vec3(0.f, 1.75f, 0.f) + f * 0.5f;
} else {
camera.position = smoothRoot + glm::vec3(0.f, 2.2f, 0.f) - camera.forward() * orbitDist;
}
if (Entity* head = scene.get(scene.findByName(localPlayerId, "Head"))) head->visible = !firstPerson;
}
charInput = CharacterInput();
keysDown.clear();
if (!escMenuOpen && !io.WantTextInput) {
const float x = (ImGui::IsKeyDown(ImGuiKey_D) ? 1.f : 0.f) - (ImGui::IsKeyDown(ImGuiKey_A) ? 1.f : 0.f);
const float z = (ImGui::IsKeyDown(ImGuiKey_W) ? 1.f : 0.f) - (ImGui::IsKeyDown(ImGuiKey_S) ? 1.f : 0.f);
const float yaw = glm::radians(camera.yaw);
const glm::vec2 fwd(std::sin(yaw), -std::cos(yaw)), right(std::cos(yaw), std::sin(yaw));
glm::vec2 mv = right * x + fwd * z;
if (glm::length(mv) > 1.f) mv = glm::normalize(mv);
charInput.move = mv;
charInput.jump = ImGui::IsKeyDown(ImGuiKey_Space);
charInput.pitch = camera.pitch;
charInput.run = io.KeyShift;
charInput.dive = ImGui::IsKeyDown(ImGuiKey_C);
charInput.lockFacing = firstPerson;
charInput.facingYaw = camera.yaw;
auto note = [&](ImGuiKey k, const char* name) {
if (ImGui::IsKeyDown(k)) keysDown.insert(name);
if (ImGui::IsKeyPressed(k, false)) keysPressed.insert(name);
};
for (int i = 0; i < 26; ++i) { const char n[2] = {(char)('a' + i), 0}; note((ImGuiKey)(ImGuiKey_A + i), n); }
for (int i = 0; i < 10; ++i) { const char n[2] = {(char)('0' + i), 0}; note((ImGuiKey)(ImGuiKey_0 + i), n); }
note(ImGuiKey_Space, "space"); note(ImGuiKey_LeftShift, "shift");
}
// Only apply graphics changes on load / when user edits settings (never spam every frame!)
renderer.resize(std::max((int)(winW * settingRenderScale), 1), std::max((int)(winH * settingRenderScale), 1));
renderer.render(scene, camera, waterTime, impulses);
if (restorePlayerPos) {
if (Entity* pe = scene.get(localPlayerId)) pe->position = savedPlayerPos;
}
impulses.clear();
ImGui::GetBackgroundDrawList()->AddImage(
(ImTextureID)(intptr_t)renderer.colorTexture(),
ImVec2(0.f, 0.f), dispSize, ImVec2(0.f, 1.f), ImVec2(1.f, 0.f));
ImGui::SetNextWindowPos(ImVec2(14.f * uiScale, 14.f * uiScale), ImGuiCond_Always);
ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.06f, 0.07f, 0.09f, 0.72f));
ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.12f, 0.14f, 0.18f, 0.90f));
ImGui::Begin("##TopLeftHud", nullptr,
ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground);
if (ImGui::Button("Menu  (Esc)", ImVec2(0.f, 34.f * uiScale))) {
escMenuOpen = !escMenuOpen;
if (escMenuOpen) { firstPerson = false; setCapture(false); }
}
ImGui::SameLine(0.f, 8.f * uiScale);
if (ImGui::Button(showPlayerList ? "Players  (Tab)" : "Show Players", ImVec2(0.f, 34.f * uiScale))) showPlayerList = !showPlayerList;
if (ImGui::IsKeyPressed(ImGuiKey_Tab, false) && !io.WantTextInput) showPlayerList = !showPlayerList;
ImGui::End();
ImGui::PopStyleColor(2);
if (showPlayerList) {
ImGui::SetNextWindowPos(ImVec2(dispSize.x - 14.f * uiScale, 14.f * uiScale), ImGuiCond_Always, ImVec2(1.f, 0.f));
ImGui::SetNextWindowSize(ImVec2(236.f * uiScale, 0.f));
ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.06f, 0.07f, 0.09f, 0.80f));
ImGui::Begin("##PlayerList", nullptr,
ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
ImGui::TextColored(ImVec4(0.00f, 0.84f, 0.52f, 1.f), "PLAYERS  (%d)", 1 + (int)net.remotePlayers().size());
ImGui::Separator();
ImGui::Spacing();
{
ImDrawList* pdl = ImGui::GetWindowDrawList();
auto rowPlayer = [&](const std::string& name, bool isMe) {
ImVec2 rp = ImGui::GetCursorScreenPos();
pdl->AddCircleFilled(ImVec2(rp.x + 6.f * uiScale, rp.y + ImGui::GetTextLineHeight() * 0.5f), 4.f * uiScale,
isMe ? IM_COL32(0, 215, 130, 255) : IM_COL32(100, 175, 255, 255));
ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 18.f * uiScale);
ImGui::Text("%s%s", name.c_str(), isMe ? " (You)" : "");
};
rowPlayer(activeAvatar.name, true);
for (const auto& kv : net.remotePlayers()) rowPlayer(kv.second.style.name, false);
}
if (net.mode() != player_net::NetMode::Offline) {
ImGui::Spacing();
ImGui::Separator();
ImGui::TextDisabled("%s", net.statusText().c_str());
}
ImGui::End();
ImGui::PopStyleColor();
}
if (net.mode() != player_net::NetMode::Offline) {
ImGui::SetNextWindowPos(ImVec2(14.f * uiScale, dispSize.y - 14.f * uiScale), ImGuiCond_Always, ImVec2(0.f, 1.f));
ImGui::SetNextWindowSize(ImVec2(380.f * uiScale, 185.f * uiScale));
ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.06f, 0.07f, 0.09f, 0.78f));
ImGui::Begin("##ChatBox", nullptr,
ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
ImGui::BeginChild("##ChatScroll", ImVec2(0.f, -ImGui::GetFrameHeightWithSpacing()), false);
for (const auto& line : net.chatHistory()) {
if (line.sender == "System") {
ImGui::PushTextWrapPos(0.f);
ImGui::TextColored(ImVec4(0.95f, 0.80f, 0.30f, 1.f), "[%s] %s", line.sender.c_str(), line.text.c_str());
ImGui::PopTextWrapPos();
} else
ImGui::TextWrapped("%s", line.text.c_str());
}
if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) ImGui::SetScrollHereY(1.0f);
ImGui::EndChild();
if (ImGui::IsKeyPressed(ImGuiKey_Slash, false) && !io.WantTextInput) {
ImGui::SetKeyboardFocusHere();
chatFocused = true;
}
ImGui::SetNextItemWidth(-1.f);
if (ImGui::InputTextWithHint("##chatinput", "Press / to chat...", chatInputBuf, sizeof(chatInputBuf),
ImGuiInputTextFlags_EnterReturnsTrue)) {
if (chatInputBuf[0] != '\0') {
net.sendChat(chatInputBuf);
chatInputBuf[0] = '\0';
}
chatFocused = false;
}
ImGui::End();
ImGui::PopStyleColor();
}
if (escMenuOpen) {
ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(0.f, 0.f), dispSize, IM_COL32(5, 7, 10, 120));
ImGui::SetNextWindowPos(ImVec2(dispSize.x * 0.5f, dispSize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
ImGui::SetNextWindowSize(ImVec2(370.f * uiScale, 0.f));
ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.085f, 0.095f, 0.120f, 0.96f));
ImGui::Begin("##EscMenu", nullptr,
ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
ImGui::SetWindowFontScale(1.22f);
ImGui::TextColored(ImVec4(0.00f, 0.84f, 0.52f, 1.f), "FORGE");
ImGui::SameLine();
ImGui::Text(escSettingsOpen ? "Settings" : "Menu");
ImGui::SetWindowFontScale(1.0f);
ImGui::Separator();
ImGui::Spacing();
if (!escSettingsOpen) {
ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.00f, 0.66f, 0.41f, 1.f));
ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.00f, 0.78f, 0.49f, 1.f));
if (ImGui::Button("Resume Game  (Esc)", ImVec2(-1.f, 40.f * uiScale))) { escMenuOpen = false; escSettingsOpen = false; }
ImGui::PopStyleColor(2);
if (ImGui::Button("Settings", ImVec2(-1.f, 38.f * uiScale))) escSettingsOpen = true;
if (ImGui::Button("Respawn Character", ImVec2(-1.f, 38.f * uiScale))) {
if (Entity* pe = scene.get(localPlayerId)) {
pe->position = chars[localPlayerId].spawnSet ? chars[localPlayerId].spawn : glm::vec3(0.f, 5.f, 0.f);
chars[localPlayerId].velocity = glm::vec3(0.f);
}
escMenuOpen = false;
escSettingsOpen = false;
}
ImGui::Spacing();
ImGui::Separator();
ImGui::Spacing();
ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.70f, 0.18f, 0.21f, 1.f));
ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.84f, 0.24f, 0.27f, 1.f));
if (ImGui::Button("Leave Experience", ImVec2(-1.f, 40.f * uiScale))) { escSettingsOpen = false; leaveGameplay(); }
ImGui::PopStyleColor(2);
} else {
drawSettingsControls();
ImGui::Spacing();
ImGui::Separator();
ImGui::Spacing();
if (ImGui::Button("<-  Back to Menu", ImVec2(-1.f, 38.f * uiScale))) escSettingsOpen = false;
}
ImGui::End();
ImGui::PopStyleColor();
}
}
else if (loggedInIdx < 0 || loggedInIdx >= (int)accounts.size()) {
setCapture(false);
// Subtle atmospheric dark gradient backdrop
ImGui::GetBackgroundDrawList()->AddRectFilledMultiColor(
ImVec2(0.f, 0.f), dispSize,
IM_COL32(10, 14, 22, 255), IM_COL32(14, 24, 28, 255),
IM_COL32(9, 12, 18, 255), IM_COL32(16, 18, 26, 255));
ImGui::GetBackgroundDrawList()->AddCircleFilled(
ImVec2(dispSize.x * 0.5f, dispSize.y * 0.28f), dispSize.y * 0.42f, IM_COL32(0, 190, 115, 16), 64);

ImGui::SetNextWindowPos(ImVec2(dispSize.x * 0.5f, dispSize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
ImGui::SetNextWindowSize(ImVec2(440.f * uiScale, 0.f));
ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(28.f * uiScale, 26.f * uiScale));
ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.088f, 0.098f, 0.125f, 0.96f));
ImGui::Begin("##ForgeLogin", nullptr,
ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
ImGui::SetWindowFontScale(1.55f);
ImGui::TextColored(ImVec4(0.00f, 0.85f, 0.52f, 1.f), "FORGE");
ImGui::SameLine(0.f, 6.f * uiScale);
ImGui::Text("PLAYER");
ImGui::SetWindowFontScale(1.0f);
ImGui::TextDisabled(isRegisterTab ? "Create your local Forge account" : "Welcome back — sign in to play");
ImGui::Spacing();
// Segmented tab switcher
const float tabW = (ImGui::GetContentRegionAvail().x - 8.f * uiScale) * 0.5f;
ImGui::PushStyleColor(ImGuiCol_Button, !isRegisterTab ? ImVec4(0.00f, 0.65f, 0.40f, 0.30f) : ImVec4(0.12f, 0.14f, 0.18f, 1.f));
if (ImGui::Button("Log In", ImVec2(tabW, 34.f * uiScale))) { isRegisterTab = false; authError.clear(); }
ImGui::PopStyleColor();
ImGui::SameLine(0.f, 8.f * uiScale);
ImGui::PushStyleColor(ImGuiCol_Button, isRegisterTab ? ImVec4(0.00f, 0.65f, 0.40f, 0.30f) : ImVec4(0.12f, 0.14f, 0.18f, 1.f));
if (ImGui::Button("Sign Up", ImVec2(tabW, 34.f * uiScale))) { isRegisterTab = true; authError.clear(); }
ImGui::PopStyleColor();
ImGui::Spacing();
ImGui::Separator();
ImGui::Spacing();
ImGui::TextDisabled(isRegisterTab ? "CHOOSE A USERNAME" : "USERNAME");
ImGui::SetNextItemWidth(-1.f);
ImGui::InputTextWithHint("##loginuser", "Enter username", loginUserBuf, sizeof(loginUserBuf));
ImGui::Spacing();
ImGui::TextDisabled("PASSWORD");
ImGui::SetNextItemWidth(-1.f);
ImGui::InputTextWithHint("##loginpass", "Enter password", loginPassBuf, sizeof(loginPassBuf), ImGuiInputTextFlags_Password);
ImGui::Spacing();
ImGui::Spacing();
ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.00f, 0.68f, 0.42f, 1.f));
ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.00f, 0.80f, 0.50f, 1.f));
if (ImGui::Button(isRegisterTab ? "Create Account & Enter" : "Sign In", ImVec2(-1.f, 42.f * uiScale))) {
std::string u = loginUserBuf;
std::string p = loginPassBuf;
if (u.size() < 2) {
authError = "Please enter a username (at least 2 characters).";
} else if (isRegisterTab) {
bool exists = false;
for (const auto& a : accounts) if (a.username == u) exists = true;
if (exists) {
authError = "That username is already taken.";
} else {
UserAccount acc;
acc.username = u;
acc.password = p;
if (u == "ForgeOfficial" || u == "forgeofficial") acc.isAdmin = true;
accounts.push_back(acc);
loggedInIdx = (int)accounts.size() - 1;
syncAvatarFromAccount();
authError.clear();
}
} else {
int found = -1;
for (int i = 0; i < (int)accounts.size(); ++i) {
if (accounts[i].username == u && accounts[i].password == p) { found = i; break; }
}
if (found >= 0) {
loggedInIdx = found;
syncAvatarFromAccount();
authError.clear();
} else {
authError = "Invalid username or password (or switch to Sign Up).";
}
}
}
ImGui::PopStyleColor(2);
if (!accounts.empty()) {
ImGui::Spacing();
ImGui::SeparatorText("Quick Switch");
for (int i = 0; i < (int)accounts.size(); ++i) {
if (ImGui::Button(("Continue as  @" + accounts[i].username).c_str(), ImVec2(-1.f, 36.f * uiScale))) {
loggedInIdx = i;
syncAvatarFromAccount();
authError.clear();
}
}
}
if (!authError.empty()) {
ImGui::Spacing();
ImGui::TextColored(ImVec4(1.f, 0.38f, 0.38f, 1.f), "%s", authError.c_str());
}
ImGui::End();
ImGui::PopStyleColor();
ImGui::PopStyleVar();
}
else {
setCapture(false);
UserAccount& me = accounts[loggedInIdx];
const float topBarH  = 58.f * uiScale;
const float sideBarW = 216.f * uiScale;

// ---- Modern Top Navigation Bar ----
ImGui::SetNextWindowPos(ImVec2(0.f, 0.f), ImGuiCond_Always);
ImGui::SetNextWindowSize(ImVec2(dispSize.x, topBarH));
ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.f * uiScale, 11.f * uiScale));
ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.078f, 0.088f, 0.112f, 1.00f));
ImGui::Begin("##RobloxTopBar", nullptr,
ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar);
ImGui::SetWindowFontScale(1.25f);
ImGui::TextColored(ImVec4(0.00f, 0.85f, 0.52f, 1.f), "FORGE");
ImGui::SetWindowFontScale(1.0f);

auto topTab = [&](const char* label, HubPage page) {
const bool act = (activePage == page);
ImGui::PushStyleColor(ImGuiCol_Button, act ? ImVec4(0.00f, 0.70f, 0.43f, 0.22f) : ImVec4(0.f, 0.f, 0.f, 0.f));
ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.18f, 0.21f, 0.27f, 0.85f));
ImGui::PushStyleColor(ImGuiCol_Text, act ? ImVec4(0.00f, 0.88f, 0.55f, 1.f) : ImVec4(0.84f, 0.87f, 0.92f, 1.f));
if (ImGui::Button(label, ImVec2(0.f, 34.f * uiScale))) activePage = page;
ImGui::PopStyleColor(3);
};
ImGui::SameLine(0.f, 26.f * uiScale);
topTab("Home", HubPage::Home);
ImGui::SameLine(0.f, 6.f * uiScale);
topTab("Charts", HubPage::Charts);
ImGui::SameLine(0.f, 6.f * uiScale);
topTab("Create", HubPage::Create);

ImGui::SameLine(0.f, 28.f * uiScale);
ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 16.f * uiScale);
ImGui::SetNextItemWidth(std::max(220.f * uiScale, std::min(460.f * uiScale, dispSize.x * 0.30f)));
ImGui::InputTextWithHint("##topsearch", "Search experiences & creators...", searchBuf, sizeof(searchBuf));
ImGui::PopStyleVar();

const float rightClusterW = 240.f * uiScale;
ImGui::SameLine(std::max(dispSize.x - rightClusterW, ImGui::GetCursorPosX() + 16.f));
ImGui::TextDisabled("@%s", me.username.c_str());
ImGui::SameLine(0.f, 12.f * uiScale);
ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.18f, 0.23f, 1.f));
if (ImGui::Button("Sign Out", ImVec2(0.f, 34.f * uiScale))) {
loggedInIdx = -1;
net.disconnect();
}
ImGui::PopStyleColor(2);
ImGui::PopStyleVar(2);
ImGui::End();

// ---- Modern Left Sidebar ----
ImGui::SetNextWindowPos(ImVec2(0.f, topBarH), ImGuiCond_Always);
ImGui::SetNextWindowSize(ImVec2(sideBarW, dispSize.y - topBarH));
ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.075f, 0.084f, 0.106f, 1.00f));
ImGui::Begin("##RobloxSideBar", nullptr,
ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);

// Profile mini-card
ImGui::BeginChild("##SideProfile", ImVec2(0.f, 62.f * uiScale), true, ImGuiWindowFlags_NoScrollbar);
ImDrawList* sdl = ImGui::GetWindowDrawList();
const ImVec2 sp = ImGui::GetCursorScreenPos();
drawRoundedAvatarCircle(sdl, ImVec2(sp.x + 18.f * uiScale, sp.y + 18.f * uiScale), 17.f * uiScale, me.skin, me.shirt, "", true);
ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + 46.f * uiScale, ImGui::GetCursorPosY() + 2.f * uiScale));
ImGui::Text("%s", me.username.c_str());
ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 46.f * uiScale);
ImGui::TextColored(ImVec4(0.00f, 0.84f, 0.52f, 1.f), "Online");
ImGui::EndChild();

ImGui::Spacing();
ImGui::TextDisabled("DISCOVER");
auto navBtn = [&](const char* label, HubPage page) {
const bool active = (activePage == page);
ImVec2 p = ImGui::GetCursorScreenPos();
ImGui::PushStyleColor(ImGuiCol_Button, active ? ImVec4(0.14f, 0.17f, 0.22f, 1.f) : ImVec4(0.f, 0.f, 0.f, 0.f));
ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.14f, 0.16f, 0.21f, 0.9f));
ImGui::PushStyleColor(ImGuiCol_Text, active ? ImVec4(0.98f, 0.99f, 1.f, 1.f) : ImVec4(0.75f, 0.79f, 0.86f, 1.f));
ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.08f, 0.5f));
if (ImGui::Button(label, ImVec2(-1.f, 38.f * uiScale))) activePage = page;
ImGui::PopStyleVar();
ImGui::PopStyleColor(3);
if (active) {
ImGui::GetWindowDrawList()->AddRectFilled(
ImVec2(p.x, p.y + 7.f * uiScale), ImVec2(p.x + 3.5f * uiScale, p.y + 31.f * uiScale),
IM_COL32(0, 215, 130, 255), 2.f);
}
};
navBtn("Home",    HubPage::Home);
navBtn("Charts",  HubPage::Charts);
ImGui::Spacing();
ImGui::TextDisabled("YOU");
navBtn("Profile",  HubPage::Profile);
navBtn("Avatar",   HubPage::Avatar);
navBtn("Create",   HubPage::Create);
navBtn("Settings", HubPage::Settings);

ImGui::Spacing();
ImGui::Separator();
ImGui::Spacing();
ImGui::BeginChild("##NetStatusCard", ImVec2(0.f, 64.f * uiScale), true, ImGuiWindowFlags_NoScrollbar);
ImGui::TextDisabled("STATUS");
ImGui::TextColored(net.mode() == player_net::NetMode::Offline
? ImVec4(0.62f, 0.66f, 0.74f, 1.f) : ImVec4(0.00f, 0.85f, 0.52f, 1.f),
"%s", net.statusText().c_str());
ImGui::EndChild();
ImGui::End();
ImGui::PopStyleColor();
ImGui::PopStyleVar();

// ---- Main Content Area ----
ImGui::SetNextWindowPos(ImVec2(sideBarW, topBarH), ImGuiCond_Always);
ImGui::SetNextWindowSize(ImVec2(dispSize.x - sideBarW, dispSize.y - topBarH));
ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(26.f * uiScale, 22.f * uiScale));
ImGui::Begin("##RobloxMainContent", nullptr,
ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
hubMainBegan = true;
if (net.isDownloadingScene()) {
ImGui::TextColored(ImVec4(0.00f, 0.85f, 0.52f, 1.f), "Joining Multiplayer Server...");
ImGui::Spacing();
ImGui::ProgressBar(net.downloadProgress(), ImVec2(420.f * uiScale, 12.f * uiScale));
ImGui::Spacing();
if (ImGui::Button("Cancel")) net.disconnect();
} else if (activePage == HubPage::Home || activePage == HubPage::Charts) {
ImGui::SetWindowFontScale(1.65f);
ImGui::Text(activePage == HubPage::Home ? "Home" : "Charts");
ImGui::SetWindowFontScale(1.0f);
ImGui::TextDisabled(activePage == HubPage::Home
? "Jump back into your favorite experiences or explore something new."
: "Top-rated and trending worlds in Forge.");
ImGui::Spacing();
ImGui::Spacing();

auto drawGameCards = [&](const char* sectionTitle, const std::vector<int>& indices) {
ImGui::SetWindowFontScale(1.18f);
ImGui::Text("%s", sectionTitle);
ImGui::SetWindowFontScale(1.0f);
ImGui::Spacing();
const float cardW = 192.f * uiScale;
const float cardH = 256.f * uiScale;
const float gap = 16.f * uiScale;
const int cols = std::max(1, (int)(ImGui::GetContentRegionAvail().x / (cardW + gap)));
int col = 0;
for (int idx : indices) {
if (idx < 0 || idx >= (int)games.size()) continue;
PublishedGame& g = games[idx];
if (!containsIgnoreCase(g.title, searchBuf) && !containsIgnoreCase(g.creator, searchBuf)) continue;
if (col > 0) ImGui::SameLine(0.f, gap);

ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.f * uiScale, 10.f * uiScale));
ImGui::BeginChild(("##card_" + std::string(sectionTitle) + "_" + std::to_string(idx)).c_str(),
ImVec2(cardW, cardH), true, ImGuiWindowFlags_NoScrollbar);
const bool cardHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
const ImVec2 winMin = ImGui::GetWindowPos();
const ImVec2 winMax(winMin.x + cardW, winMin.y + cardH);
const ImVec2 cp = ImGui::GetCursorScreenPos();
const float thumbSize = cardW - 20.f * uiScale;
ImDrawList* cdl = ImGui::GetWindowDrawList();

if (g.thumbTex) {
cdl->AddImageRounded((ImTextureID)(intptr_t)g.thumbTex, cp, ImVec2(cp.x + thumbSize, cp.y + thumbSize),
ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 255), 8.f * uiScale);
ImGui::Dummy(ImVec2(thumbSize, thumbSize));
} else {
const ImU32 c1 = IM_COL32((int)(g.accentColor.r * 225), (int)(g.accentColor.g * 225), (int)(g.accentColor.b * 225), 255);
const ImU32 c2 = IM_COL32((int)(g.accentColor.r * 75),  (int)(g.accentColor.g * 75),  (int)(g.accentColor.b * 115), 255);
cdl->AddRectFilledMultiColor(cp, ImVec2(cp.x + thumbSize, cp.y + thumbSize), c1, c1, c2, c2);
cdl->AddText(ImVec2(cp.x + 12.f * uiScale, cp.y + thumbSize * 0.42f), IM_COL32(255, 255, 255, 245), g.title.c_str());
ImGui::Dummy(ImVec2(thumbSize, thumbSize));
}

if (cardHovered) {
cdl->AddRect(winMin, winMax, IM_COL32(0, 215, 130, 210), 12.f * uiScale, 0, 1.8f * uiScale);
const ImVec2 playC(cp.x + thumbSize - 22.f * uiScale, cp.y + thumbSize - 22.f * uiScale);
cdl->AddCircleFilled(playC, 15.f * uiScale, IM_COL32(0, 185, 110, 245), 24);
cdl->AddTriangleFilled(
ImVec2(playC.x - 4.f * uiScale, playC.y - 6.f * uiScale),
ImVec2(playC.x - 4.f * uiScale, playC.y + 6.f * uiScale),
ImVec2(playC.x + 6.f * uiScale, playC.y),
IM_COL32(255, 255, 255, 255));
}

ImGui::Spacing();
ImGui::Text("%s", g.title.c_str());
ImGui::TextColored(ImVec4(0.00f, 0.84f, 0.52f, 1.f), "%d%%", g.likesPct);
ImGui::SameLine(0.f, 6.f * uiScale);
ImGui::TextDisabled("@%s", g.creator.c_str());
if (cardHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
selectedGameIdx = idx;
activePage = HubPage::GameDetails;
}
ImGui::EndChild();
ImGui::PopStyleVar();
col = (col + 1) % cols;
}
ImGui::Spacing();
ImGui::Spacing();
};
std::vector<int> allIndices;
for (int i = 0; i < (int)games.size(); ++i) allIndices.push_back(i);
if (activePage == HubPage::Home && !me.recentGameIds.empty()) {
std::vector<int> recIndices;
for (const auto& rid : me.recentGameIds) {
for (int i = 0; i < (int)games.size(); ++i) if (games[i].id == rid) recIndices.push_back(i);
}
if (!recIndices.empty()) drawGameCards("Continue Playing", recIndices);
}
drawGameCards(activePage == HubPage::Home ? "Recommended For You" : "Most Popular", allIndices);
}
if (activePage == HubPage::GameDetails && selectedGameIdx >= 0 && selectedGameIdx < (int)games.size()) {
PublishedGame& g = games[selectedGameIdx];
if (ImGui::Button("<-  Back", ImVec2(96.f * uiScale, 32.f * uiScale))) activePage = HubPage::Home;
ImGui::Spacing();
const float bannerW = std::min(ImGui::GetContentRegionAvail().x, 980.f * uiScale);
const float bannerH = 260.f * uiScale;
const ImVec2 bp = ImGui::GetCursorScreenPos();
ImDrawList* bdl = ImGui::GetWindowDrawList();
if (g.bannerTex) {
ImGui::Image((ImTextureID)(intptr_t)g.bannerTex, ImVec2(bannerW, bannerH));
} else {
const ImU32 c1 = IM_COL32((int)(g.accentColor.r * 215), (int)(g.accentColor.g * 215), (int)(g.accentColor.b * 215), 255);
const ImU32 c2 = IM_COL32(22, 26, 34, 255);
bdl->AddRectFilledMultiColor(bp, ImVec2(bp.x + bannerW, bp.y + bannerH), c1, c2, c2, c1);
ImGui::Dummy(ImVec2(bannerW, bannerH));
}
// Soft dark gradient vignette at bottom of banner for readable title overlay
bdl->AddRectFilledMultiColor(
ImVec2(bp.x, bp.y + bannerH * 0.45f), ImVec2(bp.x + bannerW, bp.y + bannerH),
IM_COL32(12, 14, 18, 0), IM_COL32(12, 14, 18, 0),
IM_COL32(12, 14, 18, 225), IM_COL32(12, 14, 18, 225));
bdl->AddRect(bp, ImVec2(bp.x + bannerW, bp.y + bannerH), IM_COL32(55, 62, 78, 160), 10.f * uiScale, 0, 1.f);
ImGui::Spacing();
ImGui::SetWindowFontScale(1.70f);
ImGui::Text("%s", g.title.c_str());
ImGui::SetWindowFontScale(1.0f);
ImGui::TextDisabled("By @%s   |   %d Plays   |   ", g.creator.c_str(), g.plays);
ImGui::SameLine(0.f, 0.f);
ImGui::TextColored(ImVec4(0.00f, 0.85f, 0.52f, 1.f), "%d%% Rating", g.likesPct);
ImGui::Spacing();
ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.00f, 0.69f, 0.43f, 1.f));
ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.00f, 0.81f, 0.51f, 1.f));
if (ImGui::Button("PLAY", ImVec2(200.f * uiScale, 46.f * uiScale))) {
net.disconnect();
if (loadGameIntoScene(g)) beginGameplay();
}
ImGui::PopStyleColor(2);
ImGui::SameLine(0.f, 12.f * uiScale);
ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.42f, 0.82f, 1.f));
ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.22f, 0.52f, 0.94f, 1.f));
if (ImGui::Button("Host Server", ImVec2(170.f * uiScale, 46.f * uiScale))) {
net.disconnect();
if (loadGameIntoScene(g)) {
const std::string worldJson = serializeSceneToString(scene);
if (net.startHost(7777, activeAvatar, me.username, worldJson)) {
hubBannerMsg.clear();
beginGameplay();
} else {
hubBannerMsg = "Failed to host server: " + net.statusText();
}
}
}
ImGui::PopStyleColor(2);
ImGui::Spacing();
ImGui::BeginChild("##JoinServerCard", ImVec2(bannerW, 0.f), true, ImGuiWindowFlags_AlwaysAutoResize);
ImGui::TextDisabled("JOIN A MULTIPLAYER SERVER");
ImGui::Spacing();
ImGui::SetNextItemWidth(260.f * uiScale);
ImGui::InputTextWithHint("##joinip", "Host IP (e.g. 127.0.0.1)", joinIpBuf, sizeof(joinIpBuf));
ImGui::SameLine(0.f, 10.f * uiScale);
static int joinPort = 7777;
ImGui::SetNextItemWidth(96.f * uiScale);
ImGui::InputInt("##joinport", &joinPort, 0, 0);
joinPort = std::clamp(joinPort, 1, 65535);
ImGui::SameLine(0.f, 10.f * uiScale);
if (ImGui::Button("Join Server", ImVec2(130.f * uiScale, 0.f))) {
if (!net.connectClient(joinIpBuf, (uint16_t)joinPort, activeAvatar, me.username)) {
hubBannerMsg = net.statusText();
} else {
hubBannerMsg.clear();
}
}
ImGui::TextDisabled("Tip: use 127.0.0.1 to test with 2 Forge Player windows on this PC, or the host's LAN/Radmin/Tailscale IP.");
ImGui::EndChild();
ImGui::Spacing();
ImGui::BeginChild("##AboutCard", ImVec2(bannerW, 0.f), true, ImGuiWindowFlags_AlwaysAutoResize);
ImGui::TextDisabled("ABOUT THIS EXPERIENCE");
ImGui::Spacing();
ImGui::TextWrapped("%s", g.description.empty() ? "No description provided." : g.description.c_str());
if (!hubBannerMsg.empty()) {
ImGui::Spacing();
ImGui::TextColored(ImVec4(1.f, 0.72f, 0.25f, 1.f), "%s", hubBannerMsg.c_str());
}
ImGui::EndChild();
}
else if (activePage == HubPage::Create) {
ImGui::SetWindowFontScale(1.55f);
ImGui::Text("Create & Publish");
ImGui::SetWindowFontScale(1.0f);
ImGui::TextDisabled("Upload a .forge place built in Forge Editor with a custom thumbnail and banner.");
ImGui::Spacing();
ImGui::BeginChild("##CreateCard", ImVec2(std::min(ImGui::GetContentRegionAvail().x, 680.f * uiScale), 0.f), true, ImGuiWindowFlags_AlwaysAutoResize);
ImGui::TextDisabled("EXPERIENCE TITLE");
ImGui::SetNextItemWidth(-1.f);
ImGui::InputTextWithHint("##pubtitle", "e.g. Mega Island Obby", pubTitleBuf, sizeof(pubTitleBuf));
ImGui::Spacing();
ImGui::TextDisabled("DESCRIPTION");
ImGui::InputTextMultiline("##pubdesc", pubDescBuf, sizeof(pubDescBuf), ImVec2(-1.f, 84.f * uiScale));
ImGui::Spacing();
ImGui::Separator();
ImGui::Spacing();
ImGui::Text("1. Place File (.forge from Forge Editor)");
if (ImGui::Button("Choose .forge File...", ImVec2(210.f * uiScale, 34.f * uiScale))) browseFile(window, "pub_forge", false);
ImGui::SameLine();
ImGui::TextDisabled("%s", pubForgeFile.empty() ? "(Optional - uses Demo Island)" : fs::path(pubForgeFile).filename().string().c_str());
ImGui::Spacing();
ImGui::Text("2. Square Thumbnail (Home & Charts cards)");
if (ImGui::Button("Upload Thumbnail...", ImVec2(210.f * uiScale, 34.f * uiScale))) browseFile(window, "pub_thumb", true);
ImGui::SameLine();
ImGui::TextDisabled("%s", pubThumbFile.empty() ? "(Optional PNG/JPG)" : fs::path(pubThumbFile).filename().string().c_str());
if (pubThumbPreview) {
ImGui::Image((ImTextureID)(intptr_t)pubThumbPreview, ImVec2(110.f * uiScale, 110.f * uiScale));
}
ImGui::Spacing();
ImGui::Text("3. Wide Banner (Game Details page)");
if (ImGui::Button("Upload Banner...", ImVec2(210.f * uiScale, 34.f * uiScale))) browseFile(window, "pub_banner", true);
ImGui::SameLine();
ImGui::TextDisabled("%s", pubBannerFile.empty() ? "(Optional PNG/JPG)" : fs::path(pubBannerFile).filename().string().c_str());
if (pubBannerPreview) {
ImGui::Image((ImTextureID)(intptr_t)pubBannerPreview, ImVec2(320.f * uiScale, 90.f * uiScale));
}
ImGui::Spacing();
ImGui::Spacing();
ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.00f, 0.69f, 0.43f, 1.f));
ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.00f, 0.81f, 0.51f, 1.f));
if (ImGui::Button("Publish to Forge Player", ImVec2(260.f * uiScale, 42.f * uiScale))) {
if (pubTitleBuf[0] == '\0') {
pubStatus = "Please enter an Experience Title first.";
} else {
const fs::path hub = hubRootDir();
const std::string gid = "game_" + std::to_string(SDL_GetTicks());
PublishedGame ng;
ng.id = gid;
ng.title = pubTitleBuf;
me = accounts[(loggedInIdx >= 0 && loggedInIdx < (int)accounts.size()) ? loggedInIdx : 0];
ng.creator = me.username;
ng.description = pubDescBuf;
ng.plays = 1;
ng.likesPct = 100;
std::error_code ec;
if (!pubForgeFile.empty() && fs::exists(pubForgeFile)) {
fs::path dst = hub / "games" / (gid + ".forge");
fs::copy_file(pubForgeFile, dst, fs::copy_options::overwrite_existing, ec);
ng.forgePath = dst.string();
}
if (!pubThumbFile.empty() && fs::exists(pubThumbFile)) {
fs::path dst = hub / "media" / (gid + "_thumb" + fs::path(pubThumbFile).extension().string());
fs::copy_file(pubThumbFile, dst, fs::copy_options::overwrite_existing, ec);
ng.thumbPath = dst.string();
}
if (!pubBannerFile.empty() && fs::exists(pubBannerFile)) {
fs::path dst = hub / "media" / (gid + "_banner" + fs::path(pubBannerFile).extension().string());
fs::copy_file(pubBannerFile, dst, fs::copy_options::overwrite_existing, ec);
ng.bannerPath = dst.string();
}
games.insert(games.begin(), ng);
pubTitleBuf[0] = '\0';
pubDescBuf[0] = '\0';
pubForgeFile.clear();
pubThumbFile.clear();
pubBannerFile.clear();
selectedGameIdx = 0;
activePage = HubPage::GameDetails;
}
}
ImGui::PopStyleColor(2);
if (!pubStatus.empty()) ImGui::TextColored(ImVec4(1.f, 0.4f, 0.4f, 1.f), "%s", pubStatus.c_str());
ImGui::EndChild();
}
else if (activePage == HubPage::Avatar) {
ImGui::SetWindowFontScale(1.55f);
ImGui::Text("Avatar Editor");
ImGui::SetWindowFontScale(1.0f);
ImGui::TextDisabled("Customize how your character looks in Forge.");
ImGui::Spacing();
ImGui::BeginChild("##AvatarCard", ImVec2(480.f * uiScale, 0.f), true, ImGuiWindowFlags_AlwaysAutoResize);
bool changed = false;
me = accounts[(loggedInIdx >= 0 && loggedInIdx < (int)accounts.size()) ? loggedInIdx : 0];
ImDrawList* adl = ImGui::GetWindowDrawList();
const ImVec2 ap = ImGui::GetCursorScreenPos();
drawRoundedAvatarCircle(adl, ImVec2(ap.x + 48.f * uiScale, ap.y + 48.f * uiScale), 42.f * uiScale, me.skin, me.shirt, "", true);
ImGui::Dummy(ImVec2(96.f * uiScale, 96.f * uiScale));
ImGui::Spacing();
changed |= ImGui::ColorEdit3("Skin Tone", &me.skin.x);
changed |= ImGui::ColorEdit3("Shirt Color", &me.shirt.x);
changed |= ImGui::ColorEdit3("Pants Color", &me.pants.x);
if (changed) {
syncAvatarFromAccount();
}
ImGui::EndChild();
}
else if (activePage == HubPage::Settings) {
ImGui::SetWindowFontScale(1.55f);
ImGui::Text("Settings");
ImGui::SetWindowFontScale(1.0f);
ImGui::TextDisabled("Adjust controls, display, and HUD preferences. Saved automatically.");
ImGui::Spacing();
ImGui::BeginChild("##SettingsCard", ImVec2(std::min(ImGui::GetContentRegionAvail().x, 540.f * uiScale), 0.f), true, ImGuiWindowFlags_AlwaysAutoResize);
drawSettingsControls();
ImGui::EndChild();
}
else if (activePage == HubPage::Profile) {
me = accounts[(loggedInIdx >= 0 && loggedInIdx < (int)accounts.size()) ? loggedInIdx : 0];
ImGui::SetWindowFontScale(1.55f);
ImGui::Text("@%s", me.username.c_str());
ImGui::SetWindowFontScale(1.0f);
ImGui::TextColored(ImVec4(0.00f, 0.85f, 0.52f, 1.f), "Online");
ImGui::Spacing();
ImGui::BeginChild("##ProfileCard", ImVec2(520.f * uiScale, 0.f), true, ImGuiWindowFlags_AlwaysAutoResize);
ImGui::TextDisabled("STATUS / BIO");
char bioBuf[160];
std::snprintf(bioBuf, sizeof(bioBuf), "%s", me.bio.c_str());
ImGui::SetNextItemWidth(-1.f);
if (ImGui::InputTextWithHint("##bioput", "Write a short bio...", bioBuf, sizeof(bioBuf))) {
me.bio = bioBuf;
}
ImGui::EndChild();
}
}
if (hubMainBegan) { ImGui::End(); ImGui::PopStyleVar(2); }
mouseDX = mouseDY = 0.f;
ImGui::Render();
glViewport(0, 0, winW, winH);
glClearColor(0.06f, 0.065f, 0.075f, 1.f);
glClear(GL_COLOR_BUFFER_BIT);
ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
SDL_GL_SwapWindow(window);
};
};
loop.run();
leaveGameplay();
renderer.shutdown();
ImGui_ImplOpenGL3_Shutdown();
ImGui_ImplSDL3_Shutdown();
ImGui::DestroyContext();
SDL_GL_DestroyContext(gl);
SDL_DestroyWindow(window);
SDL_Quit();
return 0;









}


























