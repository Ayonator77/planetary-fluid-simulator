#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

class Camera {
public:
  Camera(int width, int height);

  // input handlers
  void ProcessMouseMovement(float x_offset, float y_offset);
  void ProcessMouseScroll(float y_offset);

  // matrix generators
  glm::mat4 GetViewMatrix() const;
  glm::mat4 GetProjectionMatrix() const;
  void SetOrbit(float yaw, float pitch, float distance, float targetY) {
    m_yaw = yaw;
    m_pitch = pitch;
    m_radius = distance;
    m_target = {0, targetY, 0};
  }
  void PolarView() { m_target = {}; m_pitch = 87.0f; m_radius = 4.6f; }
  void UpdateResolution(int width, int height);

private:
  glm::vec3 m_target; // center of the planet
  float m_radius;     // distance from the planet
  float m_pitch;      // up/down angle
  float m_yaw;        // left/right angle

  int m_screen_width;
  int m_screen_height;
};
