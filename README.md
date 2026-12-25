# Planetary Fluid Simulator (C++ / OpenGL 4.6)

> A real-time procedural planet generator and GPU-accelerated fluid simulator, built from scratch.

I'm Ayodeji. I built this engine because I'm fascinated by the intersection of mathematics, graphics programming, and low-level systems work. Rather than using Unity or Unreal, I wanted to build the rendering pipeline from the ground up: GLSL shaders, GPU buffer management, procedural geometry, compute-based physics, screen-space fluid rendering, and a custom editor.

![Animation of The Great Flood: a large drop of water falls on the north pole of a dry planet, spreads over the mountains, and becomes an ocean](docs/images/great-flood.webp)

With 32,768 particles, the editor runs at about 230 frames per second in a 1600 × 1000 window on an NVIDIA RTX 3080 (Release build).

---

## What It Does

The engine generates procedural planets and runs a Smoothed Particle Hydrodynamics (SPH) fluid simulation on the GPU. The fluid collides with the planet's terrain, and everything runs in real time inside an interactive editor.

### Cinematic simulations

Open the **Cinema** tab and click a sequence, or press its number key. Each sequence starts dry on the current terrain. The camera follows a keyframed orbit, and the particle solver advances in fixed 8 ms steps with slower playback at impact.

| Key | Sequence | Duration | Action |
| --- | --- | --- | --- |
| `1` | The Great Flood | 45 s | A sphere falls over the north pole and spreads across the planet. |
| `2` | Water Ring | 28 s | A tilted, rotating belt collapses toward the surface. |
| `3` | Two Oceans Collide | 32 s | Two mirrored spheres strike opposite sides and send waves toward each other. |
| `4` | Living Planet | 36 s | Rain fills the basins. River valleys turn green as the camera pulls back to show the continents. |

| Water Ring | Two Oceans Collide |
| --- | --- |
| ![Animation of a tilted ring of water that falls inward and breaks on the mountains](docs/images/water-ring.webp) | ![Animation of two drops that land on opposite sides of a planet and flood it from both sides](docs/images/two-oceans.webp) |

![Living Planet in the final orbit with continents, oceans, rivers and the Cinema controls](docs/images/living_planet.png)

In **Living Planet**, choose **Rain** to watch the storm, **Rivers** to see tributaries up close, or **Final orbit** to inspect the finished planet. The shot ends paused. Drag to orbit and scroll to zoom in.

The particle solver handles the falling rain. A separate water budget increases over the first storm and fills low ground according to the terrain's elevation and area. The final waterline targets about two-thirds ocean coverage. The engine traces drainage paths toward the coast and widens rivers where tributaries join. The channels show the drainage network without simulating currents or erosion. Change the terrain seed for a new coastline and keep **Relief** above zero for river valleys.

Drag the timeline to pause and seek. In the first three sequences, **Reveal**, **Impact** and **Aftermath** jump to preset shots. Seeking backward reruns the simulation from the start of the drop and can take a moment. Drag or scroll in the viewport to take over the camera. Check **Cinematic camera** to rejoin the path.

Starting a sequence replaces the current water and temporarily uses its own physics settings. **Replay** restarts the shot. **Stop** or **Backspace** clears the water and restores manual solver controls. Press **F10** to hide or restore the interface during playback.

### Procedural Planet Generation

Planets start as an icosahedron defined by the golden ratio φ = (1+√5)/2. The 12 base vertices are subdivided using edge-midpoint caching — each pass splits every triangle into four by inserting normalized midpoints on each edge, projecting them onto the unit sphere. At subdivision level 6, this produces 81,920 triangles and 40,962 vertices.

A broad simplex noise field shapes continents. Ridged multifractal noise adds ranges of mountains with finer ridges at higher elevations. The basin floor sets the minimum terrain elevation. Basins start dry, with soil and grass visible. Slope, elevation and latitude influence vegetation, exposed rock and snow. The terrain formula changed with the addition of continents, so seeds produce different landscapes from earlier versions.

![Procedural terrain](docs/images/planet_terrain.png)

### GPU Fluid Simulation (SPH)

