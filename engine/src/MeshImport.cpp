#include "engine/MeshImport.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>

namespace engine {

namespace {
struct Ref { int v = -1, n = -1; };

int resolve(int idx, int count) { return idx < 0 ? count + idx : idx - 1; }

Ref parseRef(const std::string& tok, int vCount, int nCount) {
    Ref r;
    int a = 0, b = 0, c = 0;
    // forms: v, v/t, v//n, v/t/n
    const size_t s1 = tok.find('/');
    if (s1 == std::string::npos) {
        a = std::atoi(tok.c_str());
        r.v = resolve(a, vCount);
        return r;
    }
    a = std::atoi(tok.substr(0, s1).c_str());
    r.v = resolve(a, vCount);
    const size_t s2 = tok.find('/', s1 + 1);
    if (s2 != std::string::npos) {
        const std::string n = tok.substr(s2 + 1);
        if (!n.empty()) { c = std::atoi(n.c_str()); r.n = resolve(c, nCount); }
    }
    (void)b;
    return r;
}
} // namespace

std::shared_ptr<MeshAsset> importObj(const std::string& path, std::string& error) {
    std::ifstream f(path);
    if (!f) { error = "Could not open the file."; return nullptr; }

    std::vector<glm::vec3> pos, nor;
    std::vector<std::vector<Ref>> faces;
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream ss(line);
        std::string tag;
        ss >> tag;
        if (tag == "v") { glm::vec3 p; ss >> p.x >> p.y >> p.z; pos.push_back(p); }
        else if (tag == "vn") { glm::vec3 n; ss >> n.x >> n.y >> n.z; nor.push_back(n); }
        else if (tag == "f") {
            std::vector<Ref> face;
            std::string tok;
            while (ss >> tok) face.push_back(parseRef(tok, (int)pos.size(), (int)nor.size()));
            if (face.size() >= 3) faces.push_back(std::move(face));
        }
    }
    if (pos.empty() || faces.empty()) { error = "No geometry found (is this a valid .obj file?)."; return nullptr; }

    size_t triCount = 0;
    for (auto& fc : faces) triCount += fc.size() - 2;
    if (triCount > 600000) { error = "Model is too large (over 600,000 triangles)."; return nullptr; }

    auto mesh = std::make_shared<MeshAsset>();
    std::map<std::pair<int, int>, unsigned> cache;
    auto addVertex = [&](const glm::vec3& p, const glm::vec3& n) {
        unsigned i = (unsigned)(mesh->vertices.size() / 6);
        mesh->vertices.insert(mesh->vertices.end(), {p.x, p.y, p.z, n.x, n.y, n.z});
        return i;
    };

    for (auto& fc : faces) {
        for (const Ref& r : fc)
            if (r.v < 0 || r.v >= (int)pos.size() || r.n >= (int)nor.size()) { error = "The file has invalid face indices."; return nullptr; }
        for (size_t i = 1; i + 1 < fc.size(); ++i) {
            const Ref tri[3] = {fc[0], fc[i], fc[i + 1]};
            const glm::vec3 p0 = pos[tri[0].v], p1 = pos[tri[1].v], p2 = pos[tri[2].v];
            glm::vec3 fn = glm::cross(p1 - p0, p2 - p0);
            fn = glm::length(fn) > 1e-12f ? glm::normalize(fn) : glm::vec3(0, 1, 0);
            for (const Ref& r : tri) {
                unsigned idx;
                if (r.n >= 0) {
                    auto key = std::make_pair(r.v, r.n);
                    auto it = cache.find(key);
                    if (it == cache.end()) {
                        glm::vec3 n = nor[r.n];
                        n = glm::length(n) > 1e-12f ? glm::normalize(n) : fn;
                        it = cache.emplace(key, addVertex(pos[r.v], n)).first;
                    }
                    idx = it->second;
                } else {
                    idx = addVertex(pos[r.v], fn);   // flat shading when the file has no normals
                }
                mesh->indices.push_back(idx);
            }
        }
    }

    // Center and scale to fit a unit box
    glm::vec3 mn(1e30f), mx(-1e30f);
    for (size_t i = 0; i < mesh->vertices.size(); i += 6) {
        glm::vec3 p(mesh->vertices[i], mesh->vertices[i + 1], mesh->vertices[i + 2]);
        mn = glm::min(mn, p); mx = glm::max(mx, p);
    }
    const glm::vec3 center = (mn + mx) * 0.5f, ext = mx - mn;
    const float maxExt = std::max({ext.x, ext.y, ext.z, 1e-6f});
    const float s = 1.f / maxExt;
    for (size_t i = 0; i < mesh->vertices.size(); i += 6) {
        mesh->vertices[i]     = (mesh->vertices[i]     - center.x) * s;
        mesh->vertices[i + 1] = (mesh->vertices[i + 1] - center.y) * s;
        mesh->vertices[i + 2] = (mesh->vertices[i + 2] - center.z) * s;
    }
    mesh->halfExtents = ext * s * 0.5f;
    mesh->sourcePath = path;
    const size_t slash = path.find_last_of("/\\");
    std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    const size_t dot = name.find_last_of('.');
    if (dot != std::string::npos) name = name.substr(0, dot);
    mesh->name = name.empty() ? "Mesh" : name;
    return mesh;
}

} // namespace engine
