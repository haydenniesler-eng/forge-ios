#pragma once
#include <functional>
#include <set>
#include <string>
#include "engine/Scene.h"

namespace engine {

// Runs the Lua scripts attached to objects while the game is playing.
//
// A script can define  onStart()  and  onUpdate(dt).  Inside, `self` is the object the script is attached to.
// Scripts are sandboxed: no file, OS or network access, and runaway loops are stopped.
class ScriptEngine {
public:
    struct Impl;                              // implementation detail (hides the Lua headers)
    using LogFn = std::function<void(bool isError, const std::string& text)>;

    ScriptEngine();
    ~ScriptEngine();
    ScriptEngine(const ScriptEngine&) = delete;
    ScriptEngine& operator=(const ScriptEngine&) = delete;

    void start(Scene& scene, LogFn log);      // loads every attached script and calls onStart()
    void update(float dt, const std::set<std::string>& keysDown, const std::set<std::string>& keysPressed);
    void stop();
    bool running() const;

    // Checks a script for syntax errors without running it. Returns false and fills 'error' on failure.
    static bool check(const std::string& source, std::string& error);

    // Executes a GUI widget's Lua onClick() handler with real access to the scene & widget properties.
    static bool runGuiClick(Scene& scene, const std::string& source,
                            std::string& text, bool& visible, glm::vec3& color, int& clicks,
                            std::string& error);

private:
    Impl* m_impl;
};

} // namespace engine
