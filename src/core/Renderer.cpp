#include "core/Renderer.h"

namespace {
void SetLights(const Shader& shader, const std::vector<PointLight>& lights) {
    const int count = glm::min(8, static_cast<int>(lights.size()));
    shader.SetInt("u_numLights", count);
    for (int i = 0; i < count; ++i) {
        const auto base = "u_lights[" + std::to_string(i) + "].";
        shader.SetVec3(base + "position", lights[i].position);
        shader.SetVec3(base + "color", lights[i].color);
        shader.SetFloat(base + "intensity", lights[i].intensity);
    }
}

void BindTexture(const Shader& shader, const char* name, int slot, GLuint texture) {
    glActiveTexture(GL_TEXTURE0 + slot);
    glBindTexture(GL_TEXTURE_2D, texture);
    shader.SetInt(name, slot);
}
}

Renderer::Renderer(int width, int height)
    : m_scene(width, height), m_surface(width, height, GL_R32F),
      m_scratch(width, height, GL_R32F, false), m_thickness(width, height, GL_RGBA16F, false) {
    glGenVertexArrays(1, &m_dummy_VAO);
}

Renderer::~Renderer() {
    glDeleteVertexArrays(1, &m_dummy_VAO);
}

void Renderer::Fullscreen() const {
    glBindVertexArray(m_dummy_VAO);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
}

void Renderer::DrawScene(Scene& scene, const RenderSettings& settings, float time, const glm::ivec4& vp) {
    const auto& camera = scene.GetCamera();
    const auto& planet = scene.GetPlanetParams();
    const auto& lights = scene.GetLights();
    const auto view = camera.GetViewMatrix();
    const auto projection = camera.GetProjectionMatrix();
    const auto invView = glm::inverse(view);
    const bool particles = scene.GetSphSolver().GetParticleCount() > 0;
    const bool water = particles && !scene.GetWatershed();

    glViewport(vp.x, vp.y, vp.z, vp.w);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (water) {
        for (Framebuffer* target : {&m_scene, &m_surface, &m_scratch, &m_thickness})
            target->Resize(vp.z, vp.w);
        m_scene.Bind();
        glClear(GL_DEPTH_BUFFER_BIT);
    }

    glDisable(GL_DEPTH_TEST);
    m_sky.Bind();
    m_sky.SetMat4("u_invProjection", glm::inverse(projection));
    m_sky.SetMat4("u_invView", invView);
    m_sky.SetFloat("u_radius", 1.0f + planet.sea_level);
    m_sky.SetFloat("u_atmosphere", settings.atmosphere);
    m_sky.SetBool("u_stars", settings.stars);
    SetLights(m_sky, lights);
    Fullscreen();

    glEnable(GL_DEPTH_TEST);
    m_planet.Bind();
    m_planet.SetMat4("model", glm::mat4(1.0f));
    m_planet.SetMat4("view", view);
    m_planet.SetMat4("projection", projection);
    m_planet.SetVec3("u_eye", glm::vec3(invView[3]));
    const auto* watershed = scene.GetWatershed();
    m_planet.SetBool("u_living", watershed != nullptr);
    if (watershed) {
        m_planet.SetFloat("u_level",watershed->Level());
        m_planet.SetFloat("u_coast",watershed->Coast());
        m_planet.SetFloat("u_fill",watershed->Fraction());
        m_planet.SetFloat("u_waves",settings.waves);
        BindTexture(m_planet,"u_rivers",0,watershed->RiverMap());
    }
    m_planet.SetFloat("u_floor", planet.sea_level);
    m_planet.SetFloat("u_amplitude", planet.amplitude);
    m_planet.SetFloat("u_atmosphere", settings.atmosphere);
    m_planet.SetFloat("u_clouds", settings.clouds);
    m_planet.SetFloat("u_time", time);
    SetLights(m_planet, lights);
    if (settings.wireframe) glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    scene.GetPlanet()->Draw();
    if (settings.wireframe) glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    if (particles) DrawWater(scene, settings, time, vp);
    if (settings.showLights) DrawLightBillboard(camera, lights);
}

void Renderer::DrawLightBillboard(const Camera& camera, const std::vector<PointLight>& lights){
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    m_light.Bind();
    m_light.SetMat4("view", camera.GetViewMatrix());
    m_light.SetMat4("projection", camera.GetProjectionMatrix());

    glBindVertexArray(m_dummy_VAO);
    for(const auto& l : lights){
        m_light.SetVec3("u_position", l.position);
        m_light.SetVec3("u_color", l.color * l.intensity);
        m_light.SetBool("u_selected", l.selected);
        m_light.SetFloat("u_pointSize", l.selected ? 22.0f : 14.0f);
        glDrawArrays(GL_POINTS, 0, 1);
    }
    glBindVertexArray(0);
    glDisable(GL_BLEND);
}

