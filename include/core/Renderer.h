#pragma once
#include "core/Framebuffer.h"
#include "core/RenderSettings.h"
#include "core/Shader.h"
#include "core/Scene.h"

class Renderer {
public:
    Renderer(int width, int height);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    void DrawScene(Scene& scene, const RenderSettings& settings, float time, const glm::ivec4& viewport);

private:
    void Fullscreen() const;
    void DrawSpray(const SphSolver& solver);
    void DrawLightBillboard(const Camera& camera, const std::vector<PointLight>& lights);
    void DrawWater(Scene& scene, const RenderSettings& settings, float time, const glm::ivec4& viewport);

    Shader m_sky{"assets/shaders/fullscreen.vert", "assets/shaders/sky.frag"};
    Shader m_planet{"assets/shaders/planet.vert", "assets/shaders/planet.frag"};
    Shader m_light{"assets/shaders/light.vert", "assets/shaders/light.frag"};
    Shader m_depth{"assets/shaders/ssfr_depth.vert", "assets/shaders/ssfr_depth.frag"};
    Shader m_blur{"assets/shaders/fullscreen.vert", "assets/shaders/ssfr_blur.frag"};
    Shader m_composite{"assets/shaders/fullscreen.vert", "assets/shaders/ssfr_debug.frag"};
    Framebuffer m_scene, m_surface, m_scratch, m_thickness;
    unsigned int m_dummy_VAO = 0;
};
