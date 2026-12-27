#include "engine/GameLoop.h"
#include <chrono>

namespace engine {

void GameLoop::run() {
    using clock = std::chrono::steady_clock;
    m_running = true;

    auto   previous    = clock::now();
    double accumulator = 0.0;

    while (m_running) {
        const auto now = clock::now();
        double frameTime = std::chrono::duration<double>(now - previous).count();
        previous = now;
        if (frameTime > 0.25) frameTime = 0.25;   // clamp huge hitches (debugger, window drag)
        accumulator += frameTime;

        // 1. Input
        if (onInput) onInput();
        if (!m_running) break;

        // 2. Update (logic & physics) at a fixed rate
        int steps = 0;
        while (accumulator >= fixedDelta && steps < maxStepsPerFrame) {
            if (onUpdate) onUpdate(fixedDelta);
            accumulator -= fixedDelta;
            ++steps;
        }
        if (steps == maxStepsPerFrame) accumulator = 0.0;   // drop the backlog

        // 3. Audio
        if (onAudio) onAudio(frameTime);

        // 4. Render
        if (onRender) onRender(accumulator / fixedDelta);
    }
}

} // namespace engine
