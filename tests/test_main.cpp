#include <gtest/gtest.h>
#include <SDL2/SDL.h>
#include <glad/glad.h>

#include "core/Renderer.h"
#include "ui/Editor.h"
#include <imgui.h>
#include "geometry/Icosahedron.h"
#include "physics/SphParams.h"

// ==============================================================================
// TEST ENVIRONMENT: HEADLESS OPENGL CONTEXT
// This spins up an invisible OpenGL context to allow VAO/VBO generation in tests.
// ==============================================================================
class HeadlessGraphicsEnvironment : public ::testing::Environment {
private:
    SDL_Window* window = nullptr;
    SDL_GLContext context = nullptr;

public:
    void SetUp() override {
        ASSERT_EQ(SDL_Init(SDL_INIT_VIDEO), 0) << "SDL Failed to initialize";
        
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 6);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);

        // Create an invisible window purely for the OpenGL context
        window = SDL_CreateWindow("V&V Headless", 0, 0, 1280, 800, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        ASSERT_NE(window, nullptr) << "Headless window creation failed";

        context = SDL_GL_CreateContext(window);
        ASSERT_NE(context, nullptr) << "OpenGL context creation failed";

        ASSERT_TRUE(gladLoadGLLoader((GLADloadproc)SDL_GL_GetProcAddress)) << "GLAD failed to load";
    }

    void TearDown() override {
        if (context) SDL_GL_DeleteContext(context);
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
    }
};

// ==============================================================================
// V&V PHASE 1: ALGORITHMIC DETERMINISM
// ==============================================================================

// Replicate the GPU hash function to prove mathematical determinism on the CPU
uint32_t CalculateSpatialHash(int x, int y, int z, uint32_t tableSize) {
    return (uint32_t(x) * 73856093u ^ uint32_t(y) * 19349663u ^ uint32_t(z) * 83492791u) % tableSize;
}

TEST(SpatialHashingValidation, DeterminismAndBounds) {
    const uint32_t tableSize = 262144; // Standard power-of-two (2^18)
    
    // Test 1: Determinism (Identical inputs must produce identical outputs)
    uint32_t hash1 = CalculateSpatialHash(10, -5, 42, tableSize);
    uint32_t hash2 = CalculateSpatialHash(10, -5, 42, tableSize);
    EXPECT_EQ(hash1, hash2) << "Hash function is not deterministic!";

    // Test 2: Avalanche Effect (Adjacent physical cells should not heavily collide)
    uint32_t hash3 = CalculateSpatialHash(11, -5, 42, tableSize);
    EXPECT_NE(hash1, hash3) << "Hash function lacks avalanche properties!";
    
    // Test 3: Array Bounds Guarantee (Modulo must strictly constrain output)
    EXPECT_LT(hash1, tableSize) << "Hash output exceeded buffer size!";
    EXPECT_LT(hash3, tableSize) << "Hash output exceeded buffer size!";
}

// ==============================================================================
// V&V PHASE 2: GEOMETRIC INTEGRITY
// ==============================================================================
TEST(GeometryValidation, IcosahedronSubdivisionCounts) {
    // A base icosahedron mathematically guarantees 12 vertices and 20 faces (60 indices)
    Icosahedron baseIco; 
    EXPECT_EQ(baseIco.GetVertices().size(), 12) << "Base vertex count violated";
    EXPECT_EQ(baseIco.GetIndices().size(), 60) << "Base index count violated";

    // 1st Subdivision mathematically guarantees:
    // Vertices: V + E = 12 + 30 = 42
    // Faces: 4 * F = 80 (240 indices)
    Icosahedron sub1Ico;
    sub1Ico.Subdivide(1); // Call the subdivision method explicitly
    EXPECT_EQ(sub1Ico.GetVertices().size(), 42) << "Subdivision 1 vertex count violated";
    EXPECT_EQ(sub1Ico.GetIndices().size(), 240) << "Subdivision 1 index count violated";
}