A Smoothed Particle Hydrodynamics solver runs entirely on the GPU via OpenGL 4.6 compute shaders. Up to 60,000 particles simulate a weakly compressible fluid. Every step runs five compute shaders:

1. **Spatial Hash Pass** (`sph_hash.comp`) — assigns each particle to a grid cell and writes a `[cellHash, particleIndex]` pair into the indices buffer.
2. **Bitonic Sort Pass** (`sph_sort.comp`) — sorts those pairs by cell hash on the GPU, driven by the classic `O(n log²n)` bitonic dispatch loop, so particles in the same cell become contiguous in memory.
3. **Offset Pass** (`sph_offsets.comp`) — builds a per-cell start-offset table so each particle can find its cell's neighbors in `O(1)`.
4. **Density & Pressure Pass** (`sph_density.comp`) — computes per-particle density using the Poly6 smoothing kernel over the 27 neighboring cells, then derives pressure from a linear equation of state, clamping negative values to zero.
5. **Forces and integration** (`sph_forces.comp`) first calculates pressure, viscosity and gravity for all particles. A second dispatch updates velocities and positions and resolves collisions against the procedural terrain.

The solver rebuilds its spatial index for each step of up to 8 ms so that fast-moving particles find neighbors in their current cells.

The particle buffer lives in a single SSBO that is bound as both a compute storage buffer and a vertex attribute buffer. The renderer reads the same GPU memory that the compute shaders write, so no particle data returns to the CPU.

### Screen-Space Fluid Rendering (SSFR)

The planet starts dry. Press **Space** or **Drop water** to release 32,768 particles at staggered heights around the planet. Gravity pulls the rain inward and water collects on both hemispheres. For a localized splash, select **Water > Next drop > Polar block** before releasing water. Each drop replaces the previous simulation. **Clear** removes the liquid and reveals the dry terrain.

1. **Depth and thickness** (`ssfr_depth.*`) render particle spheres at the current viewport scale. Sparse droplets render as fine spray. One pass captures the front surface and another accumulates visible thickness and weighted particle height, clipped at the terrain.
2. **Bilateral blur** (`ssfr_blur.frag`) smooths depth horizontally and vertically, preserving isolated droplets.
3. **Composite** (`ssfr_debug.frag`) reconstructs normals from neighboring depths. Connected pools use the local mean waterline to smooth particle outlines. Waves perturb the surface normals. Water refracts the scene behind it, absorbs light depending on depth and reflects more sky at grazing angles. Thickness, foam and sky reflection are visual approximations. Fast-moving water near terrain creates whitewater. Sparse spray renders separately with depth testing.

![Screen-space fluid rendering](docs/images/ssfr_fluid.png)

### Lighting & Shading

Up to eight point lights illuminate both the terrain and the fluid. Animated wave highlights, drifting cloud patterns and a blue atmospheric glow follow the planet as you orbit. The star field stays fixed in world space.

### Editor

![The editor during the Water Ring sequence: the planet on the left, and the Cinema tab with three simulations, a timeline, and camera controls on the right](docs/images/hero.png)

The dockable inspector has four tabs. **Cinema** controls the four preset simulations. **Planet** offers Earthlike, Islands and Alpine presets. Select **Apply terrain** to update the mesh and collisions together. Atmosphere and cloud cover update live. **Water** lets you release rain, a polar block, a sphere, a ring or opposing spheres manually. It also controls particle count, waves, tint, clarity, refraction, visible drop size and solver parameters. **Lights** lets you add, select and edit light sources.

The toolbar controls playback, speed and spawning. **View** includes layout reset and display toggles. **Tools** provides the memory profiler, GPU state logging, hydrostatic CSV export and a pressure plot from the saved CSV.

### Physics checks

Water at rest should be almost still, and its pressure should rise toward the planet's core. To check a simulation, let the water settle, select **Tools > Export hydrostatic CSV**, and then select **Tools > Graph saved CSV**. The panel tests two values and plots the pressure of every particle.

![The validation panel with two passing checks above a plot of pressure against radius, where pressure falls steadily from the seabed to the surface](docs/images/validation_panel.png)

| Check | Passes when | Result |
| --- | --- | --- |
| Average speed | Below 0.1 units per second | 0.018 |
| Correlation between pressure and radius (Pearson r) | -0.50 or lower | -0.954 |

