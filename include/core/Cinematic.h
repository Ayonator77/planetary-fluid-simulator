#pragma once
#include "core/Scene.h"

enum class Film { None, Flood, Ring, Collision, LivingPlanet };

struct FilmInfo {
    const char* title;
    WaterShape shape;
    float reveal, release, impact, flow, settle, duration;
};

class Cinematic {
public:
    static const FilmInfo& Info(Film film);
    void Play(Scene& scene, Film film);
    void Stop(Scene& scene);
    void Seek(float seconds);
    void Advance(Scene& scene, float seconds);
    void FrameCamera(Camera& camera, float aspect) const;
    Film Current() const { return m_film; }
    bool Active() const { return m_film != Film::None; }
    bool Seeking() const { return m_seeking; }
    bool Finished() const { return Active() && !m_seeking && m_time >= Info(m_film).duration; }
    float Time() const { return m_time; }
    const char* Phase() const;
    bool followCamera = true;

private:
    Film m_film = Film::None;
    SphParams m_manual{};
    float m_time = 0, m_scale = 1;
    int m_ticks = 0;
    bool m_seeking = false;
};