// ==============================================================================
// V&V PHASE 3: PHYSICS PARAMETER SAFETY
// ==============================================================================
TEST(PhysicsValidation, SafeInitialization) {
    SphParams defaultParams;
    
    // Test to ensure default parameters do not trigger division-by-zero in compute shaders
    EXPECT_GT(defaultParams.target_density, 0.0f) << "Target density must be > 0";
    EXPECT_GT(defaultParams.smoothing_radius, 0.0f) << "Smoothing radius must be > 0";
}

TEST(Rendering, PlanetAndWaterComposite) {
    glEnable(GL_PROGRAM_POINT_SIZE);
    Scene scene(640,480);
    Renderer renderer(640,480);
    RenderSettings settings;
    auto& solver = scene.GetSphSolver();
    scene.GetCamera().PolarView();

    auto centerPixel = [&] {
        renderer.DrawScene(scene,settings,0,{0,0,640,480});
        glm::vec4 pixel;
        glReadPixels(320,240,1,1,GL_RGBA,GL_FLOAT,&pixel.x);
        EXPECT_EQ(glGetError(), GL_NO_ERROR);
        return pixel;
    };
    EXPECT_EQ(solver.GetParticleCount(), 0);
    auto depthMap = [] {
        std::vector<float> pixels(640*480);
        glReadPixels(0,0,640,480,GL_DEPTH_COMPONENT,GL_FLOAT,pixels.data());
        return pixels;
    };
    auto dry = centerPixel();
    auto ground = depthMap();
    scene.GetCamera().ProcessMouseMovement(0,-580);
    centerPixel();
    auto oppositeGround = depthMap();
    scene.GetCamera().PolarView();
    EXPECT_GT(dry.g, .04f);
    solver.Reset();
    // Wait for the rain to reach the ground before sampling the liquid.
    for (int i = 0; i < 90; ++i) solver.Update(.016f,scene.GetPlanetParams());
    auto wet = centerPixel();
    EXPECT_GT(glm::length(wet-dry), .025f);

    // Test both poles. A single local splash must not pass the coverage test.
    auto coverage = [&](const std::vector<float>& terrain) {
        auto liquid = depthMap();
        int covered = 0, total = 0;
        for (size_t i = 0; i < terrain.size(); ++i) {
            if (terrain[i] >= 1.0f) continue;
            ++total;
            if (terrain[i] - liquid[i] > 1e-5f) ++covered;
        }
        return float(covered) / total;
    };
    EXPECT_GT(coverage(ground), .95f);
    scene.GetCamera().ProcessMouseMovement(0,-580);
    centerPixel();
    EXPECT_GT(coverage(oppositeGround), .95f);
    scene.GetCamera().PolarView();

    // Exercise reallocation with a nonzero viewport origin and an odd size.
    scene.GetCamera().UpdateResolution(513,391);
    renderer.DrawScene(scene,settings,0,{20,10,513,391});
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
    scene.GetCamera().UpdateResolution(640,480);
    EXPECT_EQ(centerPixel(), wet);
    solver.Clear();
    EXPECT_EQ(solver.GetParticleCount(), 0);
    EXPECT_EQ(centerPixel(), dry);
    EXPECT_EQ(depthMap(), ground);
}

TEST(PhysicsValidation, DropPatternsAndParticleCounts) {
    SphParams params;
    params.spawn_count = 12345; // Deliberately not a cube or power of two.
    SphSolver solver(params);
    solver.Reset();
    EXPECT_EQ(solver.GetParticleCount(), params.spawn_count);
    int north = 0;
    for (const auto& p : solver.GetParticlesRaw()) {
        north += p.position.y > 0;
        ASSERT_GT(glm::length(glm::vec3(p.position)), 1.2f);
    }
    EXPECT_EQ(north, params.spawn_count / 2);

    solver.GetParams().shape = WaterShape::Block;
    solver.Reset();
    EXPECT_EQ(solver.GetParticleCount(), params.spawn_count);
    for (const auto& p : solver.GetParticlesRaw()) ASSERT_GE(p.position.y, 3.0f);
}

