#pragma once
#include <string>
#include "engine/Scene.h"

namespace engine {
// Scene files are JSON. They contain entities, materials, imported meshes, animations and the environment.
bool saveScene(const Scene& scene, const std::string& path, std::string& error);
bool loadScene(Scene& scene, const std::string& path, std::string& error);
}
