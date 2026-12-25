#pragma once
#include <glm/glm.hpp>

struct RenderSettings {
    float atmosphere = 1.0f;
    float clouds = 0.32f;
    float waves = 0.65f;
    float clarity = 1.0f;
    float refraction = 0.45f;
    float surfaceRadius = 0.68f;
    glm::vec3 waterColor{0.012f, 0.19f, 0.36f};
    bool wireframe = false;
    bool showLights = true;
    bool stars = true;
};
