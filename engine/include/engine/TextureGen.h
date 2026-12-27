#pragma once
#include <string>
#include <vector>
#include <glm/glm.hpp>
#include "engine/Scene.h"

namespace engine {

// A recipe for a procedural, tileable PBR material. It produces three images: a color map, a roughness map
// and a normal map (OpenGL style, +Y up).
struct MaterialRecipe {
    std::string name = "Generated";
    std::string type = "stone";   // noise, stone, bricks, planks, tiles, metal, rust, fabric
    int   seed = 1;
    int   size = 512;             // pixels per side
    float scale = 4.f;            // how many cells / rows / planks across the tile
    float contrast = 1.f;         // strength of the large-scale variation
    float detail = 0.5f;          // amount of fine grain
    glm::vec3 colorA{0.55f};      // main color
    glm::vec3 colorB{0.35f};      // secondary color (variation)
    glm::vec3 colorC{0.08f};      // accent: cracks, mortar, grout, rust, dirt
    float roughMin = 0.4f, roughMax = 0.9f;
    float bump = 1.f;             // normal map strength
    float metallic = 0.f;         // goes onto the material
    float wear = 0.3f;            // dirt / chips / rust amount
};

struct MaterialMaps {
    int size = 0;
    std::vector<unsigned char> color;       // RGB
    std::vector<unsigned char> roughness;   // RGB (gray)
    std::vector<unsigned char> normal;      // RGB
};

MaterialMaps generateMaps(const MaterialRecipe& r);
bool writePng(const std::string& path, int w, int h, int channels, const unsigned char* data);

// Generates the three maps, saves them as PNG files in 'dir', and fills 'out' with a material that uses them.
bool generateMaterial(const MaterialRecipe& r, const std::string& dir, Material& out, std::string& error);

// Ready-made recipes (wood, brick, stone, rusty metal...).
const std::vector<MaterialRecipe>& builtinRecipes();

} // namespace engine