TEST(EditorControls, PlaybackAndViewport) {
    Editor editor(SDL_GL_GetCurrentWindow(), SDL_GL_GetCurrentContext());
    ImGui::GetIO().IniFilename = nullptr;
    PlanetParams planet;
    SphSolver solver(SphParams{});
    RenderSettings settings;
    std::vector<PointLight> lights;
    Cinematic cinema;
    auto frame = [&] {
        editor.BeginFrame();
        auto output = editor.OnRender(planet, solver, lights, settings, cinema);
        editor.EndFrame();
        return output;
    };
    auto press = [&](ImGuiKey key) {
        ImGui::GetIO().AddKeyEvent(key, true);
        auto output = frame();
        ImGui::GetIO().AddKeyEvent(key, false);
        frame();
        return output;
    };
    frame();
    frame();
    const auto docked = frame().viewport;
    EXPECT_LT(docked.z, 1280);
    EXPECT_TRUE(press(ImGuiKey_Space).sim_reset_requested);
    EXPECT_EQ(press(ImGuiKey_1).play,Film::Flood);
    EXPECT_EQ(press(ImGuiKey_2).play,Film::Ring);
    EXPECT_EQ(press(ImGuiKey_3).play,Film::Collision);
    EXPECT_EQ(press(ImGuiKey_4).play,Film::LivingPlanet);
    EXPECT_TRUE(press(ImGuiKey_P).paused);
    EXPECT_TRUE(press(ImGuiKey_N).step);
    EXPECT_FALSE(press(ImGuiKey_P).paused);
    EXPECT_FALSE(press(ImGuiKey_N).step);
    EXPECT_TRUE(press(ImGuiKey_R).reset_camera);
    EXPECT_TRUE(press(ImGuiKey_F).polar_view);
    press(ImGuiKey_F1);
    EXPECT_TRUE(settings.wireframe);
    EXPECT_EQ(press(ImGuiKey_F10).viewport, glm::ivec4(0,0,1280,800));
    press(ImGuiKey_F10);
    EXPECT_EQ(frame().viewport, docked);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST(Cinematics, FormationsAndPlayback) {
    Scene scene(640,480);
    auto& solver = scene.GetSphSolver();
    auto& camera = scene.GetCamera();
    Cinematic cinema;
    solver.GetParams().spawn_count = 5432;
    solver.GetParams().gravity = -3.f;
    for (Film film : {Film::Flood,Film::Ring,Film::Collision}) {
        cinema.Play(scene,film);
        const auto& f = Cinematic::Info(film);
        EXPECT_EQ(solver.GetParticleCount(),0);
        cinema.Seek(f.release);
        cinema.Advance(scene,0);
        const auto& particles = solver.GetParticlesRaw();
        ASSERT_EQ(particles.size(),32768);
        EXPECT_EQ(solver.GetParams().shape, f.shape);
        cinema.FrameCamera(camera,640.f/480);
        auto vp = camera.GetProjectionMatrix() * camera.GetViewMatrix();
        for (size_t i=0; i<particles.size(); i+=2) {
            glm::vec3 p = particles[i].position;
            auto clip = vp * glm::vec4(p,1);
            ASSERT_LT(std::abs(clip.x),clip.w);
            ASSERT_LT(std::abs(clip.y),clip.w);
            if (film == Film::Ring) {
                glm::vec3 velocity = particles[i].velocity;
                ASSERT_LT(std::abs(glm::dot(p,velocity)), .001f);
                ASSERT_GT(glm::length(velocity),3.f);
            } else if (film == Film::Collision) {
                ASSERT_LT(glm::length(p+glm::vec3(particles[i+1].position)),.001f);
            } else {
                ASSERT_GT(p.y, 2.f);
            }
        }

        cinema.Seek(f.impact);
        for (int i=0; i<32 && cinema.Seeking(); ++i) cinema.Advance(scene,0);
        ASSERT_FALSE(cinema.Seeking());
        EXPECT_FLOAT_EQ(cinema.Time(),f.impact);
        EXPECT_GE(solver.interpolation,0.f);
        EXPECT_LE(solver.interpolation,1.f);
        // Read a simulated particle to verify that the GPU advanced the shot.
        Particle gpu;
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,solver.GetParticleSSBO());
        glGetBufferSubData(GL_SHADER_STORAGE_BUFFER,0,sizeof(gpu),&gpu);
        EXPECT_GT(glm::distance(glm::vec3(gpu.position),glm::vec3(particles[0].position)),.3f);
        cinema.Seek(f.reveal-.5f);
        cinema.Advance(scene,0);
        EXPECT_EQ(solver.GetParticleCount(),0);
    }
    cinema.Seek(100);
    for (int i=0; i<100 && cinema.Seeking(); ++i) cinema.Advance(scene,0);
    EXPECT_TRUE(cinema.Finished());
    cinema.Stop(scene);
    EXPECT_FALSE(cinema.Active());
    EXPECT_EQ(solver.GetParticleCount(),0);
    EXPECT_EQ(solver.GetParams().spawn_count,5432);
    EXPECT_FLOAT_EQ(solver.GetParams().gravity,-3.f);
    EXPECT_EQ(glGetError(),GL_NO_ERROR);
}