The results are for the default rain of 32,768 particles after 43 simulated seconds. Uneven terrain keeps the correlation from reaching a perfect -1.

## Controls

| Input             | Action                                            |
|-------------------|---------------------------------------------------|
| Left-drag         | Orbit camera                                      |
| Scroll wheel      | Zoom in / out                                     |
| Left-click        | Pick a light (ray-cast)                           |
| Hold `G` and move | Reposition the selected light over the viewport   |
| `1` / `2` / `3` / `4` | Play a cinematic sequence                         |
| `Backspace`       | Stop the sequence and clear the water             |
| `Space`           | Release the selected manual formation             |
| `P` / `N`         | Pause or resume / step once while paused          |
| `R` / `F`         | Reset the camera / view the drop from above       |
| `F1`              | Toggle wireframe                                  |
| `F10`             | Hide or restore the editor                        |
| `F11`             | Toggle borderless fullscreen                      |
| `Esc`             | Quit                                              |
| Clear button      | Remove simulated water                            |

The window is freely resizable; the camera aspect ratio and the SSFR framebuffers are reallocated dynamically on resize.

---

## Architecture

```
Application (main loop owner)
├── GraphicsContext     — SDL2 window + OpenGL 4.6 core context
├── Input               — SDL keyboard/mouse polling
├── Renderer            — draws the sky, planet, water, and lights
│   └── Framebuffer[]   — off-screen targets for the SSFR passes
├── Editor              — ImGui lifecycle + all UI panels
├── Cinematic           — timing, camera paths and seeking for four sequences
└── Scene               — owns all world state
    ├── Camera          — orbital (spherical coordinates)
    ├── Icosahedron     — procedural planet mesh
    ├── PointLight[]    — dynamic lights with ray-pick selection
    └── SphSolver       — GPU fluid simulation
        ├── sph_hash.comp     — spatial cell hashing
        ├── sph_sort.comp     — GPU bitonic sort
        ├── sph_offsets.comp  — per-cell offset table
        ├── sph_density.comp  — Poly6 density + equation of state
        └── sph_forces.comp   — Spiky pressure + viscosity + terrain collision + Euler integration
```

Each frame processes input and editor actions, advances the solver, then draws the scene and UI. The `Scene` owns the world state. The `Renderer` owns shader programs and off-screen targets, which resize to the central viewport.

---

## Tech Stack

| Component     | Choice                                |
|---------------|---------------------------------------|
| Language      | C++20                                 |
| Graphics API  | OpenGL 4.6 (Core Profile)             |
| GPU Compute   | OpenGL Compute Shaders (GLSL 460)     |
| GL Loader     | GLAD                                  |
| Windowing     | SDL2                                  |
| Math          | GLM                                   |
| UI            | Dear ImGui (Docking Branch)           |
| Build         | CMake + vcpkg                         |
| Testing       | Google Test                           |
| Logging       | spdlog                                |

---

## Directory Structure

```
├── assets/shaders/         # GLSL shaders (vertex, fragment, compute)
│   ├── planet.vert/frag    # Dry terrain and cloud shading
│   ├── sky.frag            # Stars and atmospheric glow
│   ├── light.vert/frag     # Point sprite light billboards
│   ├── particle.vert/frag  # Raw point-sprite particle rendering
│   ├── fullscreen.vert     # Fullscreen-triangle vertex stage (SSFR passes)
│   ├── ssfr_depth.vert/frag # SSFR sphere depth and thickness
│   ├── ssfr_blur.frag      # Separable bilateral depth blur
│   ├── ssfr_debug.frag     # Fluid refraction and lighting
│   ├── sph_hash.comp       # Compute: spatial cell hashing
│   ├── sph_sort.comp       # Compute: GPU bitonic sort
│   ├── sph_offsets.comp    # Compute: per-cell offset table
│   ├── sph_density.comp    # Compute: Poly6 density + pressure EOS
│   └── sph_forces.comp     # Compute: Spiky/viscosity forces + terrain collision + integration
├── include/
│   ├── core/               # Application, Camera, Cinematic, Renderer, Shader, ComputeShader, Framebuffer, etc.
│   ├── geometry/           # Icosahedron (procedural mesh)
│   ├── physics/            # Particle, SphParams, SphSolver
│   └── ui/                 # Editor (ImGui panels)
├── src/                    # Implementation files (mirrors include/ layout)
├── docs/images/            # README screenshots & media
└── tests/                  # Google Test suite
```

