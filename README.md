# Forge (working title)

A lightweight 2D/3D game engine with a dark-mode editor.

Features: dockable editor (Viewport, Explorer, Properties, Environment, Assets, Animation, Console), fly camera,
click-to-select, move/rotate/scale handles with snapping, scene save/load (.forge), Play/Stop with scene restore.

- Rendering: PBR materials, volumetric clouds, time-of-day sky with sun/moon/stars, animated water, shadows, MSAA, tone mapping
- Lighting & Sky: click "Lighting & Sky" in the Explorer (or the Environment tab) to edit everything, with quick presets
- Shapes: cube, sphere, cylinder, cone, torus, wedge, plane, water; import .obj models
- Materials library: colors, patterns (checker/stripes/bricks/noise), image textures, metallic/roughness/glow/transparency
- Player: R6 character with a smiley face (or your own face image), walk/run/jump/idle/swim animations, swimming and diving, climbing out of water, third- and first-person camera (V)
- Water: planar reflections of objects and clouds, depth-based refraction and color, shoreline foam, caustics, interactive splashes and wakes (GPU ripple simulation), objects that float on and tilt with the real waves; reflectiveness, clarity, choppiness and more are adjustable
- Materials made easy: lit preview thumbnails, drag-and-drop onto objects, paint mode, one-click presets (brick, stone, wood, metal, fabric...) and a generator that creates color + roughness + normal maps
- Lights: point and spot lights; sun direction, soft shadows (quality/reach/softness), height fog, bloom, vignette, grain, lens fringing, warm/cool
- Scripting: Lua scripts attached to objects (onStart / onUpdate), with a built-in editor, templates and a sandbox
- Rotation gizmo with rings, an angle readout and a World/Local toggle
- Animation maker: keyframe timeline for any object or the player's limbs, with preview

## Build

Requires CMake 3.20+, a C++20 compiler and Git. SDL3 and Dear ImGui (docking) are downloaded automatically.

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release
    ./build/forge_editor          # Windows: build\Release\forge_editor.exe

Linux needs the usual SDL build deps, e.g. on Ubuntu:

    sudo apt install build-essential cmake git libgl1-mesa-dev libx11-dev libxext-dev libxrandr-dev \
         libxcursor-dev libxi-dev libxss-dev libxfixes-dev libwayland-dev libxkbcommon-dev libdecor-0-dev

## Layout

    engine/   runtime library (game loop now; scene, renderer, physics later). No UI or windowing code.
    editor/   the editor app (SDL3 window, OpenGL context, ImGui panels)

Panel layout is saved to `editor_layout.ini`; View > Reset Layout restores the default.
