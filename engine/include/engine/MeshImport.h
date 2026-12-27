#pragma once
#include <memory>
#include <string>
#include "engine/Scene.h"

namespace engine {
// Loads a Wavefront .obj file. The model is centered and scaled to fit a unit box.
std::shared_ptr<MeshAsset> importObj(const std::string& path, std::string& error);
}