TEST(Cinematics, LivingPlanetWaterCycle) {
    glEnable(GL_PROGRAM_POINT_SIZE);
    Scene scene(640,480);
    Renderer renderer(640,480);
    RenderSettings settings;
    Cinematic cinema;
    auto& solver = scene.GetSphSolver();
    ASSERT_EQ(scene.GetWatershed(),nullptr);
    cinema.Play(scene,Film::LivingPlanet);
    const auto& f = Cinematic::Info(cinema.Current());
    const auto* water = scene.GetWatershed();
    ASSERT_NE(water,nullptr);
    EXPECT_FLOAT_EQ(water->Fraction(),0.f);
    EXPECT_EQ(solver.GetParticleCount(),0);
    EXPECT_GT(water->ChannelCount(),0u);
    const auto map = water->RiverMap();
    EXPECT_TRUE(glIsTexture(map));
    const float dry = water->Level();

    auto seek = [&](float t) {
        cinema.Seek(t);
        for (int i=0; i<32 && cinema.Seeking(); ++i) cinema.Advance(scene,0);
        ASSERT_FALSE(cinema.Seeking());
        cinema.FrameCamera(scene.GetCamera(),640.f/480);
        renderer.DrawScene(scene,settings,cinema.Time(),{0,0,640,480});
        EXPECT_EQ(glGetError(),GL_NO_ERROR);
    };
    seek(f.impact);
    EXPECT_GT(solver.GetParticleCount(),0);
    const float rising = water->Level();
    EXPECT_GT(rising,dry);
    EXPECT_LT(rising,water->Coast());
    seek(f.duration);
    EXPECT_TRUE(cinema.Finished());
    EXPECT_EQ(solver.GetParticleCount(),0);
    EXPECT_FLOAT_EQ(water->Fraction(),1.f);
    EXPECT_FLOAT_EQ(water->Level(),water->Coast());
    const auto& terrain = *scene.GetPlanet();
    const auto count = terrain.GetVertices().size();
    unsigned ocean = 0;
    for (unsigned i=0; i<count; ++i) {
        if (terrain.Elevation(i)<water->Level()) ++ocean;
    }
    EXPECT_NEAR(float(ocean)/count,.665f,.035f);

    seek(0);
    EXPECT_EQ(solver.GetParticleCount(),0);
    EXPECT_FLOAT_EQ(water->Fraction(),0.f);
    EXPECT_FLOAT_EQ(water->Level(),dry);
    seek(f.impact);
    EXPECT_FLOAT_EQ(water->Level(),rising);
    cinema.Play(scene,Film::Ring);
    EXPECT_EQ(scene.GetWatershed(),nullptr);
    EXPECT_FALSE(glIsTexture(map));
    cinema.Stop(scene);
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    
    // Register the headless OpenGL context to spin up before tests run
    ::testing::AddGlobalTestEnvironment(new HeadlessGraphicsEnvironment());
    
    return RUN_ALL_TESTS();
}