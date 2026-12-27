#pragma once
#include <functional>

namespace engine {

// Fixed-timestep game loop. Each frame runs, in order:
//   1. Input   2. Update (logic & physics, fixed dt)   3. Audio   4. Render
class GameLoop {
public:
    std::function<void()>       onInput;    // poll keyboard / mouse / controller
    std::function<void(double)> onUpdate;   // called with fixedDelta, 0..N times per frame
    std::function<void(double)> onAudio;    // called once per frame with the frame time
    std::function<void(double)> onRender;   // called once per frame with interpolation alpha [0,1)

    double fixedDelta       = 1.0 / 60.0;
    int    maxStepsPerFrame = 5;            // prevents the "spiral of death" after a long stall

    void run();
    void stop() { m_running = false; }
    bool running() const { return m_running; }

private:
    bool m_running = false;
};

} // namespace engine