---

## Building

**Prerequisites:** Visual Studio 2026 (MSVC), CMake ≥ 3.20, Git, and vcpkg (with `VCPKG_ROOT` set in your environment)

```bash
git clone https://github.com/Ayonator77/planetary-fluid-simulator.git
cd planetary-fluid-simulator
.\run.bat
```

`run.bat` configures the project on first run (`cmake --preset msvc`) and then builds and launches it. The build uses vcpkg for dependency management (SDL2, GLAD, GLM, spdlog, Google Test) and fetches ImGui's docking branch via CMake's FetchContent. No prebuilt binaries are stored in the repo.

**Manual build:**
```bash
cmake --preset msvc
cmake --build build/msvc --config Debug --target run
```

**Run the tests:**
```bash
.\test.bat
```

The eight tests cover the spatial hash, the mesh, the drop shapes, the renderer, the editor controls, and the cinematic sequences. They need a GPU with OpenGL 4.6. Run `run.bat` once first, because it configures the build.

---

## SPH Math Reference

The fluid simulation implements the Navier-Stokes equations discretized over particles:

**Density estimation** (Poly6 kernel):
```
ρᵢ = Σⱼ mⱼ · W_poly6(‖rᵢ - rⱼ‖, h)
W_poly6(r, h) = (315 / 64πh⁹) · (h² - r²)³    for r < h
```

**Pressure** (linear equation of state, clamped at zero):
```
pᵢ = max(0, k · (ρᵢ - ρ₀))
```

**Pressure force** (Spiky kernel gradient):
```
Fᵢ_pressure = -Σⱼ mⱼ · (pᵢ + pⱼ)/(2ρⱼ) · ∇W_spiky
∇W_spiky(r, h) = -(45/πh⁶) · (h - r)² · (r̂/r)
```

**Viscosity force** (Laplacian kernel):
```
Fᵢ_visc = μ · Σⱼ mⱼ · (vⱼ - vᵢ)/ρⱼ · ∇²W_visc
∇²W_visc(r, h) = (45/πh⁶) · (h - r)
```

**Integration** (semi-implicit Euler with damping, sub-stepped):
```
v += a · dt
v *= 0.995          (energy bleed for stability)
x += v · dt
```

---

## Project Status

This is an active prototype. The planetary generation pipeline, GPU SPH fluid simulation, screen-space fluid rendering, and editor are all functional.

**What's working:**
- Procedural planet generation with seeded, deterministic output
- Icosahedral subdivision with edge caching (up to 327k triangles)
- Ridged multifractal noise terrain with weight-feedback octaves
- GPU-accelerated SPH fluid simulation (multi-pass compute pipeline)
- Neighbor search with a spatial hash and a GPU bitonic sort
- Fluid-vs-terrain collision against the procedural planet surface
- Four cinematic sequences with a keyframed camera, slow motion, and a timeline
- Five water formations: rain, block, sphere, ring, and opposing spheres
- Sub-stepped semi-implicit Euler integration for stability
- Screen-space fluid rendering with refraction, depth-based absorption, foam, and spray
- Adaptive central-difference normal reconstruction with silhouette handling
- Dual SSBO/VBO binding for zero-copy particle rendering
- Biome shading and animated ocean highlights with up to 8 dynamic point lights
- Interactive point lights with ray-cast picking and drag movement
- ImGui docking editor with planet, fluid, and light controls
- Scientific validation panel (hydrostatic equilibrium, Pearson correlation, scatter plot)
- Architecture & memory profiler (RAM, VRAM/SSBO footprint, struct alignment)
- Dynamic resolution scaling and F11 borderless fullscreen
- GPU VRAM multi-frame diagnostic dump and hydrostatic CSV export

**What's planned:**
- N-Body orbital mechanics (Verlet/RK4 integration)
- General relativity visualization experiments
- Particle LOD and adaptive timestep