void Renderer::DrawWater(Scene& scene, const RenderSettings& settings, float time, const glm::ivec4& vp) {
    const auto& camera = scene.GetCamera();
    auto& solver = scene.GetSphSolver();
    const float radius = solver.GetParams().smoothing_radius * settings.surfaceRadius;
    const auto projection = camera.GetProjectionMatrix();

    m_depth.Bind();
    m_depth.SetMat4("view", camera.GetViewMatrix());
    m_depth.SetMat4("projection", projection);
    m_depth.SetFloat("u_particleRadius", radius);
    m_depth.SetFloat("u_interpolation", solver.interpolation);
    m_depth.SetFloat("u_floor", 1.0f + scene.GetPlanetParams().sea_level);
    m_depth.SetFloat("u_kernel", solver.GetParams().smoothing_radius);
    m_depth.SetFloat("u_height", float(vp.w));
    m_depth.SetBool("u_thickness", false);
    m_depth.SetBool("u_spray", false);
    const bool rain = scene.GetWatershed() != nullptr;
    m_depth.SetBool("u_rain", rain);
    if (rain) {
        // In Living Planet, only airborne rain uses particles. The receiving
        // surface comes from the terrain water budget, even during the storm.
        DrawSpray(solver);
        return;
    }

    // Front of the liquid, then the sum of visible particle chords.
    m_surface.Bind();
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    BindTexture(m_depth, "u_sceneDepth", 0, m_scene.GetDepthAttachment());
    glBindVertexArray(solver.GetVAO());
    glDrawArrays(GL_POINTS, 0, solver.GetParticleCount());

    m_thickness.Bind();
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    m_depth.SetBool("u_thickness", true);
    glDrawArrays(GL_POINTS, 0, solver.GetParticleCount());
    glBindVertexArray(0);
    glDisable(GL_BLEND);

    // Separable bilateral filter. Keep depth in full precision for normal reconstruction.
    m_blur.Bind();
    BindTexture(m_blur, "u_thickness", 1, m_thickness.GetColorAttachment());
    m_blur.SetFloat("u_radius", radius);
    m_blur.SetFloat("u_pixelScale", projection[1][1] * vp.w * 0.5f);
    m_scratch.Bind();
    BindTexture(m_blur, "u_depth", 0, m_surface.GetColorAttachment());
    m_blur.SetBool("u_horizontal", true);
    Fullscreen();
    m_surface.Bind();
    BindTexture(m_blur, "u_depth", 0, m_scratch.GetColorAttachment());
    m_blur.SetBool("u_horizontal", false);
    Fullscreen();

    m_surface.Unbind();
    glViewport(vp.x, vp.y, vp.z, vp.w);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    m_composite.Bind();
    m_composite.SetMat4("u_invProjection", glm::inverse(projection));
    m_composite.SetMat4("u_projection", projection);
    m_composite.SetMat4("u_view", camera.GetViewMatrix());
    m_composite.SetFloat("u_opacity", solver.opacity);
    m_composite.SetFloat("u_floor", 1.0f + scene.GetPlanetParams().sea_level);
    m_composite.SetFloat("u_radius", radius);
    m_composite.SetFloat("u_atmosphere", settings.atmosphere);
    m_composite.SetFloat("u_waves", settings.waves);
    m_composite.SetFloat("u_time", time);
    m_composite.SetFloat("u_clarity", settings.clarity);
    m_composite.SetFloat("u_refraction", settings.refraction);
    m_composite.SetVec3("u_waterColor", settings.waterColor);
    SetLights(m_composite, scene.GetLights());
    BindTexture(m_composite, "u_depth", 0, m_surface.GetColorAttachment());
    BindTexture(m_composite, "u_scene", 1, m_scene.GetColorAttachment());
    BindTexture(m_composite, "u_sceneDepth", 2, m_scene.GetDepthAttachment());
    BindTexture(m_composite, "u_thickness", 3, m_thickness.GetColorAttachment());
    Fullscreen();
    glActiveTexture(GL_TEXTURE0);
    glDepthFunc(GL_LESS);

    DrawSpray(solver);
}

void Renderer::DrawSpray(const SphSolver& solver) {
    // Sparse spray has no connected surface. Draw it over the composite with
    // depth testing so it cannot corrupt normals or appear through terrain.
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    m_depth.Bind();
    m_depth.SetBool("u_spray", true);
    m_depth.SetFloat("u_opacity", solver.opacity);
    glBindVertexArray(solver.GetVAO());
    glDrawArrays(GL_POINTS, 0, solver.GetParticleCount());
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}
